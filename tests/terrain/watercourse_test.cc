#include <moppe/terrain/channel_beds.hh>
#include <moppe/terrain/river_surface.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/sea_waves.hh>
#include <moppe/terrain/watercourse.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

using namespace moppe;
using namespace moppe::terrain;

namespace {
  float sheet_level_m (const WaterSheets& sheets, std::size_t cell) {
    return surface_elevation_value (
      spatial::get<surface_elevation> (sheets)[cell]);
  }

  float sheet_wave (const WaterSheets& sheets, std::size_t cell) {
    return spatial::get<wave_amplitude> (sheets)[cell].numerical_value_in (one);
  }

  Vec3 sheet_velocity (const WaterSheets& sheets, std::size_t cell) {
    return spatial::get<water_velocity> (sheets)[cell].numerical_value_in (
      u::m / u::s);
  }

  const RiverReach* watercourse_reach_containing (const RiverNetwork& network,
                                                  CellIndex cell) {
    for (const RiverReach& reach : network.reaches)
      if (std::ranges::find (reach.cells, cell) != reach.cells.end ())
        return &reach;
    return nullptr;
  }

  std::vector<float> valley_to_sea () {
    std::vector<float> heights (9 * 9);
    for (int y = 0; y < 9; ++y)
      for (int x = 0; x < 9; ++x)
        heights[static_cast<std::size_t> (y) * 9 + x] =
          100.0f *
          (y == 8 ? -0.1f : 0.6f - 0.06f * y + 0.03f * std::abs (x - 4));
    return heights;
  }

  // Nine samples of fifty metres: a catchment of a fifth of a square
  // kilometre, enough to make a brook.
  TerrainDomain valley_grid () {
    return { 9, 9, 50.0f * mp_units::si::metre, 50.0f * mp_units::si::metre };
  }

  float sheet_speed (const WaterSheets& sheets, std::size_t cell) {
    const Vec3 velocity = sheet_velocity (sheets, cell);
    return std::hypot (velocity[0], velocity[2]);
  }

  struct PaintedValley {
    std::vector<float> heights;
    FloodField flood;
    LakeCensus census;
    DrainageGraph drainage;
    RiverNetwork rivers;
    WaterSheets sheets;
  };

  PaintedValley paint_valley (const WatercoursePaint& parameters = {}) {
    std::vector<float> heights = valley_to_sea ();
    const ElevationMap terrain = make_elevation_map (valley_grid (), heights);
    FloodField flood =
      analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
    LakeCensus census = census_lakes (flood);
    DrainageGraph drainage = analyze_wet_drainage (flood, census);
    RiverNetwork rivers = extract_river_network (
      flood,
      census,
      drainage,
      20000.0f * mp_units::si::metre * mp_units::si::metre);
    WaterSheets sheets =
      paint_watercourses (terrain, flood, census, drainage, rivers, parameters);
    return { std::move (heights),  std::move (flood),  std::move (census),
             std::move (drainage), std::move (rivers), std::move (sheets) };
  }
}

MOPPE_TEST (running_rivers_are_shallow_flowing_water_in_the_shared_field) {
  const PaintedValley valley = paint_valley ();
  MOPPE_CHECK (!valley.rivers.reaches.empty ());

  bool found_running_cell = false;
  for (std::size_t cell = 0; cell < valley.heights.size (); ++cell) {
    if (valley.flood.water_depth_m (cell) > 0.0f)
      continue;
    const float depth =
      sheet_level_m (valley.sheets, cell) - valley.heights[cell];
    const Vec3 velocity = sheet_velocity (valley.sheets, cell);
    if (depth <= 0.005f || std::hypot (velocity[0], velocity[2]) <= 0.25f)
      continue;
    MOPPE_CHECK (depth <= 2.5f);
    MOPPE_CHECK_NEAR (sheet_wave (valley.sheets, cell), 0.0f, 0.0f);
    found_running_cell = true;
    break;
  }
  MOPPE_CHECK (found_running_cell);
}

MOPPE_TEST (standing_water_keeps_its_level_and_wave_character) {
  const PaintedValley valley = paint_valley ();
  const std::size_t sea = 8 * 9 + 1;

  MOPPE_CHECK (valley.flood.ocean[sea]);
  MOPPE_CHECK_NEAR (sheet_level_m (valley.sheets, sea),
                    valley.flood.water_level_m (sea),
                    1e-6f);
  MOPPE_CHECK_NEAR (sheet_wave (valley.sheets, sea), 1.0f, 0.0f);
}

MOPPE_TEST (a_river_runs_on_into_the_sea_and_slows_to_nothing_there) {
  const PaintedValley valley = paint_valley ();
  // The valley's axis: the brook two rows above the shore, and the sea
  // ten metres deep off its mouth.
  const std::size_t brook = 6 * 9 + 4;
  MOPPE_CHECK (sheet_speed (valley.sheets, brook) > 0.5f);
  const std::size_t sea = 8 * 9 + 4;
  MOPPE_CHECK (valley.flood.ocean[sea]);
  const Vec3 seaward = sheet_velocity (valley.sheets, sea);
  MOPPE_CHECK (seaward[2] > 0.0f);
  MOPPE_CHECK (sheet_speed (valley.sheets, sea) <
               0.05f * sheet_speed (valley.sheets, brook));
}

