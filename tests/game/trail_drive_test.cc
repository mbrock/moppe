#include <moppe/game/animals.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/machine_controls.hh>
#include <moppe/game/point/point_play.hh>
#include <moppe/game/pointing.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/local_route.hh>
#include <moppe/shared/walker.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <memory>

using namespace moppe;

namespace moppe::tests::ride {
  using namespace game;
  using namespace terrain;

  const auto period = plan_extent (256.f * u::m, 256.f * u::m);
  const auto east = unit_direction (Vec3 (1, 0, 0));
  const auto pace = 8.f * u::m / u::s;

  plan_position_t place (int x, int z = 64) {
    return plan_position (x * u::m, z * u::m);
  }

  Road lane (std::initializer_list<plan_position_t> line) {
    Road road;
    road.points.assign (line.begin (), line.end ());
    road.heights.resize (line.size (), surface_elevation_point (12.f * u::m));
    return road;
  }

  map::SurfaceGeometry practice_ground () {
    map::SurfaceGeometry surface (
      TerrainDomain (128, 128, spatial_extent_in_metres (Vec3 (256, 0, 256))));
    for (std::size_t z = 0; z < 128; ++z)
      for (std::size_t x = 0; x < 128; ++x)
        spatial::get<surface_elevation> (surface[TerrainIndex { x, z }]) =
          surface_elevation_point (10.f * u::m);
    map::rebuild_geometry (surface);
    return surface;
  }
}

MOPPE_TEST (a_click_follows_the_chosen_road_through_a_crossing) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  roads.roads = { {},
                  lane ({ place (30), place (48), place (65), place (100) }),
                  lane ({ place (65, 36), place (65, 95) }) };
  const RoadSurface surface (roads, period);
  const auto hold = [&] (plan_position_t target) {
    return RoadRide::along_road (
      roads, surface, period, place (44), east, target);
  };
  MOPPE_CHECK (hold (place (44)) && hold (place (78)));
  MOPPE_CHECK (!hold (place (35)) && !hold (place (65, 78)) &&
               !hold (place (75, 80)));
  auto ride = RoadRide::choose (
    roads, surface, period, place (37, 71), east, place (48, 65));
  MOPPE_CHECK (ride && ride->road == 1 && ride->forward);
  const auto hinted = ride->preview_lane (roads, period, place (37, 71));
  MOPPE_CHECK (hinted.count == 14);
  MOPPE_CHECK (hinted.at[0] == place (48));
  MOPPE_CHECK (hinted.at[hinted.count - 1] == place (100));
  MOPPE_CHECK (!ride->joined);
  MOPPE_CHECK (!ride->follow (roads, period, place (40, 72), pace));
  MOPPE_CHECK (!ride->joined);
  auto start = ride->follow (roads, period, place (44, 66), pace);
  MOPPE_CHECK (start && ride->joined);
  MOPPE_CHECK_NEAR (meters_value (start->across), 2.f, .01f);
  for (int x = 45; x <= 98; ++x) {
    const auto guide = ride->follow (roads, period, place (x, 65), pace);
    MOPPE_CHECK (guide.has_value ());
    MOPPE_CHECK (x_of (guide->aim) > x * u::m);
    MOPPE_CHECK_NEAR (meters_value (z_of (guide->aim)), 64.f, .02f);
    MOPPE_CHECK_NEAR (meters_value (guide->end), 100.f - x, .03f);
    MOPPE_CHECK (guide->guide.at[guide->guide.count - 1] == place (100));
    MOPPE_CHECK (guide->ahead (-1.f * u::m) == guide->guide.at[0]);
    MOPPE_CHECK (guide->ahead (60.f * u::m) == place (100));
    // Include the last, often shortened, interval.
    const auto near_end = guide->ahead (guide->end - .5f * u::m);
    MOPPE_CHECK_NEAR (meters_value (x_of (near_end)), 99.5f, .01f);
  }
  MOPPE_CHECK (!RoadRide::choose (
    roads, surface, period, place (45), east, place (45, 70)));
  MOPPE_CHECK (!surface.link (RoadSample {}));
}

MOPPE_TEST (a_sounded_leg_crosses_the_seam_and_slows_at_the_landing) {
  using namespace moppe::tests::ride;
  auto route =
    water_path (std::array { place (240), place (24) }, "Bay", period);
  MOPPE_CHECK (route && route->water && route->distance == 40.f * u::m);
  auto ride = RoadRide::from_post (route, period);
  MOPPE_CHECK (ride.has_value ());
  const auto lead = ride->follow ({}, period, place (14), pace);
  MOPPE_CHECK (lead && ride->readout ()->remaining == 10.f * u::m);
  InputFrame input {};
  MOPPE_CHECK (lead->helm (input, {}, pace));
  MOPPE_CHECK (input.following_path && input.drive < 0.f * control_signal[one]);
}

MOPPE_TEST (a_clicked_loop_crosses_the_world_seam_either_way) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  auto loop = lane ({ place (0),
                      place (8),
                      place (8),
                      place (80),
                      place (156),
                      place (240),
                      place (256) });
  loop.loop = true;
  roads.roads.push_back (loop);
  const RoadSurface surface (roads, period);
  auto next =
    RoadRide::choose (roads, surface, period, place (251), east, place (12));
  MOPPE_CHECK (next && next->forward);
  const auto across = next->preview_lane (roads, period, place (251));
  MOPPE_CHECK (across.count == RoadGuide::capacity);
  MOPPE_CHECK (x_of (across.at[0]) > 256.f * u::m);
  for (int x = 251; x < 272; ++x) {
    const auto guide =
      next->follow (roads, period, place (x % 256), pace, RidePace::brisk);
    MOPPE_CHECK (guide && guide->end > 60.f * u::m);
    MOPPE_CHECK (x_of (guide->aim) > ((x % 256) + 4.f) * u::m);
    MOPPE_CHECK (guide->cruise > 13.f * u::m / u::s);
    MOPPE_CHECK (z_of (guide->aim) > 65.f * u::m);
    const auto& lit = guide->guide;
    for (std::size_t i = 1; i < lit.count; ++i) {
      MOPPE_CHECK (z_of (lit.at[i]) > 65.f * u::m);
      MOPPE_CHECK_NEAR (
        meters_value (x_of (lit.at[i]) - x_of (lit.at[i - 1])), 4.f, .01f);
    }
  }
  auto back =
    RoadRide::choose (roads, surface, period, place (10), east, place (251));
  MOPPE_CHECK (back && !back->forward);
  for (int x = 266; x >= 247; --x) {
    const auto guide = back->follow (roads, period, place (x % 256), pace);
    MOPPE_CHECK (guide && guide->end > 60.f * u::m);
    MOPPE_CHECK (x_of (guide->aim) < ((x % 256) - 4.f) * u::m);
    MOPPE_CHECK (z_of (guide->aim) < 63.f * u::m);
    const auto& lit = guide->guide;
    MOPPE_CHECK (lit.count == RoadGuide::capacity);
    MOPPE_CHECK (x_of (lit.at[lit.count - 1]) < x_of (lit.at[0]) - 71.f * u::m);
    MOPPE_CHECK (z_of (lit.at[lit.count - 1]) < 63.f * u::m);
  }
}

MOPPE_TEST (take_the_bend_on_the_deck_but_leave_the_footpath_alone) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  auto path = lane ({ place (16), place (48) });
  path.kind = Road::Kind::Footpath;
  auto track = lane ({ place (72),
                       place (100),
                       place (108),
                       place (108, 80),
                       place (108, 150) });
  track.bridges.push_back ({ .first = 1, .last = 2 });
  roads.roads = { path, track };
  const RoadSurface surface (roads, period);
  MOPPE_CHECK (
    !RoadRide::choose (roads, surface, period, place (25), east, place (37)));
  const auto hit = surface.nearest (place (104));
  MOPPE_CHECK (hit.bridge && surface.link (hit)->first == 1);
  auto ride =
    RoadRide::choose (roads, surface, period, place (80), east, place (104));
  MOPPE_CHECK (ride.has_value ());
  speed_t previous {};
  for (auto mode : { RidePace::amble, RidePace::cruise, RidePace::brisk }) {
    auto run = *ride;
    const auto approach = run.follow (roads, period, place (80), pace, mode);
    const auto bend = run.follow (roads, period, place (92), pace, mode);
    const auto enter = run.follow (roads, period, place (104), pace, mode);
    MOPPE_CHECK (approach && bend && enter);
    MOPPE_CHECK (approach->cruise >= bend->cruise &&
                 bend->cruise > enter->cruise);
    MOPPE_CHECK (enter->cruise > previous && enter->cruise < 5.f * u::m / u::s);
    previous = enter->cruise;
    MOPPE_CHECK (z_of (enter->aim) > 65.f * u::m);
  }
}

MOPPE_TEST (the_lit_lane_keeps_a_posted_turn_and_finishes_on_the_track) {
  using namespace moppe::tests::ride;
  auto route = std::make_shared<PostedRoute> ();
  route->line = lane ({ place (30), place (62), place (62, 92) });
  route->sections = { { .tier = WayTier::Highway, .paved = true },
                      { .tier = WayTier::CountryRoad, .paved = false } };
  const auto ride = RoadRide::from_post (route, period);
  MOPPE_CHECK (ride.has_value ());
  const auto guide = ride->preview_lane ({}, period, place (30));
  MOPPE_CHECK (guide.count > 8);
  MOPPE_CHECK (z_of (guide.at[0]) > 65.f * u::m);
  MOPPE_CHECK (x_of (guide.at[7]) == 62.f * u::m);
  MOPPE_CHECK (z_of (guide.at[7]) > 64.f * u::m);
  MOPPE_CHECK (guide.at[guide.count - 1] == place (62, 92));
}

