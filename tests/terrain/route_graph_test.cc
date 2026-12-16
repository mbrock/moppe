#include <moppe/terrain/route_graph.hh>

#include <moppe/correct_math.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/place_names.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/road_alignment.hh>
#include <moppe/terrain/torus.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <utility>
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
        meters_t h = 38.0f * u::m +
                     95.0f * std::max (0.0f * u::m, 1.0f * u::m - r * 2.15f);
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

// The last and first legs of the through road meet at the same
// intersection. Starting the polyline there used to leave a raw 135°
// corner, with overlapping shoulders either side of the wrap.
MOPPE_TEST (road_alignment_rounds_the_closing_bend_as_part_of_the_circuit) {
  const std::array survey {
    plan_position (0, 0),      plan_position (-78, -78),
    plan_position (-78, -234), plan_position (128, -312),
    plan_position (820, -312), plan_position (860, -70),
    plan_position (920, 0),    plan_position (1024, 0)
  };
  const auto line = align_road (survey, WayTier::Highway, true);
  const auto& p = line.points;
  MOPPE_CHECK (line.knots.size () == survey.size ());
  MOPPE_CHECK (line.knots.front () == 0);
  MOPPE_CHECK (line.knots.back () + 1 == p.size ());
  for (std::size_t i = 1; i < line.knots.size (); ++i)
    MOPPE_CHECK (line.knots[i] > line.knots[i - 1]);
  MOPPE_CHECK (length ((p.back () - p.front ()) -
                       (survey.back () - survey.front ())) < 0.001f * u::m);

  const auto& spec = tier_spec (WayTier::Highway);
  const auto width = spec.half_width + spec.shoulder + 1.8f * u::m;
  const auto miter = [&] (std::size_t i) {
    const auto a = i ? p[i] - p[i - 1] : p.back () - p[p.size () - 2];
    const auto b = i + 1 < p.size () ? p[i + 1] - p[i] : p[1] - p.front ();
    const auto cosine =
      static_cast<float> (dot (a, b) / (length (a) * length (b)));
    // No single joint should carry even 20 degrees of turn.
    MOPPE_CHECK (cosine > 0.94f);
    return width * std::sqrt (std::max (0.0f, 1 - cosine) / (1 + cosine));
  };
  for (std::size_t i = 1; i < p.size (); ++i)
    MOPPE_CHECK (length (p[i] - p[i - 1]) > miter (i - 1) + miter (i));
}

// Rounding the corner swings the highway's tangent through the approach
// bearing. The spur must stay on the same side of the highway.
MOPPE_TEST (road_alignment_preserves_the_order_of_arms_at_a_moved_junction) {
  RouteGraph graph;
  graph.period = plan_extent (1024.0f * u::m, 1024.0f * u::m);
  const auto corner = plan_position (300, 300), spur = plan_position (222, 222);
  graph.nodes = { { .at = corner }, { .at = spur } };
  graph.circuit_ways = 1;
  graph.ways = { { .from = 0,
                   .to = 0,
                   .tier = WayTier::Highway,
                   .loop = true,
                   .points = { corner,
                               plan_position (300, 378),
                               plan_position (378, 378),
                               plan_position (600, 300),
                               plan_position (1246, 300),
                               plan_position (1324, 300) } },
                 { .from = 1,
                   .to = 0,
                   .tier = WayTier::ForestTrack,
                   .points = { spur, corner } } };
  align_roads (graph);
  const auto& loop = graph.ways[0].points;
  const auto& branch = graph.ways[1].points;
  MOPPE_CHECK (length (graph.nodes[0].at - corner) > 1.0f * u::m);
  MOPPE_CHECK (length (loop.front () - graph.nodes[0].at) < 0.001f * u::m);
  MOPPE_CHECK (length (branch.back () - loop.front ()) < 0.001f * u::m);
  const auto back = loop[loop.size () - 2] - loop.back ();
  const auto out = branch[branch.size () - 2] - branch.back ();
  MOPPE_CHECK (x_of (back) * z_of (out) > z_of (back) * x_of (out));
}

