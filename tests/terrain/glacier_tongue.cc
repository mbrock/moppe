#include <moppe/terrain/glacier_tongue.hh>
#include <moppe/terrain/rock_shelves.hh>

#include <tests/test.hh>

#include <string>

namespace moppe::terrain {
  MOPPE_TEST (glacier_follows_the_trough_and_reserves_water_and_paths) {
    const TerrainDomain grid (512, 512, 156.25f * u::m, 156.25f * u::m);
    map::SurfaceGeometry ground (grid);
    map::SurfaceReadings readings (grid);
    WaterSheets water (grid);
    auto& bed = spatial::get<surface_elevation> (ground);
    auto& shore = spatial::get<map::waterline_distance> (readings);
    const auto at = [&] (int step, int side = 0) {
      return grid.offset (
        { std::size_t (316 - step), std::size_t (246 + step + side) });
    };
    for (auto& h : bed)
      h = surface_elevation_point (1400.f * u::m);
    for (int step = 0; step < 12; ++step) {
      bed[at (step)] = surface_elevation_point ((1100.f - 40.f * step) * u::m);
      shore[at (step)] = 120.f * map::waterline_distance[u::m];
    }
    shore[at (3)] = 25.f * map::waterline_distance[u::m];
    spatial::get<surface_elevation> (water)[at (4)] = bed[at (4)] + 1.f * u::m;
    spatial::get<map::trail_influence> (readings)[at (5)] =
      1.f * map::trail_influence[one];
    shore[at (7, 1)] = 120.f * map::waterline_distance[u::m];
    const auto* old = environment ("MOPPE_BIOMES");
    const std::string saved = old ? old : "";
    set_environment ("MOPPE_BIOMES", "1");
    const GlacierTongue ice (readings, ground, water);
    const RockShelves shelves (readings, ground, water, 123);
    set_environment ("MOPPE_BIOMES", old ? saved.c_str () : nullptr);
    MOPPE_CHECK (ice[at (2)] == 1.f * proportion[one]);
    MOPPE_CHECK (ice[at (3)] == proportion_t {});
    MOPPE_CHECK (ice[at (4)] == proportion_t {});
    MOPPE_CHECK (ice[at (5)] == proportion_t {});
    MOPPE_CHECK (ice[at (7)] == 1.f * proportion[one]);
    MOPPE_CHECK (ice[at (7, 1)] == proportion_t {});

    const TileBounds tile { 308, 246, 8, 8 };
    std::vector<SurfaceElevation> fine (32 * 32);
    for (std::size_t i = 0; i < fine.size (); ++i)
      fine[i] = bed[grid.offset ({ 308 + i % 32 / 4, 246 + i / 128 })];
    shelves.shape (grid, bed, tile, 4, fine);
    bool folded = false;
    for (int step = 2; step <= 5; ++step) {
      meters_t sum {};
      for (int z = 0; z < 4; ++z)
        for (int x = 0; x < 4; ++x) {
          const auto i = (4 * step + z) * 32 + 4 * (8 - step) + x;
          const meters_t change (fine[i] - bed[at (step)]);
          if (step == 2)
            folded |= abs (change) > .05f * u::m;
          else
            MOPPE_CHECK (change == meters_t {});
          sum += change;
        }
      MOPPE_CHECK (abs (sum) < .002f * u::m);
    }
    MOPPE_CHECK (folded);
  }
}