MOPPE_TEST (more_water_stands_deeper_and_runs_faster) {
  // One valley, one slope, one cross-section: all that changes down it is
  // how much water has gathered. In spate, so that the brook stands deeper
  // than the thread every river is at least.
  const PaintedValley valley =
    paint_valley ({ .flow = 1.0f * proportion[one] });
  const std::size_t upper = 5 * 9 + 4;
  const std::size_t lower = 7 * 9 + 4;
  const auto depth = [&] (std::size_t cell) {
    return sheet_level_m (valley.sheets, cell) - valley.heights[cell];
  };
  MOPPE_CHECK (valley.drainage.contributing_area_at (upper) <
               valley.drainage.contributing_area_at (lower));
  MOPPE_CHECK (depth (upper) > 0.03f);
  MOPPE_CHECK (depth (lower) > 1.2f * depth (upper));
  MOPPE_CHECK (depth (lower) < 0.5f);
  MOPPE_CHECK (sheet_speed (valley.sheets, lower) >
               sheet_speed (valley.sheets, upper));
  // Down so steep a bed the water runs at the critical pace, and descends
  // as fast as its surface falls.
  MOPPE_CHECK_NEAR (sheet_speed (valley.sheets, lower),
                    std::sqrt (9.81f * depth (lower)),
                    0.05f);
  MOPPE_CHECK (-sheet_velocity (valley.sheets, lower)[1] >
               0.05f * sheet_speed (valley.sheets, lower));
}

MOPPE_TEST (sill_between_terraced_bodies_signs_to_the_lower_level) {
  // Two flooded terraces stepping down toward the global-minimum drain at
  // the right: the upper basin fills to its 5 m sill, the lower to its 3 m
  // sill. The dry sill between them must carry the LOWER body's level so
  // the upper plate ends at its own waterline instead of extending across
  // the sill and overhanging the drop.
  constexpr std::size_t width = 9;
  constexpr std::size_t height = 3;
  const std::array<float, width> profile { 0.9f,  0.1f, 0.1f, 0.5f, 0.05f,
                                           0.05f, 0.3f, 0.0f, 0.9f };
  std::vector<float> heights (width * height);
  for (std::size_t y = 0; y < height; ++y)
    for (std::size_t x = 0; x < width; ++x)
      heights[y * width + x] = 10.0f * (y == 1 ? profile[x] : 0.9f);
  const TerrainDomain grid (
    width, height, 20.0f * mp_units::si::metre, 20.0f * mp_units::si::metre);
  const ElevationMap terrain = make_elevation_map (grid, heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (-10.0f * u::m));
  const LakeCensus census = census_lakes (flood);

  // Both terraces must be real, sheet-rendered bodies for the sill to
  // matter, and they must sit at distinct levels.
  std::size_t permanent_bodies = 0;
  for (const WaterBody& body : census.water_bodies ())
    permanent_bodies += water_body_is_permanent (body);
  MOPPE_CHECK (permanent_bodies == 2);
  const std::size_t upper = 1 * width + 1;
  const std::size_t sill = 1 * width + 3;
  const std::size_t lower = 1 * width + 4;
  MOPPE_CHECK_NEAR (flood.water_level_m (upper), 5.0f, 1e-5f);
  MOPPE_CHECK_NEAR (flood.water_level_m (lower), 3.0f, 1e-5f);

  const DrainageGraph drainage = analyze_wet_drainage (flood, census);
  const RiverNetwork rivers = extract_river_network (
    flood, census, drainage, 1e9f * mp_units::si::metre * mp_units::si::metre);
  const WaterSheets sheets =
    paint_watercourses (terrain, flood, census, drainage, rivers);

  MOPPE_CHECK_NEAR (sheet_level_m (sheets, upper), 5.0f, 1e-5f);
  MOPPE_CHECK_NEAR (sheet_level_m (sheets, lower), 3.0f, 1e-5f);
  MOPPE_CHECK_NEAR (sheet_level_m (sheets, sill), 3.0f, 1e-5f);
}

