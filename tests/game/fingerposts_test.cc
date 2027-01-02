#include <moppe/game/directions.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/game/trip_planner.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>

using namespace moppe;
using terrain::Road;
using terrain::RoadPlace;

namespace {
  // A cart road west to east with the trailhead 300 m west of a junction
  // and the landing 400 m east of it, and a footpath, long abandoned,
  // leaving the junction north for a sanctuary, its smoothed line ending
  // 15 m short of the road it was planned from.
  terrain::RoadNetwork tee () {
    terrain::RoadNetwork network;
    network.places = {
      { RoadPlace::Kind::Trailhead,
        plan_position (200.0f, 500.0f),
        terrain::surface_elevation_point (10.0f * u::m) },
      { RoadPlace::Kind::Landing,
        plan_position (900.0f, 500.0f),
        terrain::surface_elevation_point (1.0f * u::m) },
      { RoadPlace::Kind::Sanctuary,
        plan_position (500.0f, 150.0f),
        terrain::surface_elevation_point (80.0f * u::m) },
    };
    Road road;
    for (float x = 200.0f; x <= 900.0f; x += 50.0f)
      road.points.push_back (plan_position (x, 500.0f));
    Road path;
    path.kind = Road::Kind::Footpath;
    path.abandoned = 120.0f * moppe::astronomy::Julian_year;
    for (int i = 0; i <= 10; ++i)
      path.points.push_back (plan_position (500.0f, 485.0f - 33.5f * i));
    network.roads = { road, path };
    return network;
  }
}

MOPPE_TEST (fingerposts_point_each_way_to_the_places_it_leads_to) {
  const auto posts = game::plan_fingerposts (
    tee (), plan_extent (1000.0f * u::m, 1000.0f * u::m));
  MOPPE_CHECK (posts.size () == 1);
  const game::Fingerpost& post = posts.front ();
  MOPPE_CHECK_NEAR (plan_value (post.junction).x (), 500.0f, 1.0f);
  MOPPE_CHECK_NEAR (plan_value (post.junction).z (), 500.0f, 1.0f);
  // Off the tread, in the widest gap: south of the road.
  MOPPE_CHECK (plan_value (post.at).z () > 505.0f);
  MOPPE_CHECK (post.arms.size () == 3);
  int found = 0;
  for (const game::Fingerpost::Arm& arm : post.arms) {
    MOPPE_CHECK (arm.boards.size () == 1);
    const auto& board = arm.boards.front ();
    if (board.place == 0) {
      MOPPE_CHECK (plan_value (arm.direction).x () < -0.99f);
      MOPPE_CHECK_NEAR (meters_value (board.distance), 300.0f, 1.0f);
      MOPPE_CHECK (!arm.abandoned && arm.kind == Road::Kind::Road);
    } else if (board.place == 1) {
      MOPPE_CHECK (plan_value (arm.direction).x () > 0.99f);
      MOPPE_CHECK_NEAR (meters_value (board.distance), 400.0f, 1.0f);
    } else {
      MOPPE_CHECK (plan_value (arm.direction).z () < -0.99f);
      MOPPE_CHECK_NEAR (meters_value (board.distance), 335.0f, 1.0f);
      MOPPE_CHECK (arm.abandoned && arm.kind == Road::Kind::Footpath);
    }
    found |= 1 << board.place;
  }
  MOPPE_CHECK (found == 7);
}

MOPPE_TEST (fingerposts_require_a_real_exit_on_surveyed_roads) {
  auto roads = tee ();
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  terrain::RouteGraph routes;
  routes.ways.resize (2);
  const auto posts = [&] {
    return game::plan_fingerposts (roads, period, &routes);
  };
  // The footpath stops fifteen metres short of the through road.
  MOPPE_CHECK (posts ().empty ());
  roads.roads[1].points.front () = roads.roads[0].points[6];
  MOPPE_CHECK (posts ().size () == 1);
  // Same plan position, but the road goes over the footpath.
  roads.roads[0].bridges.push_back ({ 5, 7 });
  MOPPE_CHECK (posts ().empty ());
  // An actual path off the abutment is still reachable.
  roads.roads[1].points.front () = roads.roads[0].points[5];
  MOPPE_CHECK (posts ().size () == 1);
}

MOPPE_TEST (fingerposts_join_across_both_seams_up_to_the_snap_distance) {
  auto roads = tee ();
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  const auto shift = plan_position (500.f, 500.f) - plan_position (0.f, 0.f);
  for (auto& p : roads.places)
    p.at += shift;
  for (auto& p : roads.roads[0].points)
    p += shift;
  // The footpath approaches from the opposite copy of the world.
  auto& trail = roads.roads[1].points;
  for (auto& p : trail)
    p -= shift;
  trail.front () = plan_position (0.f, -39.95f);
  const auto posts = game::plan_fingerposts (roads, period);
  MOPPE_CHECK (posts.size () == 1);
  MOPPE_CHECK (posts.front ().arms.size () == 3);
  MOPPE_CHECK_NEAR (plan_value (posts.front ().junction).x (), 0.f, .01f);
  MOPPE_CHECK_NEAR (plan_value (posts.front ().junction).z (), 0.f, .01f);
  trail.front () = plan_position (0.f, -40.f);
  MOPPE_CHECK (game::plan_fingerposts (roads, period).empty ());
}