MOPPE_TEST (the_navigator_follows_a_finite_route_across_a_seam) {
  using namespace moppe::tests::ride;
  const auto world = plan_extent (1000.f * u::m, 1000.f * u::m);
  RoadNetwork roads;
  roads.roads = { lane ({ place (900, 400), place (1260, 400) }),
                  lane ({ place (60, 400), place (60, 760) }) };
  roads.places = { { .at = place (900, 400) }, { .at = place (60, 760) } };
  PostGraph graph;
  (void)plan_fingerposts (roads, world, nullptr, &graph);
  const auto ride_to = [&] (auto a, auto b) {
    const auto plan = plan_drive (graph, roads, world, a, b, "Backen");
    return RoadRide::from_post (plan.route, world);
  };
  auto ride = ride_to (place (920, 400), place (100, 640));
  MOPPE_CHECK (ride && ride->route->finishes_on_foot ());
  auto info = ride->readout ();
  MOPPE_CHECK (info && info->next);
  // Exclude the last 40 m walk. Steering looks 11 m ahead before joining.
  MOPPE_CHECK_NEAR (meters_value (info->remaining), 380.f, .02f);
  MOPPE_CHECK_NEAR (meters_value (info->next->distance), 140.f, .02f);
  MOPPE_CHECK (info->next->turn == RideReadout::Turn::right);
  MOPPE_CHECK (info->fork && info->fork->exit && info->fork->exit->place == 1);
  const auto fork = *info->fork;
  MOPPE_CHECK (!info->offer (fork.at, fork.distance, 139.f * u::m));
  MOPPE_CHECK (
    info->offer (fork.at, fork.distance, fork.distance).has_value ());
  for (int x = 920; x < 1060; x += 10) {
    MOPPE_CHECK (
      ride->follow (roads, world, place (x % 1000, 400), pace).has_value ());
    info = ride->readout ();
    MOPPE_CHECK (info && info->next);
    MOPPE_CHECK_NEAR (meters_value (info->remaining), 1300.f - x, .02f);
    MOPPE_CHECK_NEAR (meters_value (info->next->distance), 1060.f - x, .02f);
    MOPPE_CHECK_NEAR (meters_value (x_of (info->next->at)), 1060.f, .02f);
  }
  for (int z : { 400, 410, 420 })
    MOPPE_CHECK (ride->follow (roads, world, place (60, z), pace).has_value ());
  MOPPE_CHECK (!ride->readout ()->next);
  MOPPE_CHECK (!ride->readout ()->offer (fork.at, fork.distance, 140.f * u::m));
  ride->forward = false;
  info = ride->readout ();
  MOPPE_CHECK (info && info->next &&
               info->next->turn == RideReadout::Turn::left);
  MOPPE_CHECK_NEAR (meters_value (info->next->distance), 20.f, .02f);
  MOPPE_CHECK (info->fork && info->fork->exit && info->fork->exit->place == 0);
  MOPPE_CHECK_NEAR (meters_value (info->remaining), 160.f, .02f);

  // The graph can also build the return ride out of reversed survey legs.
  const auto back = ride_to (place (60, 640), place (920, 400));
  MOPPE_CHECK (back && back->readout () && back->readout ()->next);
  MOPPE_CHECK (back->readout ()->next->turn == RideReadout::Turn::left);
  MOPPE_CHECK_NEAR (
    meters_value (back->readout ()->next->distance), 240.f, .02f);
  MOPPE_CHECK (!RoadRide {}.readout ());
}

MOPPE_TEST (answer_the_second_fork_and_follow_the_other_board) {
  using namespace moppe::tests::ride;
  const auto world = plan_extent (2000.f * u::m, 2000.f * u::m);
  RoadNetwork roads;
  roads.roads = { lane ({ place (50), place (200), place (400), place (600) }),
                  lane ({ place (200), place (200, 220) }),
                  lane ({ place (400, 264), place (400) }) };
  roads.places = { { .at = place (600) }, { .at = place (400, 264) } };
  PostGraph graph;
  (void)plan_fingerposts (roads, world, nullptr, &graph);
  auto route =
    plan_drive (graph, roads, world, place (80), place (600), "Å").route;
  MOPPE_CHECK (route && route->junctions.size () == 2);
  PointPlay p;
  PlayDirector director;
  p.road = RoadRide::from_post (route, world);
  const auto follow = [&] (plan_position_t at) {
    MOPPE_CHECK (p.road->follow (roads, world, at, pace, p.pace).has_value ());
    return p.invitation (director, *p.road->readout ());
  };
  for (int x = 80; x < 400; x += 10) {
    const auto ask = follow (place (x));
    if (x == 130 || x == 200)
      MOPPE_CHECK (ask == Invitation::none);
    if (x == 140 || x == 350)
      MOPPE_CHECK (ask == Invitation::junction);
    if (x == 350) {
      const auto fork = *p.road->readout ()->fork;
      const auto arms = exits (graph, roads, fork);
      MOPPE_CHECK (arms.size () == 2);
      const auto other =
        arms.front () == *fork.exit ? arms.back () : arms.front ();
      MOPPE_CHECK (other.place == 1 && other.reverse);
      p.road->route = take_exit (graph,
                                 roads,
                                 world,
                                 *route,
                                 fork,
                                 other,
                                 roads.places[*other.place].at,
                                 "Vik");
      MOPPE_CHECK (p.road->route && p.road->route->name == "Vik");
    }
  }
  for (int z = 64; z <= 264; z += 10)
    MOPPE_CHECK (follow (place (400, z)) == Invitation::none);
  MOPPE_CHECK (p.road->readout ()->remaining < .01f * u::m);
}

MOPPE_TEST (pass_the_bench_stop_at_camp_and_resume_the_same_trip) {
  using namespace moppe::tests::ride;
  const auto world = plan_extent (3000.f * u::m, 3000.f * u::m);
  RoadNetwork roads;
  roads.roads = { lane ({ place (50), place (1300) }) };
  PostGraph graph;
  (void)plan_fingerposts (roads, world, nullptr, &graph);
  auto route =
    plan_drive (graph, roads, world, place (80), place (1200), "Å").route;
  PointPlay p;
  PlayDirector director;
  p.road = RoadRide::from_post (route, world);
  const RoutePlace bench { .kind = PlaceKind::ViewBench,
                           .at = place (250, 59) };
  const RoutePlace camp { .kind = PlaceKind::Campsite, .at = place (950, 99) };
  p.stops = { { route->turnoff (0, bench.at, world).value (), place (250, 57) },
              { route->turnoff (1, camp.at, world).value (),
                place (950, 71) } };
  MOPPE_CHECK (p.stops.front ().turnoff.right == -5.f * u::m);
  MOPPE_CHECK (p.stops.back ().turnoff.right == 35.f * u::m);
  MOPPE_CHECK (!route->turnoff (2, place (600, 100), world));
  int offers = 0;
  bool shown = false;
  for (int x = 80; x <= 1200; x += 10) {
    auto lane = p.road->follow (roads, world, place (x), pace, p.pace);
    MOPPE_CHECK (lane.has_value ());
    if (auto park = p.approach_stop (lane->end)) {
      MOPPE_CHECK (*park == place (950, 71) && x == 940);
      p.pause_trip ();
      MOPPE_CHECK (!p.road && p.paused->route == route);
      p.rejoin ();
      continue;
    }
    const bool ask =
      p.invitation (director, *p.road->readout ()) == Invitation::stop;
    if (ask && !shown && ++offers == 2)
      p.accept_stop ();
    shown = ask;
  }
  MOPPE_CHECK (offers == 2 && p.stops.empty () && !p.landing);
  MOPPE_CHECK (p.road->route == route &&
               p.road->readout ()->remaining < .01f * u::m);
}

MOPPE_TEST (a_fork_has_first_call_on_a_shared_turnoff) {
  using namespace moppe::tests::ride;
  PointPlay p;
  PlayDirector director;
  RideReadout read;
  read.fork = PostedRoute::Junction { .distance = 200.f * u::m,
                                      .exit = PostedRoute::Exit {} };
  p.stops.push_back ({ { 0, 0, {}, 200.f * u::m, {} }, {} });
  read.station = 100.f * u::m;
  MOPPE_CHECK (p.invitation (director, read) == Invitation::stop);
  read.station = 136.f * u::m;
  MOPPE_CHECK (p.invitation (director, read) == Invitation::junction);
  read.station = 200.f * u::m;
  MOPPE_CHECK (p.invitation (director, read) == Invitation::none);
  read.station = 136.f * u::m;
  p.finish = PointPlay::Finish {
    terrain::PlaceKind::Village, "Altorp", 210.f * u::m, 62.f * u::m, {}
  };
  MOPPE_CHECK (p.invitation (director, read) == Invitation::junction);
  read.station = 148.f * u::m;
  MOPPE_CHECK (p.invitation (director, read) == Invitation::arrival);
  p.cancel_route ();
  MOPPE_CHECK (!p.finish);
  MOPPE_CHECK (p.invitation (director, {}) == Invitation::none);
}

MOPPE_TEST (the_far_side_waits_for_the_turn_and_manual_control_withdraws_it) {
  using namespace moppe::tests::ride;
  PointPlay p;
  PlayDirector director;
  RideReadout read;
  read.fork = PostedRoute::Junction { .distance = 80.f * u::m,
                                      .exit = PostedRoute::Exit {} };
  p.stops.push_back ({ { 0, 0, {}, 98.f * u::m, {} }, {} });
  MOPPE_CHECK (p.invitation (director, read) == Invitation::none);
  read.fork.reset ();
  read.station = 81.f * u::m;
  MOPPE_CHECK (p.invitation (director, read) == Invitation::stop);
  if (director.guidance ({ .manual = true, .guiding = true }) ==
      Guidance::cancel)
    p.cancel_route ();
  MOPPE_CHECK (p.invitation (director, read) == Invitation::none);
}

MOPPE_TEST (only_a_choice_of_drivable_exits_counts_as_a_turn) {
  using namespace moppe::tests::ride;
  const auto world = plan_extent (1000.f * u::m, 1000.f * u::m);
  RoadNetwork roads;
  roads.roads = {
    lane ({ place (200, 100), place (200, 400), place (300, 400) }),
    lane ({ place (300, 400), place (500, 400), place (700, 400) }),
    lane ({ place (360, 480), place (500, 400) }),
    lane ({ place (200, 400), place (130, 500) })
  };
  roads.roads.back ().kind = Road::Kind::Footpath;
  PostGraph graph;
  (void)plan_fingerposts (roads, world, nullptr, &graph);
  const auto towards = [&] (plan_position_t to) {
    const auto plan =
      plan_drive (graph, roads, world, place (200, 150), to, "Byn");
    auto ride = RoadRide::from_post (plan.route, world);
    MOPPE_CHECK (ride && ride->readout ());
    return *ride->readout ();
  };
  // Pass the ninety-degree bend, the footpath and a change of road.
  // Take the sharp right fork, even though its road was surveyed backwards.
  const auto turn = towards (place (360, 480));
  MOPPE_CHECK (turn.next && turn.next->turn == RideReadout::Turn::right);
  MOPPE_CHECK_NEAR (meters_value (turn.next->distance), 550.f, .02f);
  const auto through = towards (place (700, 400));
  MOPPE_CHECK (!through.next && through.fork &&
               through.fork->turn == RideReadout::Turn::straight);
}