MOPPE_TEST (traversed_channel_like_bodies_join_the_running_water_field) {
  // A valley descending to the sea with a flooded channel stretch midway:
  // five cells of flat water one cell wide, permanent by size but shaped
  // like a river. The route must cross it as one continuous alignment that
  // pools at the flood level. The one water field keeps that level while its
  // wave amplitude and velocity identify the stretch as running water.
  constexpr std::size_t width = 14;
  constexpr std::size_t height = 3;
  const std::array<float, width> profile { 0.9f,  0.55f, 0.5f,  0.45f, 0.2f,
                                           0.2f,  0.2f,  0.2f,  0.2f,  0.25f,
                                           0.15f, 0.1f,  -0.1f, 0.9f };
  std::vector<float> heights (width * height);
  for (std::size_t y = 0; y < height; ++y)
    for (std::size_t x = 0; x < width; ++x)
      heights[y * width + x] = 100.0f * (y == 1 ? profile[x] : 0.9f);
  const TerrainDomain grid (
    width, height, 20.0f * mp_units::si::metre, 20.0f * mp_units::si::metre);
  const ElevationMap terrain = make_elevation_map (grid, heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const LakeCensus census = census_lakes (flood);

  const WaterBodyId pond_id = census.body_at (CellIndex { 1 * width + 6 });
  MOPPE_CHECK (pond_id != LakeCensus::dry);
  const WaterBody& pond = census.water_body (pond_id);
  MOPPE_CHECK (water_body_is_permanent (pond));
  MOPPE_CHECK (pond.channel_like);
  MOPPE_CHECK (!water_body_terminates_rivers (pond));

  const DrainageGraph drainage = analyze_wet_drainage (flood, census);
  const RiverNetwork rivers =
    extract_river_network (flood,
                           census,
                           drainage,
                           1000.0f * mp_units::si::metre * mp_units::si::metre);

  MOPPE_CHECK (rivers.body_traversed.size () == census.domain ().size ());
  MOPPE_CHECK (rivers.body_traversed[pond_id]);

  // The inlet reach continues across the pond: it links downstream and its
  // alignment pools at the flood level.
  const RiverReach* inlet =
    watercourse_reach_containing (rivers, 1 * width + 3);
  MOPPE_CHECK (inlet);
  if (!inlet)
    return;
  MOPPE_CHECK (inlet->downstream_reach != RiverReach::no_id);
  bool pooled_point = false;
  for (const RiverAlignmentPoint& point : inlet->alignment.points)
    if (point.pooled > 0.9f * proportion[one]) {
      pooled_point = true;
      MOPPE_CHECK (point.standing_water < 0.1f * proportion[one]);
      MOPPE_CHECK_NEAR (
        surface_elevation_value (point.water_level), 0.25f * 100.0f, 0.5f);
    }
  MOPPE_CHECK (pooled_point);

  // The shared sheet holds the pool a little above the level it would
  // only just spill at, by the head its outflow needs over the sill, and
  // level from end to end. Its current is the river's, slowed to what so
  // deep a section needs to pass the same water; the sea keeps its
  // standing plate.
  const WaterSheets sheets =
    paint_watercourses (terrain, flood, census, drainage, rivers);
  const std::size_t pond_cell = 1 * width + 6;
  const float pond_level = sheet_level_m (sheets, pond_cell);
  MOPPE_CHECK (pond_level > flood.water_level_m (pond_cell));
  MOPPE_CHECK (pond_level < flood.water_level_m (pond_cell) + 0.5f);
  MOPPE_CHECK_NEAR (sheet_level_m (sheets, 1 * width + 4), pond_level, 0.02f);
  MOPPE_CHECK_NEAR (sheet_level_m (sheets, 1 * width + 8), pond_level, 0.02f);
  MOPPE_CHECK_NEAR (sheet_wave (sheets, pond_cell), 0.0f, 0.0f);
  const Vec3 pond_velocity = sheet_velocity (sheets, pond_cell);
  MOPPE_CHECK (pond_velocity[0] > 0.0f);
  MOPPE_CHECK (std::hypot (pond_velocity[0], pond_velocity[2]) <
               0.1f * sheet_speed (sheets, 1 * width + 10));
  MOPPE_CHECK (-pond_velocity[1] < 0.001f);
  const std::size_t sea_cell = 1 * width + 12;
  MOPPE_CHECK_NEAR (sheet_level_m (sheets, sea_cell), 0.0f, 1e-5f);
}

MOPPE_TEST (dry_ridges_remain_still) {
  const PaintedValley valley = paint_valley ();
  // Row 0 borders the sea across the wrap and receives shore treatment;
  // probe an interior ridge cell instead.
  const std::size_t ridge = 3 * 9;
  MOPPE_CHECK_NEAR (
    sheet_level_m (valley.sheets, ridge), valley.heights[ridge], 1e-6f);
  const Vec3 velocity = sheet_velocity (valley.sheets, ridge);
  MOPPE_CHECK_NEAR (velocity[0], 0.0f, 0.0f);
  MOPPE_CHECK_NEAR (velocity[2], 0.0f, 0.0f);
}

MOPPE_TEST (a_stream_stepping_diagonally_runs_on_across_each_corner) {
  // A narrow valley five metres a sample running corner to corner down to
  // the sea, its sides steep: the brook steps diagonally from cell to cell,
  // and at every step the two cells beside it stand well over its water.
  constexpr int size = 24;
  constexpr int shore = 2 * size - 8;
  std::vector<float> heights (size * size);
  for (int z = 0; z < size; ++z)
    for (int x = 0; x < size; ++x)
      heights[static_cast<std::size_t> (z) * size + x] =
        x + z >= shore ? -3.0f
                       : 1.0f + 0.15f * static_cast<float> (shore - x - z) +
                           0.6f * static_cast<float> (std::abs (x - z));
  const TerrainDomain grid (
    size, size, 5.0f * mp_units::si::metre, 5.0f * mp_units::si::metre);
  const ElevationMap terrain = make_elevation_map (grid, heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const LakeCensus census = census_lakes (flood);
  const DrainageGraph drainage = analyze_wet_drainage (flood, census);
  const RiverNetwork rivers =
    extract_river_network (flood,
                           census,
                           drainage,
                           200.0f * mp_units::si::metre * mp_units::si::metre);
  const WaterSheets sheets =
    paint_watercourses (terrain, flood, census, drainage, rivers);
  const auto depth = [&] (int x, int z) {
    const std::size_t cell = static_cast<std::size_t> (z) * size + x;
    return sheet_level_m (sheets, cell) - heights[cell];
  };
  // Water stands on the course, not on the sides, and between each cell
  // and the next the field read bilinearly, as the renderer reads it,
  // stays wet across the corner.
  for (int step = 4; step + 1 < shore / 2; ++step) {
    MOPPE_CHECK (depth (step, step) > 0.0f);
    MOPPE_CHECK (depth (step + 1, step) < 0.0f);
    MOPPE_CHECK (depth (step, step + 1) < 0.0f);
    MOPPE_CHECK (depth (step, step) + depth (step + 1, step + 1) +
                   depth (step + 1, step) + depth (step, step + 1) >
                 0.0f);
  }
}

MOPPE_TEST (a_navigable_outlet_clears_its_sill_and_lake_shelf_only_once) {
  const TerrainDomain grid (6, 6, 20.f * u::m, 20.f * u::m);
  std::vector<float> heights (36, 11.f);
  heights[14] = 9.95f; // Outlet.
  heights[13] = 9.9f;  // Lake shelf.
  heights[12] = 5.f;
  heights[15] = 8.f; // Already deep.
  heights[8] = 4.9f; // A separate pool below a drop.
  auto ground = make_elevation_map (grid, heights);
  auto& bed = spatial::get<surface_elevation> (ground);
  WaterSheets water (grid);
  auto& level = spatial::get<surface_elevation> (water);
  std::ranges::fill (level, surface_elevation_point (10.f * u::m));
  level[8] = surface_elevation_point (5.f * u::m);
  auto drainage = analyze_drainage (ground);
  RiverNetwork rivers {};
  rivers.reaches.emplace_back ().cells.push_back (CellIndex { 14 });
  MOPPE_CHECK (!clear_river_bed (bed, water, drainage, rivers));
  spatial::get<contributing_area> (drainage.readings)[14] =
    2.e6f * contributing_area[u::m2];
  MOPPE_CHECK (clear_river_bed (bed, water, drainage, rivers));
  for (std::size_t i = 0; i < bed.size (); ++i)
    MOPPE_CHECK_NEAR (surface_elevation_value (bed[i]),
                      (i == 13 || i == 14) ? 9.2f : heights[i],
                      1e-5f);
  MOPPE_CHECK (!clear_river_bed (bed, water, drainage, rivers));
}

MOPPE_TEST (a_pooled_reach_spills_across_the_seam_into_its_successor) {
  // The ten-metre descent in seed 126, translated across the world seam.
  // The head pool ends at (6,2). The painter stored the lower lake's
  // signed bank margin on both intervening river samples at (0,3),(1,3).
  const TerrainDomain grid (7, 7, 19.53125f * u::m, 19.53125f * u::m);
  const auto elevation = [] (float y) {
    return surface_elevation_point (y * u::m);
  };
  std::vector<SurfaceElevation> bed (grid.size (), elevation (289));
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  auto& flow = spatial::get<water_velocity> (water);
  std::ranges::fill (sheet, elevation (274.12f));
  std::ranges::fill (flow, WaterVelocity::zero ());
  bed[20] = elevation (281.25f);
  bed[21] = elevation (284.12f);
  bed[22] = elevation (276.12f);
  bed[23] = elevation (270.87f);
  bed[14] = elevation (285.38f);
  bed[27] = elevation (286.f);
  sheet[14] = sheet[20] = sheet[27] = elevation (284.12f);
  flow[20] = flow[23] = Vec3 (.06f, 0, 0) * water_velocity[u::m / u::s];
  RiverNetwork rivers {};
  rivers.reaches.resize (2);
  auto& up = rivers.reaches[0];
  auto& down = rivers.reaches[1];
  up.downstream_reach = RiverReachId { 1 };
  down.downstream_reach = RiverReach::no_id;
  up.cells = { CellIndex { 20 } };
  down.cells = { CellIndex { 21 }, CellIndex { 22 } };
  const auto point = [&] (std::size_t i, bool pool) {
    const auto [x, z] = grid.index (i);
    RiverAlignmentPoint p {};
    p.place = plan_position (float (x) * grid.spacing_x (),
                             float (z) * grid.spacing_z ());
    p.water_level = pool ? sheet[i] : bed[i];
    p.pooled = (pool ? 1.f : 0.f) * proportion[one];
    p.contributing_area = 377000.f * u::m2;
    return p;
  };
  up.alignment.points = { point (20, true), point (21, false) };
  down.alignment.points = { point (21, false),
                            point (22, false),
                            point (23, true) };
  const auto old = bed;
  const auto banks = sheet;
  const auto currents = flow;
  // A road, two halves of one level lake, a lost receiving channel,
  // and a diagonal over a cliff must all leave the whole sill dry.
  RoadNetwork net;
  auto& road = net.roads.emplace_back ();
  road.points = { plan_position (0.f, 59.f), plan_position (60.f, 59.f) };
  road.heights = { bed[21], bed[22] };
  RoadSurface roads (net, plan_extent (grid.period_x (), grid.period_z ()));
  MOPPE_CHECK (!join_river_surface (water, bed, rivers, &roads));
  MOPPE_CHECK (bed == old && sheet == banks && flow == currents);
  sheet[23] = sheet[20];
  MOPPE_CHECK (!join_river_surface (water, bed, rivers));
  // Low shoal between slightly different water levels. Make its
  // profile otherwise eligible to check the flow-depth threshold.
  sheet[23] = sheet[20] - .65f * u::m;
  bed[22] = sheet[20] - .4f * u::m;
  down.alignment.points[1] = point (22, false);
  MOPPE_CHECK (!join_river_surface (water, bed, rivers));
  bed[22] = old[22];
  down.alignment.points[1] = point (22, false);
  sheet[23] = banks[23];
  down.alignment.points.pop_back ();
  MOPPE_CHECK (!join_river_surface (water, bed, rivers));
  down.alignment.points.push_back (point (23, true));
  bed[14] = elevation (306);
  MOPPE_CHECK (!join_river_surface (water, bed, rivers));
  bed[14] = old[14];
  MOPPE_CHECK (bed == old && sheet == banks && flow == currents);
  MOPPE_CHECK (join_river_surface (water, bed, rivers));
  MOPPE_CHECK (sheet[20] == banks[20] && sheet[23] == banks[23]);
  MOPPE_CHECK (bed[20] == old[20] && bed[23] == old[23]);
  MOPPE_CHECK (sheet[14] < bed[14] && sheet[27] < bed[27]);
  for (auto i : { 21, 22 }) {
    MOPPE_CHECK (sheet[i] > bed[i] + .7f * u::m);
    MOPPE_CHECK (sheet[i - 1] >= sheet[i] && sheet[i] >= sheet[i + 1]);
    MOPPE_CHECK (sheet_velocity (water, i)[0] > 0.f);
    MOPPE_CHECK (sheet_velocity (water, i)[1] < 0.f);
  }
  // Stress the exact place where the refined surface grew back across
  // the outlet. A fourfold tile stores subcell centres, displaced by
  // 1.5 fine texels from the coarse nodes. Check the reconstructed bed
  // along the entire crossing, including the wrap at its downstream end.
  const TerrainDomain fine (
    28, 28, grid.spacing_x () / 4.f, grid.spacing_z () / 4.f);
  std::vector<SurfaceElevation> crest (fine.size (), elevation (286.f));
  ChannelBeds (rivers, water, bed).shape (grid, bed, { 0, 0, 7, 7 }, 4, crest);
  for (int j = 0; j <= 64; ++j) {
    const auto t = float (j) / 64.f;
    const auto s = 1.f - t;
    const auto depth = s * s * (sheet[20] - bed[20]) +
                       t * t * (sheet[21] - bed[21]) +
                       t * s * ((sheet[14] - bed[14]) + (sheet[27] - bed[27]));
    MOPPE_CHECK (depth > .5f * u::m);
    const auto at =
      at_height (plan_position ((25.5f + 4.f * t) * fine.spacing_x (),
                                (9.5f + 4.f * t) * fine.spacing_z ()),
                 0.f * u::m);
    const auto refined =
      spatial::sample_field (fine, at, [&] (TerrainIndex index) {
        return crest[fine.offset (index)];
      });
    MOPPE_CHECK (sheet[20] - refined > .3f * u::m);
  }
  const auto solved = bed;
  const auto surface = sheet;
  const auto velocity = flow;
  MOPPE_CHECK (!join_river_surface (water, bed, rivers));
  MOPPE_CHECK (bed == solved && sheet == surface && flow == velocity);
}

MOPPE_TEST (a_refined_crest_cannot_dam_a_running_channel_at_a_tile_edge) {
  const TerrainDomain grid (4, 4, 20.f * u::m, 20.f * u::m);
  const auto base = surface_elevation_point (101.f * u::m);
  std::vector<SurfaceElevation> bed (grid.size (), base);
  RiverNetwork rivers {};
  rivers.reaches.emplace_back ().cells = { CellIndex { 0 },
                                           CellIndex { 2 },
                                           CellIndex { 10 } };
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  auto& flow = spatial::get<water_velocity> (water);
  std::ranges::fill (sheet, base);
  std::ranges::fill (flow, WaterVelocity::zero ());
  sheet[0] = sheet[2] = base + .7f * u::m;
  flow[0] = flow[10] = Vec3 (1, 0, 0) * water_velocity[u::m / u::s];
  const ChannelBeds beds (rivers, water, bed);
  std::vector<SurfaceElevation> fine (256, base + 1.6f * u::m);
  fine[33] = base - 1.2f * u::m;
  beds.shape (grid, bed, { 0, 0, 4, 4 }, 4, fine);
  MOPPE_CHECK (fine[33] == base - 1.2f * u::m);
  MOPPE_CHECK (fine[17] < sheet[0] && fine[18] < sheet[0]);
  MOPPE_CHECK (fine[25] == base + 1.6f * u::m);
  MOPPE_CHECK (fine[9 * 16 + 9] == base + 1.6f * u::m);
  std::vector<SurfaceElevation> other (16, base + 1.6f * u::m);
  beds.shape (grid, bed, { 3, 0, 1, 1 }, 4, other);
  MOPPE_CHECK (other[7] == fine[31] && other[7] < sheet[0]);
}

MOPPE_TEST (a_diagonal_run_stays_wet_without_flooding_its_banks) {
  const TerrainDomain grid (5, 5, 20.f * u::m, 20.f * u::m);
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  auto& flow = spatial::get<water_velocity> (water);
  std::ranges::fill (sheet, surface_elevation_point (5.f * u::m));
  std::ranges::fill (flow, WaterVelocity::zero ());
  std::vector<SurfaceElevation> bed (25, surface_elevation_point (11.f * u::m));
  // A diagonal tributary across the east seam, then a second cell
  // between unrelated pools with no hydraulic connection.
  for (auto i : { 9u, 10u, 16u }) {
    bed[i] = surface_elevation_point (9.f * u::m);
    sheet[i] = surface_elevation_point (9.5f * u::m);
  }
  bed[9] = surface_elevation_point (12.f * u::m);
  sheet[9] = surface_elevation_point (12.36f * u::m);
  RiverNetwork rivers {};
  rivers.reaches.emplace_back ().cells = { CellIndex { 9 }, CellIndex { 10 } };
  join_river_surface (water, bed, rivers);
  MOPPE_CHECK_NEAR (sheet_level_m (water, 5), 5.f, 1.e-5f);
  flow[9] = flow[10] = Vec3 (1.f, 0.f, 1.f) * water_velocity[u::m / u::s];
  bed[14] = surface_elevation_point (28.f * u::m);
  join_river_surface (water, bed, rivers);
  MOPPE_CHECK_NEAR (sheet_level_m (water, 5), 5.f, 1.e-5f);
  bed[14] = bed[5];
  join_river_surface (water, bed, rivers);
  const auto bank = sheet[5];
  MOPPE_CHECK (bank < bed[5] && sheet[14] < bed[14]);
  // Bilinear reconstruction at the centre, where it used to run dry.
  MOPPE_CHECK ((sheet[5] - bed[5]) + (sheet[14] - bed[14]) +
                 (sheet[9] - bed[9]) + (sheet[10] - bed[10]) >
               0.f * u::m);
  MOPPE_CHECK_NEAR (sheet_level_m (water, 11), 5.f, 1.e-5f);
  MOPPE_CHECK_NEAR (sheet_level_m (water, 15), 5.f, 1.e-5f);
  join_river_surface (water, bed, rivers);
  MOPPE_CHECK (sheet[5] == bank);
}

MOPPE_TEST (the_stream_rounds_a_ridge_without_a_crest_or_a_wet_bank) {
  const TerrainDomain grid (5, 5, 20.f * u::m, 20.f * u::m);
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  auto& current = spatial::get<water_velocity> (water);
  std::vector<SurfaceElevation> bed (25,
                                     surface_elevation_point (439.8f * u::m));
  std::ranges::fill (sheet, surface_elevation_point (433.5f * u::m));
  // The crossing in Temple's sixth river photo, translated to a small grid.
  bed[6] = surface_elevation_point (437.81f * u::m);
  bed[12] = surface_elevation_point (434.5f * u::m);
  bed[7] = surface_elevation_point (439.6f * u::m);
  sheet[6] = bed[6] + .5f * u::m;
  sheet[12] = bed[12] + .35f * u::m;
  current[6] = current[12] = Vec3 (1, 0, 1) * water_velocity[u::m / u::s];
  RiverNetwork rivers {};
  rivers.reaches.emplace_back ().cells = { CellIndex { 6 }, CellIndex { 12 } };
  const auto original = bed;
  const auto levels = sheet;
  RoadNetwork net;
  auto& road = net.roads.emplace_back ();
  road.points = { plan_position (10.f * u::m, 20.f * u::m),
                  plan_position (60.f * u::m, 20.f * u::m) };
  road.heights = { bed[7], bed[7] };
  RoadSurface roads (net, plan_extent (grid.period_x (), grid.period_z ()));
  MOPPE_CHECK (!join_river_surface (water, bed, rivers, &roads));
  MOPPE_CHECK (bed == original && sheet == levels);
  MOPPE_CHECK (join_river_surface (water, bed, rivers));
  for (const auto i : { 7, 11 }) {
    MOPPE_CHECK (sheet[i] < bed[i]);
    MOPPE_CHECK (bed[i] >= original[i] - 3.f * u::m);
    MOPPE_CHECK (sheet[12] <= sheet[i] && sheet[i] <= sheet[6]);
  }
  MOPPE_CHECK ((sheet[6] - bed[6]) * (sheet[12] - bed[12]) >
               (bed[7] - sheet[7]) * (bed[11] - sheet[11]));
  const auto joined = sheet;
  MOPPE_CHECK (!join_river_surface (water, bed, rivers));
  MOPPE_CHECK (sheet == joined);
}

MOPPE_TEST (a_river_does_not_cut_across_an_island_or_a_spit) {
  const TerrainDomain grid (5, 5, 20.f * u::m, 20.f * u::m);
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  auto& current = spatial::get<water_velocity> (water);
  std::vector<SurfaceElevation> bed (25,
                                     surface_elevation_point (121.f * u::m));
  std::ranges::fill (sheet, surface_elevation_point (119.f * u::m));
  bed[12] = surface_elevation_point (120.f * u::m);
  sheet[12] = bed[12] - .47f * u::m;
  for (const auto i : { 7, 11, 13, 17 }) {
    bed[i] = surface_elevation_point (118.73f * u::m);
    sheet[i] = bed[i] + .8f * u::m;
    current[i] = Vec3 (1, 0, 1) * water_velocity[u::m / u::s];
  }
  RiverNetwork rivers {};
  rivers.reaches.emplace_back ().cells = { CellIndex { 7 }, CellIndex { 11 } };
  const auto original = bed;
  const auto island = sheet[12];
  for (const auto i : { 7, 17 }) {
    if (i == 17)
      sheet[i] = bed[i];
    MOPPE_CHECK (!join_river_surface (water, bed, rivers));
    MOPPE_CHECK (bed == original && sheet[12] == island);
  }
}

MOPPE_TEST (a_chain_of_falls_connects_to_water_without_planting_lone_pools) {
  const TerrainDomain grid (7, 7, 20.f * u::m, 20.f * u::m);
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  std::vector<SurfaceElevation> bed (49, surface_elevation_point (20.f * u::m));
  std::ranges::fill (sheet, surface_elevation_point (3.f * u::m));
  RiverNetwork rivers {};
  for (auto i : { 9u, 10u, 11u, 37u }) {
    bed[i + 1] = bed[i] - 2.f * u::m;
    auto& fall = rivers.waterfalls.emplace_back ();
    fall.lip_cell = CellIndex { i };
    fall.foot_cell = CellIndex { i + 1 };
    fall.contributing_area = 400000.f * u::m2;
  }
  sheet[12] = bed[12] + .1f * u::m;
  join_river_surface (water, bed, rivers);
  for (const auto i : { 9, 10, 11, 12 })
    MOPPE_CHECK (sheet[i] > bed[i]);
  MOPPE_CHECK (sheet[37] <= bed[37] && sheet[38] <= bed[38]);
  const auto once = sheet;
  join_river_surface (water, bed, rivers);
  MOPPE_CHECK (sheet == once);
}

MOPPE_TEST (the_lip_of_a_fall_runs_into_its_existing_pool_only_once) {
  const TerrainDomain grid (5, 5, 20.f * u::m, 20.f * u::m);
  WaterSheets water (grid);
  auto& sheet = spatial::get<surface_elevation> (water);
  std::vector<SurfaceElevation> bed (25, surface_elevation_point (20.f * u::m));
  std::ranges::fill (sheet, surface_elevation_point (8.f * u::m));
  bed[12] = surface_elevation_point (7.f * u::m);
  RiverNetwork rivers {};
  auto& fall = rivers.waterfalls.emplace_back ();
  fall.lip_cell = CellIndex { 7 };
  fall.foot_cell = CellIndex { 12 };
  fall.contributing_area = 400000.f * u::m2;
  join_river_surface (water, bed, rivers);
  const auto lip = sheet[7];
  MOPPE_CHECK (lip > bed[7] && lip <= bed[7] + .45f * u::m);
  MOPPE_CHECK_NEAR (sheet_level_m (water, 12), 8.f, 1.e-5f);
  join_river_surface (water, bed, rivers);
  MOPPE_CHECK (sheet[7] == lip);
}

MOPPE_TEST (cliff_rimmed_pond_does_not_perch_over_a_dry_drop) {
  // A permanent pond spilling east down a gentle narrow outlet channel while
  // its north rim stands only 0.4 m above the spill sill and borders a 12 m
  // dry canyon. Even under heavy outflow, settle() must cap the rise at the
  // cliff rim instead of painting a perched water ledge over the dry drop.
  constexpr int width = 16;
  constexpr int height = 12;
  std::vector<float> heights (width * height, 55.0f);
  const auto at = [&] (int x, int z) -> float& {
    return heights[static_cast<std::size_t> (z) * width + x];
  };
  // Sea along the eastern edge so both the outlet and the dry canyon drain.
  for (int z = 0; z < height; ++z)
    at (14, z) = -2.0f;
  // Wide catchment sloping into the pond from the west.
  for (int z = 1; z <= 10; ++z)
    for (int x = 1; x <= 5; ++x)
      at (x, z) = 31.5f + 0.6f * static_cast<float> (5 - x) +
                  0.4f * static_cast<float> (std::abs (z - 5));
  // 3x3 pond basin (900 m^2 at 10 m spacing, 5 m deep): permanent body.
  for (int z = 4; z <= 6; ++z)
    for (int x = 6; x <= 8; ++x)
      at (x, z) = 25.0f;
  // Gentle, narrow outlet channel to the east starting at sill 30.0 m.
  at (9, 5) = 30.0f;
  at (10, 5) = 29.8f;
  at (11, 5) = 29.6f;
  at (12, 5) = 29.4f;
  at (13, 5) = 29.2f;
  // Dry canyon 12 m below the pond's spill level along z = 2.
  for (int x = 6; x <= 13; ++x)
    at (x, 2) = 18.0f - 0.5f * static_cast<float> (x - 6);
  // Low cliff rim (30.4 m) separating the pond from the dry 18 m canyon.
  at (7, 3) = 30.4f;
  at (8, 3) = 30.4f;

  const TerrainDomain grid (
    width, height, 10.0f * mp_units::si::metre, 10.0f * mp_units::si::metre);
  const ElevationMap terrain = make_elevation_map (grid, heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const LakeCensus census = census_lakes (flood);
  const std::size_t pond_cell = 5 * width + 7;
  const WaterBodyId body = census.body_at (CellIndex { pond_cell });
  MOPPE_CHECK (body != LakeCensus::dry);
  MOPPE_CHECK (water_body_is_permanent (census.water_body (body)));
  MOPPE_CHECK_NEAR (flood.water_level_m (pond_cell), 30.0f, 1e-4f);

  const DrainageGraph drainage = analyze_wet_drainage (flood, census);
  const RiverNetwork rivers =
    extract_river_network (flood,
                           census,
                           drainage,
                           2500.0f * mp_units::si::metre * mp_units::si::metre);
  MOPPE_CHECK (watercourse_reach_containing (rivers, 5 * width + 10) !=
               nullptr);
  MOPPE_CHECK (watercourse_reach_containing (rivers, 2 * width + 7) == nullptr);

  // Heavy flow pushes the narrow outlet's stage metres above the 30.0 m sill.
  const WaterSheets sheets =
    paint_watercourses (terrain,
                        flood,
                        census,
                        drainage,
                        rivers,
                        { .flow = 20.0f * proportion[one] });

  const std::size_t rim_far = 3 * width + 7;
  const std::size_t rim_near = 3 * width + 8;
  const std::size_t canyon = 2 * width + 7;
  MOPPE_CHECK (sheet_level_m (sheets, pond_cell) <= 30.4f + 1e-3f);
  MOPPE_CHECK (sheet_level_m (sheets, rim_far) <= heights[rim_far]);
  MOPPE_CHECK (sheet_level_m (sheets, rim_near) <= heights[rim_near]);
  MOPPE_CHECK (sheet_level_m (sheets, canyon) <= heights[canyon] + 1e-5f);
}

MOPPE_TEST (river_stamp_does_not_paint_a_shelf_over_a_cliff_drop) {
  // A river runs south along a terrace bench (x = 6, shallow rim at x = 7)
  // with a 15 m cliff drop at x = 8 (6 m east, inside wetted width + 3 m bank
  // margin). The river's stamp must skip the cliff drop rather than painting a
  // deep hovering shelf over it.
  constexpr int width = 16;
  constexpr int height = 24;
  std::vector<float> heights (width * height);
  for (int z = 0; z < height; ++z)
    for (int x = 0; x < width; ++x) {
      const meters_t bed = (40.0f - 0.5f * static_cast<float> (z)) * u::m;
      meters_t h = bed;
      if (z == height - 1)
        h = -2.0f * u::m;
      else if (x < 6)
        h = bed + (1.2f * static_cast<float> (6 - x)) * u::m;
      else if (x == 6)
        h = bed;
      else if (x == 7)
        h = bed + 0.05f * u::m;
      else
        h = bed - (15.0f + 0.5f * static_cast<float> (x - 8)) * u::m;
      heights[static_cast<std::size_t> (z) * width + x] = meters_value (h);
    }
  const TerrainDomain grid (
    width, height, 3.0f * mp_units::si::metre, 3.0f * mp_units::si::metre);
  const ElevationMap terrain = make_elevation_map (grid, heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const LakeCensus census = census_lakes (flood);
  const DrainageGraph drainage = analyze_wet_drainage (flood, census);
  const RiverNetwork rivers =
    extract_river_network (flood,
                           census,
                           drainage,
                           200.0f * mp_units::si::metre * mp_units::si::metre);
  MOPPE_CHECK (watercourse_reach_containing (rivers, 16 * width + 6) !=
               nullptr);
  MOPPE_CHECK (watercourse_reach_containing (rivers, 16 * width + 8) ==
               nullptr);

  const WaterSheets sheets =
    paint_watercourses (terrain, flood, census, drainage, rivers);

  for (int z = 12; z <= 18; ++z) {
    const std::size_t river_cell = static_cast<std::size_t> (z) * width + 6;
    const std::size_t cliff_cell = static_cast<std::size_t> (z) * width + 8;
    MOPPE_CHECK (sheet_level_m (sheets, river_cell) > heights[river_cell]);
    MOPPE_CHECK (sheet_level_m (sheets, cliff_cell) <=
                 heights[cliff_cell] + 1e-5f);
  }
}

MOPPE_TEST (diagonal_stream_beside_a_cliff_does_not_ramp_water_up_the_cliff) {
  // A diagonal brook with a gentle bank on one side (x > z) and a sheer 10 m
  // cliff wall on the other (x < z). The diagonal corner-bridging override
  // must not lift the cliff bank's water level up the cliff face.
  constexpr int size = 24;
  constexpr int shore = 2 * size - 8;
  std::vector<float> heights (size * size);
  for (int z = 0; z < size; ++z)
    for (int x = 0; x < size; ++x) {
      if (x + z >= shore) {
        heights[static_cast<std::size_t> (z) * size + x] = -3.0f;
      } else {
        const meters_t bed =
          (1.0f + 0.15f * static_cast<float> (shore - x - z)) * u::m;
        const meters_t rise = (x >= z ? 0.6f * static_cast<float> (x - z)
                                      : 10.0f * static_cast<float> (z - x)) *
                              u::m;
        heights[static_cast<std::size_t> (z) * size + x] =
          meters_value (bed + rise);
      }
    }
  const TerrainDomain grid (
    size, size, 5.0f * mp_units::si::metre, 5.0f * mp_units::si::metre);
  const ElevationMap terrain = make_elevation_map (grid, heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const LakeCensus census = census_lakes (flood);
  const DrainageGraph drainage = analyze_wet_drainage (flood, census);
  const RiverNetwork rivers =
    extract_river_network (flood,
                           census,
                           drainage,
                           200.0f * mp_units::si::metre * mp_units::si::metre);
  const WaterSheets sheets =
    paint_watercourses (terrain, flood, census, drainage, rivers);

  for (int step = 6; step + 1 < shore / 2; ++step) {
    const std::size_t stream_cell =
      static_cast<std::size_t> (step) * size + step;
    const std::size_t cliff_cell =
      static_cast<std::size_t> (step + 1) * size + step;
    const SurfaceElevation stream_level =
      spatial::get<surface_elevation> (sheets)[stream_cell];
    const SurfaceElevation cliff_level =
      spatial::get<surface_elevation> (sheets)[cliff_cell];
    const SurfaceElevation stream_bed =
      surface_elevation_point (heights[stream_cell] * u::m);
    const SurfaceElevation cliff_ground =
      surface_elevation_point (heights[cliff_cell] * u::m);
    MOPPE_CHECK (stream_level > stream_bed);
    MOPPE_CHECK (cliff_ground > stream_level + 9.0f * u::m);
    MOPPE_CHECK (cliff_level < cliff_ground);
    MOPPE_CHECK (cliff_level <= stream_level + 1.0f * u::m);
  }
}

MOPPE_TEST (the_sea_still_moves_every_substep_after_a_week) {
  constexpr duration_t week = 604800. * u::s;
  constexpr auto later = week + (1. / 120.) * u::s;
  static_assert (value_cast<float> (week) == value_cast<float> (later));
  for (const auto& train : sea_wave_trains)
    MOPPE_CHECK (sea_wave_phase (train, week) != sea_wave_phase (train, later));
  const auto crest = [&] (duration_t time) {
    return sea_waves_at (
             plan_position (21.25f, 73.5f), time, 1.f * proportion[one])
      .height;
  };
  MOPPE_CHECK (crest (week) != crest (later));
}

// The water program displaces the water resting at a place up and down and
// to and fro; what floats reads the height at the place it stands. The two
// must agree there, or the boat rides other waves than those drawn.
MOPPE_TEST (sea_waves_read_back_the_surface_the_water_program_displaces) {
  for (const duration_t time : { 0.0 * u::s, 13.7 * u::s, 4321.25 * u::s })
    for (const float rest_x : { 3.0f, 517.4f, 4980.0f })
      for (const float rest_z : { -2.0f, 1051.9f }) {
        // Forward, as the vertex shader does it.
        float x = rest_x, z = rest_z, y = 0.0f;
        for (const SeaWaveTrain& t : sea_wave_trains) {
          const float heading = radians_value (sea_wind_heading + t.heading);
          const float dx = std::cos (heading), dz = std::sin (heading);
          const float a = meters_value (t.amplitude);
          const float theta = per_metre_value (sea_wave_number (t)) *
                                (dx * rest_x + dz * rest_z) +
                              radians_value (sea_wave_phase (t, time));
          x +=
            a * sea_wave_lean.numerical_value_in (one) * dx * std::cos (theta);
          z +=
            a * sea_wave_lean.numerical_value_in (one) * dz * std::cos (theta);
          y += a * std::sin (theta);
        }
        MOPPE_CHECK_NEAR (
          meters_value (
            sea_waves_at (plan_position (x, z), time, 1.0f * proportion[one])
              .height),
          y,
          0.01f);
      }
  MOPPE_CHECK (sea_waves_at (plan_position (10.0f, 20.0f),
                             5.0 * u::s,
                             0.0f * proportion[one])
                 .height == 0.0f * u::m);
  // A river carries none, a lake hardly any, and the sea dies on its shore.
  MOPPE_CHECK (sea_wave_scale (0.0f * wave_amplitude[one], 3.0f * u::m) ==
               0.0f * proportion[one]);
  MOPPE_CHECK (sea_wave_scale (0.10f * wave_amplitude[one], 30.0f * u::m) <
               0.011f * proportion[one]);
  MOPPE_CHECK (sea_wave_scale (1.0f * wave_amplitude[one], 0.0f * u::m) ==
               0.0f * proportion[one]);
  MOPPE_CHECK (sea_wave_scale (1.0f * wave_amplitude[one], 10.0f * u::m) ==
               1.0f * proportion[one]);
}