MOPPE_TEST (place_names_are_the_seeds_own_and_say_what_the_place_is) {
  terrain::RoadNetwork network;
  for (int i = 0; i < 30; ++i)
    network.places.push_back ({ RoadPlace::Kind::LakeOutlet });
  network.places.push_back ({ RoadPlace::Kind::Landing });
  const auto names = game::name_places (network, 123);
  MOPPE_CHECK (names == game::name_places (network, 123));
  MOPPE_CHECK (names != game::name_places (network, 124));
  MOPPE_CHECK (std::set<std::string> (names.begin (), names.end ()).size () ==
               names.size ());
  const auto ends = [] (const std::string& name, std::string_view end) {
    return name.size () > end.size () && name.ends_with (end);
  };
  for (int i = 0; i < 30; ++i)
    MOPPE_CHECK (ends (names[i], "kvarn") || ends (names[i], "fors") ||
                 ends (names[i], "forsen") || ends (names[i], "os") ||
                 ends (names[i], "ström"));
  const std::string& landing = names.back ();
  MOPPE_CHECK (ends (landing, "vik") || ends (landing, "viken") ||
               ends (landing, "hamn") || ends (landing, "näs") ||
               ends (landing, "sund") || ends (landing, "udden"));
  // A place keeps its name when another kind's places change.
  network.places.push_back ({ RoadPlace::Kind::Sanctuary });
  MOPPE_CHECK (game::name_places (network, 123)[0] == names[0]);
}

MOPPE_TEST (signs_keep_their_picker_order_when_only_one_square_is_visible) {
  struct Display : test::TextRenderer {
    render::WorldTextPtr create_world_text (const render::TextList&) override {
      return std::make_shared<render::WorldText> ();
    }
    bool in_scene (position_t, meters_t) const override {
      return visible;
    }
    void draw_world_text (const render::WorldText&) override {
      ++text_draws;
    }
    bool visible = true;
    int text_draws = 0;
  } display;

  auto network = tee ();
  auto other = tee ();
  const auto east = [] (const plan_position_t& at) {
    return plan_position (x_of (at) + 12000.f * u::m, z_of (at));
  };
  for (auto& place : other.places) {
    place.at = east (place.at);
    network.places.push_back (place);
  }
  for (auto& road : other.roads) {
    for (auto& at : road.points)
      at = east (at);
    network.roads.push_back (road);
  }
  game::RoadSigns signs;
  signs.plan (network, plan_extent (25000.f * u::m, 25000.f * u::m));
  MOPPE_CHECK (signs.posts ().size () == 2);
  mov::TrunkField obstacles;
  obstacles.set_trunks ({}, plan_extent (25000.f * u::m, 25000.f * u::m));
  const auto post = signs.posts ().front ().at;
  const auto hit = [&] (meters_t height) {
    return obstacles.cast_mover (
             at_height (post, height) - as_move (displacement (Vec3 (1, 0, 0))),
             {},
             {},
             .04f * u::m,
             displacement (Vec3 (2, 0, 0))) < 1.f * proportion[one];
  };
  for (int level : { 1, 5 }) {
    signs.settle_shafts (
      obstacles,
      1,
      [level] (plan_position_t) {
        return terrain::surface_elevation_point (level * (1.f * u::m));
      },
      level);
    obstacles.focus (at_height (post, {}));
    MOPPE_CHECK (hit (1.1f * u::m) == (level == 1));
    MOPPE_CHECK (hit (5.1f * u::m) == (level == 5));
  }
  render::Font font (render::TrueTypeFont::load (
    std::string (MOPPE_TEST_SOURCE_DIR) + "/fonts/Geomini-SemiBold.ttf"));
  font.upload (display);
  const auto names = game::name_places (network, 123);
  game::FrameCamera camera;
  camera.frame_forward = unit_direction (Vec3 (1, 0, 0));
  camera.far_plane = 9000.f * u::m;
  auto local = 10.f * u::m;
  unsigned reads = 0;
  std::uint64_t revision = 0;
  const auto field = [&] (const plan_position_t& at) {
    ++reads;
    if (at == plan_position (20, 40))
      return terrain::surface_elevation_point (meters_t {});
    return terrain::surface_elevation_point (
      x_of (at) < camera.far_plane ? local : 20.f * u::m);
  };
  const auto draw = [&] {
    signs.settle (display, &font, names, field, revision);
    signs.draw (display, camera);
  };
  draw ();
  MOPPE_CHECK (reads == 2);
  MOPPE_CHECK (display.meshes_drawn == 1 && display.text_draws == 1);
  MOPPE_CHECK (display.baked_vertex_counts.size () == 2);
  MOPPE_CHECK (signs.timber ().size () == 2);
  signs.settle_shafts (
    obstacles,
    1,
    [local] (plan_position_t) {
      return terrain::surface_elevation_point (local);
    },
    revision);
  obstacles.focus (at_height (post, local));
  // A vertical throw away from the shaft hits the west board, but
  // another well beyond the tip is free.
  const auto overhead = [&] (meters_t west) {
    return obstacles.cast_mover (
             at_height (post, local) -
               as_move (displacement (Vec3 (meters_value (west), 0, 0))),
             {},
             {},
             .04f * u::m,
             displacement (Vec3 (0, 4, 0))) < 1.f * proportion[one];
  };
  MOPPE_CHECK (overhead (.5f * u::m));
  MOPPE_CHECK (!overhead (3.f * u::m));
  for (std::size_t i = 0; i != signs.posts ().size (); ++i) {
    MOPPE_CHECK (x_of (signs.timber ()[i].foot) == x_of (signs.posts ()[i].at));
    MOPPE_CHECK (!signs.timber ()[i].arms.empty ());
  }

  // Refining one square rebuilds only it, even out of view. The
  // shadow map has its own frustum and still receives both meshes.
  display.visible = false;
  draw ();
  MOPPE_CHECK (reads == 2);
  local += 1.f * u::m;
  ++revision;
  signs.settle (display, nullptr, names, field, revision);
  MOPPE_CHECK (reads == 2);
  draw ();
  MOPPE_CHECK (reads == 5);
  MOPPE_CHECK (display.baked_vertex_counts.size () == 3);
  MOPPE_CHECK (display.meshes_drawn == 1 && display.text_draws == 1);
  signs.cast_shadow (display);
  MOPPE_CHECK (display.meshes_drawn == 3);
  display.visible = true;
  camera.position = position (Vec3 (6000, 0, 0));
  draw ();
  MOPPE_CHECK (display.baked_vertex_counts.size () == 3);
  MOPPE_CHECK (display.meshes_drawn == 5 && display.text_draws == 3);
  MOPPE_CHECK (reads == 5);

  // A caller with no revision can still supply an arbitrary field.
  local += 1.f * u::m;
  signs.settle (display, &font, names, field);
  MOPPE_CHECK (display.baked_vertex_counts.size () == 4);
  draw ();
  const auto stable = reads;
  const std::array path { plan_position (20, 40), plan_position (21, 43) };
  signs.add_path (path.front (), 0, "Bastu", path);
  draw ();
  MOPPE_CHECK (reads == stable + 1);
  MOPPE_CHECK (signs.timber ().size () == 3);
  MOPPE_CHECK (!signs.timber ().back ().arms.empty ());
}