MOPPE_TEST (route_graph_is_deterministic_across_runs) {
  const ElevationMap terrain = synthetic_island ();
  // Expose the plains so a highway can wind around the world.
  const SurfaceElevation sea = surface_elevation_point (0.0f * u::m);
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

  // Surveying clockwise and counterclockwise, or two villages each
  // buying the same approach, must still build just one physical link.
  std::vector<std::uint32_t> queue { a.ways.front ().from };
  std::vector<bool> reached (a.nodes.size ());
  reached[queue.front ()] = true;
  for (std::size_t i = 0; i < queue.size (); ++i) {
    for (const auto wi : a.incident[queue[i]]) {
      const auto& w = a.ways[wi];
      if (w.tier > WayTier::ForestTrack)
        continue;
      const auto next = w.from == queue[i] ? w.to : w.from;
      if (!reached[next]) {
        reached[next] = true;
        queue.push_back (next);
      }
    }
  }
  const auto point = [&] (plan_position_t p) {
    p = wrap (p, a.period);
    return std::pair { x_of (p), z_of (p) };
  };
  using Site = std::pair<meters_t, meters_t>;
  std::set<std::pair<Site, Site>> built;
  for (const auto& w : a.ways) {
    if (w.tier > WayTier::ForestTrack)
      continue;
    MOPPE_CHECK (reached[w.from] && reached[w.to]);
    MOPPE_CHECK (
      length (torus_offset (w.points.front (), a.nodes[w.from].at, a.period)) <
      0.01f * u::m);
    MOPPE_CHECK (
      length (torus_offset (w.points.back (), a.nodes[w.to].at, a.period)) <
      0.01f * u::m);
    for (std::size_t i = 1; i < w.points.size (); ++i) {
      auto x = point (w.points[i - 1]), y = point (w.points[i]);
      if (x > y)
        std::swap (x, y);
      MOPPE_CHECK (x != y);
      MOPPE_CHECK (built.emplace (x, y).second);
    }
  }

  const auto network = to_road_network (a);
  MOPPE_CHECK (std::ranges::count (network.roads, true, &Road::loop) == 1);
  const auto& loop = network.roads.front ();
  MOPPE_CHECK (loop.loop && loop.tier == WayTier::Highway);
  MOPPE_CHECK (loop.points.size () == loop.heights.size ());
  MOPPE_CHECK (length (loop.points.back () - loop.points.front ()) >=
               11999.0f * u::m);
  for (std::size_t i = 1; i < loop.points.size (); ++i)
    MOPPE_CHECK (length (loop.points[i] - loop.points[i - 1]) < 220.0f * u::m);
}

MOPPE_TEST (route_graph_road_surface_respects_all_five_way_tiers) {
  RoadNetwork net;
  const std::array<WayTier, 5> tiers {
    WayTier::Highway, WayTier::CountryRoad, WayTier::ForestTrack,
    WayTier::Trail,   WayTier::FaintPath,
  };
  for (std::size_t i = 0; i < tiers.size (); ++i) {
    const meters_t z = (40.0f + static_cast<float> (i) * 40.0f) * u::m;
    Road r;
    r.tier = tiers[i];
    r.kind = (tiers[i] == WayTier::Trail || tiers[i] == WayTier::FaintPath)
               ? Road::Kind::Footpath
               : Road::Kind::Road;
    r.points = { plan_position (20.0f * u::m, z),
                 plan_position (120.0f * u::m, z) };
    r.heights = { surface_elevation_point (65.0f * u::m),
                  surface_elevation_point (65.0f * u::m) };
    net.roads.push_back (std::move (r));
  }

  const RoadSurface surface (net, plan_extent (256.0f * u::m, 256.0f * u::m));
  for (std::size_t i = 0; i < tiers.size (); ++i) {
    const meters_t z = (40.0f + static_cast<float> (i) * 40.0f) * u::m;
    const RoadSample s = surface.nearest (plan_position (70.0f * u::m, z));
    MOPPE_CHECK (s.found);
    MOPPE_CHECK (s.tier == tiers[i]);
    MOPPE_CHECK (abs (s.half_width - tier_spec (tiers[i]).half_width) <
                 1e-3f * u::m);
    MOPPE_CHECK (abs (s.shoulder - tier_spec (tiers[i]).shoulder) <
                 1e-3f * u::m);
    if (tiers[i] == WayTier::Highway)
      MOPPE_CHECK (s.paved);
    if (tiers[i] == WayTier::ForestTrack)
      MOPPE_CHECK (!s.paved);
    const SurfaceElevation field = surface_elevation_point (60.0f * u::m);
    const SurfaceElevation g =
      surface.ground (plan_position (70.0f * u::m, z), field);
    if (tiers[i] == WayTier::Trail || tiers[i] == WayTier::FaintPath) {
      // Footpaths and faint paths leave the natural terrain height untouched.
      MOPPE_CHECK (g == field);
    } else {
      // Built carriageways lift to the solved road elevation.
      MOPPE_CHECK (g > surface_elevation_point (64.9f * u::m));
    }
  }
}

