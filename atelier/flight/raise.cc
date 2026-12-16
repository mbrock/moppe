#include <atelier/flight/relief.hh>

#include <moppe/nhal/shader_units.hh>
#include <moppe/terrain/elevation_hash.hh>
#include <moppe/terrain/gpu_evolution.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>

#include <orogeny_ice_downsample.hh>

namespace moppe::flight {
  namespace {
    using namespace terrain;
    using Clock = std::chrono::steady_clock;
    namespace reduction = nhal::shaders::orogeny_ice_downsample;

    void checkpoint (std::stop_token stop) {
      if (stop.stop_requested ())
        throw std::runtime_error ("Terrain generation stopped");
    }

    seconds_t elapsed (Clock::time_point start) {
      return seconds (
        std::chrono::duration<float> (Clock::now () - start).count ());
    }

    spatial_extent_t extent (const Recipe& recipe) {
      const auto width = meters_value (recipe.period);
      return spatial_extent_in_metres (Vec3 (width, 320, width));
    }

    StreamPowerEvolution climate (const Recipe& recipe) {
      return make_world_recipe (extent (recipe),
                                recipe.resolution,
                                recipe.seed,
                                datum,
                                TerrainGenerationProfile::Play)
        .evolution ();
    }

    int steps (const StreamPowerEvolution& model) {
      return static_cast<int> (
        std::ceil ((julian_years_f64_t (model.duration) / model.time_step)
                     .numerical_value_in (one)));
    }

    Rasters::writer borrow (Rasters& pool) {
      auto writer = pool.try_borrow ();
      if (!writer)
        throw std::logic_error ("Flight preview exceeded its sample budget");
      return std::move (*writer);
    }

    // Always include the final surface. Sample more frequently during
    // uplift, when the mountains rise out of the flat survey.
    bool sample (int done, int total, int extra) {
      return done == total || done == extra || done == 1 || done == 2 ||
             done == 6 || done == 10 || done % ((total + 9) / 10) == 0;
    }

    void reduce (std::span<const SurfaceElevation> in,
                 int n,
                 std::span<SurfaceElevation> out,
                 int side) {
      if (side == n) {
        std::ranges::copy (in, out.begin ());
        return;
      }
      // The exact block footprint used by the glacial reduction kernel.
      const int block = n / side;
      const auto values = surface_elevation_values (in);
      auto result = surface_elevation_values (out);
      for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x) {
          float sum = 0;
          for (int dz = 0; dz < block; ++dz)
            for (int dx = 0; dx < block; ++dx)
              sum += values[(z * block + dz) * n + x * block + dx];
          result[z * side + x] = sum / (block * block);
        }
    }

    // On the solver's private queue. Never bring the complete height field
    // back to the CPU for a preview, even for the coarse multigrid steps.
    class Reduction {
    public:
      Reduction (nhal::Device& gpu, const OrogenyShaders& shaders, int side)
          : m_gpu (gpu), m_side (side) {
        m_pipeline = gpu.create_compute_pipeline (
          { &reduction::program, shaders.orogeny_ice_downsample, "relief" });
        m_out = gpu.create_buffer ({ .size = m_side * m_side * sizeof (float),
                                     .usage = nhal::buffer_storage_write,
                                     .label = "relief" });
      }

      ~Reduction () {
        m_gpu.destroy (m_out);
        m_gpu.destroy (m_pipeline);
      }

      void copy (const TerrainDomain& domain,
                 nhal::Buffer heights,
                 std::span<SurfaceElevation> out) {
        if (domain.width () % m_side || domain.height () % m_side)
          throw std::logic_error ("Uneven preview blocks");
        const auto bits = [] (std::uint32_t n) {
          return std::bit_cast<float> (n);
        };
        reduction::Ice params {};
        params.ice_dims = { bits (domain.width ()),
                            bits (domain.height ()),
                            bits (m_side),
                            bits (m_side) };
        if (!m_gpu.begin_frame ())
          throw std::runtime_error ("Terrain preview frame unavailable");
        m_gpu.begin_compute_pass ("relief");
        m_gpu.set_pipeline (m_pipeline);
        m_gpu.set_uniforms (0, params);
        m_gpu.set_buffer (1, heights);
        m_gpu.set_buffer (2, m_out);
        m_gpu.dispatch (m_side * m_side / 128);
        m_gpu.end_compute_pass ();
        m_gpu.end_frame ();
        m_gpu.read_buffer (m_out, 0, std::as_writable_bytes (out));
      }