MOPPE_TEST (both_painted_faces_clear_the_actual_board_at_79_km) {
  test::TextRenderer display;
  render::Font font (render::TrueTypeFont::load (
    std::string (MOPPE_TEST_SOURCE_DIR) + "/fonts/Geomini-SemiBold.ttf"));
  font.upload (display);
  const std::array<std::string, 1> names { "Myrporten" };
  const auto ground = [] (plan_position_t) {
    return terrain::surface_elevation_point (622.f * u::m);
  };
  for (const plan_direction_t way :
       { plan_unit_direction (Vec2 (1, 0)),
         plan_unit_direction (Vec2 (0, 1)),
         plan_unit_direction (Vec2 (.6f, .8f)),
         plan_unit_direction (Vec2 (.8f, -.6f)),
         plan_unit_direction (Vec2 (-.6f, -.8f)) }) {
    game::Fingerpost post;
    post.at = plan_position (79312.25f * u::m, 73241.75f * u::m);
    auto& arm = post.arms.emplace_back ();
    arm.direction = way;
    arm.boards.emplace_back ().distance = 19000.f * u::m;
    const auto signs =
      game::make_fingerposts (display, font, { &post, 1 }, names, ground);
    const auto& vertices = signs.mesh.vertices ();
    const auto& letters = signs.lettering.quads ();
    MOPPE_CHECK (vertices.size () >= 18 && letters.size () > 4);
    // The first two fans are the arrow's front and back. Reconstruct
    // each glyph like the shader, taking out the large origin first.
    const position_t origin = signs.timber.front ().foot;
    for (const int first : { 0, 9 }) {
      const auto& v = vertices[first];
      const direction_t normal = unit_direction (Vec3 (v.nx, v.ny, v.nz));
      meters_t outer {};
      for (int i = first; i < first + 9; ++i) {
        const auto& p = vertices[i];
        const auto point = position (Vec3 (p.px, p.py, p.pz));
        outer = std::max (outer, meters_t (dot (point - origin, normal)));
      }
      std::size_t visible = 0;
      for (const auto& q : letters) {
        const position_t high =
          position (Vec3 (q.origin[0], q.origin[1], q.origin[2]));
        const displacement_t ink =
          quantity_cast<isq::displacement> (high - origin) +
          displacement (Vec3 (q.axis_x[3], 0, q.axis_y[3]));
        const meters_t depth (dot (ink, normal));
        if (depth <= meters_t {})
          continue;
        ++visible;
        MOPPE_CHECK_NEAR (meters_value (depth - outer), .002f, 2e-6f);
      }
      MOPPE_CHECK (2 * visible == letters.size ());
    }
  }
}

