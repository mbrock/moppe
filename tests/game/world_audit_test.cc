#include <moppe/game/world_audit.hh>
#include <moppe/terrain/roads.hh>

#include <tests/surface_fixture.hh>
#include <tests/test.hh>

#include <algorithm>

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
