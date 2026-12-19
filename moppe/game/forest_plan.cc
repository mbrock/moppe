#include <moppe/game/forest_plan.hh>

#include <moppe/game/forest_recruitment.hh>
#include <moppe/parallel.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace moppe::game {
  namespace {
    constexpr std::uint64_t forest_plan_magic = 0x4d4f505045465253ULL;
    constexpr std::uint32_t forest_plan_version = 21;

    struct ForestPlanHeader {
      std::uint64_t magic;
      std::uint32_t version;
      std::uint32_t seed;
      std::array<float, 3> period;
      std::uint32_t reserved;
      std::uint64_t site_count;
    };

    struct ForestSiteRecord {
      std::array<float, 3> position;
      std::array<float, 3> normal;
      float cover;
      float moisture;
      float size;
      std::uint32_t seed;
      std::uint32_t form;
      std::uint32_t age;
    };

    static_assert (std::is_trivially_copyable_v<ForestPlanHeader>);
    static_assert (std::is_trivially_copyable_v<ForestSiteRecord>);
    static_assert (sizeof (ForestPlanHeader) == 40);
    static_assert (sizeof (ForestSiteRecord) == 48);

    using ForestCandidate = woodland::Candidate;

    position_t sample_position (meters_t x, meters_t z) {
      return position (
        Vec3 (x.numerical_value_in (u::m), 0, z.numerical_value_in (u::m)));
    }

    // Precomputed bilinear interpolation weights and offsets for one point on
    // a TerrainDomain, matching TerrainDomain::visit_interpolation_stencil and
    // spatial::sample_field bit for bit.
    struct BilinearStencil {
      std::array<std::size_t, 4> offsets;
      std::array<blend_weight_t, 4> weights;

      BilinearStencil (const terrain::TerrainDomain& domain,
                       meters_t x_pos,
                       meters_t z_pos) {
        const std::size_t width = domain.width ();
        const std::size_t height = domain.height ();
        const auto cells = [] (meters_t along, meters_t spacing) {
          return (along / spacing).numerical_value_in (mp_units::one);
        };
        const proportion_t x =
          terrain::wrap_coordinate (cells (x_pos, domain.spacing_x ()),
                                    static_cast<float> (width)) *
          proportion[one];
        const proportion_t z =
          terrain::wrap_coordinate (cells (z_pos, domain.spacing_z ()),
                                    static_cast<float> (height)) *
          proportion[one];
        const std::size_t x0 =
          static_cast<std::size_t> (std::floor (x.numerical_value_in (one)));
        const std::size_t z0 =
          static_cast<std::size_t> (std::floor (z.numerical_value_in (one)));
        const std::size_t x1 = (x0 + 1) % width;
        const std::size_t z1 = (z0 + 1) % height;
        const blend_weight_t tx =
          (x.numerical_value_in (one) - static_cast<float> (x0)) *
          blend_weight[one];
        const blend_weight_t tz =
          (z.numerical_value_in (one) - static_cast<float> (z0)) *
          blend_weight[one];
        const blend_weight_t sx = 1.0f * blend_weight[one] - tx;
        const blend_weight_t sz = 1.0f * blend_weight[one] - tz;
        const auto weight = [] (blend_weight_t a, blend_weight_t b) {
          return quantity_cast<blend_weight> (
            quantity_cast<dimensionless> (a * b));
        };
        offsets = {
          z0 * width + x0, z0 * width + x1, z1 * width + x0, z1 * width + x1
        };
        weights = {
          weight (sx, sz), weight (tx, sz), weight (sx, tz), weight (tx, tz)
        };
      }

      template <typename Column>
      auto sample (const Column& column) const {
        using Value = typename Column::value_type;
        if constexpr (mp_units::QuantityPoint<Value>) {
          const Value anchor = column[offsets[0]];
          using Difference =
            decltype (std::declval<Value> () - std::declval<Value> ());
          Difference offset {};
          for (std::size_t k = 0; k < 4; ++k)
            offset += weights[k].numerical_value_in (one) *
                      (column[offsets[k]] - anchor);
          return anchor + offset;
        } else {
          Value result {};
          for (std::size_t k = 0; k < 4; ++k)
            result += weights[k].numerical_value_in (one) * column[offsets[k]];
          return result;
        }
      }
    };

    map::SurfaceMoisture
    moisture_at (const map::SurfaceReadings& readings, meters_t x, meters_t z) {
      return spatial::sample<map::surface_moisture> (readings,
                                                     sample_position (x, z));
    }

    bool roots_dry (const map::SurfaceGeometry& surface,
                    const terrain::WaterSheets& water,
                    bool same_water_domain,
                    meters_t x,
                    meters_t z) {
      const auto& ground_col =
        spatial::get<terrain::surface_elevation> (surface);
      const auto& water_col = spatial::get<terrain::surface_elevation> (water);
      const terrain::TerrainDomain& surface_domain = surface.domain ();
      return woodland::roots_dry (x, z, [&] (meters_t px, meters_t pz) {
        terrain::SurfaceElevation ground;
        terrain::SurfaceElevation level;
        if (same_water_domain) {
          const BilinearStencil stencil (surface_domain, px, pz);
          ground = stencil.sample (ground_col);
          level = stencil.sample (water_col);
        } else {
          const position_t where = sample_position (px, pz);
          ground = spatial::sample<terrain::surface_elevation> (surface, where);
          level = spatial::sample<terrain::surface_elevation> (water, where);
        }
        return level - ground;
      });
    }

    position_t forest_position (meters_t x,
                                terrain::SurfaceElevation elevation,
                                meters_t z) {
      return position (
        Vec3 (x.numerical_value_in (u::m),
              elevation.delta_from_zero ().numerical_value_in (u::m),
              z.numerical_value_in (u::m)));
    }

    bool same_extent (const std::array<float, 3>& stored,
                      const spatial_extent_t& expected) {
      const Vec3 value = extent_value (expected);
      return stored[0] == value[0] && stored[1] == value[1] &&
             stored[2] == value[2];
    }

    template <typename T>
    void write_record (std::ofstream& output, const T& value) {
      output.write (reinterpret_cast<const char*> (&value), sizeof (value));
      if (!output)
        throw std::runtime_error ("could not write forest plan");
    }
  }

  ForestPlan plan_global_forest (const map::SurfaceGeometry& surface,
                                 const map::SurfaceReadings& readings,
                                 const terrain::WaterSheets& water,
                                 std::uint32_t seed,
                                 meters_t spacing) {
    if (spacing <= 0.0f * u::m)
      throw std::invalid_argument ("Forest spacing must be positive");
    const terrain::TerrainDomain& domain = surface.domain ();
    ForestPlan plan;
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    plan.period = spatial_extent_in_metres (Vec3 (
      width.numerical_value_in (u::m), 0, depth.numerical_value_in (u::m)));
    // Draw a deterministic uniform proposal stream over the whole torus, then
    // use habitat-weighted selection and Matérn-style priority thinning. The
    // count matches the earlier fine proposal density, but positions have no
    // cell boundaries or preferred row and column for the hard-core pass to
    // inherit.
    // Widen the global planting pitch above 10 km so memory stays
    // bounded on 16 GiB machines while 10 km and smaller worlds stay exact.
    const meters_t largest_side = std::max (width, depth);
    const meters_t effective_spacing =
      largest_side > 10000.0f * u::m
        ? spacing * std::pow (meters_value (largest_side) / 10000.0f, 0.78f)
        : spacing;
    const meters_t proposal_spacing = effective_spacing / std::sqrt (2.0f);
    const std::uint64_t proposal_count = std::max<std::uint64_t> (
      1,
      static_cast<std::uint64_t> (
        std::ceil ((width / proposal_spacing).numerical_value_in (one) *
                   (depth / proposal_spacing).numerical_value_in (one))));
    const auto& moisture_col = spatial::get<map::surface_moisture> (readings);
    const auto& bedrock_col = spatial::get<map::bedrock_exposure> (readings);
    const auto& alvar_col = spatial::get<map::alvar_abundance> (readings);
    const auto& surface_normal_col =
      spatial::get<terrain::terrain_normal> (surface);
    const terrain::TerrainDomain& readings_domain = readings.domain ();
    const bool same_surface_readings = (domain == readings_domain);
    const bool same_water_domain = (domain == water.domain ());
    const woodland::Groves groves { width, depth, seed };
    const std::size_t chunks = std::min<std::size_t> (
      parallel_width (),
      std::max<std::size_t> (1,
                             static_cast<std::size_t> (proposal_count / 4096)));
    std::vector<spatial::LargeVector<ForestCandidate>> chunk_candidates (
      chunks);
    parallel_for (
      chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
        for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
          const std::uint64_t begin = proposal_count * chunk / chunks;
          const std::uint64_t end = proposal_count * (chunk + 1) / chunks;
          auto& local = chunk_candidates[chunk];
          local.reserve (static_cast<std::size_t> ((end - begin) / 12));
          for (std::uint64_t proposal = begin; proposal < end; ++proposal) {
            const std::uint32_t identity =
              lattice_hash (static_cast<std::uint32_t> (proposal),
                            static_cast<std::uint32_t> (proposal >> 32),
                            seed);
            const proportion_t plant_draw = woodland::draw (identity, 2);
            if (plant_draw.numerical_value_in (one) >
                woodland::proposal_scale_max.numerical_value_in (one))
              continue;
            const meters_t x = hash_lane (identity, 0) * width;
            const meters_t z = hash_lane (identity, 1) * depth;
            const BilinearStencil stencil (readings_domain, x, z);
            const terrain::TerrainNormal ground_normal =
              same_surface_readings
                ? stencil.sample (surface_normal_col)
                : BilinearStencil (domain, x, z).sample (surface_normal_col);
            const proportion_t substrate =
              woodland::soil_suitability (stencil.sample (bedrock_col),
                                          stencil.sample (alvar_col),
                                          ground_normal);
            const auto candidate = woodland::recruit (
              x,
              z,
              identity,
              plant_draw,
              substrate,
              groves,
              [&]<typename Field> (Field) {
                return stencil.sample (spatial::get<Field {}> (readings));
              },
              [&] {
                return roots_dry (surface, water, same_water_domain, x, z);
              });
            if (candidate)
              local.push_back (*candidate);
          }
          std::ranges::sort (local, woodland::precedes);
        }
      });

    spatial::LargeVector<ForestCandidate> candidates;
    if (chunks == 1) {
      candidates = std::move (chunk_candidates[0]);
    } else {
      std::vector<std::size_t> runs;
      runs.reserve (chunks + 1);
      runs.push_back (0);
      for (const auto& local : chunk_candidates)
        runs.push_back (runs.back () + local.size ());
      candidates.resize (runs.back ());
      parallel_for (
        chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
          for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
            std::ranges::copy (chunk_candidates[chunk],
                               candidates.begin () +
                                 static_cast<std::ptrdiff_t> (runs[chunk]));
            spatial::LargeVector<ForestCandidate> ().swap (
              chunk_candidates[chunk]);
          }
        });
      chunk_candidates.clear ();
      while (runs.size () > 2) {
        const std::size_t pairs = (runs.size () - 1) / 2;
        parallel_for (
          pairs, 1, [&] (std::size_t first_pair, std::size_t last_pair) {
            for (std::size_t pair = first_pair; pair < last_pair; ++pair) {
              const auto first = candidates.begin () +
                                 static_cast<std::ptrdiff_t> (runs[pair * 2]);
              const auto mid = candidates.begin () +
                               static_cast<std::ptrdiff_t> (runs[pair * 2 + 1]);
              const auto last =
                candidates.begin () +
                static_cast<std::ptrdiff_t> (runs[pair * 2 + 2]);
              std::inplace_merge (first, mid, last, woodland::precedes);
            }
          });
        std::vector<std::size_t> next_runs;
        next_runs.reserve ((runs.size () + 1) / 2 + 1);
        for (std::size_t i = 0; i < runs.size (); i += 2)
          next_runs.push_back (runs[i]);
        if (next_runs.back () != runs.back ())
          next_runs.push_back (runs.back ());
        runs = std::move (next_runs);
      }
    }
    const meters_t exclusion =
      effective_spacing * woodland::exclusion_ratio.numerical_value_in (one);
    // How many whole lengths of SPAN fit, rounded up.
    const auto lengths = [] (meters_t extent, meters_t span) {
      return std::ceil ((extent / span).numerical_value_in (one));
    };
    const std::uint32_t bins_x =
      std::max (1U, static_cast<std::uint32_t> (lengths (width, exclusion)));
    const std::uint32_t bins_z =
      std::max (1U, static_cast<std::uint32_t> (lengths (depth, exclusion)));
    const meters_t bin_x = width / static_cast<float> (bins_x);
    const meters_t bin_z = depth / static_cast<float> (bins_z);
    const int reach_x = static_cast<int> (lengths (exclusion, bin_x));
    const int reach_z = static_cast<int> (lengths (exclusion, bin_z));
    spatial::LargeVector<std::int32_t> heads (
      static_cast<std::size_t> (bins_x) * bins_z, -1);
    spatial::LargeVector<std::int32_t> next;
    spatial::LargeVector<ForestCandidate> accepted;
    next.reserve (candidates.size ());
    accepted.reserve (candidates.size ());
    const auto wrap = [] (int value, std::uint32_t period) {
      const int extent = static_cast<int> (period);
      value %= extent;
      return static_cast<std::uint32_t> (value < 0 ? value + extent : value);
    };
    const square_meters_t exclusion_squared = exclusion * exclusion;
    const auto bin_of = [] (meters_t at, meters_t bin, std::uint32_t bins) {
      return std::min (
        static_cast<std::uint32_t> ((at / bin).numerical_value_in (one)),
        bins - 1);
    };

    for (const ForestCandidate& candidate : candidates) {
      const std::uint32_t bx = bin_of (candidate.x, bin_x, bins_x);
      const std::uint32_t bz = bin_of (candidate.z, bin_z, bins_z);
      bool separated = true;
      for (int dz = -reach_z; separated && dz <= reach_z; ++dz)
        for (int dx = -reach_x; separated && dx <= reach_x; ++dx) {
          const std::uint32_t nx = wrap (static_cast<int> (bx) + dx, bins_x);
          const std::uint32_t nz = wrap (static_cast<int> (bz) + dz, bins_z);
          std::int32_t index =
            heads[static_cast<std::size_t> (nz) * bins_x + nx];
          while (index >= 0) {
            const ForestCandidate& neighbour =
              accepted[static_cast<std::size_t> (index)];
            const meters_t delta_x =
              terrain::minimum_image_delta (candidate.x - neighbour.x, width);
            const meters_t delta_z =
              terrain::minimum_image_delta (candidate.z - neighbour.z, depth);
            if (delta_x * delta_x + delta_z * delta_z < exclusion_squared) {
              separated = false;
              break;
            }
            index = next[static_cast<std::size_t> (index)];
          }
        }
      if (!separated)
        continue;
      const std::size_t bin = static_cast<std::size_t> (bz) * bins_x + bx;
      next.push_back (heads[bin]);
      heads[bin] = static_cast<std::int32_t> (accepted.size ());
      accepted.push_back (candidate);
    }

    plan.sites.resize (accepted.size ());
    const auto& surface_elev_col =
      spatial::get<terrain::surface_elevation> (surface);
    parallel_for (
      accepted.size (), 256, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const ForestCandidate& candidate = accepted[i];
          const meters_t x = candidate.x;
          const meters_t z = candidate.z;
          const map::ForestCover cover = candidate.cover;
          const BilinearStencil surface_stencil (domain, x, z);
          const terrain::SurfaceElevation elevation =
            surface_stencil.sample (surface_elev_col);
          const terrain::TerrainNormal normal =
            surface_stencil.sample (surface_normal_col);
          const map::SurfaceMoisture sampled_moisture =
            same_surface_readings ? surface_stencil.sample (moisture_col)
                                  : moisture_at (readings, x, z);
          ForestSite& site = plan.sites[i];
          site = { .position = forest_position (x, elevation, z),
                   .normal = normal,
                   .cover = cover,
                   .moisture = sampled_moisture,
                   .seed = candidate.identity };
          woodland::mature (site, candidate);
        }
      });
    return plan;
  }

  void save_forest_plan (const ForestPlan& plan,
                         std::uint32_t seed,
                         const std::string& path) {
    const Vec3 period = extent_value (plan.period);
    const ForestPlanHeader header {
      .magic = forest_plan_magic,
      .version = forest_plan_version,
      .seed = seed,
      .period = { period[0], period[1], period[2] },
      .reserved = 0,
      .site_count = plan.sites.size (),
    };
    std::ofstream output (path, std::ios::binary | std::ios::trunc);
    if (!output)
      throw std::runtime_error ("could not create forest plan: " + path);
    write_record (output, header);
    for (const ForestSite& site : plan.sites) {
      const Vec3 point = position_value (site.position);
      const Vec3 normal = site.normal.numerical_value_in (one);
      const ForestSiteRecord record {
        .position = { point[0], point[1], point[2] },
        .normal = { normal[0], normal[1], normal[2] },
        .cover = site.cover.numerical_value_in (one),
        .moisture = site.moisture.numerical_value_in (one),
        .size = site.size.numerical_value_in (one),
        .seed = site.seed,
        .form = static_cast<std::uint32_t> (site.form),
        .age = static_cast<std::uint32_t> (site.age),
      };
      write_record (output, record);
    }
    output.close ();
    if (!output)
      throw std::runtime_error ("could not write forest plan: " + path);
  }

  std::optional<ForestPlan>
  try_load_forest_plan (const std::string& path,
                        std::uint32_t seed,
                        const spatial_extent_t& expected_period) {
    std::ifstream input (path, std::ios::binary);
    ForestPlanHeader header {};
    input.read (reinterpret_cast<char*> (&header), sizeof (header));
    if (!input || header.magic != forest_plan_magic ||
        header.version != forest_plan_version || header.seed != seed ||
        !same_extent (header.period, expected_period) ||
        header.site_count > 25'000'000)
      return std::nullopt;
    const std::uintmax_t expected_bytes =
      sizeof (header) + header.site_count * sizeof (ForestSiteRecord);
    std::error_code error;
    if (std::filesystem::file_size (path, error) != expected_bytes || error)
      return std::nullopt;

    ForestPlan plan;
    plan.period = expected_period;
    plan.sites.reserve (static_cast<std::size_t> (header.site_count));
    for (std::uint64_t i = 0; i < header.site_count; ++i) {
      ForestSiteRecord record {};
      input.read (reinterpret_cast<char*> (&record), sizeof (record));
      if (!input ||
          record.form > static_cast<std::uint32_t> (ForestForm::Snag) ||
          record.age > static_cast<std::uint32_t> (ForestAge::Ancient))
        return std::nullopt;
      plan.sites.push_back (
        { .position = position (
            Vec3 (record.position[0], record.position[1], record.position[2])),
          .normal =
            Vec3 (record.normal[0], record.normal[1], record.normal[2]) *
            terrain::terrain_normal[one],
          .cover = record.cover * map::forest_cover[one],
          .moisture = record.moisture * map::surface_moisture[one],
          .size = record.size * tree_size_factor[one],
          .seed = record.seed,
          .form = static_cast<ForestForm> (record.form),
          .age = static_cast<ForestAge> (record.age) });
    }
    return plan;
  }
}