MOPPE_TEST (fingerpost_distance_rounds_cleanly_across_the_kilometre_boundary) {
  MOPPE_CHECK (game::fingerpost_distance (-15.0f * u::m) == "0 m");
  MOPPE_CHECK (game::fingerpost_distance (344.0f * u::m) == "340 m");
  MOPPE_CHECK (game::fingerpost_distance (994.0f * u::m) == "990 m");
  MOPPE_CHECK (game::fingerpost_distance (996.0f * u::m) == "1,0");
  MOPPE_CHECK (game::fingerpost_distance (1260.0f * u::m) == "1,3");
}

MOPPE_TEST (directions_retrace_the_painted_route_across_a_seam) {
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  auto roads = tee ();
  const std::vector<std::string> names { "Home", "Landing", "Peak", "Mill" };
  // The new branch meets the road between two vertices, and was
  // surveyed from the mill, so travel reverses it after the turn.
  roads.roads[0].tier = terrain::WayTier::Highway;
  auto& branch = roads.roads.emplace_back ();
  branch.tier = terrain::WayTier::ForestTrack;
  for (int i = 0; i <= 5; ++i)
    branch.points.push_back (plan_position (672.f, 750.f - i * 50.f));
  roads.places.push_back (
    { RoadPlace::Kind::LakeOutlet, plan_position (672.f, 736.f) });
  const auto shift = plan_position (425.f, 0.f) - plan_position (0, 0);
  for (auto& r : roads.roads)
    for (auto& p : r.points)
      p += shift;
  for (auto& p : roads.places)
    p.at += shift;
  const auto posts = game::plan_fingerposts (roads, period);
  const auto sign = std::ranges::find_if (posts, [] (const auto& post) {
    return length (post.junction - plan_position (925, 500)) < 1.f * u::m;
  });
  MOPPE_CHECK (sign != posts.end ());
  const auto book = game::read_post (*sign, roads, names, period, true);
  MOPPE_CHECK (book->riding);
  MOPPE_CHECK (book->ways.size () == 4);
  bool found = false;
  for (const auto& route : book->ways) {
    if (route->name == "Peak") {
      MOPPE_CHECK (route->trail && route->abandoned);
      MOPPE_CHECK (!game::RoadRide::from_post (route, period));
      continue;
    }
    MOPPE_CHECK (route->rideable ());
    if (route->name != "Mill")
      continue;
    found = true;
    MOPPE_CHECK (route->surface () == "Forest track");
    MOPPE_CHECK (route->compass () == "E");
    MOPPE_CHECK (route->length_label () == "410 m");
    MOPPE_CHECK (route->place == plan_position (97, 736));
    const auto& points = route->line.points;
    MOPPE_CHECK (points.front () == plan_position (925, 500));
    MOPPE_CHECK (points.back () == plan_position (1097, 736));
    MOPPE_CHECK (points.size () == route->sections.size () + 1);
    meters_t actual {};
    for (std::size_t i = 1; i < points.size (); ++i) {
      auto length_here = length (points[i] - points[i - 1]);
      MOPPE_CHECK (length_here > 1.f * u::m && length_here <= 50.1f * u::m);
      actual += length_here;
    }
    MOPPE_CHECK_NEAR (meters_value (actual), 408.f, .02f);
    auto ride = game::RoadRide::from_post (route, period);
    MOPPE_CHECK (ride && ride->lane > meters_t {});
    // The held directions carry all the geometry, even when the
    // vehicle is passing a side road or turning into the forest track.
    for (int d = 0; d < 412; d += 6) {
      auto here = d < 172 ? plan_position (925 + d, 500)
                          : plan_position (97, 500 + d - 172);
      const auto lead = ride->follow ({}, period, here, 6.f * u::m / u::s);
      MOPPE_CHECK (lead && lead->across < .02f * u::m);
      if (d > 180)
        MOPPE_CHECK (ride->lane == meters_t {});
      if (d == 408)
        MOPPE_CHECK (lead->end < .02f * u::m);
    }
  }
  MOPPE_CHECK (found);
}