MOPPE_TEST (route_graph_convivial_places_plan_clearings_hearths_and_meshes) {
  RouteGraph g;
  g.period = plan_extent (512.0f * u::m, 512.0f * u::m);
  const auto add = [&] (PlaceKind kind, meters_t x, meters_t z, bool emergent) {
    RoutePlace p;
    p.kind = kind;
    p.scale = default_place_scale (kind);
    p.at = plan_position (x, z);
    p.height = surface_elevation_point (80.0f * u::m);
    p.facing = plan_unit_direction (Vec2 (0.6f, 0.8f));
    p.has_facing = true;
    p.emergent = emergent;
    g.places.push_back (p);
  };
  add (PlaceKind::ViewBench, 80.0f * u::m, 80.0f * u::m, true);
  add (PlaceKind::Campsite, 140.0f * u::m, 80.0f * u::m, true);
  add (PlaceKind::Fountain, 200.0f * u::m, 80.0f * u::m, true);
  add (PlaceKind::Garden, 260.0f * u::m, 80.0f * u::m, true);
  add (PlaceKind::Trailhead, 320.0f * u::m, 80.0f * u::m, true);
  add (PlaceKind::Pass, 380.0f * u::m, 80.0f * u::m, false);

  game::PlaceGround pg;
  pg.ground = [] (plan_position_t) {
    return surface_elevation_point (80.0f * u::m);
  };
  pg.water = [] (plan_position_t) {
    return surface_elevation_point (50.0f * u::m);
  };
  pg.sea_level = surface_elevation_point (50.0f * u::m);
  pg.period = g.period;

  const game::ConvivialPlacesPlan cp =
    game::plan_convivial_places (g, pg, 777u);
  MOPPE_CHECK (cp.props.size () == 6);
  MOPPE_CHECK (cp.campsite_hearths.size () == 1);

  game::PlacesPlan places;
  game::append_convivial_clearings (cp, places);
  game::append_convivial_hearths (cp, places);
  MOPPE_CHECK (places.clearings.size () == 6);
  MOPPE_CHECK (places.hearths.size () == 1);

  test::RecordingRenderer renderer;
  game::ConvivialPlacesLandscape landscape;
  landscape.rebuild (renderer, cp, g, pg);
  MOPPE_CHECK (landscape.instance_count () == 6);
  MOPPE_CHECK (!landscape.colliders ().empty ());
  MOPPE_CHECK (!landscape.box_colliders ().empty ());
  // Campsite sleeping platform emits a walkable SolidBox floor slab.
  const bool has_walkable =
    std::any_of (landscape.box_colliders ().begin (),
                 landscape.box_colliders ().end (),
                 [] (const mov::SolidBox& b) { return b.walkable_floor; });
  MOPPE_CHECK (has_walkable);

  // Refinement may arrive after the furniture has been baked. Move its
  // collision roots with the visible mesh and keep the shared mesh handles.
  const auto roots = landscape.colliders ();
  const auto mesh_count = renderer.baked_vertex_counts.size ();
  pg.ground = [] (plan_position_t) {
    return surface_elevation_point (81.5f * u::m);
  };
  MOPPE_CHECK (landscape.settle (pg));
  MOPPE_CHECK (!landscape.settle (pg));
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == mesh_count);
  MOPPE_CHECK (landscape.colliders ().size () == roots.size ());
  for (std::size_t i = 0; i < roots.size (); ++i)
    MOPPE_CHECK (abs (y_of (landscape.colliders ()[i].root) -
                      y_of (roots[i].root) - 1.5f * u::m) < 0.001f * u::m);
}