MOPPE_TEST (the_only_junction_on_a_closed_road_offers_both_directions) {
  using namespace moppe::tests::ride;
  const auto world = plan_extent (1000.f * u::m, 1000.f * u::m);
  RoadNetwork roads;
  auto loop = lane (
    { place (0, 500), place (300, 500), place (700, 500), place (1000, 500) });
  loop.loop = true;
  roads.roads = { loop, lane ({ place (0, 200), place (0, 500) }) };
  PostGraph graph;
  (void)plan_fingerposts (roads, world, nullptr, &graph);
  using Turn = RideReadout::Turn;
  for (int x : { -100, 100 }) {
    const auto plan =
      plan_drive (graph, roads, world, place (0, 350), place (x, 500), "Å");
    const auto ride = RoadRide::from_post (plan.route, world);
    MOPPE_CHECK (ride && ride->readout () && ride->readout ()->next);
    const auto next = *ride->readout ()->next;
    MOPPE_CHECK (next.turn == (x < 0 ? Turn::right : Turn::left));
    MOPPE_CHECK_NEAR (meters_value (next.distance), 150.f, .02f);
  }
}

MOPPE_TEST (a_map_tap_snaps_to_a_drivable_road_inside_its_radius) {
  using namespace moppe::tests::ride;
  const auto world = plan_extent (1000.f * u::m, 1000.f * u::m);
  RoadNetwork roads;
  roads.roads = { lane ({ place (850, 400), place (1150, 400) }),
                  lane ({ place (15, 400), place (15, 610) }) };
  roads.roads.back ().kind = Road::Kind::Footpath;
  PostGraph graph;
  (void)plan_fingerposts (roads, world, nullptr, &graph);
  const auto here = place (15, 405);
  const auto hit = snap_road (graph, roads, world, here, 5.f * u::m);
  MOPPE_CHECK (hit && *hit == place (15, 400));
  MOPPE_CHECK (!snap_road (graph, roads, world, here, 4.f * u::m));
  MOPPE_CHECK (!snap_road ({}, roads, world, here, 5.f * u::m));
}

MOPPE_TEST (a_held_road_click_only_changes_its_mind_on_a_real_drag) {
  using namespace game;
  RidePull pull;
  const auto p = 50.f * u::pt;
  pull.press (p, p);
  pull.update (p + 1.f * u::pt, p, true, 1.f * u::s);
  MOPPE_CHECK (!pull.dragging);
  pull.update (p + 9.f * u::pt, p, true, .01f * u::s);
  MOPPE_CHECK (pull.dragging);
  MOPPE_CHECK (pull.aim_x > p && pull.aim_x < p + 9.f * u::pt);
  pull.update (p + 9.f * u::pt, p, true, .4f * u::s);
  MOPPE_CHECK (pull.aim_x > p + 8.f * u::pt && pull.aim_y == p);
  MOPPE_CHECK (pull.plan_due (false));
  pull.update (p + 400.f * u::pt, p, false, .02f * u::s);
  MOPPE_CHECK (!pull.plan_due (false));
  pull.update (p + 400.f * u::pt, p, false, .04f * u::s);
  MOPPE_CHECK (pull.plan_due (true));
  MOPPE_CHECK (!pull.plan_due (true));
  pull.release ();
  MOPPE_CHECK (!pull.held && !pull.dragging);
  pull.press (p, p);
  pull.update (p, p, false, .09f * u::s);
  MOPPE_CHECK (!pull.dragging);
  pull.update (p, p, false, .13f * u::s);
  MOPPE_CHECK (pull.dragging);
}

MOPPE_TEST (only_a_double_tap_after_travel_locks_the_pull) {
  using namespace game;
  const auto x = 90.f * u::pt, y = 45.f * u::pt;
  PointPlay play;
  auto& pull = play.pull;
  pull.press (x, y);
  pull.update (x, y, false, .1f * u::s);
  pull.lift ({ .1f * u::s, x, y });
  MOPPE_CHECK (!pull.resume ({ .2f * u::s, x, y }, false));

  pull.press (x, y);
  pull.update (x, y, false, 1.f * u::s);
  pull.lift ({ 2.f * u::s, x, y });
  MOPPE_CHECK (pull.continuing ({ 2.1f * u::s, x, y }, false));
  MOPPE_CHECK (!pull.continuing ({ 2.5f * u::s, x, y }, false));
  MOPPE_CHECK (!pull.resume ({ 2.5f * u::s, x, y }, false));
  const auto near = x + 24.f * u::pt;
  MOPPE_CHECK (!pull.resume ({ 2.1f * u::s, near, y }, false));
  MOPPE_CHECK (pull.resume ({ 2.1f * u::s, near, y }, true));
  MOPPE_CHECK (!pull.locked);
  pull.lift ({ 2.15f * u::s, near, y });
  MOPPE_CHECK (pull.resume ({ 2.3f * u::s, x, y }, true));
  pull.lift ({ 2.35f * u::s, x, y });
  pull.update (y, x, false, 1.f * u::s);
  MOPPE_CHECK (pull.locked && pull.dragging && pull.held);
  MOPPE_CHECK (pull.aim_x == x && pull.aim_y == y);
  play.cancel_route ();
  MOPPE_CHECK (!pull.held && !pull.locked && !pull.dragging);
}

MOPPE_TEST (holding_the_pointer_reaches_a_run_at_every_size) {
  using namespace moppe::tests::ride;
  for (auto size :
       { AvatarSize::Tiny, AvatarSize::Normal, AvatarSize::Colossal }) {
    AvatarCustomization avatar { .size = size };
    const auto factor = avatar.scale ().numerical_value_in (one);
    const pointing_detail::Travel foot (Doing::on_foot (), avatar);
    RidePull pull;
    pull.press ({}, {});
    pull.update ({}, {}, false, .4f * u::s);
    InputFrame input;
    const auto reach =
      std::min (foot.ray_limit - 8.f * u::m * factor, foot.horizon);
    pull.walk (input, reach / factor, {}, false);
    MOPPE_CHECK (input.run);
    const pointing_detail::Travel bike (Doing::driving (Machine::bike), avatar);
    pull.course = plan_displacement (bike.horizon, meters_t {});
    constexpr auto cruise = RidePace::cruise;
    MOPPE_CHECK (pull.speed_for (cruise, {}, bike.size) ==
                 ride_style (cruise).drag);
    pull.course = plan_displacement (1.f * u::m * factor, meters_t {});
    MOPPE_CHECK (pull.speed_for (cruise, {}, bike.size) == speed_t {});
    RideAim pin { .range = 1.f * u::m * factor,
                  .stopping = true,
                  .size = bike.size };
    MOPPE_CHECK (pin.arrived ({}) && pin.stopping_speed () == speed_t {});
    pin.range *= 2;
    MOPPE_CHECK (!pin.arrived ({}) && pin.stopping_speed () > speed_t {});
    const pointing_detail::Travel bus (Doing::driving (Machine::school_bus),
                                       avatar);
    MOPPE_CHECK (bus.radius == 1.55f * u::m);
  }
}

MOPPE_TEST (holding_and_sweeping_the_pointer_can_run_then_walk) {
  game::RidePull pull;
  const auto stride =
    [&] (meters_t range, bool shift = false, bool fast = false) {
      game::InputFrame input { .run = shift };
      pull.walk (input, range, {}, fast);
      MOPPE_CHECK (input.drive == 1.f * control_signal[one]);
      return input.run;
    };
  pull.press ({}, {});
  pull.update ({}, {}, false, .22f * u::s);
  MOPPE_CHECK (!stride (12.f * u::m));
  MOPPE_CHECK (stride (2.f * u::m, true));
  pull.update ({}, {}, false, .15f * u::s);
  MOPPE_CHECK (stride (8.f * u::m));
  MOPPE_CHECK (stride (4.f * u::m));
  MOPPE_CHECK (!stride (2.f * u::m));
  MOPPE_CHECK (!stride (4.f * u::m));
  MOPPE_CHECK (stride (8.f * u::m));
  pull.release ();
  MOPPE_CHECK (!stride (8.f * u::m));
  MOPPE_CHECK (stride (8.f * u::m, true));
  MOPPE_CHECK (stride (8.f * u::m, false, true));
}

MOPPE_TEST (a_drag_behind_the_hiker_keeps_turning_the_same_way) {
  game::RidePull pull;
  pull.press ({}, {});
  pull.update ({}, {}, false, .4f * u::s);
  const auto dt = 1.f * u::s / 60.f;
  MOPPE_CHECK (pull.face (-3.13f * u::rad, dt) < radians_t {});
  MOPPE_CHECK (pull.face (3.13f * u::rad, dt) < radians_t {});
  MOPPE_CHECK (pull.face (1.3f * u::rad, dt) > radians_t {});
  game::InputFrame input;
  pull.walk (input, 6.f * u::m, .7f * u::rad, false);
  MOPPE_CHECK (input.drive > control_signal_t {});
  MOPPE_CHECK (input.drive < 1.f * control_signal[one]);
  pull.walk (input, 6.f * u::m, 2.f * u::rad, false);
  MOPPE_CHECK (input.drive == control_signal_t {});
}

MOPPE_TEST (an_anchor_brakes_without_throwing_the_machine_into_reverse) {
  using namespace game;
  RideSteering steering;
  const auto dt = 1.f * u::s / 120.f;
  InputFrame input;
  RideAim aim { .angle = .16f * u::rad,
                .range = 2.f * u::m,
                .cruise = 12.f * u::m / u::s,
                .stopping = true };
  MOPPE_CHECK (
    steering.drive (input, aim, 8.f * u::m / u::s, dt, Machine::bike));
  MOPPE_CHECK (input.drive < control_signal_t {} && input.following_path);
  MOPPE_CHECK (input_value (input.turn) > 0 && input_value (input.turn) < .1f);
  aim.range = .8f * u::m;
  input = {};
  MOPPE_CHECK (
    !steering.drive (input, aim, 1.f * u::m / u::s, dt, Machine::bike));
  MOPPE_CHECK (!input.following_path);
}