MOPPE_TEST (directions_keep_old_trails_and_missing_links_on_the_map_only) {
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  auto roads = tee ();
  // A road whose first section is missing still gets a board.
  roads.roads[1].kind = Road::Kind::Road;
  roads.roads[1].abandoned = {};
  const std::vector<std::string> names { "Home", "Landing", "Peak", "Mill" };
  roads.places.push_back (
    { RoadPlace::Kind::LakeOutlet, plan_position (695.f, 500.f) });
  const auto posts = game::plan_fingerposts (roads, period);
  MOPPE_CHECK (posts.size () == 1);
  // From a second post on the main road, crossing the 15 m break
  // before the last leg is never a continuous ride.
  auto half = posts.front ();
  for (auto& arm : half.arms)
    for (auto& board : arm.boards)
      if (board.place == 2) {
        board.legs.insert (board.legs.begin (),
                           { 0,
                             plan_position (695, 500),
                             plan_position (500, 500),
                             7,
                             10,
                             true });
        board.distance = 996.f * u::m;
      }
  const auto book = game::read_post (half, roads, names, period, false);
  MOPPE_CHECK (!book->riding);
  const auto it = std::ranges::find_if (
    book->ways, [] (const auto& route) { return route->name == "Peak"; });
  MOPPE_CHECK (it != book->ways.end ());
  MOPPE_CHECK ((*it)->broken);
  MOPPE_CHECK ((*it)->length_label () == "1,0 km");
  MOPPE_CHECK (!game::RoadRide::from_post (*it, period));
}

MOPPE_TEST (map_rides_start_and_end_at_arbitrary_stations_on_a_dirt_road) {
  auto roads = tee ();
  roads.roads[0].tier = terrain::WayTier::ForestTrack;
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  game::PostGraph graph;
  (void)game::plan_fingerposts (roads, period, nullptr, &graph);
  const auto ride = [&] (float from, float to) {
    const auto plan = game::plan_drive (graph,
                                        roads,
                                        period,
                                        plan_position (from, 502.f),
                                        plan_position (to, 501.f),
                                        "Liden");
    MOPPE_CHECK (plan.route && plan.route->rideable ());
    const auto& route = *plan.route;
    MOPPE_CHECK (route.ride_label () == "Ride to Liden");
    MOPPE_CHECK (route.surface () == "Forest track");
    MOPPE_CHECK_NEAR (
      meters_value (route.distance), std::abs (to - from), .03f);
    const auto& line = route.line.points;
    MOPPE_CHECK_NEAR (plan_value (line.front ()).x (), from, .01f);
    MOPPE_CHECK_NEAR (plan_value (line.back ()).x (), to, .01f);
    MOPPE_CHECK (route.sections.size () + 1 == line.size ());
    MOPPE_CHECK (game::RoadRide::from_post (plan.route, period).has_value ());
  };
  ride (223, 782);
  ride (782, 223);
  ride (467, 421);
  ride (655, 684);
  const auto trail = game::plan_drive (graph,
                                       roads,
                                       period,
                                       plan_position (213, 501),
                                       plan_position (500, 411),
                                       "Kojan");
  MOPPE_CHECK (trail.route && trail.route->rideable ());
  MOPPE_CHECK_NEAR (meters_value (trail.route->walk), 89.f, .01f);
  MOPPE_CHECK (trail.route->ride_label () == "Ride near Kojan");
  MOPPE_CHECK (trail.route->last_stretch ().find ("on foot") !=
               std::string::npos);
}

MOPPE_TEST (a_map_route_finds_the_gravel_detour_around_a_shorter_footpath) {
  const auto period = plan_extent (2000.f * u::m, 2000.f * u::m);
  terrain::RoadNetwork roads;
  const auto a = plan_position (300, 100);
  const auto b = plan_position (800, 100);
  const auto way = [&] (std::initializer_list<plan_position_t> ps) -> Road& {
    auto& line = roads.roads.emplace_back ();
    line.tier = terrain::WayTier::CountryRoad;
    line.points = ps;
    return line;
  };
  way ({ plan_position (100, 100), a });
  way ({ a, b }).kind = Road::Kind::Footpath;
  way ({ a, plan_position (300, 300), plan_position (800, 300), b });
  way ({ b, plan_position (900, 100) });
  game::PostGraph graph;
  const auto start = plan_position (200, 101);
  const auto end = plan_position (850, 102);
  const auto plan = [&] {
    (void)game::plan_fingerposts (roads, period, nullptr, &graph);
    return game::plan_drive (graph, roads, period, start, end, "Ulvfors");
  };
  const auto route = plan ().route;
  MOPPE_CHECK (route && route->rideable ());
  MOPPE_CHECK_NEAR (meters_value (route->distance), 1050.f, .04f);
  MOPPE_CHECK (route->line.points.size () == 6);
  roads.roads[2].abandoned = 10.f * astronomy::Julian_year;
  MOPPE_CHECK (plan ().status == game::DrivePlan::disconnected);
  MOPPE_CHECK (!plan ().route);
  MOPPE_CHECK (
    game::plan_drive (graph, roads, period, start, start, "Here").status ==
    game::DrivePlan::already_here);
  MOPPE_CHECK (game::plan_drive (
                 graph, roads, period, plan_position (500, 700), end, "Far")
                 .status == game::DrivePlan::off_network);
}

