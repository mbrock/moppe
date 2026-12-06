#include <moppe/game/generated_world.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/map/surface.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/world_recipe.hh>

#include <tests/test.hh>

#include <cstdint>

using namespace moppe;

namespace {
  // A small finished world's sheet, painted as the game paints it.
  game::ReliefMap small_sheet (int size) {
    const terrain::WorldRecipe recipe = terrain::make_world_recipe (
      spatial_extent_in_metres (Vec3 (1200.0f, 320.0f, 1200.0f)),
      65,
      terrain::Seed { 123 },
      50.0f * u::m,
      terrain::TerrainGenerationProfile::Smoke);
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      recipe.resolution (), recipe.resolution (), recipe.extent ()));
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
    map::evolve_terrain (surface, uplift, recipe.evolution ());
    (void)map::form_river_channels (surface, recipe.water_datum ());
    (void)map::form_terrain_trails (surface, recipe.trail_formation ());
    const terrain::TrailNetwork trails =
      terrain::analyze_trail_network (surface, recipe.trail_formation ());
    map::rebuild_geometry (surface);
    const game::Hydrology hydrology = game::analyze_hydrology (surface, recipe);
    const auto [water, readings] =
      game::analyze_surface (surface, recipe, hydrology, trails.use);
    return game::paint_relief_map (
      surface,
      readings,
      water,
      std::get<terrain::RiverNetwork> (hydrology),
      trails,
      terrain::RoadNetwork {},
      terrain::surface_elevation_point (recipe.water_datum ()),
      size);
  }
}

MOPPE_TEST (relief_map_is_an_opaque_square_of_the_whole_world) {
  const game::ReliefMap sheet = small_sheet (96);
  MOPPE_CHECK (sheet.size == 96);
  MOPPE_CHECK (sheet.rgba.size () == 96u * 96u * 4u);
  MOPPE_CHECK (sheet.period == plan_extent (1200.0f * u::m, 1200.0f * u::m));
  bool opaque = true;
  for (std::size_t pixel = 0; pixel < 96u * 96u; ++pixel)
    opaque = opaque && sheet.rgba[pixel * 4 + 3] == 255;
  MOPPE_CHECK (opaque);
}

MOPPE_TEST (relief_map_marks_tops_above_the_sea_inside_the_world) {
  const game::ReliefMap sheet = small_sheet (64);
  MOPPE_CHECK (sheet.highest_above_sea > 0.0f * u::m);
  const meters_t period_x = plan_value (sheet.period).x () * u::m;
  const meters_t period_z = plan_value (sheet.period).z () * u::m;
  for (const game::ReliefMap::Summit& top : sheet.summits) {
    MOPPE_CHECK (top.above_sea >= 30.0f * u::m);
    MOPPE_CHECK (top.above_sea <= sheet.highest_above_sea);
    MOPPE_CHECK (x_of (top.position) >= 0.0f * u::m &&
                 x_of (top.position) < period_x);
    MOPPE_CHECK (z_of (top.position) >= 0.0f * u::m &&
                 z_of (top.position) < period_z);
  }
}

// The picture is the same however many threads paint it.
MOPPE_TEST (relief_map_paints_the_same_sheet_twice) {
  MOPPE_CHECK (small_sheet (64).rgba == small_sheet (64).rgba);
}

