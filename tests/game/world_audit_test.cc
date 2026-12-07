#include <moppe/game/world_audit.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/watercourse.hh>

#include <tests/surface_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>

using namespace moppe;

MOPPE_TEST (world_audit_detects_submerged_roads_cliffs_and_sloping_water) {
  constexpr meters_t period = 320.0f * u::m;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    64,
    64,
    spatial_extent_in_metres (
      Vec3 (meters_value (period), 0, meters_value (period)))));
  const auto base =
    terrain::surface_elevation_point (50.0f * mp_units::si::metre);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface), base);
  map::rebuild_geometry (surface);

  terrain::WaterSheets water = test::dry_water (surface);
  auto& level = spatial::get<terrain::surface_elevation> (water);
  const terrain::TerrainDomain& domain = surface.domain ();
  // Put a lake band across x in [100, 140], and introduce a tilted water step
  // inside it at x = 120 to verify sloping-still-water detection.
  for (std::size_t z = 0; z < domain.height (); ++z) {
    for (std::size_t x = 0; x < domain.width (); ++x) {
      const meters_t wx = static_cast<float> (x) * domain.spacing_x ();
      if (wx >= 100.0f * u::m && wx <= 140.0f * u::m) {
        level[z * domain.width () + x] =
          base + (wx >= 120.0f * u::m ? 2.0f : 1.0f) * mp_units::si::metre;
      }
    }
  }

  // A road running straight across the lake with an unbridged submerged span
  // and a 4 m elevated cliff-step stretch on dry ground.
  terrain::RoadNetwork network;
  terrain::Road road;
  road.kind = terrain::Road::Kind::Road;
  for (int i = 0; i <= 10; ++i) {
    const meters_t x = (40.0f + 20.0f * static_cast<float> (i)) * u::m;
    road.points.push_back (plan_position (x, 160.0f * u::m));
    const terrain::SurfaceElevation h =
      x > 180.0f * u::m ? base + 4.0f * mp_units::si::metre : base;
    road.heights.push_back (h);
  }
  network.roads.push_back (road);

  const game::AuditReport report =
    game::audit_world (surface, terrain::WaterView (&water), network);
  MOPPE_CHECK (
    report.counts[static_cast<std::size_t> (game::AuditKind::submerged_road)] >=
    1);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::road_cliff_step)] >= 1);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::sloping_still_water)] >= 1);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::perched_water_rim)] >= 1);
}

MOPPE_TEST (world_audit_is_clean_after_bridging_a_wet_macro_road) {
  // Macro-scale spacing (~20 m per cell, matching 80 km worlds) where a river
  // channel passes right between two road vertices.
  constexpr meters_t period = 1280.0f * u::m;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    64,
    64,
    spatial_extent_in_metres (
      Vec3 (meters_value (period), 0, meters_value (period)))));
  const auto base =
    terrain::surface_elevation_point (50.0f * mp_units::si::metre);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  std::ranges::fill (elev, base);
  const terrain::TerrainDomain& domain = surface.domain ();
  // Carve a 2-cell-wide channel around x = 640 m (cells 31..32).
  for (std::size_t z = 0; z < domain.height (); ++z) {
    elev[z * domain.width () + 31] = base - 1.5f * mp_units::si::metre;
    elev[z * domain.width () + 32] = base - 1.5f * mp_units::si::metre;
  }
  map::rebuild_geometry (surface);

  terrain::WaterSheets water = test::dry_water (surface);
  auto& wlevel = spatial::get<terrain::surface_elevation> (water);
  for (std::size_t z = 0; z < domain.height (); ++z) {
    wlevel[z * domain.width () + 31] = base - 0.1f * mp_units::si::metre;
    wlevel[z * domain.width () + 32] = base - 0.1f * mp_units::si::metre;
  }

  terrain::RoadNetwork network;
  terrain::Road road;
  road.kind = terrain::Road::Kind::Road;
  // Vertices spaced 35 m apart so the river channel falls across segment
  // interiors, not only on vertices.
  for (int i = 0; i <= 14; ++i) {
    const meters_t x = (400.0f + 35.0f * static_cast<float> (i)) * u::m;
    const plan_position_t pt = plan_position (x, 640.0f * u::m);
    road.points.push_back (pt);
    const terrain::SurfaceElevation g =
      spatial::sample<terrain::surface_elevation> (surface,
                                                   at_height (pt, 0.0f * u::m));
    road.heights.push_back (g);
  }
  network.roads.push_back (road);

  const std::size_t added =
    terrain::bridge_wet_roads (domain, elev, wlevel, network);
  MOPPE_CHECK (added >= 1);
  const game::AuditReport report =
    game::audit_world (surface, terrain::WaterView (&water), network);
  MOPPE_CHECK (
    report.counts[static_cast<std::size_t> (game::AuditKind::submerged_road)] ==
    0);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::bridge_low_clearance)] == 0);
}