MOPPE_TEST (a_map_ride_wraps_via_the_short_side_of_a_closed_road) {
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  terrain::RoadNetwork roads;
  auto& loop = roads.roads.emplace_back ();
  loop.loop = true;
  for (int i = 0; i <= 20; ++i)
    loop.points.push_back (plan_position (i * 50.f, 500.f));
  game::PostGraph graph;
  (void)game::plan_fingerposts (roads, period, nullptr, &graph);
  for (const int sign : { -1, 1 }) {
    const auto ride = game::plan_drive (graph,
                                        roads,
                                        period,
                                        plan_position (sign * 20.f, 500),
                                        plan_position (-sign * 32.f, 500),
                                        "Å");
    MOPPE_CHECK (ride.route && ride.route->rideable ());
    MOPPE_CHECK_NEAR (meters_value (ride.route->distance), 52.f, .015f);
    MOPPE_CHECK (ride.route->line.points.size () == 3);
    const auto d =
      ride.route->line.points.back () - ride.route->line.points.front ();
    MOPPE_CHECK_NEAR (meters_value (x_of (d)), -sign * 52.f, .015f);
  }
}

MOPPE_TEST (the_camp_fingerpost_and_map_offer_the_same_walk) {
  using namespace game;
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  const std::array path { plan_position (508, 30),
                          plan_position (522, 30),
                          plan_position (522, 61) };
  RoadSigns signs;
  signs.plan ({}, period);
  signs.add_path (plan_position (507, 32), 0, "Sauna", path);
  const std::array<std::string, 1> names { "Bastu" };
  const auto& post = signs.posts ().back ();
  const auto destination = plan_position (10, 61);
  const auto route = signs.path_to (destination, period);
  MOPPE_CHECK (route && route->walkable () && !route->rideable ());
  MOPPE_CHECK (route->distance == 45.f * u::m &&
               route->sections.back ().end == route->distance);
  MOPPE_CHECK (!signs.path_to (plan_position (40, 30), period));
  const auto menu = [&] (bool riding) {
    return Signpost { .post = 0,
                      .guide = read_post (post, {}, names, period, riding) };
  };
  Interaction play;
  play.show (menu (false));
  const auto first = play.current ();
  MOPPE_CHECK (first && first->options.front ().label == "Walk to Sauna");
  MOPPE_CHECK (play.answer (first, 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::walk &&
               play.outcome ()->route == route);
  play.show (menu (true));
  MOPPE_CHECK (play.current ()->options.front ().label == "Show on map");
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::pin &&
               play.outcome ()->route == route);

  TripPlanner trip;
  using Answer = TripPlanner::Answer;
  const auto update = [&] (Doing mode, plan_position_t from) {
    trip.update (signs.graph (),
                 {},
                 period,
                 from,
                 mode,
                 destination,
                 "Sauna",
                 false,
                 route);
    return trip.current ();
  };
  const auto foot = Doing::on_foot ();
  const auto camp = plan_position (1, 31);
  const auto seen = update (foot, camp);
  MOPPE_CHECK (seen->walk == route && !trip.reply (seen, Answer::ride));
  MOPPE_CHECK (!update (Doing::driving (Machine::bike), camp)->walk);
  MOPPE_CHECK (!trip.reply (seen, Answer::walk));
  MOPPE_CHECK (!update (foot, plan_position (300, 240))->walk);
  const auto beside = plan_position (11, 52);
  const auto entry = route->join_trail (beside, period);
  MOPPE_CHECK (entry && entry->next == 2 && entry->miss == 1.f * u::m &&
               entry->ahead == plan_position (10, 56));
  MOPPE_CHECK_NEAR (meters_value (entry->remaining), 9.1231f, .001f);
  const auto bend = route->join_trail (plan_position (5, 30), period);
  MOPPE_CHECK (bend && bend->remaining == 36.f * u::m);
  MOPPE_CHECK (update (foot, beside)->walk == route);
  MOPPE_CHECK (!update (foot, plan_position (20, 52))->walk);
  MOPPE_CHECK (trip.reply (update (foot, camp), Answer::walk));
  signs.plan ({}, period);
  MOPPE_CHECK (!signs.path_to (destination, period));
}