    private:
      nhal::Device& m_gpu;
      std::uint32_t m_side;
      nhal::Pipeline m_pipeline;
      nhal::Buffer m_out;
    };

    // Retain only the authoritative column, independent of all previews.
    ElevationField field (map::SurfaceGeometry&& source) {
      using Land = spatial::Bundle<TerrainDomain, SurfaceElevation>;
      auto land = std::make_shared<const Land> (
        source.domain (), std::move (spatial::get<surface_elevation> (source)));
      return [land] (plan_position_t p) {
        const auto& d = land->domain ();
        const auto& heights = spatial::get<surface_elevation> (*land);
        return spatial::sample_field (
          d, at_height (p, 0.0f * u::m), [&] (TerrainIndex i) {
            return heights[d.offset (i)];
          });
      };
    }
  }

  int Recipe::preview_side () const {
    return std::min (resolution, 256);
  }

  Plate sketch (const Recipe& recipe, Rasters& pool, std::stop_token stop) {
    const auto side = recipe.preview_side ();
    map::SurfaceGeometry coarse (TerrainDomain (side, side, extent (recipe)));
    map::initialize_terrain (coarse, recipe.seed, datum, {}, stop);
    auto writer = borrow (pool);
    std::ranges::copy (spatial::get<surface_elevation> (coarse),
                       writer.writable ().begin ());
    return { 0,
             steps (climate (recipe)),
             std::move (writer).seal (pool.slot_size ()) };
  }

  World raise_land (const Recipe& recipe,
                    std::stop_token stop,
                    Rasters& pool,
                    int extra,
                    const std::function<void (Plate)>& publish) {
    const auto start = Clock::now ();
    const int n = recipe.resolution;
    const auto model = climate (recipe);
    map::SurfaceGeometry surface (TerrainDomain (n, n, extent (recipe)));
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed, datum, {}, stop);
    checkpoint (stop);
    const auto geology = elapsed (start);
    const auto begin = Clock::now ();
    const auto capture = [&] (int done, int total, auto&& copy) {
      checkpoint (stop);
      if (publish && sample (done, total, extra)) {
        auto writer = borrow (pool);
        copy (writer.writable ());
        publish ({ done, total, std::move (writer).seal (pool.slot_size ()) });
      }
    };
    LocalEvolutionBudget budget;
    if (recipe.backend == EvolutionBackend::Cpu) {
      const auto report = map::evolve_terrain (
        surface,
        uplift,
        model,
        [&] (IterationCount done,
             IterationCount total,
             std::span<const SurfaceElevation> heights) {
          capture (done.numerical_value_in (one),
                   total.numerical_value_in (one),
                   [&] (auto out) {
                     reduce (heights, n, out, recipe.preview_side ());
                   });
        });
      budget = { report.tectonic_uplift_volume,
                 report.exported_sediment_volume,
                 report.sediment_balance_residual,
                 std::nullopt };
    } else {
      auto device = create_orogeny_device ();
      const auto& shaders = orogeny_shaders ();
      std::optional<Reduction> preview;
      if (publish)
        preview.emplace (*device, shaders, recipe.preview_side ());
      budget = evolve_gpu (
        *device,
        shaders,
        surface,
        uplift,
        model,
        recipe.backend == EvolutionBackend::GpuMultigrid,
        { .step =
            [&] (int done, int total, const TerrainDomain& d, nhal::Buffer h) {
              capture (
                done, total, [&] (auto out) { preview->copy (d, h, out); });
            },
          .interactive = bool (publish) });
    }
    checkpoint (stop);
    const auto evolution = elapsed (begin);
    const auto hash =
      elevation_hash (spatial::get<surface_elevation> (surface));
    return std::make_shared<const Country> (
      recipe, field (std::move (surface)), hash, geology, evolution, budget);
  }
}