MOPPE_TEST (route_graph_nested_centers_grade_terraces_and_compose_places) {
  RouteGraph g;
  g.period = plan_extent (640.0f * u::m, 640.0f * u::m);
  const auto add = [&] (PlaceKind kind, meters_t x, meters_t z) {
    RoutePlace p;
    p.kind = kind;
    p.scale = default_place_scale (kind);
    p.at = plan_position (x, z);
    p.height = surface_elevation_point (60.0f * u::m);
    p.facing = plan_unit_direction (Vec2 (1.0f, 0.0f));
    p.has_facing = true;
    g.places.push_back (p);
  };
  // Village on gentle dry land, Harbor beside a shoreline at x = 320 m,
  // Waterfall overlook and Meadow rest on separate clear ground.
  add (PlaceKind::Village, 120.0f * u::m, 140.0f * u::m);
  add (PlaceKind::Crossroads, 120.0f * u::m, 340.0f * u::m);
  add (PlaceKind::Harbor, 314.0f * u::m, 140.0f * u::m);
  add (PlaceKind::Waterfall, 120.0f * u::m, 500.0f * u::m);
  add (PlaceKind::Meadow, 220.0f * u::m, 500.0f * u::m);

  game::PlaceGround pg;
  // Gentle slope descending into the sea east of x = 320 m.
  pg.ground = [] (plan_position_t pt) {
    const meters_t x = x_of (pt);
    if (x > 305.0f * u::m) {
      const meters_t drop = (x - 305.0f * u::m) * 0.22f;
      return surface_elevation_point (53.5f * u::m - drop);
    }
    return surface_elevation_point (58.0f * u::m +
                                    0.03f * (z_of (pt) - 300.0f * u::m));
  };
  pg.water = [] (plan_position_t) {
    return surface_elevation_point (50.0f * u::m);
  };
  pg.sea_level = surface_elevation_point (50.0f * u::m);
  pg.period = g.period;

  const game::ConvivialPlacesPlan cp =
    game::plan_convivial_places (g, pg, 1234u);
  // Village + Crossroads + Harbor compose cottages/barns, waterfront jetty,
  // hearth, fountains, garden, kiosk, benches, and graded earthwork terraces.
  MOPPE_CHECK (cp.center_farms.size () >= 2);
  MOPPE_CHECK (cp.center_jetties.size () == 1);
  MOPPE_CHECK (cp.campsite_hearths.size () == 1);
  MOPPE_CHECK (cp.earthworks.size () >= 6);
  MOPPE_CHECK (cp.props.size () >= 7);

  game::PlacesPlan places;
  game::append_convivial_centers (cp, places);
  game::append_convivial_clearings (cp, places);
  game::append_convivial_hearths (cp, places);
  MOPPE_CHECK (places.farms.size () == cp.center_farms.size ());
  MOPPE_CHECK (places.stages.size () == 1);
  MOPPE_CHECK (places.hearths.size () == 1);
  MOPPE_CHECK (!places.clearings.empty ());

  // Passing an overlapping existing earthwork pad suppresses the Village
  // square.
  terrain::SiteEarthworks blocker (g.period);
  blocker.add ({
    .center = plan_position (120.0f * u::m, 140.0f * u::m),
    .half_x = 12.0f * u::m,
    .half_z = 12.0f * u::m,
    .elevation = surface_elevation_point (58.0f * u::m),
  });
  const game::ConvivialPlacesPlan blocked =
    game::plan_convivial_places (g, pg, 1234u, nullptr, &blocker);
  MOPPE_CHECK (blocked.center_farms.size () < cp.center_farms.size ());
}