MOPPE_TEST (downhill_pin_rides_to_the_post_then_follows_the_club_trail) {
  using namespace game;
  const auto roads = tee ();
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  RoadSigns signs;
  signs.plan (roads, period);
  const std::array trail { plan_position (400, 500),
                           plan_position (400, 600),
                           plan_position (550, 600) };
  signs.add_path (trail.front (), 0, "Granbranten", trail, true);
  const auto path = signs.path_to (trail.back (), period);
  MOPPE_CHECK (path && path->walkable () && path->rideable ());
  TripPlanner trip;
  trip.update (signs.graph (),
               roads,
               period,
               plan_position (250, 500),
               Doing::driving (Machine::bike),
               trail.back (),
               path->name,
               true,
               path);
  const auto ride = trip.current ()->plan.route;
  MOPPE_CHECK (ride && ride->rideable () &&
               ride->line.points.back () == trail.back ());
  MOPPE_CHECK_NEAR (meters_value (ride->distance), 400.f, .01f);
  MOPPE_CHECK (ride->walk == meters_t {} && ride->junctions.size () == 1);
}

MOPPE_TEST (a_pin_keeps_its_name_but_the_ride_belongs_to_the_current_vehicle) {
  using namespace game;
  using Answer = TripPlanner::Answer;
  const auto roads = tee ();
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  PostGraph graph;
  (void)plan_fingerposts (roads, period, nullptr, &graph);
  const auto place = plan_position (860, 500);
  TripPlanner trip;
  const auto update =
    [&] (Doing seat, plan_position_t here, bool refresh = false) {
      trip.update (graph, roads, period, here, seat, place, "Gråstad", refresh);
      return trip.current ();
    };
  const auto garage = plan_position (249, 503);
  const auto foot = update (Doing::on_foot (), garage);
  MOPPE_CHECK (foot && foot->name == "Gråstad" && !foot->vehicle);
  MOPPE_CHECK (!trip.reply (foot, Answer::ride));
  const auto bike = update (Doing::driving (Machine::bike), garage);
  MOPPE_CHECK (bike && bike->plan.route && bike != foot);
  MOPPE_CHECK (!trip.reply (foot, Answer::remove));
  MOPPE_CHECK (bike->plan.route->ride_label () == "Ride to Gråstad");
  const auto jeep = Doing::driving (Machine::jeep);
  const auto car = update (jeep, garage);
  MOPPE_CHECK (car && car != bike && car->name == bike->name);
  MOPPE_CHECK (!trip.reply (bike, Answer::ride));
  const auto moved = plan_position (680, 501);
  MOPPE_CHECK (update (jeep, moved) == car);
  const auto next = update (jeep, moved, true);
  MOPPE_CHECK (next != car && next->plan.route);
  MOPPE_CHECK_NEAR (meters_value (next->plan.route->distance), 180.f, .01f);
  MOPPE_CHECK (!trip.reply (car, Answer::ride));
  MOPPE_CHECK (trip.reply (next, Answer::ride));
  MOPPE_CHECK (!trip.current () && !trip.reply (next, Answer::ride));
  const auto away = update (jeep, plan_position (420, 830));
  MOPPE_CHECK (away && !away->plan.route);
  MOPPE_CHECK (!trip.reply (away, Answer::ride));
  MOPPE_CHECK (trip.reply (away, Answer::remove));
  MOPPE_CHECK (!trip.current ());
  const auto returned = update (jeep, garage);
  MapSheet map;
  const auto look = [&] {
    trip.update (graph,
                 roads,
                 period,
                 garage,
                 jeep,
                 map.waypoint (),
                 map.waypoint_name ());
    return trip.current ();
  };
  map.set_waypoint (place); // A moving tracker.
  MOPPE_CHECK (!look ());
  MOPPE_CHECK (!trip.reply (returned, Answer::ride));
  map.set_waypoint (place, std::string {}); // A click on a road.
  const auto stop = look ();
  MOPPE_CHECK (stop && stop->name.empty () && stop->plan.route);
  MOPPE_CHECK (stop->plan.route->ride_label () == "Ride here");
  MOPPE_CHECK (trip.reply (stop, Answer::ride));
  map.set_route (stop->plan.route);
  MOPPE_CHECK (map.waypoint_name () && map.waypoint_name ()->empty ());
  map.clear_waypoint ();
  MOPPE_CHECK (!look ());
}