MOPPE_TEST (steep_mountain_road_stays_within_buildable_earthwork) {
  // A 1 km mountain flank rising steadily at 17%: holding 10% grade strictly
  // would launch the road tens of metres into the sky. Verify solve_profile
  // relaxes grade smoothly to stay within buildable earthwork.
  constexpr std::size_t side = 128;
  constexpr meters_t step = 10.0f * u::m;
  const terrain::TerrainDomain domain (side, side, step, step);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  constexpr grade_t flank_grade = 0.17f * grade[mp_units::one];
  for (std::size_t z = 0; z < side; ++z) {
    for (std::size_t x = 0; x < side; ++x) {
      const meters_t x_m = static_cast<float> (x) * step;
      const meters_t climb =
        x_m > 120.0f * u::m && x_m < 1120.0f * u::m
          ? meters_t (quantity_cast<mp_units::isq::length> (
              (x_m - 120.0f * u::m) * flank_grade))
        : x_m >= 1120.0f * u::m ? 170.0f * u::m
                                : 0.0f * u::m;
      elev[z * side + x] =
        terrain::surface_elevation_point (60.0f * u::m + climb);
    }
  }
  map::rebuild_geometry (surface);
  const terrain::FloodField flood = terrain::analyze_standing_water (
    surface, terrain::surface_elevation_point (0.0f * u::m));
  const terrain::DrainageGraph drainage = terrain::analyze_drainage (surface);

  terrain::RoadNetwork network;
  terrain::Road climb_road { .kind = terrain::Road::Kind::Road };
  for (int x = 140; x <= 1100; x += 8)
    climb_road.points.push_back (
      plan_position (static_cast<float> (x) * u::m, 640.0f * u::m));
  network.roads.push_back (climb_road);

  terrain::RoadFormation params;
  params.culvert_area = 1.0e12f * u::m * u::m;
  params.bridge_area = 1.0e12f * u::m * u::m;
  const terrain::RoadFormationResult built =
    terrain::form_roads (domain, elev, network, flood, drainage, params);

  const terrain::Road& formed = network.roads.front ();
  meters_t worst_fill = 0.0f * u::m;
  for (std::size_t i = 0; i < formed.points.size (); ++i) {
    const terrain::SurfaceElevation nat =
      spatial::sample<terrain::surface_elevation> (
        surface, at_height (formed.points[i], 0.0f * u::m));
    const meters_t diff =
      quantity_cast<mp_units::isq::length> (formed.heights[i] - nat);
    worst_fill = std::max (worst_fill, diff);
  }
  MOPPE_CHECK (worst_fill < 4.5f * u::m);
  std::ranges::copy (built.heights, elev.begin ());
  map::rebuild_geometry (surface);
  const terrain::WaterSheets dry = test::dry_water (surface);
  const game::AuditReport report =
    game::audit_world (surface, terrain::WaterView (&dry), network);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::road_cliff_step)] == 0);
}

