#include <moppe/terrain/route_graph.hh>

#include <moppe/correct_math.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/river.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace moppe;
using namespace moppe::terrain;

namespace {
  // Synthetic 12 km x 12 km island torus with a broad bay, two river valleys,
  // a central mountain range with a saddle pass, and coastal plains.
  ElevationMap synthetic_island () {
    constexpr std::size_t n = 128;
    constexpr meters_t spacing = 93.75f * u::m; // 12 km torus
    std::vector<float> heights (n * n, 35.0f);
    for (std::size_t z = 0; z < n; ++z) {
      for (std::size_t x = 0; x < n; ++x) {
        const proportion_t u =
          (static_cast<float> (x) / static_cast<float> (n)) * proportion[one];
        const proportion_t v =
          (static_cast<float> (z) / static_cast<float> (n)) * proportion[one];
        const auto dx = u - 0.5f * proportion[one];
        const auto dz = v - 0.5f * proportion[one];
        const meters_t r =
          cr::hypot (dx.numerical_value_in (one), dz.numerical_value_in (one)) *
          u::m;
        // Broad island landmass surrounded by sea.
        meters_t h =
          38.0f * u::m + 95.0f * std::max (0.0f * u::m, 1.0f * u::m - r * 2.15f);
        // Twin peaks separated by a central saddle pass along x = 0.5.
        const auto p1 = cr::hypot (u.numerical_value_in (one) - 0.36f,
                                   v.numerical_value_in (one) - 0.42f);
        const auto p2 = cr::hypot (u.numerical_value_in (one) - 0.64f,
                                   v.numerical_value_in (one) - 0.58f);
        h += 240.0f * cr::exp (-p1 * p1 * 55.0f) * u::m;
        h += 210.0f * cr::exp (-p2 * p2 * 55.0f) * u::m;
        // Gentle valley indentation & cove bay on the south-west shore.
        const auto bay = cr::hypot (u.numerical_value_in (one) - 0.25f,
                                    v.numerical_value_in (one) - 0.72f);
        h -= 35.0f * cr::exp (-bay * bay * 90.0f) * u::m;
        heights[z * n + x] = meters_value (h);
      }
    }
    return make_elevation_map (TerrainDomain (n, n, spacing, spacing), heights);
  }
} // namespace

MOPPE_TEST (route_graph_builds_convivial_hierarchy_and_valid_incidence) {
  const ElevationMap terrain = synthetic_island ();
  const SurfaceElevation sea = surface_elevation_point (50.0f * u::m);
  const FloodField flood = analyze_standing_water (terrain, sea);
  const LakeCensus lakes = census_lakes (flood);
  const DrainageGraph drainage = analyze_wet_drainage (flood, lakes);
  const RiverNetwork rivers = extract_river_network (
    flood, lakes, drainage, visible_river_minimum_area ());

  const CellIndex home { 64 * 128 + 44 };
  RoutePlanOptions opts;
  opts.max_macro_lattice = 128;
  opts.regional_trail_spacing = 93.75f * u::m;

  const RouteGraph g = plan_route_graph (terrain.domain (),
                                         elevations (terrain),
                                         flood,
                                         drainage,
                                         rivers,
                                         {},
                                         visible_river_minimum_area (),
                                         home,
                                         sea,
                                         123,
                                         opts);

  MOPPE_CHECK (!g.places.empty ());
  MOPPE_CHECK (!g.nodes.empty ());
  MOPPE_CHECK (!g.ways.empty ());
  MOPPE_CHECK (g.incident.size () == g.nodes.size ());

  // Explicit graph incidence invariant: every way endpoint is a valid node and
  // appears in its incident list.
  for (std::uint32_t wi = 0; wi < g.ways.size (); ++wi) {
    const RouteWay& w = g.ways[wi];
    MOPPE_CHECK (w.from < g.nodes.size ());
    MOPPE_CHECK (w.to < g.nodes.size ());
    MOPPE_CHECK (w.points.size () >= 2);
    MOPPE_CHECK (w.heights.size () == w.points.size ());
    MOPPE_CHECK (std::ranges::find (g.incident[w.from], wi) !=
                 g.incident[w.from].end ());
    MOPPE_CHECK (std::ranges::find (g.incident[w.to], wi) !=
                 g.incident[w.to].end ());
  }

  // Convivial richness: multiple scales and oriented micro-places (benches or
  // harbors/beaches with unit facing directions).
  MOPPE_CHECK (g.report.macro_places >= 1);
  MOPPE_CHECK (g.report.meso_places + g.report.micro_places >= 3);
  bool any_facing = false;
  for (const RoutePlace& p : g.places) {
    if (p.has_facing) {
      any_facing = true;
      const meters_t len =
        hypot (plan_displacement (plan_value (p.facing) * 1.0f));
      MOPPE_CHECK (abs (len - 1.0f * u::m) < 1e-2f * u::m);
    }
  }
  MOPPE_CHECK (any_facing);
}

MOPPE_TEST (route_graph_is_deterministic_across_runs) {
  const ElevationMap terrain = synthetic_island ();
  const SurfaceElevation sea = surface_elevation_point (50.0f * u::m);
  const FloodField flood = analyze_standing_water (terrain, sea);
  const LakeCensus lakes = census_lakes (flood);
  const DrainageGraph drainage = analyze_wet_drainage (flood, lakes);
  const RiverNetwork rivers = extract_river_network (
    flood, lakes, drainage, visible_river_minimum_area ());

  const CellIndex home { 64 * 128 + 44 };
  RoutePlanOptions opts;
  opts.max_macro_lattice = 128;
  opts.regional_trail_spacing = 93.75f * u::m;

  const RouteGraph a = plan_route_graph (terrain.domain (),
                                         elevations (terrain),
                                         flood,
                                         drainage,
                                         rivers,
                                         {},
                                         visible_river_minimum_area (),
                                         home,
                                         sea,
                                         42,
                                         opts);
  const RouteGraph b = plan_route_graph (terrain.domain (),
                                         elevations (terrain),
                                         flood,
                                         drainage,
                                         rivers,
                                         {},
                                         visible_river_minimum_area (),
                                         home,
                                         sea,
                                         42,
                                         opts);

  MOPPE_CHECK (a.places == b.places);
  MOPPE_CHECK (a.nodes == b.nodes);
  MOPPE_CHECK (a.ways == b.ways);
  MOPPE_CHECK (a.sightlines == b.sightlines);
}
