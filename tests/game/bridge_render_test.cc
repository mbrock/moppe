#include <moppe/game/bridge_render.hh>
#include <moppe/game/market.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (roadside_solids_follow_the_formed_verge_and_exposed_culvert) {
  constexpr auto m = u::m;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres ({ 2560, 0, 2560 })));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (40.f * m));
  map::rebuild_geometry (surface);
  const auto period = plan_extent (2560.f * m, 2560.f * m);
  terrain::RoadNetwork network;
  auto& road = network.roads.emplace_back ();
  road.tier = terrain::WayTier::CountryRoad;
  for (int i = 0; i <= 130; ++i) {
    road.points.push_back (plan_position (100.f + i * 10.f, 600.f));
    road.heights.push_back (terrain::surface_elevation_point (45.f * m));
  }
  road.culverts.push_back (
    { .at = 40,
      .invert = terrain::surface_elevation_point (42.f * m),
      .diameter = 1.1f * m });
  // No cover: neither a headwall nor an invisible obstacle.
  road.culverts.push_back (
    { .at = 70,
      .invert = terrain::surface_elevation_point (45.f * m),
      .diameter = 1.1f * m });
  const terrain::RoadSurface roads (network, period, {});
  test::RecordingRenderer renderer;
  BridgeSurface bridges;
  bridges.rebuild (renderer, surface, network, roads);
  mov::TrunkField field;
  field.set_trunks ({}, period);
  bridges.append_obstacles (field);
  const auto drop = [&] (plan_position_t at) {
    const auto start = at_height (at, 50.f * m);
    field.focus (start);
    return field.cast_down (start, .04f * m, 15.f * m);
  };
  const auto& spec = terrain::tier_spec (road.tier);
  const auto verge = spec.half_width + spec.shoulder + .97f * m;
  MOPPE_CHECK (drop (plan_position (1100.f * m, 600.f * m - verge)).hit);
  MOPPE_CHECK (!drop (plan_position (1100.f * m, 600.f * m + verge)).hit);
  MOPPE_CHECK (!drop (road.points[40]).hit);
  MOPPE_CHECK (
    field.gather_boxes (at_height (road.points[70], {}), 20.f * m).empty ());

  // Compare with the footings recorded at the actual daylight search result.
  std::vector<render::GroundContact> feet;
  bridges.ground_contacts (feet, at_height (road.points[40], {}));
  MOPPE_CHECK (!feet.empty ());
  for (const auto& foot : feet) {
    const auto hit = drop (plan (foot.at));
    MOPPE_CHECK (hit.hit);
    const auto rise = y_of (hit.point) - y_of (foot.at);
    MOPPE_CHECK (rise > .06f * m && rise < .18f * m);
  }
}

MOPPE_TEST (bog_planks_wrap_and_only_freestanding_blazes_block_the_way) {
  constexpr auto m = u::m;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres ({ 1024, 0, 1024 })));
  const auto period = plan_extent (1024.f * m, 1024.f * m);
  terrain::RoadNetwork network;
  network.roads.push_back ({ .kind = terrain::Road::Kind::Footpath,
                             .points = { plan_position (1016.f, 500.f),
                                         plan_position (1032.f, 500.f) },
                             .tier = terrain::WayTier::FaintPath });
  const terrain::RoadSurface roads (network, period, {});
  test::RecordingRenderer renderer;
  BridgeSurface bridges;
  bridges.rebuild (renderer, surface, network, roads);
  const auto wet = [] (plan_position_t) { return true; };
  bridges.lay_boardwalks (renderer, surface, network, wet, {});

  MarketDay day;
  auto& bent =
    day.halls.emplace_back ().arcade.emplace ().bents.emplace_back ();
  bent.frame.at = position ({ 19, 0, 500 });
  bent.half_span = 1.f * m;
  const TrailBlaze marks[] {
    { { position ({ 20, 0, 500 }) }, 1.f * scale_factor[one], true },
    { { position ({ 40, 0, 500 }) }, 1.f * scale_factor[one], false },
    { { position ({ 60, 0, 500 }) }, 1.f * scale_factor[one], true },
  };
  bridges.paint_trails (renderer, marks, &day).finish ();
  mov::TrunkField field;
  const auto publish = [&] {
    field.set_trunks ({}, period);
    bridges.append_obstacles (field);
  };
  const auto drop = [&] (position_t p) {
    field.focus (p);
    return field.cast_down (p, .02f * m, 4.f * m);
  };
  publish ();
  const auto plank = drop (position ({ 0, 3, 500.16f }));
  MOPPE_CHECK (plank.hit);
  MOPPE_CHECK_NEAR (meters_value (y_of (plank.point)), .272f, .01f);
  MOPPE_CHECK (drop (position ({ 1024, 3, 499.84f })).hit);
  MOPPE_CHECK (!drop (position ({ 0, 3, 500.5f })).hit);
  MOPPE_CHECK (!drop (position ({ 20, 3, 500 })).hit);
  MOPPE_CHECK (drop (position ({ 40, 3, 500 })).hit);
  MOPPE_CHECK (drop (position ({ 60, 3, 500 })).hit);

  // Leave just one bay, too short to retain. Relaying removes the old
  // boards and sleepers, not the independently painted trail markers.
  bridges.lay_boardwalks (
    renderer, surface, network, wet, [] (plan_position_t p) {
      return x_of (p) < 1016.f * u::m || x_of (p) > 1019.f * u::m;
    });
  publish ();
  MOPPE_CHECK (!drop (position ({ 0, 3, 500.16f })).hit);
  MOPPE_CHECK (!drop (position ({ 1017, 3, 500.16f })).hit);
  MOPPE_CHECK (drop (position ({ 60, 3, 500 })).hit);
}