MOPPE_TEST (deep_gorge_crossing_promotes_to_bridge_and_clears_painted_water) {
  constexpr std::size_t side = 64;
  constexpr meters_t step = 8.0f * u::m;
  const terrain::TerrainDomain domain (side, side, step, step);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  for (std::size_t z = 0; z < side; ++z) {
    for (std::size_t x = 0; x < side; ++x) {
      const meters_t dx = abs (static_cast<float> (x) * step - 256.0f * u::m);
      const meters_t gorge =
        dx < 24.0f * u::m
          ? (1.0f - (dx / (24.0f * u::m)).numerical_value_in (one)) * 8.0f *
              u::m
          : 0.0f * u::m;
      elev[z * side + x] =
        terrain::surface_elevation_point (80.0f * u::m - gorge);
    }
  }
  map::rebuild_geometry (surface);
  // Water fills the bottom 3 m of the 8 m gorge (standing water at 75 m),
  // matching a real wooded cove or stream canyon too deep for a pipe culvert.
  const terrain::FloodField flood = terrain::analyze_standing_water (
    surface, terrain::surface_elevation_point (75.0f * u::m));
  const terrain::DrainageGraph drainage = terrain::analyze_drainage (surface);

  terrain::RoadNetwork network;
  terrain::Road over { .kind = terrain::Road::Kind::Road };
  for (int x = 120; x <= 392; x += 8)
    over.points.push_back (
      plan_position (static_cast<float> (x) * u::m, 256.0f * u::m));
  network.roads.push_back (over);

  terrain::RoadFormation params;
  params.bridge_area = 1.0e12f * u::m * u::m;
  const terrain::RoadFormationResult built =
    terrain::form_roads (domain, elev, network, flood, drainage, params);
  MOPPE_CHECK (!network.roads.front ().bridges.empty ());
  std::ranges::copy (built.heights, elev.begin ());
  map::rebuild_geometry (surface);

  // Now simulate painted river stage rising above the existing bridge deck
  // and confirm bridge_wet_roads lifts the bridge deck clear of the water.
  terrain::WaterSheets water = test::dry_water (surface);
  auto& wlevel = spatial::get<terrain::surface_elevation> (water);
  const terrain::RoadBridge& b = network.roads.front ().bridges.front ();
  const terrain::SurfaceElevation mid_deck =
    network.roads.front ().heights[(b.first + b.last) / 2];
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 30; x <= 34; ++x)
      wlevel[z * side + x] = mid_deck + 0.35f * u::m;

  terrain::bridge_wet_roads (domain, elev, wlevel, network, params);
  const game::AuditReport report =
    game::audit_world (surface, terrain::WaterView (&water), network);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::bridge_low_clearance)] == 0);
  MOPPE_CHECK (
    report.counts[static_cast<std::size_t> (game::AuditKind::submerged_road)] ==
    0);
}

MOPPE_TEST (unbanked_river_rim_clamps_instead_of_hovering_above_dry_bank) {
  constexpr int width = 20;
  constexpr int height = 24;
  const terrain::TerrainDomain grid (width, height, 3.0f * u::m, 3.0f * u::m);
  std::vector<terrain::SurfaceElevation> elev (
    static_cast<std::size_t> (width * height));
  for (int z = 0; z < height; ++z) {
    for (int x = 0; x < width; ++x) {
      const meters_t bed = (40.0f - 0.5f * static_cast<float> (z)) * u::m;
      meters_t h = bed;
      if (z == height - 1)
        h = -2.0f * u::m;
      else if (x < 8)
        h = bed + (1.2f * static_cast<float> (8 - x)) * u::m;
      else if (x == 8)
        h = bed;
      else if (x == 9)
        h = bed + 0.05f * u::m;
      else
        h = bed - (2.5f + 0.3f * static_cast<float> (x - 10)) * u::m;
      elev[static_cast<std::size_t> (z * width + x)] =
        terrain::surface_elevation_point (h);
    }
  }
  map::SurfaceGeometry surface (grid);
  std::ranges::copy (
    elev, spatial::get<terrain::surface_elevation> (surface).begin ());
  map::rebuild_geometry (surface);
  const terrain::FloodField flood = terrain::analyze_standing_water (
    surface, terrain::surface_elevation_point (0.0f * u::m));
  const terrain::LakeCensus census = terrain::census_lakes (flood);
  const terrain::DrainageGraph drainage =
    terrain::analyze_wet_drainage (flood, census);
  const terrain::RiverNetwork rivers = terrain::extract_river_network (
    flood, census, drainage, 150.0f * u::m * u::m);
  const terrain::WaterSheets sheets =
    terrain::paint_watercourses (surface, flood, census, drainage, rivers);

  const terrain::RoadNetwork no_roads;
  const game::AuditReport report =
    game::audit_world (surface, terrain::WaterView (&sheets), no_roads);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::perched_water_rim)] == 0);
  MOPPE_CHECK (report.counts[static_cast<std::size_t> (
                 game::AuditKind::sloping_still_water)] == 0);
}