MOPPE_TEST (a_guided_rider_coasts_through_a_nudge_but_brakes_for_a_bend) {
  using namespace game;
  const auto dt = 1.f * u::s / 60;
  const auto speed = 12.f * u::m / u::s;
  for (auto machine : { Machine::bike, Machine::jeep }) {
    RideSteering steering;
    InputFrame input;
    RideAim aim { .angle = .22f * u::rad,
                  .range = 20.f * u::m,
                  .cruise = speed,
                  .guided = true };
    MOPPE_CHECK (steering.drive (input, aim, speed, dt, machine));
    MOPPE_CHECK (input.turn > control_signal_t {});
    MOPPE_CHECK (input.drive == control_signal_t {});
    aim.angle = .8f * u::rad;
    MOPPE_CHECK (steering.drive (input, aim, speed, dt, machine));
    MOPPE_CHECK (input.drive < control_signal_t {});
  }
}

MOPPE_TEST (a_rider_can_slow_and_turn_without_a_false_stall) {
  using namespace game;
  RouteProgress moving;
  constexpr auto dt = .25f * u::s;
  for (int i = 0; i < 24; ++i) {
    // At first the bike is still travelling away from the destination.
    const auto speed = std::max (3, 15 - i * 2) * u::m / u::s;
    const auto error =
      std::max (0.f, 3.1f - .22f * std::max (0, i - 7)) * u::rad;
    MOPPE_CHECK (!moving.stalled (10.f * u::m, dt, error, speed));
  }
  // Rocking against an obstacle cannot keep the command alive.
  for (int i = 0; i < 12; ++i) {
    const auto angle = (i % 2 ? 1.f : -1.f) * u::rad;
    MOPPE_CHECK (moving.stalled (9.f * u::m, dt, angle) == (i == 11));
  }
}

MOPPE_TEST (the_motocross_turns_back_and_stops_at_a_pin_on_its_tyres) {
  using namespace moppe::tests::ride;
  const auto surface = practice_ground ();
  constexpr auto step = 1.f * u::s / 60.f;
  for (const auto offset : { plan_displacement (3.f * u::m, -16.f * u::m),
                             plan_displacement (-3.f * u::m, meters_t {}) }) {
    mov::Vehicle bike (at_height (place (100), 10.f * u::m),
                       0 * u::deg,
                       surface,
                       1800 * u::N,
                       5.2f * u::kW,
                       175 * u::kg);
    const auto speed = [&] {
      return length (velocity_value (bike.velocity ())) * u::m / u::s;
    };
    for (int i = 0; i < 60; ++i)
      bike.update (step);
    bike.set_thrust (1.f * control_signal[one]);
    for (int i = 0; i < 240 && speed () < 11.f * u::m / u::s; ++i)
      bike.update (step);
    MOPPE_CHECK (speed () >= 11.f * u::m / u::s);
    const auto target = plan (bike.position ()) + offset;
    RideSteering bars;
    RouteProgress progress;
    bool stopped = false;
    for (int i = 0; i < 9 * 60; ++i) {
      InputFrame input;
      if (!stopped) {
        const auto aim = at_height (target, y_of (bike.position ()));
        const auto range = length (target - plan (bike.position ()));
        const auto angle =
          range < .05f * u::m
            ? radians_t {}
            : -yaw_between (bike.forward (),
                            direction_of (aim - bike.position ()));
        MOPPE_CHECK (!progress.stalled (range, step, angle, speed ()));
        const RideAim pin { .angle = angle,
                            .range = range,
                            .cruise = 7.4f * u::m / u::s,
                            .stopping = true };
        stopped = !bars.drive (input, pin, speed (), step, Machine::bike);
      }
      drive (bike,
             Machine::bike,
             { .turn = input.turn, .go = input.drive, .skid = stopped },
             false);
      bike.update (step);
      MOPPE_CHECK (direction_value (bike.up ())[1] > .7f);
    }
    MOPPE_CHECK (stopped);
    MOPPE_CHECK (length (target - plan (bike.position ())) < 1.6f * u::m);
    MOPPE_CHECK (speed () < .25f * u::m / u::s);
  }
}

static void check_highway_turn (direction_t heading, bool moving) {
  using namespace moppe::tests::ride;
  const auto surface = practice_ground ();
  RoadNetwork roads;
  auto& road =
    roads.roads.emplace_back (lane ({ place (102, 8), place (102, 240) }));
  road.tier = WayTier::Highway;
  const RoadSurface asphalt (roads, period);
  constexpr auto step = 1.f * u::s / 60.f;
  mov::Car jeep (surface, mov::jeep_rig);
  jeep.place (at_height (place (moving ? 100 : 102, 96), 10.f * u::m), heading);
  jeep.set_parked (false);
  for (int i = 0; i < 60; ++i)
    jeep.update (step, -20.f * u::m);
  const auto speed = [&] {
    return length (velocity_value (jeep.velocity ())) * u::m / u::s;
  };
  if (moving) {
    jeep.set_drive (1.f * control_signal[one]);
    for (int i = 0; i < 300 && speed () < 11.f * u::m / u::s; ++i)
      jeep.update (step, -20.f * u::m);
    MOPPE_CHECK (speed () >= 11.f * u::m / u::s);
  }
  auto ride = RoadRide::choose (roads,
                                asphalt,
                                period,
                                plan (jeep.position ()),
                                jeep.forward (),
                                place (102, 70));
  MOPPE_CHECK (ride && !ride->forward);
  RideSteering wheel;
  bool reversed = false, resumed = false;
  for (int i = 0; i < 9 * 60; ++i) {
    InputFrame input;
    const auto here = jeep.position ();
    const auto lead = ride->follow (roads, period, plan (here), speed ());
    MOPPE_CHECK (lead.has_value ());
    const auto move =
      ride->turn.advance (Machine::jeep, *lead, jeep.forward (), speed ());
    if (move) {
      MOPPE_CHECK (!resumed);
      if (move->reverse && !reversed) {
        MOPPE_CHECK (speed () < .2f * u::m / u::s);
        reversed = true;
      }
      move->drive (input, speed ());
    } else {
      if (!resumed)
        MOPPE_CHECK (reversed && speed () < .2f * u::m / u::s);
      resumed = true;
      const auto to = at_height (lead->aim, y_of (here)) - here;
      const RideAim aim { .angle =
                            -yaw_between (jeep.forward (), direction_of (to)),
                          .range = lead->end,
                          .cruise = lead->cruise,
                          .stopping = true,
                          .road = true };
      MOPPE_CHECK (wheel.drive (input, aim, speed (), step, Machine::jeep));
    }
    drive (jeep,
           { .turn = input.turn, .go = input.drive, .boost = input.boost });
    jeep.update (step, -20.f * u::m);
    const auto across = x_of (plan (jeep.position ())) - 102.f * u::m;
    for (const auto& b : machine_kind (Machine::jeep).bumpers) {
      const auto x =
        across + direction_value (jeep.forward ())[0] * z_of (b.centre);
      MOPPE_CHECK (abs (x) + b.radius < 4.2f * u::m);
    }
  }
  MOPPE_CHECK (resumed && speed () > 8.f * u::m / u::s);
  MOPPE_CHECK (direction_value (jeep.forward ())[2] < -.95f);
  MOPPE_CHECK (abs (x_of (plan (jeep.position ())) -
                    (102.f * u::m + ride->lane)) < .4f * u::m);
}

MOPPE_TEST (the_jeep_makes_a_three_point_turn_inside_the_highway) {
  check_highway_turn (unit_direction (Vec3 (0, 0, 1)), true);
}

MOPPE_TEST (a_parked_jeep_can_join_an_oblique_lane_either_way) {
  // The angle at the Tallstugan sign in seed 129. A plain forward arc
  // takes the car over the edge of the road before it can line up.
  for (const float side : { -1.f, 1.f }) {
    check_highway_turn (
      unit_direction (normalized (Vec3 (.744f * side, 0, .669f))), false);
    check_highway_turn (unit_direction (Vec3 (side, 0, 0)), false);
  }
}

MOPPE_TEST (a_car_checks_the_way_behind_before_reversing_to_a_pin) {
  using namespace moppe::tests::ride;
  ParkAtPin parking;
  RideAim pin {
    .angle = PI * u::rad, .range = 4.f * u::m, .cruise = pace, .stopping = true
  };
  const auto first = parking.advance (Machine::jeep, pin, pace);
  MOPPE_CHECK (first && !first->reverse && first->pace == speed_t {});
  InputFrame input;
  first->drive (input, pace);
  MOPPE_CHECK (input.boost == 1.f * proportion[one]);
  const auto reverse = parking.advance (Machine::jeep, pin, {});
  MOPPE_CHECK (reverse && reverse->reverse);
  const auto here = at_height (place (80), 12.f * u::m);
  const auto to = reverse->sweep (here, east, {});
  MOPPE_CHECK (x_of (to) < 80.f * u::m);
  const MachineBody car { .machine = Machine::jeep,
                          .position = at_height (place (75), 12.f * u::m) };
  MOPPE_CHECK (
    traffic_limit (std::span (&car, 1), Machine::jeep, here, to, {}) ==
    speed_t {});
  // Live drag, narrow bikes and machines with trailers keep manual reverse.
  pin.stopping = false;
  MOPPE_CHECK (!parking.advance (Machine::jeep, pin, {}));
  pin.stopping = true;
  MOPPE_CHECK (!parking.advance (Machine::bike, pin, {}));
  MOPPE_CHECK (!parking.advance (Machine::tractor, pin, {}));
}

MOPPE_TEST (a_jeep_facing_away_lines_up_before_joining_the_road) {
  using namespace moppe::tests::ride;
  ParkAtPin parking;
  RideAim entry { .angle = 2.67f * u::rad,
                  .range = 12.f * u::m,
                  .cruise = pace };
  MOPPE_CHECK (!parking.advance (Machine::jeep, entry, {}));
  MOPPE_CHECK (!parking.advance (Machine::jeep, entry, pace, true));
  MOPPE_CHECK (!parking.manoeuvring ());
  const auto backing = parking.advance (Machine::jeep, entry, {}, true);
  MOPPE_CHECK (backing && backing->reverse && parking.manoeuvring ());
  MOPPE_CHECK (backing->turn < control_signal_t {});
  entry.angle = .64f * u::rad;
  const auto stop =
    parking.advance (Machine::jeep, entry, 1.8f * u::m / u::s, true);
  MOPPE_CHECK (stop && stop->pace == speed_t {} && parking.manoeuvring ());
  MOPPE_CHECK (!parking.advance (Machine::jeep, entry, {}, true));
  MOPPE_CHECK (!parking.manoeuvring ());
}