MOPPE_TEST (relief_map_scales_stream_ink_threshold_on_macro_sheets) {
  // Flat dry plain with one hairline brook (0.25 km^2) across the northern
  // half and one major trunk river (30 km^2) across the southern half.
  const auto paint_with_extent = [] (meters_t side) {
    const terrain::TerrainDomain domain (16, 16, side / 16.0f, side / 16.0f);
    map::SurfaceGeometry surface (domain);
    map::SurfaceReadings readings (domain);
    const terrain::SurfaceElevation land =
      terrain::surface_elevation_point (80.0f * u::m);
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (50.0f * u::m);
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       land);
    terrain::WaterSheets water (domain);
    std::ranges::fill (spatial::get<terrain::surface_elevation> (water), land);
    terrain::RiverNetwork rivers;
    rivers.minimum_area = terrain::visible_river_minimum_area ();
    const auto make_reach =
      [&] (terrain::RiverReachId id, meters_t z, square_meters_t area) {
        terrain::RiverReach reach;
        reach.id = id;
        reach.upstream_area = area;
        reach.downstream_area = area;
        reach.alignment.points = {
          { .place = plan_position (0.25f * side, z),
            .distance = 0.0f * u::m,
            .contributing_area = area },
          { .place = plan_position (0.70f * side, z),
            .distance = 0.45f * side,
            .contributing_area = area },
        };
        return reach;
      };
    rivers.reaches.push_back (
      make_reach (0, (73.5f / 256.0f) * side, 0.25e6f * u::m2));
    rivers.reaches.push_back (
      make_reach (1, (188.5f / 256.0f) * side, 30.0e6f * u::m2));
    terrain::TrailNetwork empty_trails { .domain = domain,
                                         .use = terrain::TrailUseMap (domain) };
    return game::paint_relief_map (surface,
                                   readings,
                                   water,
                                   rivers,
                                   empty_trails,
                                   terrain::RoadNetwork {},
                                   sea,
                                   256);
  };
  const auto peak_blue_over_red = [] (const game::ReliefMap& sheet, int y) {
    int best = -255;
    for (int dy = -1; dy <= 1; ++dy) {
      const std::size_t idx = (static_cast<std::size_t> (y + dy) *
                                 static_cast<std::size_t> (sheet.size) +
                               static_cast<std::size_t> (sheet.size / 2 + 5)) *
                              4u;
      best = std::max (best,
                       static_cast<int> (sheet.rgba[idx + 2]) -
                         static_cast<int> (sheet.rgba[idx]));
    }
    return best;
  };

  const game::ReliefMap ordinary = paint_with_extent (10000.0f * u::m);
  const game::ReliefMap macro = paint_with_extent (40000.0f * u::m);
  // At 10 km both the 0.25 km^2 brook (~row 73) and 30 km^2 trunk (~row 188)
  // are inked in blue.
  MOPPE_CHECK (peak_blue_over_red (ordinary, 73) > 20);
  MOPPE_CHECK (peak_blue_over_red (ordinary, 188) > 40);
  // At 40 km the 0.25 km^2 brook is below the scaled cartographic cutoff
  // (~2.78 km^2), leaving the northern paper clean while the 30 km^2 trunk
  // still strokes crisply in blue.
  MOPPE_CHECK (peak_blue_over_red (macro, 73) < 0);
  MOPPE_CHECK (peak_blue_over_red (macro, 188) > 40);
}

MOPPE_TEST (relief_map_paints_structure_footprints_deterministically) {
  const meters_t side = 1000.0f * u::m;
  const terrain::TerrainDomain domain (16, 16, side / 16.0f, side / 16.0f);
  map::SurfaceGeometry surface (domain);
  map::SurfaceReadings readings (domain);
  const terrain::SurfaceElevation land =
    terrain::surface_elevation_point (80.0f * u::m);
  const terrain::SurfaceElevation sea =
    terrain::surface_elevation_point (50.0f * u::m);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface), land);
  terrain::WaterSheets water (domain);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water), land);
  terrain::RiverNetwork rivers;
  terrain::TrailNetwork empty_trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };

  game::MapStructures structures;
  structures.footprints.push_back ({
    .center = plan_position (500.0f, 500.0f),
    .forward = plan_unit_direction (Vec2 (0.0f, 1.0f)),
    .half_width = 18.0f * u::m,
    .half_length = 45.0f * u::m,
    .kind = game::MapStructures::Footprint::Kind::Building,
  });
  structures.footprints.push_back ({
    .center = plan_position (250.0f, 500.0f),
    .forward = plan_unit_direction (Vec2 (1.0f, 0.0f)),
    .half_width = 14.0f * u::m,
    .half_length = 60.0f * u::m,
    .kind = game::MapStructures::Footprint::Kind::Runway,
  });

  const game::ReliefMap plain = game::paint_relief_map (surface,
                                                        readings,
                                                        water,
                                                        rivers,
                                                        empty_trails,
                                                        terrain::RoadNetwork {},
                                                        sea,
                                                        128);
  const game::ReliefMap built = game::paint_relief_map (surface,
                                                        readings,
                                                        water,
                                                        rivers,
                                                        empty_trails,
                                                        terrain::RoadNetwork {},
                                                        sea,
                                                        128,
                                                        &structures);
  const game::ReliefMap built_again =
    game::paint_relief_map (surface,
                            readings,
                            water,
                            rivers,
                            empty_trails,
                            terrain::RoadNetwork {},
                            sea,
                            128,
                            &structures);
  MOPPE_CHECK (built.rgba == built_again.rgba);
  // The building at the centre paints its roof tint over the plain ground.
  const std::size_t mid = (64u * 128u + 64u) * 4u;
  MOPPE_CHECK (built.rgba[mid] != plain.rgba[mid] ||
               built.rgba[mid + 1] != plain.rgba[mid + 1]);
  // The tarmac runway west of centre darkens the ground there too.
  const std::size_t rw = (64u * 128u + 32u) * 4u;
  MOPPE_CHECK (built.rgba[rw + 1] < plain.rgba[rw + 1]);
}