MOPPE_TEST (route_graph_place_names_fingerposts_and_kiosk_labels) {
  RouteGraph g;
  g.period = plan_extent (4000.0f * u::m, 4000.0f * u::m);
  const auto add_place = [&] (PlaceKind kind, meters_t x, meters_t z) {
    RoutePlace p;
    p.kind = kind;
    p.scale = default_place_scale (kind);
    p.at = plan_position (x, z);
    p.height = surface_elevation_point (60.0f * u::m);
    p.emergent = true;
    g.places.push_back (p);
  };
  add_place (PlaceKind::Village, 400.0f * u::m, 2000.0f * u::m);
  add_place (PlaceKind::Crossroads, 1600.0f * u::m, 2000.0f * u::m);
  add_place (PlaceKind::Harbor, 3000.0f * u::m, 2000.0f * u::m);
  add_place (PlaceKind::Pass, 1600.0f * u::m, 800.0f * u::m);
  add_place (PlaceKind::Waterfall, 1600.0f * u::m, 3200.0f * u::m);
  add_place (PlaceKind::Campsite, 2400.0f * u::m, 1200.0f * u::m);

  RoadNetwork net;
  // One RoadPlace coinciding with the Harbor so name inheritance is tested.
  RoadPlace rp;
  rp.kind = RoadPlace::Kind::Landing;
  rp.at = plan_position (3010.0f * u::m, 2005.0f * u::m);
  rp.height = surface_elevation_point (60.0f * u::m);
  net.places.push_back (rp);

  const auto make_road = [] (Road::Kind kind,
                             WayTier tier,
                             meters_t x0,
                             meters_t z0,
                             meters_t x1,
                             meters_t z1) {
    Road r;
    r.kind = kind;
    r.tier = tier;
    r.points = { plan_position (x0, z0),
                 plan_position (0.5f * (x0 + x1), 0.5f * (z0 + z1)),
                 plan_position (x1, z1) };
    return r;
  };
  // Highway running west-east, ForestTrack north, Trail south, meeting at
  // (1600, 2000).
  net.roads.push_back (make_road (Road::Kind::Road,
                                  WayTier::Highway,
                                  400.0f * u::m,
                                  2000.0f * u::m,
                                  3000.0f * u::m,
                                  2000.0f * u::m));
  net.roads.push_back (make_road (Road::Kind::Road,
                                  WayTier::ForestTrack,
                                  1600.0f * u::m,
                                  2000.0f * u::m,
                                  1600.0f * u::m,
                                  800.0f * u::m));
  net.roads.push_back (make_road (Road::Kind::Footpath,
                                  WayTier::Trail,
                                  1600.0f * u::m,
                                  2000.0f * u::m,
                                  1600.0f * u::m,
                                  3200.0f * u::m));

  const std::vector<std::string> road_names = game::name_places (net, 42u);
  const std::vector<std::string> route_names =
    game::name_route_places (g, net, road_names, 42u);
  MOPPE_CHECK (route_names.size () == g.places.size ());
  // Harbor coincides with the Landing RoadPlace, so it inherits its exact name.
  MOPPE_CHECK (route_names[2] == road_names[0]);
  // Every RoutePlace receives a distinct non-empty Swedish name.
  const std::set<std::string> uniq (route_names.begin (), route_names.end ());
  MOPPE_CHECK (uniq.size () == g.places.size ());
  for (const std::string& n : route_names)
    MOPPE_CHECK (!n.empty ());

  // Tier-aware fingerposts at the (1600, 2000) junction point to Highway,
  // ForestTrack, and Trail destinations including RouteGraph places.
  const std::vector<game::Fingerpost> posts =
    game::plan_fingerposts (net, g.period, &g);
  MOPPE_CHECK (!posts.empty ());
  bool saw_highway = false;
  bool saw_track = false;
  bool saw_trail = false;
  bool saw_route_board = false;
  for (const game::Fingerpost& post : posts)
    for (const game::Fingerpost::Arm& arm : post.arms) {
      if (arm.tier == WayTier::Highway)
        saw_highway = true;
      if (arm.tier == WayTier::ForestTrack)
        saw_track = true;
      if (arm.tier == WayTier::Trail)
        saw_trail = true;
      for (const game::Fingerpost::Board& b : arm.boards)
        if (b.place >= net.places.size ())
          saw_route_board = true;
    }
  MOPPE_CHECK (saw_highway && saw_track && saw_trail && saw_route_board);

  // Crossroads kiosk inherits its Swedish title and destination subtitle.
  game::PlaceGround pg;
  pg.ground = [] (plan_position_t) {
    return surface_elevation_point (60.0f * u::m);
  };
  pg.water = [] (plan_position_t) {
    return surface_elevation_point (40.0f * u::m);
  };
  pg.sea_level = surface_elevation_point (40.0f * u::m);
  pg.period = g.period;
  const game::ConvivialPlacesPlan cp =
    game::plan_convivial_places (g, pg, 99u, nullptr, nullptr, route_names);
  bool saw_labeled_kiosk = false;
  for (const game::ConvivialProp& prop : cp.props)
    if (prop.kind == game::ConvivialPropKind::Trailhead &&
        !prop.title.empty () && !prop.subtitle.empty ())
      saw_labeled_kiosk = true;
  MOPPE_CHECK (saw_labeled_kiosk);
}