MOPPE_TEST (a_sidehill_prefers_the_contour_then_the_fall_line) {
  using namespace moppe::tests::ride;
  const auto route = [&] (plan_position_t end, bool trail) {
    RoadNetwork roads;
    if (trail) {
      roads.roads = { lane ({ place (0, 3), place (40, 3) }) };
      roads.roads.front ().kind = Road::Kind::Footpath;
    }
    const auto hill = [trail] (plan_position_t p) {
      return at_height (p, trail ? meters_t {} : z_of (p) * .32f);
    };
    return LocalRoute::terrain_line (hill (place (0, 0)),
                                     hill (end),
                                     hill,
                                     RoadSurface (roads, period),
                                     [] (position_t, position_t b) {
                                       return z_of (b) < 23.f * u::m ||
                                              x_of (b) > 1.f * u::m;
                                     },
                                     {});
  };
  MOPPE_CHECK (route (place (40, 0), false).empty ());
  MOPPE_CHECK (route (place (0, 40), false).empty ());
  const auto across = route (place (24, 24), false);
  MOPPE_CHECK (across.size () == 2);
  const auto bend = plan (across.back ());
  MOPPE_CHECK (abs (z_of (bend)) < .1f * u::m);
  const auto trail = route (place (40, 0), true);
  MOPPE_CHECK (trail.size () == 3 && z_of (trail.back ()) == 3.f * u::m);
}

MOPPE_TEST (a_giant_keeps_walking_a_clear_bend_while_the_hold_replans) {
  using namespace moppe::tests::ride;
  PointPlay play;
  play.pull.dragging = true;
  const pointing_detail::Travel travel (
    play.mode, AvatarCustomization { .size = AvatarSize::Colossal });
  const auto surface = [] (plan_position_t p) {
    return at_height (p, meters_t {});
  };
  const auto start = surface (place (0, 0));
  const auto bend = surface (place (32, 9));
  const auto pin = surface (place (50, 0));
  play.path = { bend };
  const auto replan = [&] (position_t to, bool held) {
    travel.detour (play, start, to, to, .24f * u::m, held);
    MOPPE_CHECK (play.search.pending ());
  };
  replan (pin, true);
  MOPPE_CHECK (play.path.size () == 1 && play.path.back () == bend);
  // The moving pin is beyond a wall. A hold can approach it without
  // waiting for an impossible route. Release still needs the actual pin.
  const auto finish = [&] (meters_t wall) {
    for (int i = 0; i < 150; ++i)
      if (auto result = play.search.advance (
            surface, [&] (position_t, position_t to, meters_t radius) {
              return x_of (to) + radius < wall;
            }))
        return *result;
    return LocalRoute::Path {};
  };
  const auto approach = finish (38.f * u::m);
  MOPPE_CHECK (!approach.empty () && x_of (approach.front ()) > 20.f * u::m);
  replan (pin, false);
  MOPPE_CHECK (!play.path.empty ());
  const auto released = finish (60.f * u::m);
  MOPPE_CHECK (!released.empty () && released.front () == pin);
  replan (surface (place (-50, 0)), true);
  MOPPE_CHECK (play.path.empty ());
}

MOPPE_TEST (detours_share_work_between_ticks_and_every_chord_is_clear) {
  using namespace game;
  using moppe::tests::ride::place;
  LocalRoute search;
  const auto surface = [] (plan_position_t p) {
    return at_height (p, meters_t {});
  };
  const auto origin = surface (place (0, 0));
  const auto end = surface (place (30, 0));
  const auto clear = [] (position_t a, position_t b, meters_t radius) {
    // One big rock in the middle of the direct line.
    const auto obstacle = plan (a) - place (15, 0);
    const auto ray = plan (b) - plan (a);
    if (length (ray) < .001f * u::m)
      return false;
    const auto t = std::clamp (-dot (plan_value (obstacle), plan_value (ray)) /
                                 dot (plan_value (ray), plan_value (ray)),
                               0.f,
                               1.f);
    return length (obstacle + ray * t) > 3.f * u::m + radius;
  };
  const auto radius = .94f * u::m;
  // A held course can take an open bend immediately, even though the
  // blocked chord costs less on this level ground.
  const terrain::RoadNetwork roads;
  const auto bend = LocalRoute::terrain_line (
    origin,
    end,
    surface,
    terrain::RoadSurface (roads, moppe::tests::ride::period),
    [&] (position_t a, position_t b) { return clear (a, b, radius); },
    {},
    true);
  MOPPE_CHECK (bend.size () == 2 && bend.front () == end);
  MOPPE_CHECK (clear (origin, bend.back (), radius));
  MOPPE_CHECK (clear (bend.back (), end, radius));
  search.begin (origin, end, radius, .24f * u::m);
  int ticks = 0;
  LocalRoute::Path path;
  while (search.pending () && ++ticks < 150) {
    int probes = 0;
    auto answer =
      search.advance (surface, [&] (position_t a, position_t b, meters_t r) {
        ++probes;
        return clear (a, b, r);
      });
    MOPPE_CHECK (probes <= 16 * 9);
    if (answer)
      path = std::move (*answer);
  }
  MOPPE_CHECK (ticks > 1 && ticks < 150);
  MOPPE_CHECK (path.size () > 1 && path.size () < 10);
  auto from = origin;
  for (auto it = path.rbegin (); it != path.rend (); ++it) {
    MOPPE_CHECK (clear (from, *it, radius));
    from = *it;
  }
  MOPPE_CHECK (length (plan (from) - plan (end)) < .25f * u::m);

  // The same rock on a longer trip. Follow each checked leg before
  // refreshing the local grid, never shortcutting to the distant pin.
  const auto far = surface (place (143, 5));
  from = origin;
  for (int leg = 0; leg < 4 && length (plan (far) - plan (from)) > .25f * u::m;
       ++leg) {
    search.begin (from, far, radius, .24f * u::m);
    while (search.pending ())
      if (auto route = search.advance (surface, clear)) {
        MOPPE_CHECK (!route->empty ());
        for (auto it = route->rbegin (); it != route->rend (); ++it) {
          MOPPE_CHECK (clear (from, *it, radius));
          from = *it;
        }
      }
  }
  MOPPE_CHECK (length (plan (from) - plan (far)) < .25f * u::m);

  // Interrupted work cannot publish an obsolete route after a new click.
  search.begin (origin, end, radius, .24f * u::m);
  MOPPE_CHECK (!search.advance (surface, clear));
  search.cancel ();
  MOPPE_CHECK (!search.pending ());
  search.begin (origin, end, radius, .24f * u::m);
  auto none = search.advance (surface, [] (auto, auto, auto) { return false; });
  MOPPE_CHECK (none && none->empty () && !search.pending ());
}

MOPPE_TEST (ride_along_the_verge_to_a_break_in_the_guardrail_across_a_seam) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  Road line { .kind = Road::Kind::Road, .traffic = 10 };
  line.tier = WayTier::Highway;
  for (int i = 212; i <= 308; i += 4) {
    line.points.push_back (place (i));
    line.heights.push_back (surface_elevation_point (20.f * u::m));
  }
  roads.roads.push_back (line);
  RoadSurface surface (roads, period);
  surface.place_guardrails (roads, [] (plan_position_t p) {
    return surface_elevation_point ((x_of (p) < 270.f * u::m ? 10.f : 20.f) *
                                    u::m);
  });
  const auto here = place (1, 72);
  constexpr auto radius = .94f * u::m;
  RideBarriers walls;
  walls.gather (surface, period, here);
  MOPPE_CHECK (!walls.clear (here, place (5), radius));
  MOPPE_CHECK (walls.clear (here, place (24, 72), radius));
  auto ride = RoadRide::choose (roads, surface, period, here, east, place (5));
  MOPPE_CHECK (ride && ride->forward);
  const auto gate = ride->approach (roads, period, here, walls, radius);
  MOPPE_CHECK (x_of (gate) > 17.f * u::m && x_of (gate) < 32.f * u::m);
  MOPPE_CHECK (
    walls.clear (plan_position (x_of (gate), z_of (here)), gate, radius));
  MOPPE_CHECK (
    !ride->follow (roads, period, here, pace, RidePace::cruise, walls));
  MOPPE_CHECK (ride->follow (roads, period, gate, pace, RidePace::cruise, walls)
                 .has_value ());
}

MOPPE_TEST (a_bridge_can_be_joined_at_the_ramp_but_not_through_its_parapet) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  auto road = lane ({ place (30), place (45), place (56), place (75) });
  road.bridges.push_back ({ .first = 1, .last = 2 });
  roads.roads.push_back (road);
  const RoadSurface surface (roads, period);
  RideBarriers walls;
  walls.gather (surface, period, place (52));
  constexpr auto bike = .94f * u::m;
  MOPPE_CHECK (walls.clear (place (35), place (65), bike));
  MOPPE_CHECK (!walls.clear (place (52, 70), place (52), bike));
  MOPPE_CHECK (!walls.clear (place (52), place (52, 60), bike));
  MOPPE_CHECK (walls.clear (place (52, 67), place (52), bike));
  MOPPE_CHECK (walls.clear (place (42, 70), place (42), bike));
  auto ride =
    RoadRide::choose (roads, surface, period, place (52, 68), east, place (55));
  MOPPE_CHECK (ride.has_value ());
  MOPPE_CHECK (!ride->follow (
    roads, period, place (52, 68), pace, RidePace::cruise, walls));
  MOPPE_CHECK (!ride->joined);
}