MOPPE_TEST (driveways_extend_an_atlas_ride_but_the_walk_ends_at_the_door) {
  using namespace game;
  const auto period = plan_extent (2000.f * u::m, 2000.f * u::m);
  const auto roads = tee ();
  RoadSigns signs;
  signs.plan (roads, period);
  // A farmhouse approach too long for a local merge, a bend before
  // the yard, and a short walk to the sauna from where the bike stops.
  const std::array home { plan_position (265, 500),
                          plan_position (265, 660),
                          plan_position (305, 660) };
  const auto door = plan_position (322, 660);
  const std::array path { at_height (home.back (), {}), at_height (door, {}) };
  signs.add_driveway (plan_position (262, 507), 0, "Home", home, path);
  const std::array garden { plan_position (735, 500),
                            plan_position (735, 489) };
  signs.add_driveway (plan_position (738, 493), 1, "Garden", garden);
  const auto& graph = signs.graph ();
  const auto walk = signs.path_to (door, period);
  MOPPE_CHECK (walk && walk->walkable () && !walk->rideable ());
  MOPPE_CHECK_NEAR (meters_value (walk->distance), 217.f, .01f);
  for (const bool returning : { false, true }) {
    const auto from = returning ? garden.back () : home.back ();
    const auto pin = returning ? door : garden.back ();
    const auto stop = returning ? home.back () : garden.back ();
    TripPlanner trip;
    trip.update (graph,
                 roads,
                 period,
                 from,
                 Doing::driving (Machine::bike),
                 pin,
                 returning ? "Home" : "Garden",
                 true,
                 signs.path_to (pin, period));
    const auto ride = trip.current ()->plan.route;
    MOPPE_CHECK (ride && ride->rideable () && !ride->walkable ());
    MOPPE_CHECK (ride->line.points.front () == from);
    MOPPE_CHECK (ride->line.points.back () == stop && ride->place == pin);
    MOPPE_CHECK_NEAR (meters_value (ride->walk), returning ? 17.f : 0.f, .01f);
    MOPPE_CHECK_NEAR (meters_value (ride->distance), 681.f, .01f);
    MOPPE_CHECK (ride->sections.front ().driveway &&
                 ride->sections.back ().driveway);
    MOPPE_CHECK (ride->sections.size () + 1 == ride->line.points.size ());
    MOPPE_CHECK (ride->junctions.size () >= 2);
    MOPPE_CHECK_NEAR (meters_value (ride->junctions.front ().distance),
                      returning ? 11.f : 200.f,
                      .01f);
    MOPPE_CHECK_NEAR (meters_value (ride->junctions.back ().distance),
                      returning ? 481.f : 670.f,
                      .01f);
    MOPPE_CHECK (RoadRide::from_post (ride, period).has_value ());
    MOPPE_CHECK (trip.reply (trip.current (), TripPlanner::Answer::ride));
  }
  const auto& board = signs.posts ()[signs.posts ().size () - 2];
  const auto guide = read_post (
    board, roads, {}, period, true, &graph, plan_position (250, 500));
  MOPPE_CHECK (guide->ways.size () == 1 && guide->ways.front ()->rideable ());
  MOPPE_CHECK (guide->ways.front ()->line.points.back () == home.back ());
  // An errand up the same drive should not go out to the road first.
  const auto partial =
    plan_drive (graph, roads, period, plan_position (266, 620), door, "Home");
  MOPPE_CHECK (partial.route && partial.route->rideable ());
  MOPPE_CHECK_NEAR (meters_value (partial.route->distance), 80.f, .01f);
  MOPPE_CHECK (partial.route->surface () == "Driveway");
  signs.plan (roads, period);
  MOPPE_CHECK (signs.graph ().driveways.empty ());
}

MOPPE_TEST (passing_an_oblique_driveway_stays_on_the_public_road) {
  using namespace game;
  const auto period = plan_extent (2000.f * u::m, 2000.f * u::m);
  const auto roads = tee ();
  RoadSigns signs;
  signs.plan (roads, period);
  const std::array drive { plan_position (600, 500), plan_position (680, 560) };
  signs.add_driveway (plan_position (600, 507), 0, "Home", drive);
  const auto pin = plan_position (750, 500);
  for (const auto from :
       { plan_position (608, 500), plan_position (606, 501) }) {
    const auto trip = plan_drive (signs.graph (), roads, period, from, pin, "");
    MOPPE_CHECK (trip.route && !trip.route->sections.front ().driveway);
    MOPPE_CHECK (x_of (trip.route->line.points.front ()) == x_of (from));
    MOPPE_CHECK (trip.route->junctions.empty ());
  }
}

MOPPE_TEST (a_private_drive_wraps_but_cannot_jump_to_a_different_road) {
  using namespace game;
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  auto roads = tee ();
  const std::array drive { plan_position (240, 500),
                           plan_position (190, 500),
                           plan_position (-10, 510),
                           plan_position (-70, 510) };
  // No road at the other end of the drive. The arrival remains in
  // the continuous image of its mouth, across the world seam.
  RoadSigns signs;
  signs.plan (roads, period);
  signs.add_driveway (plan_position (233, 497), 0, "Camp", drive);
  const auto from = plan_position (330, 500);
  const auto pin = plan_position (930, 510);
  const auto way =
    plan_drive (signs.graph (), roads, period, from, pin, "Camp");
  MOPPE_CHECK (way.route && way.route->line.points.back () == drive.back ());
  MOPPE_CHECK (way.route->distance < 401.f * u::m);
  // A second road could lie within the ordinary last-walk radius.
  // Never claim access to the private turn from that other road.
  const std::array far { plan_position (500, 350), plan_position (500, 150) };
  signs.add_driveway (plan_position (502, 345), 1, "Loft", far);
  const auto missing =
    plan_drive (signs.graph (), roads, period, from, far.back (), "Loft");
  MOPPE_CHECK (!missing.route && missing.status == DrivePlan::disconnected);
}
