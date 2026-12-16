#include <atelier/flight/relief.hh>

#include <moppe/terrain/elevation_hash.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace moppe::flight {
  namespace {
    using namespace terrain;
    using Clock = std::chrono::steady_clock;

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
    bool sample (IterationCount done, IterationCount total, int extra) {
      constexpr auto step = iteration_count[one];
      const IterationCount interval = ((total + 9 * step) / 10);
      return done == total || done == extra * step || done == 1 * step ||
             done == 2 * step || done == 6 * step || done == 10 * step ||
             done % interval == IterationCount {};
    }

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
    const auto capture = [&] (IterationCount completed,
                              IterationCount count,
                              const EvolutionPreview::Copy& copy) {
      checkpoint (stop);
      if (publish && copy && sample (completed, count, extra)) {
        auto writer = borrow (pool);
        copy (writer.writable ());
        publish ({ completed.numerical_value_in (one),
                   count.numerical_value_in (one),
                   std::move (writer).seal (pool.slot_size ()) });
      }
    };
    const auto budget = evolve_local (
      surface,
      uplift,
      model,
      recipe.backend,
      { .side = publish ? std::uint32_t (recipe.preview_side ()) : 0u,
        .step = capture,
        .interactive = bool (publish) });
    checkpoint (stop);
    const auto evolution = elapsed (begin);
    const auto hash =
      elevation_hash (spatial::get<surface_elevation> (surface));
    return std::make_shared<const Country> (
      recipe, field (std::move (surface)), hash, geology, evolution, budget);
  }
}