MOPPE_TEST (the_next_opening_can_be_beyond_the_local_search_grid) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  auto& road = roads.roads.emplace_back ();
  road.tier = WayTier::Highway;
  for (int i = 218; i <= 426; i += 4) {
    road.points.push_back (place (i));
    road.heights.push_back (surface_elevation_point (20.f * u::m));
  }
  RoadSurface surface (roads, period);
  surface.place_guardrails (roads, [] (plan_position_t p) {
    return surface_elevation_point ((x_of (p) < 370.f * u::m ? 10.f : 20.f) *
                                    u::m);
  });

  auto here = place (233, 72);
  auto ride =
    RoadRide::choose (roads, surface, period, here, east, place (245));
  MOPPE_CHECK (ride && ride->forward);
  constexpr auto radius = .94f * u::m;
  RideBarriers walls;
  int legs = 0;
  while (++legs < 8) {
    walls.gather (surface, period, here);
    const auto to = ride->approach (roads, period, here, walls, radius);
    MOPPE_CHECK (x_of (to) > x_of (here));
    MOPPE_CHECK (length (to - here) < 64.f * u::m);
    if (!ride->beside) {
      MOPPE_CHECK (x_of (to) > 370.f * u::m);
      MOPPE_CHECK (
        ride->follow (roads, period, to, pace, RidePace::cruise, walls)
          .has_value ());
      break;
    }
    MOPPE_CHECK (!ride->joined && walls.clear (here, to, radius));
    here = to - plan_displacement (7.f * u::m, meters_t {});
  }
  MOPPE_CHECK (legs > 3 && ride->joined && !ride->beside);
}

MOPPE_TEST (rider_waits_for_a_crossing_bus_then_resumes_on_the_same_line) {
  using namespace game;
  const auto period = plan_extent (800.f * u::m, 800.f * u::m);
  const auto here = position (Vec3 (10.f, 20.f, 800.f));
  const auto aim = plan_position (10.f, 820.f);
  BusPose bus { .position = position (Vec3 (13, 20, 4)),
                .forward = unit_direction (Vec3 (1, 0, 0)) };
  const auto limit = [&] (speed_t speed = {}) {
    const auto body = bus_body (bus, here, period);
    return traffic_limit (
      std::span (&body, 1), Machine::bike, here, aim, speed);
  };
  MOPPE_CHECK (limit () == speed_t {});
  bus.position = position (Vec3 (19, 20, 4));
  MOPPE_CHECK (!limit ());
  bus.position = position (Vec3 (0, 20, 10));
  MOPPE_CHECK (!limit ());
  bus.speed = 6.f * u::m / u::s;
  const auto crossing = limit (7.f * u::m / u::s);
  MOPPE_CHECK (crossing && *crossing < 7.f * u::m / u::s);
  bus.position = position (Vec3 (10, 29, 10));
  MOPPE_CHECK (!limit (7.f * u::m / u::s));
  bus.position = position (Vec3 (10, 20, -8));
  MOPPE_CHECK (!limit ());
  bus.position = position (Vec3 (10, 20, 8));
  bus.forward = unit_direction (Vec3 (0, 0, 1));
  bus.speed = 3.f * u::m / u::s;
  MOPPE_CHECK (limit (5.f * u::m / u::s) == bus.speed);
}

MOPPE_TEST (a_cow_pivots_along_the_bank_before_the_rider_resumes) {
  using namespace game;
  const auto here = position (Vec3 (100, 20, 17));
  const auto aim = plan_position (100, 32);
  const Presence rider { .position = here, .machine = true };
  const AnimalGround bank {
    .ground =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (20.f * u::m);
      },
    .dry = [] (plan_position_t p) { return z_of (p) <= 20.f * u::m; },
    .pasture = [] (plan_position_t) { return Pasture {}; },
  };
  // The cow faces the water. Its chosen escape runs along the bank,
  // but no forward step is safe until it has turned through 90 degrees.
  Animals herd;
  herd.rebuild (
    { .herds = { Herd {} },
      .animals = { Animal { .species = Species::cow,
                            .position = position (Vec3 (100, 20, 20)),
                            .doing = Animal::Doing::fleeing,
                            .left = 8.f * u::s,
                            .goal = plan_position (110, 20),
                            .threat = here,
                            .fright = 1.f * proportion[one] } } });
  const auto limit = [&] {
    return traffic_limit (
      {}, Machine::bike, here, aim, {}, {}, { herd.animals (), {} });
  };
  MOPPE_CHECK (limit () == speed_t {});
  constexpr auto dt = 1.f * u::s / 120.f;
  for (int step = 0; step < 3 * 120; ++step) {
    const auto at = plan (herd.animals ().front ().position);
    herd.step (bank, std::span (&rider, 1), here, 30.f * u::m, dt);
    const auto next = plan (herd.animals ().front ().position);
    MOPPE_CHECK (bank.dry (next));
    MOPPE_CHECK (length (next - at) <=
                 traits (Species::cow).run * dt + .001f * u::m);
    if (step < 60)
      MOPPE_CHECK (limit () == speed_t {});
  }
  MOPPE_CHECK (!limit ());
}

MOPPE_TEST (a_deer_crossing_the_seam_holds_the_rider_until_the_lane_clears) {
  using namespace game;
  const auto period = plan_extent (800.f * u::m, 800.f * u::m);
  const auto here = position (Vec3 (800, 20, 20));
  const auto aim = plan_position (820, 20);
  Animal deer { .species = Species::roe_deer,
                .position = position (Vec3 (10, 20, 14)),
                .speed = 5.f * u::m / u::s };
  const auto limit = [&] (speed_t speed) {
    return traffic_limit ({},
                          Machine::bike,
                          here,
                          aim,
                          speed,
                          {},
                          { std::span (&deer, 1), period });
  };
  // The rider is heading east. The deer is six metres off the track
  // but will reach it in 1.2 s, just as the bike covers the ten metres.
  const auto pace = 8.f * u::m / u::s;
  const auto crossing = limit (pace);
  MOPPE_CHECK (crossing && *crossing < pace);
  RideSteering rider;
  const auto drive = [&] (speed_t speed) {
    InputFrame input;
    const RideAim route { .range = 20.f * u::m,
                          .cruise = limit (speed).value_or (pace),
                          .road = true };
    MOPPE_CHECK (
      rider.drive (input, route, speed, 1.f * u::s / 120.f, Machine::bike));
    MOPPE_CHECK (input.following_path);
    return input.drive;
  };
  MOPPE_CHECK (drive (pace) < control_signal_t {});
  deer.position = position (Vec3 (10, 20, 26));
  MOPPE_CHECK (!limit (pace));
  deer.speed = {};
  deer.position = position (Vec3 (3, 20, 20));
  MOPPE_CHECK (limit ({}) == speed_t {});
  for (int i = 0; i < 360; ++i)
    MOPPE_CHECK (drive ({}) == control_signal_t {});
  deer.position = position (Vec3 (3, 20, 27));
  MOPPE_CHECK (drive ({}) > control_signal_t {});
  deer.position = position (Vec3 (3, 20, 20));
  deer.indoors = true;
  MOPPE_CHECK (!limit ({}));
  deer.indoors = false;
  deer.position = position (Vec3 (3, 12, 20));
  MOPPE_CHECK (!limit ({}));
  deer.position = position (Vec3 (797, 20, 20));
  MOPPE_CHECK (!limit ({}));
}

MOPPE_TEST (road_rider_rebuilds_a_short_gap_instead_of_racing_a_peer) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  roads.roads = { lane ({ place (0), place (100), place (200) }) };
  RoadRide ride { .half_width = 3.f * u::m, .lane = 1.65f * u::m };
  const MachineBody self { .machine = Machine::jeep,
                           .position = position (Vec3 (10, 10, 65.65f)),
                           .forward = east };
  auto peer = self;
  peer.position = position (Vec3 (21, 10, 65.65f));
  peer.velocity = velocity (Vec3 (12, 0, 0));
  const auto speed = 13.f * u::m / u::s;
  auto lead = ride.follow (roads, period, plan (self.position), speed);
  const std::span traffic (&peer, 1);
  ride.overtake (*lead, roads, period, self, speed, traffic);
  MOPPE_CHECK (ride.pass == RoadRide::Pass::home);
  const auto limit = traffic_limit (traffic,
                                    self.machine,
                                    self.position,
                                    lead->aim,
                                    speed,
                                    TrafficLane { ride, roads, period });
  MOPPE_CHECK (limit && *limit < 12.f * u::m / u::s);
}

MOPPE_TEST (school_bus_waits_then_clears_a_slow_bus_before_returning) {
  using namespace moppe::tests::ride;
  const auto surface = practice_ground ();
  RoadNetwork roads;
  roads.roads = { lane ({ place (0), place (120), place (240) }) };
  RoadRide ride { .half_width = 3.f * u::m, .lane = 1.65f * u::m };
  mov::Car car (surface, mov::fire_truck_rig);
  car.place (position (Vec3 (10, 10, 65.65f)), east);
  car.set_parked (false);
  RideSteering wheel;
  constexpr auto dt = 1.f * u::s / 60.f;
  bool passed = false;
  for (int i = 0; i < 22 * 60; ++i) {
    const auto here = car.position ();
    const auto speed = length (velocity_value (car.velocity ())) * u::m / u::s;
    auto lead = ride.follow (roads, period, plan (here), speed);
    MOPPE_CHECK (lead.has_value ());
    const MachineBody self { .machine = Machine::school_bus,
                             .position = here,
                             .forward = car.forward () };
    const auto leader =
      bus_body ({ .position = position (Vec3 (43 + i / 15.f, 10, 65.65f)),
                  .forward = east,
                  .speed = 4.f * u::m / u::s },
                here,
                period);
    const MachineBody cars[] { leader,
                               { .machine = Machine::jeep,
                                 .position =
                                   position (Vec3 (125 - i / 5.f, 10, 62.35f)),
                                 .forward = -east,
                                 .velocity = velocity (Vec3 (-12, 0, 0)) } };
    ride.overtake (*lead, roads, period, self, speed, cars);
    const auto limit = traffic_limit (cars,
                                      self.machine,
                                      here,
                                      lead->aim,
                                      speed,
                                      TrafficLane { ride, roads, period });
    const auto to = at_height (lead->aim, y_of (here)) - here;
    RideAim aim { .angle = -yaw_between (car.forward (), direction_of (to)),
                  .range = lead->end,
                  .cruise =
                    std::min (lead->cruise, limit.value_or (lead->cruise)),
                  .road = true };
    InputFrame input;
    MOPPE_CHECK (wheel.drive (input, aim, speed, dt, self.machine));
    drive (car, { .turn = input.turn, .go = input.drive });
    car.update (dt, -20.f * u::m);
    const auto gap = x_of (leader.position) - x_of (here);
    if (x_of (cars[1].position) > x_of (here))
      MOPPE_CHECK (lead->lateral > 1.f * u::m && gap > 11.f * u::m);
    if (abs (gap) < 9.f * u::m) {
      MOPPE_CHECK (lead->lateral < -1.f * u::m);
      MOPPE_CHECK (z_of (lead->ahead (12.f * u::m)) < 63.f * u::m);
      passed = true;
    }
    if (ride.pass == RoadRide::Pass::returning)
      MOPPE_CHECK (z_of (lead->ahead (20.f * u::m)) > 65.f * u::m);
  }
  MOPPE_CHECK_NEAR (meters_value (z_of (car.position ())), 65.65f, .35f);
  MOPPE_CHECK (passed && ride.pass == RoadRide::Pass::home);
}

MOPPE_TEST (a_steering_correction_does_not_put_the_next_lane_in_our_way) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  roads.roads = { lane ({ place (0), place (80) }) };
  RoadRide ride { .half_width = 3.f * u::m, .lane = 1.65f * u::m };
  const auto here = position (Vec3 (0, 12, 65.9f));
  BusPose bus { .position = position (Vec3 (12, 12, 63.1f)),
                .forward = -east,
                .speed = BusLine::cruise };
  const auto limit = [&] {
    const auto body = bus_body (bus, here, period);
    return traffic_limit (std::span (&body, 1),
                          Machine::jeep,
                          here,
                          plan_position (7, 65.65f),
                          pace,
                          TrafficLane { ride, roads, period });
  };
  MOPPE_CHECK (!limit ());
  bus.speed = {};
  MOPPE_CHECK (!limit ());
  bus.position = position (Vec3 (9, 12, 64.9f));
  bus.forward = east;
  MOPPE_CHECK (limit () == speed_t {});
}

MOPPE_TEST (matching_a_leader_only_on_the_riders_own_line) {
  using namespace game;
  const auto here = position (Vec3 (25, 0, 20));
  const auto aim = plan_position (25, 40);
  MachineBody other { .machine = Machine::jeep,
                      .position = position (Vec3 (25, 0, 25)),
                      .velocity = velocity (Vec3 (0, 0, 4)) };
  const auto limit = [&] {
    return traffic_limit (
      std::span (&other, 1), Machine::jeep, here, aim, 8.f * u::m / u::s);
  };
  MOPPE_CHECK (limit () == 4.f * u::m / u::s);
  other.position = position (Vec3 (21.5f, 0, 25));
  MOPPE_CHECK (!limit ());
  other.position = position (Vec3 (25, 0, 100));
  MOPPE_CHECK (!limit ());
}

MOPPE_TEST (the_parapet_opens_only_at_a_level_junction) {
  using namespace moppe::tests::ride;
  for (const bool overpass : { false, true }) {
    RoadNetwork roads;
    auto wide = lane ({ place (30), place (90) });
    wide.tier = WayTier::CountryRoad;
    wide.bridges = { { .first = 0, .last = 1 } };
    auto branch = lane ({ place (60, 35), place (60, 64) });
    branch.tier = WayTier::ForestTrack;
    branch.bridges = wide.bridges;
    if (overpass)
      branch.heights.assign (2, surface_elevation_point (16.f * u::m));
    roads.roads = { wide, branch };
    const RoadSurface surface (roads, period);
    MOPPE_CHECK (!surface.shared_deck (1, 0));
    const auto rails = surface.parapets (0, 0);
    MOPPE_CHECK (rails.size () == (overpass ? 2 : 3));
    RideBarriers walls;
    walls.gather (surface, period, place (60));
    constexpr auto radius = .94f * u::m;
    // Both arms are open at the level meeting. The rail opposite
    // the junction and the stretches further along remain solid.
    MOPPE_CHECK (walls.clear (place (60, 45), place (60), radius) != overpass);
    MOPPE_CHECK (walls.clear (place (40), place (80), radius) != overpass);
    MOPPE_CHECK (!walls.clear (place (60), place (60, 75), radius));
    MOPPE_CHECK (!walls.clear (place (48), place (48, 55), radius));
    MOPPE_CHECK (!walls.clear (place (72), place (72, 55), radius));
  }
}

MOPPE_TEST (one_track_on_an_island_between_two_bridges_shares_both) {
  using namespace moppe::tests::ride;
  RoadNetwork roads;
  auto wide = lane (
    { place (5), place (20), place (43), place (57), place (80), place (95) });
  wide.tier = WayTier::Highway;
  wide.bridges = { { .first = 1, .last = 2 }, { .first = 3, .last = 4 } };
  auto track = lane ({ place (24, 65), place (50, 65), place (76, 65) });
  track.tier = WayTier::ForestTrack;
  track.bridges = { { .first = 0, .last = 2 } };
  roads.roads = { track, wide };
  const RoadSurface surface (roads, period);
  MOPPE_CHECK (surface.shared_deck (0, 0));
  MOPPE_CHECK (surface.nearest (place (50)).paved);
  MOPPE_CHECK (surface.nearest (place (40)).bridge);
  MOPPE_CHECK (surface.nearest (place (60)).bridge);
  RideBarriers walls;
  walls.gather (surface, period, place (50));
  MOPPE_CHECK (walls.clear (place (18, 66), place (82, 66), .94f * u::m));
}

MOPPE_TEST (tapping_the_road_by_your_wheels_stops_before_getting_off) {
  using namespace moppe::tests::ride;
  const auto near = 3.f * u::m;
  const auto far = 9.f * u::m;
  MOPPE_CHECK (ride_tap (false, true, near, pace) == RideTap::stop);
  MOPPE_CHECK (ride_tap (false, true, far, pace) == RideTap::go);
  MOPPE_CHECK (ride_tap (false, false, near, pace) == RideTap::stop);
  MOPPE_CHECK (ride_tap (true, false, far, pace) == RideTap::stop);
  // A driver waiting for a bus can still call off their route.
  MOPPE_CHECK (ride_tap (true, true, {}, {}) == RideTap::stop);
  MOPPE_CHECK (ride_tap (true, false, {}, {}) == RideTap::get_off);
  MOPPE_CHECK (ride_tap (false, false, near, {}) == RideTap::go);
}

MOPPE_TEST (pulling_over_reserves_room_for_the_whole_machine) {
  using namespace moppe::tests::ride;
  const auto road = RoadRide { .half_width = 4.f * u::m, .lane = 1.6f * u::m };
  const auto lane = RoadLead { .centre = place (20),
                               .aim = place (30),
                               .way = plan_unit_direction (Vec2 (1, 0)),
                               .lateral = road.lane };
  RideStop stop { .initial = pace };
  for (const auto m : { Machine::bike, Machine::jeep, Machine::tractor }) {
    const auto margin = RideStop::clearance (m);
    const auto aim = stop.aim (road, lane, margin, false);
    const auto to_edge = z_of (aim - lane.aim) + road.lane;
    MOPPE_CHECK (to_edge > road.lane);
    MOPPE_CHECK (to_edge + margin <= road.half_width + .001f * u::m);
    MOPPE_CHECK (length (stop.aim (road, lane, margin, true) - lane.aim) ==
                 meters_t {});
    auto west = lane;
    west.aim = place (10);
    MOPPE_CHECK (z_of (stop.aim (road, west, margin, false)) < z_of (west.aim));
    auto other = lane;
    other.lateral = -1.f * u::m;
    MOPPE_CHECK (z_of (stop.aim (road, other, margin, false)) <
                 z_of (lane.aim) - road.lane);
  }
  stop.can_shift = false;
  MOPPE_CHECK (
    length (stop.aim (road, lane, RideStop::clearance (Machine::bike), false) -
            lane.aim) == meters_t {});
}

MOPPE_TEST (a_stop_feathers_both_brakes_and_never_asks_for_reverse) {
  using namespace moppe::tests::ride;
  RideStop stop { .initial = pace };
  auto dt = .1f * u::s;
  InputFrame input;
  MOPPE_CHECK (stop.slow (input, pace, dt, false));
  const auto first = input.drive;
  MOPPE_CHECK (first < control_signal_t {} && input.following_path);
  MOPPE_CHECK (stop.slow (input, pace, dt, false));
  MOPPE_CHECK (input.drive < first);
  MOPPE_CHECK (stop.slow (input, pace, dt, true));
  MOPPE_CHECK (input.drive == -1.f * control_signal[one]);
  for (const auto speed : { -2.f, 0.f, 1.f, 1.6f }) {
    input = {};
    MOPPE_CHECK (!stop.slow (input, speed * u::m / u::s, dt, false));
    MOPPE_CHECK (input.drive == control_signal_t {});
  }
}

MOPPE_TEST (the_same_bend_has_one_speed_limit_across_the_last_guide_interval) {
  using namespace moppe::tests::ride;
  for (const bool reverse : { false, true }) {
    RoadNetwork roads;
    auto turn =
      lane ({ place (20), place (70), place (92, 80), place (140, 106) });
    if (reverse)
      std::reverse (turn.points.begin (), turn.points.end ());
    roads.roads.push_back (turn);
    const RoadSurface surface (roads, period);
    auto ride =
      RoadRide::choose (roads, surface, period, place (50), east, place (66));
    MOPPE_CHECK (ride && ride->forward != reverse);
    auto entry = ride->follow (roads, period, place (66), pace);
    MOPPE_CHECK (entry && entry->cruise < pace);
    for (int x = 67; x < 70; ++x) {
      auto lead = ride->follow (roads, period, place (x), pace);
      MOPPE_CHECK (lead.has_value ());
      MOPPE_CHECK_NEAR (
        speed_value (lead->cruise), speed_value (entry->cruise), .001f);
    }
  }
}

MOPPE_TEST (the_driver_coasts_between_bend_samples_but_brakes_for_a_hazard) {
  using namespace game;
  for (const int hz : { 30, 60, 120 }) {
    const auto dt = 1.f * u::s / float (hz);
    RideSteering steering;
    RideAim aim { .range = 72.f * u::m,
                  .cruise = 9.9f * u::m / u::s,
                  .stopping = true,
                  .road = true };
    const auto speed = 10.f * u::m / u::s;
    InputFrame input;
    // The survey temporarily splits a turn across two chords. No burst
    // of power on the optimistic sample and no brake flash on the next.
    for (int i = 0; i < 2 * hz; ++i) {
      aim.cruise = (i % (hz / 3) < hz / 6 ? 9.9f : 11.f) * u::m / u::s;
      MOPPE_CHECK (steering.drive (input, aim, speed, dt, Machine::caddy));
      MOPPE_CHECK (input.drive >= control_signal_t {});
      MOPPE_CHECK (input.drive < .14f * control_signal[one]);
    }
    aim.range = 16.3f * u::m;
    MOPPE_CHECK (steering.drive (input, aim, speed, dt, Machine::caddy));
    MOPPE_CHECK (input.drive < control_signal_t {});
    aim.stopping = false;
    aim.cruise = speed_t {};
    MOPPE_CHECK (steering.drive (input, aim, speed, dt, Machine::caddy));
    MOPPE_CHECK (input.drive == -1.f * control_signal[one]);
    aim.cruise = 11.f * u::m / u::s;
    aim.road = false;
    MOPPE_CHECK (steering.drive (input, aim, speed, dt, Machine::caddy));
    MOPPE_CHECK (input.drive > .5f * control_signal[one]);
  }
}

MOPPE_TEST (the_atlas_can_send_a_rider_back_across_a_narrow_bridge) {
  using namespace moppe::tests::ride;
  const auto surface = practice_ground ();
  constexpr auto dt = 1.f * u::s / 60.f;
  for (const auto start : { 0.f, 5.f, 14.f }) {
    mov::Vehicle bike (at_height (place (100), 10.f * u::m),
                       0 * u::deg,
                       surface,
                       1800 * u::N,
                       5.2f * u::kW,
                       175 * u::kg);
    const auto speed = [&] {
      return length (velocity_value (bike.velocity ())) * u::m / u::s;
    };
    for (int i = 0; i < 60; ++i)
      bike.update (dt);
    bike.set_thrust (1.f * control_signal[one]);
    for (int i = 0; i < 480 && speed () < start * u::m / u::s; ++i)
      bike.update (dt);
    MOPPE_CHECK (speed () >= start * u::m / u::s);
    const auto here = plan (bike.position ());
    auto post = std::make_shared<PostedRoute> ();
    post->line = lane ({ here, here + plan_displacement ({}, -60.f * u::m) });
    post->sections = { { .tier = WayTier::ForestTrack, .end = 60.f * u::m } };
    auto road = RoadRide::from_post (post, period);
    MOPPE_CHECK (road.has_value ());
    RideSteering bars;
    RouteProgress progress;
    bool passed = false;
    for (int i = 0; i < 12 * 60; ++i) {
      const auto at = plan (bike.position ());
      const auto lead = road->follow ({}, period, at, speed ());
      MOPPE_CHECK (lead && !road->off_course (*lead));
      const auto goal = at_height (lead->aim, y_of (bike.position ()));
      const auto angle =
        -yaw_between (bike.forward (), direction_of (goal - bike.position ()));
      const RideAim aim { .angle = angle,
                          .range = lead->end,
                          .cruise = lead->cruise,
                          .stopping = true,
                          .road = true };
      InputFrame input;
      MOPPE_CHECK (!progress.road_stalled (dt, angle, speed ()));
      MOPPE_CHECK (bars.drive (input, aim, speed (), dt, Machine::bike));
      drive (bike,
             Machine::bike,
             { .turn = input.turn, .go = input.drive, .skid = input.run },
             false);
      bike.update (dt);
      // Include both axles, even when the frame is across the deck.
      const auto reach =
        abs (x_of (at - here)) +
        std::abs (direction_value (bike.forward ())[0]) * .74f * u::m;
      MOPPE_CHECK (reach < 1.8f * u::m);
      MOPPE_CHECK (direction_value (bike.up ())[1] > .7f);
      if (z_of (at - here) < -5.f * u::m) {
        passed = true;
        break;
      }
    }
    MOPPE_CHECK (passed);
    RoadLead off;
    off.lateral = off.across = 13.f * u::m;
    MOPPE_CHECK (road->off_course (off));
  }
}

MOPPE_TEST (the_rider_never_asks_for_reverse_to_recover_a_rollback) {
  using namespace moppe::tests::ride;
  RideSteering rider;
  InputFrame input;
  const RideAim aim { .angle = 1.3f * u::rad,
                      .range = 15.f * u::m,
                      .cruise = pace,
                      .rolling_back = true };
  MOPPE_CHECK (rider.drive (input, aim, pace, .02f * u::s, Machine::bike));
  MOPPE_CHECK (input.drive > control_signal_t {});
}

MOPPE_TEST (the_cargo_bike_can_paddle_round_but_not_rock_forever) {
  using namespace moppe::tests::ride;
  RouteProgress progress;
  for (int i = 0; i < 80; ++i) {
    const auto angle = (3.14f - .035f * i) * u::rad;
    MOPPE_CHECK (!progress.road_stalled (.1f * u::s, angle, {}));
  }
  bool blocked = false;
  for (int i = 0; i < 40; ++i)
    blocked =
      progress.road_stalled (.1f * u::s, (i % 2 ? .38f : -.4f) * u::rad, {});
  MOPPE_CHECK (blocked);
}

MOPPE_TEST (a_rider_goes_round_a_bank_the_walker_can_scramble_over) {
  using namespace moppe::tests::ride;
  const test::RoadFixture ridge (
    [] (float x, float z) {
      const auto run = std::max (std::abs (x - 32.f), std::abs (z - 32.f));
      return (10.f + .68f * std::max (0.f, 6.f - run)) * u::m;
    },
    64.f * u::m,
    128,
    meters_t {},
    14.f * u::m);
  const auto ground = ridge.ground ();
  const auto sample = [&] (plan_position_t p) { return ground.on_ground (p); };
  const auto a = sample (place (20, 32));
  const auto b = sample (place (44, 32));
  const auto check = [&] (position_t from, position_t to, meters_t radius) {
    return pointing_detail::clear (
      ground, from, to, radius, riding_grade (Machine::bike));
  };
  constexpr auto width = .94f * u::m;
  MOPPE_CHECK (pointing_detail::clear (ground, a, b, .43f * u::m));
  MOPPE_CHECK (!check (a, b, width));
  LocalRoute search;
  search.begin (a, b, width, .24f * u::m);
  std::optional<LocalRoute::Path> answer;
  for (int i = 0; i < 160 && !answer; ++i)
    answer = search.advance (sample, check);
  MOPPE_CHECK (answer && answer->size () > 1);
  auto previous = a;
  while (!answer->empty ()) {
    MOPPE_CHECK (check (previous, answer->back (), width));
    previous = answer->back ();
    answer->pop_back ();
  }
  MOPPE_CHECK (length (plan (b) - plan (previous)) < .25f * u::m);
}

MOPPE_TEST (local_routes_fit_under_shelters_and_detour_around_posts) {
  using namespace moppe::tests::ride;
  test::RoadFixture yard ([] (float, float) { return 10.f * u::m; },
                          64.f * u::m,
                          128,
                          meters_t {},
                          14.f * u::m);
  const auto ground = yard.ground ();
  yard.trunks.set_trunks ({}, ground.period ());
  const mov::SolidBox boxes[] = {
    { .center = position (Vec3 (32, 11.5f, 32)),
      .half_extents = spatial_extent_in_metres (Vec3 (.12f, 1.5f, .12f)) },
    { .center = position (Vec3 (32, 13, 45)),
      .half_extents = spatial_extent_in_metres (Vec3 (1, .1f, 2)) },
  };
  yard.trunks.append_boxes (boxes);
  const auto sample = [&] (plan_position_t p) { return ground.on_ground (p); };
  yard.trunks.focus (sample (place (32, 32)));
  for (auto size :
       { AvatarSize::Tiny, AvatarSize::Normal, AvatarSize::Colossal }) {
    AvatarCustomization avatar { .size = size };
    const pointing_detail::Travel foot (Doing::on_foot (), avatar);
    const auto clear = [&] (position_t from, position_t to, meters_t radius) {
      return pointing_detail::clear (
        ground, from, to, radius, .77f * grade[one], foot.size);
    };
    const auto half = size == AvatarSize::Tiny ? 2 : 10;
    const auto start = sample (place (32 - half, 32));
    const auto end = sample (place (32 + half, 32));
    MOPPE_CHECK (!clear (start, end, foot.radius));
    MOPPE_CHECK (clear (sample (place (22, 45)),
                        sample (place (42, 45)),
                        foot.radius) == (size != AvatarSize::Colossal));
    const auto offset = plan_displacement (meters_t {}, .3f * u::m);
    MOPPE_CHECK (clear (sample (plan (start) + offset),
                        sample (plan (end) + offset),
                        foot.radius) == (size == AvatarSize::Tiny));
    LocalRoute route;
    route.begin (start, end, foot.radius, .03f * u::m, foot.spacing);
    std::optional<LocalRoute::Path> path;
    for (int i = 0; i < 160 && !path; ++i)
      path = route.advance (sample, clear);
    MOPPE_CHECK (path && path->size () > 1);
    auto previous = start;
    for (auto it = path->rbegin (); it != path->rend (); ++it) {
      MOPPE_CHECK (clear (previous, *it, foot.radius));
      previous = *it;
    }
    MOPPE_CHECK (length (plan (end) - plan (previous)) <= .03f * u::m);
  }
}

MOPPE_TEST (a_tender_leaving_the_garage_clears_the_slab_but_not_its_walls) {
  using namespace moppe::tests::ride;
  test::RoadFixture yard ([] (float, float) { return 10.f * u::m; },
                          64.f * u::m,
                          128,
                          meters_t {},
                          14.f * u::m);
  const auto ground = yard.ground ();
  yard.trunks.set_trunks ({}, ground.period ());
  const mov::SolidBox boxes[] = {
    { .center = position (Vec3 (32, 9.91f, 27)),
      .half_extents = spatial_extent_in_metres (Vec3 (3.8f, .15f, 6)),
      .walkable_floor = true },
    { .center = position (Vec3 (35.7f, 12, 27)),
      .half_extents = spatial_extent_in_metres (Vec3 (.1f, 2, 6)) },
  };
  yard.trunks.append_boxes (boxes);
  const auto start = position (Vec3 (32, 10.06f, 32.5f));
  yard.trunks.focus (start);
  const auto clear = [&] (plan_position_t stop) {
    return pointing_detail::clear (ground,
                                   start,
                                   ground.on_ground (stop),
                                   1.55f * u::m,
                                   riding_grade (Machine::fire_truck));
  };
  MOPPE_CHECK (clear (place (32, 44)));
  MOPPE_CHECK (!clear (place (42, 30)));
}
