#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_call.hh>
#include <moppe/game/market_chart.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_motor.hh>
#include <moppe/game/market_outing.hh>
#include <moppe/game/market_ride.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <cmath>

namespace test_lorry {
  using namespace moppe;
  using namespace moppe::game;
  using namespace moppe::game::market;
  constexpr auto m = u::m;
  constexpr auto s = u::s;

  // The road crosses the seam and the second leg is stored backwards.
  struct Coast {
    terrain::RouteGraph graph;
    Day day;
    Run run;
    Coast () {
      graph.period = plan_extent (2000.f * m, 2000.f * m);
      graph.ways = { { .from = 0,
                       .to = 1,
                       .length = 800.f * m,
                       .points = { plan_position (1550.f * m, 460.f * m),
                                   plan_position (2350.f * m, 460.f * m) } },
                     { .from = 2,
                       .to = 1,
                       .length = 650.f * m,
                       .points = { plan_position (350.f * m, 1110.f * m),
                                   plan_position (350.f * m, 460.f * m) } } };
      auto& trip = day.deliveries.emplace_back ();
      trip.legs = { { 0, 0, 1, Carrier::van, 200.f * s, 280.f * s },
                    { 1, 1, 2, Carrier::van, 280.f * s, 345.f * s } };
      run = { { { 0, 0, 2 } }, 0, 2, 200.f * s, 345.f * s };
    }
  };
}

MOPPE_TEST (market_motor_uses_the_booked_direction_and_rejects_gaps) {
  using namespace test_lorry;
  Coast road;
  const auto route = trace_run (road.run, road.day, road.graph);
  MOPPE_CHECK (route && route->route.size () == 3);
  MOPPE_CHECK (route->route.back ().along == 1450.f * m);
  MOPPE_CHECK (x_of (route->point (880.f * m)) == 2350.f * m);
  MOPPE_CHECK (z_of (route->point (880.f * m)) == 540.f * m);
  auto& way = road.graph.ways.back ();
  way.abandoned = 1.f * age[astronomy::Julian_year];
  MOPPE_CHECK (!trace_run (road.run, road.day, road.graph));
  way.abandoned = {};
  way.points.back () = plan_position (440.f * m, 460.f * m);
  MOPPE_CHECK (!trace_run (road.run, road.day, road.graph));
}

MOPPE_TEST (
  market_motor_starts_and_stops_at_the_kerb_and_brakes_before_a_turn) {
  using namespace test_lorry;
  Coast road;
  const auto route = trace_run (road.run, road.day, road.graph);
  MOPPE_CHECK (route.has_value ());
  const auto begin = route->lay_by (false, 8.f * m, -3.4f * m);
  const auto end = route->lay_by (true, 8.f * m, -3.5f * m);
  const auto time = road.run.arrive - road.run.depart;
  const auto way = route->join (begin, end, time);
  MOPPE_CHECK (way.has_value ());
  MOPPE_CHECK (way->drive (-8.f * s).frame.at == begin.frame.at);
  MOPPE_CHECK (way->drive (time + 1.f * s).frame.at == end.frame.at);
  MOPPE_CHECK (way->drive (time).speed == speed_t {});
  MOPPE_CHECK (way->drive (seconds_t {}).speed == speed_t {});
  MOPPE_CHECK (way->drive (1.f * s).speed < 2.5f * m / s);
  auto lowest = 60.f * m / s;
  meters_t before {};
  for (auto tick = 0; tick <= 1450; ++tick) {
    auto t = tick * .1f * s;
    auto q = way->drive (t);
    MOPPE_CHECK (q.along >= before && q.along - before < 1.8f * m);
    before = q.along;
    if (q.along > 775.f * m && q.along < 794.f * m)
      lowest = std::min (lowest, q.speed);
  }
  MOPPE_CHECK (lowest < 6.f * m / s);
  MOPPE_CHECK (way->drive (42.f * s).speed > 8.f * m / s);
  MOPPE_CHECK (!route->join (begin, end, 2.f * s));
}

MOPPE_TEST (market_motor_four_tyres_follow_the_camber) {
  using namespace test_lorry;
  const auto at = plan_position (100.f * m, 150.f * m);
  const MotorWay::Motion motion { { at, plan_unit_direction ({ 1.f, 0.f }) } };
  const auto pose = motion.pose ([&] (plan_position_t p) {
    return 17.f * m + x_of (p - at) * .06f + z_of (p - at) * .1f;
  });
  MOPPE_CHECK (abs (y_of (pose.position) - 17.4f * m) < .001f * m);
  for (auto d : pose.wheel_drop)
    MOPPE_CHECK (abs (d) < .001f * m);
  MOPPE_CHECK (direction_value (pose.forward)[1] > .098f);
  MOPPE_CHECK (direction_value (pose.up)[0] < -.059f);
}

MOPPE_TEST (market_passenger_can_wait_for_the_driver_and_ride_to_the_far_door) {
  using namespace test_lorry;
  using Verb = Affordance::Verb;
  Coast coast;
  auto book = std::make_shared<MarketDay> ();
  auto& run = book->traffic.runs.emplace_back (coast.run);
  const auto route = trace_run (run, coast.day, coast.graph);
  MOPPE_CHECK (route.has_value ());
  auto& job = book->hauls.emplace_back ();
  job.load.parking = route->lay_by (false, 7.f * m, -3.f * m);
  job.unload.parking = route->lay_by (true, 7.f * m, -3.f * m);
  job.unload.hall = 1;
  job.unload.back = run.arrive + 80.f * s;
  auto way =
    route->join (job.load.parking, job.unload.parking, run.arrive - run.depart);
  MOPPE_CHECK (way.has_value ());
  job.road = std::move (*way);
  for (auto p : { job.load.parking, job.unload.parking })
    book->halls.emplace_back ().frame = SiteFrame::at_height (p.frame, {});

  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (2000, 0, 2000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (2000, 60, 2000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto& logic = session.logic ();
  const auto period = coast.graph.period;
  PlacesPlan places;
  places.period = period;
  places.market = book;
  Surroundings here { .world = &world, .surface = &surface, .places = &places };
  const auto near = at_height (door (job.load.parking.frame), {});
  session.walker ().spawn (near, unit_direction (Vec3 (0, 0, 1)));
  const auto button = [&] (Button b) {
    return affordances (session, surface, &here).for_button (b);
  };
  const auto act = [&] (const Affordance& a) {
    perform (session, surface, &here, a);
  };
  const auto offer = button (Button::mount);
  MOPPE_CHECK (offer && offer->verb == Verb::board_pickup);
  // A stale invitation cannot take a seat that someone else has
  // taken, or catch a moving truck.
  CompanionSnapshot other;
  other.mode = Doing::on_market_run ();
  here.companions = { &other, 1 };
  act (*offer);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot ());
  here.companions = {};
  logic.m_total_time = play_time (207);
  act (*offer);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot ());
  logic.m_total_time = play_time (60);
  act (*offer);
  MOPPE_CHECK (logic.m_doing == Doing::on_market_run ());
  const auto wait = button (Button::use);
  MOPPE_CHECK (wait && wait->verb == Verb::await_driver);
  here.companions = { &other, 1 };
  act (*wait);
  MOPPE_CHECK (phase (bus_time (logic)) == 60.f * s);
  here.companions = {};
  act (*wait);
  const auto early = phase (bus_time (logic));
  MOPPE_CHECK (early > run.depart - 4.f * s && early < run.depart);
  // Waiting for departure cannot double as a skip down the road.
  logic.m_total_time += 15. * u::s;
  follow_ride (session, here);
  const auto travel = bus_time (logic);
  act (*wait);
  MOPPE_CHECK (bus_time (logic) == travel);
  MOPPE_CHECK (session.subject_speed_kmh () > 0.f * u::km / u::h);
  const auto skip = button (Button::use);
  MOPPE_CHECK (skip && skip->verb == Verb::ride_ahead);
  const auto stop = button (Button::mount);
  MOPPE_CHECK (stop && stop->verb == Verb::leave_pickup);
  act (*stop);
  MOPPE_CHECK (logic.m_bus_alight);
  act (*stop);
  MOPPE_CHECK (logic.m_bus_alight);
  act (*skip);
  MOPPE_CHECK (phase (bus_time (logic)) > run.arrive - 11.f * s &&
               phase (bus_time (logic)) < run.arrive);
  const auto there = door (job.unload.parking.frame);
  MOPPE_CHECK (length (terrain::torus_offset (
                 plan (session.subject_position ()), there, period)) <
               130.f * m);
  logic.m_total_time += 12. * u::s;
  follow_ride (session, here);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot () && !logic.m_bus_alight);
  MOPPE_CHECK (length (terrain::torus_offset (
                 plan (session.subject_position ()), there, period)) <
               .01f * m);
  int seen = 0;
  each_truck (
    logic,
    *book,
    surface,
    session.subject_position (),
    period,
    [&] (const MachineBody& body) {
      MOPPE_CHECK (body.machine == Machine::pickup && !body.bumpers.empty ());
      MOPPE_CHECK (length (plan (body.position) -
                           plan (session.subject_position ())) < 2.f * m);
      ++seen;
    });
  MOPPE_CHECK (seen == 1);

  // The driver still has to work. At the end of the last walk
  // there is time to catch a ride back through the same seam.
  book->traffic.deliveries = coast.day.deliveries;
  PlaceGround land;
  land.period = period;
  land.water = [] (plan_position_t) {
    return terrain::surface_elevation_point (-2.f * m);
  };
  job.homeward = plan_return (
    job, *book, coast.graph, {}, places, land, [] (plan_position_t) {
      return [] (plan_position_t) { return carpentry::Sounding {}; };
    });
  MOPPE_CHECK (job.homeward.has_value ());
  const auto busy = button (Button::mount);
  MOPPE_CHECK (!busy || busy->verb != Verb::board_pickup);
  logic.m_total_time += 100. * u::s;
  const auto again = button (Button::mount);
  MOPPE_CHECK (again && again->verb == Verb::board_pickup);
  act (*again);
  MOPPE_CHECK (logic.m_doing == Doing::on_market_run ());
  const auto wait_again = button (Button::use);
  MOPPE_CHECK (wait_again && wait_again->verb == Verb::await_driver);
  act (*wait_again);
  logic.m_total_time += 6. * u::s;
  follow_ride (session, here);
  const auto turning = button (Button::use);
  MOPPE_CHECK (!turning || turning->verb != Verb::ride_ahead);
  logic.m_total_time += 27. * u::s;
  follow_ride (session, here);
  const auto go_home = button (Button::use);
  MOPPE_CHECK (go_home && go_home->verb == Verb::ride_ahead);
  act (*go_home);
  const auto& home = *job.homeward;
  MOPPE_CHECK (phase (bus_time (logic)) <
               home.arrive - home.parking.duration ());
  logic.m_total_time += duration_t (home.parking.duration ()) + 11. * u::s;
  follow_ride (session, here);
  const auto down = button (Button::mount);
  MOPPE_CHECK (down && down->moment == Affordance::Moment::step_down);
  act (*down);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot ());
  MOPPE_CHECK (length (terrain::torus_offset (
                 plan (session.subject_position ()), plan (near), period)) <
               .01f * m);
}

MOPPE_TEST (market_supper_can_be_returned_passed_on_the_path_and_shared_once) {
  using namespace test_lorry;
  using Verb = Affordance::Verb;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (2000, 0, 2000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (2000, 60, 2000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto& logic = session.logic ();
  auto& help = logic.m_hospitality;
  auto book = std::make_shared<MarketDay> ();
  auto& trip = book->suppers.emplace_back ();
  trip.table.at = position (Vec3 (525, 1, 200.56f));
  trip.fire.at = position (Vec3 (526.77f, 0, 50));
  trip.walk.points = { plan_position (525, 200), plan_position (525, 50) };
  trip.walk.distance = 150.f * m;
  trip.stations = { {}, 150.f * m };
  trip.ready = 15.f * s;
  trip.leave_fire = 20.f * s;
  trip.at_table = 120.f * s;
  trip.leave_table = 128.f * s;
  trip.home = 244.f * s;
  PlacesPlan places;
  places.period = plan_extent (2000.f * m, 2000.f * m);
  places.market = book;
  Surroundings here { .world = &world, .surface = &surface, .places = &places };
  const auto use = [&] {
    return affordances (session, surface, &here).for_button (Button::use);
  };
  const auto act = [&] (const Affordance& a) {
    perform (session, surface, &here, a);
  };
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  session.walker ().spawn (position (Vec3 (525, 0, 200)), forward);
  logic.m_total_time = play_time (19);
  const auto take = use ();
  MOPPE_CHECK (take && take->verb == Verb::take_portion);
  logic.m_total_time = play_time (126);
  act (*take);
  MOPPE_CHECK (!help.carrying);
  logic.m_total_time = play_time (19);
  act (*take);
  MOPPE_CHECK (help.carrying && use ()->verb == Verb::return_portion);
  act (*use ());
  MOPPE_CHECK (!help.carrying && help.book.empty ());
  act (*take);
  session.walker ().spawn (position (Vec3 (525, 0, 126.39f)), -forward);
  logic.m_total_time = play_time (70);
  const auto to_town = wayfarer (trip, help, bus_time (logic));
  MOPPE_CHECK (to_town && !to_town->homeward);
  MOPPE_CHECK (abs (z_of (to_town->at) - 125.f * m) < .02f * m);
  const auto give = use ();
  MOPPE_CHECK (give && give->verb == Verb::give_portion);
  logic.m_total_time = play_time (80);
  act (*give);
  MOPPE_CHECK (help.carrying.has_value ());
  logic.m_total_time = play_time (70);
  act (*give);
  MOPPE_CHECK (!help.carrying && help.book.size () == 1 &&
               help.book.front ().meeting);
  act (*give);
  MOPPE_CHECK (help.book.front ().visits == 1);
  MOPPE_CHECK (!wayfarer (trip, help, play_time (72)));
  logic.m_total_time = play_time (77);
  const auto heading_home = wayfarer (trip, help, bus_time (logic));
  MOPPE_CHECK (heading_home && heading_home->homeward);
  MOPPE_CHECK (heading_home->heading == -to_town->heading);
  const auto host =
    keeper (trip, help, bus_time (logic), places.period, [] (plan_position_t) {
      return meters_t {};
    });
  MOPPE_CHECK (abs (z_of (heading_home->at) - z_of (host.walker.position)) <
               .02f * m);
  watch_keeper (session, here, 1.f * s);
  MOPPE_CHECK (help.in_company > .9f * proportion[one]);
  session.walker ().spawn (position (Vec3 (525, 0, 126.39f)), forward);
  watch_keeper (session, here, 1.f * s);
  MOPPE_CHECK (help.in_company < .1f * proportion[one]);
  MOPPE_CHECK (!wayfarer (trip, help, play_time (164)));
  MOPPE_CHECK (!wayfarer (trip, help, play_time (4500)));
  auto& camp = logic.m_camp;
  camp.resting = true;
  camp.place_rest.kind = PlaceRest::Kind::bench;
  camp.place_rest.seat = position (Vec3 (526.77f, .46f, 51.75f));
  camp.place_rest.fireside = true;
  logic.m_total_time = play_time (93);
  const auto wait = use ();
  MOPPE_CHECK (wait && wait->verb == Verb::wait_at_fire);
  here.companion_clock = clock_time (9);
  act (*wait);
  MOPPE_CHECK (bus_time (logic) == logic.m_total_time);
  here.companion_clock.reset ();
  act (*wait);
  const auto early = phase (bus_time (logic));
  MOPPE_CHECK (early > 114.f * s && early < 126.f * s);
  logic.m_total_time += 20. * si::second;
  const auto share = use ();
  MOPPE_CHECK (share && share->verb == Verb::share_supper);
  act (*share);
  MOPPE_CHECK (help.book.front ().shared == bus_time (logic));
  MOPPE_CHECK (use ()->verb == Verb::get_up);
  const auto ate = help.book.front ().shared;
  logic.m_total_time += 7. * si::second;
  act (*share);
  MOPPE_CHECK (help.book.front ().shared == ate);
}

MOPPE_TEST (market_three_point_turn_reverses_at_rest_in_both_directions) {
  using namespace test_lorry;
  const auto bay = spatial::PlanFrame::rotated (
    plan_position (19.f * m, 3.2f * m), 40.f * u::deg);
  MOPPE_CHECK (!Turn::between (bay, true, .3f * m, 5.f * m));
  MOPPE_CHECK (!Turn::between (bay, true, 10.f * m, 5.f * m));
  for (const int side : { -1, 1 })
    for (const bool leaving : { false, true }) {
      auto arc = Turn::between (bay, leaving, side * 5.3f * m, 5.36f * m);
      MOPPE_CHECK (arc.has_value ());
      const auto end = arc->duration ();
      const auto step = .02f * s;
      const auto opposite = bay.world (side * 5.3f * m, -Turn::wheelbase);
      auto before = arc->drive (-step);
      MOPPE_CHECK (before.frame.at == (leaving ? bay.at : opposite));
      MOPPE_CHECK (before.speed == speed_t {} && before.steer == radians_t {});
      auto forward = 0, reverse = 0;
      for (seconds_t t {}; t < end + 2 * step; t += step) {
        const auto now = arc->drive (t);
        if (now.speed > speed_t {} && before.speed <= speed_t {})
          ++forward;
        if (now.speed < speed_t {} && before.speed >= speed_t {})
          ++reverse;
        // The rear axle rolls without slipping while the cab sweeps
        // outwards. Travel in reverse must unwind the wheels.
        const auto delta = now.frame.world ({}, -Turn::axle) -
                           before.frame.world ({}, -Turn::axle);
        const auto dz = now.frame.local_offset (delta);
        MOPPE_CHECK (abs (x_of (dz)) < .00029f * m);
        MOPPE_CHECK (abs (z_of (dz) - (now.along - before.along)) <
                     .00012f * m);
        MOPPE_CHECK (abs (now.speed - before.speed) < .085f * m / s);
        const auto q = now.frame.local_offset (now.frame.at - before.frame.at);
        MOPPE_CHECK (abs (x_of (q) - now.lateral * step) < .00059f * m);
        before = now;
      }
      MOPPE_CHECK (forward == 2 && reverse == 1);
      MOPPE_CHECK (before.frame.at == (leaving ? opposite : bay.at));
      MOPPE_CHECK (before.speed == speed_t {} &&
                   abs (before.steer) < .0001f * u::rad);
    }
}

MOPPE_TEST (market_return_needs_time_dry_tyres_and_an_empty_apron) {
  using namespace test_lorry;
  Coast coast;
  MarketDay book;
  book.traffic = coast.day;
  book.traffic.runs.push_back (coast.run);
  auto& run = book.traffic.runs.front ();
  const auto route = trace_run (run, book.traffic, coast.graph);
  MOPPE_CHECK (route.has_value ());
  market::Haul job;
  job.load.parking = route->lay_by (false, 7.f * m, -3.49f * m);
  job.unload.parking = route->lay_by (true, 7.f * m, -3.49f * m);
  job.unload.hall = 1;
  job.unload.back = run.arrive + 73.f * s;
  job.road = *route->join (
    job.load.parking, job.unload.parking, run.arrive - run.depart);
  auto& meal = book.suppers.emplace_back ();
  meal.hall = 1;
  meal.home = 1600.f * s;
  meal.walk.distance = 500.f * m;
  auto lake = 2.f * m;
  PlaceGround land;
  land.period = coast.graph.period;
  land.water = [&] (plan_position_t) {
    return terrain::surface_elevation_point (lake);
  };
  ConvivialPlacesPlan village;
  PlacesPlan layout;
  auto try_it = [&] {
    return plan_return (
      job, book, coast.graph, village, layout, land, [] (plan_position_t) {
        return [] (plan_position_t) {
          return carpentry::Sounding { 4.f * m, 4.f * m };
        };
      });
  };
  job.homeward = try_it ();
  MOPPE_CHECK (job.homeward.has_value ());
  const auto& home = *job.homeward;
  MOPPE_CHECK (home.depart > meal.home + 400.f * s);
  const auto begin = job.leg (run, run.arrive);
  const auto back = job.leg (run, job.unload.back + 12.f * s);
  MOPPE_CHECK (begin.to.hall == 1 && back.from.hall == 1 && back.to.hall == 0);
  MOPPE_CHECK (home.arrive < round_time && back.arrive == home.arrive);
  MOPPE_CHECK (job.at (run, home.depart).along == job.road.track.back ().along);
  MOPPE_CHECK (job.at (run, home.depart).frame == job.unload.parking.frame);
  MOPPE_CHECK (job.at (run, home.arrive).frame == job.load.parking.frame);
  const auto end = home.arrive - back.turning_in;
  for (auto cut :
       { home.depart, home.depart + back.turning_out, end, home.arrive }) {
    const auto a = job.at (run, cut - .01f * s);
    const auto b = job.at (run, cut + .01f * s);
    MOPPE_CHECK (length (a.frame.at - b.frame.at) < .002f * m);
    MOPPE_CHECK (abs (a.along - b.along) < .002f * m);
    MOPPE_CHECK (abs (a.speed - b.speed) < .05f * m / s);
  }
  lake = 3.96f * m;
  MOPPE_CHECK (!try_it ());
  lake = 2.f * m;
  village.props.push_back (
    { .kind = ConvivialPropKind::Fountain,
      .at = at_height (
        terrain::wrap (job.unload.parking.frame.world (4.1f * m, 4.f * m),
                       land.period),
        {}),
      .clearing_radius = 1.15f * m });
  MOPPE_CHECK (!try_it ());
  village.props.clear ();
  MOPPE_CHECK (try_it ().has_value ());
  job.unload.back = round_time - 45.f * s;
  MOPPE_CHECK (!try_it ());
}

MOPPE_TEST (market_bench_separates_loading_and_departure_on_the_same_road) {
  using namespace test_lorry;
  const auto period = plan_extent (2000.f * m, 2000.f * m);
  MarketDay day;
  auto& job = day.hauls.emplace_back ();
  job.load.out = 90.f * s;
  job.unload.hall = 1;
  job.unload.back = 420.f * s;
  auto& run = day.traffic.runs.emplace_back ();
  run.depart = 173.f * s;
  run.arrive = 350.f * s;
  job.homeward.emplace ();
  job.homeward->depart = 1900.f * s;
  job.homeward->arrive = 2100.f * s;
  for (auto x : { 1993, 622 }) {
    auto& h = day.halls.emplace_back ();
    h.frame.at = at_height (plan_position (x * m, 70.f * m), {});
    h.bay.guest = displacement (1.72f * m, .52f * m, -4.25f * m);
  }
  auto seat = [&] (int i) {
    const auto& h = day.halls[i];
    return h.frame.world (*h.bay.guest);
  };
  auto first = next_call (day, seat (0), period, play_time (80));
  auto last = next_call (day, seat (0), period, play_time (105));
  auto back = next_call (day, seat (1), period, play_time (650));
  MOPPE_CHECK (first && first->kind == market::Call::Kind::loading);
  MOPPE_CHECK (last && last->kind == market::Call::Kind::departure);
  MOPPE_CHECK (last->slot != first->slot && last->wait == 33.f * s);
  MOPPE_CHECK (back && back->kind == market::Call::Kind::homeward);

  GameLogicState logic;
  auto& path = day.errands.emplace_back ().walk.points;
  path = { plan_position (112.f * m, 70.f * m),
           plan_position (1993.f * m, 70.f * m) };
  job.load.parking.frame.at = path.back ();
  auto road = chart (day, logic, seat (0), period);
  auto near = unfold (day, road, period);
  MOPPE_CHECK (road.hall == 0 && road.service == &job && !road.aboard);
  MOPPE_CHECK (near && near->width < 206.f * m);
  logic.m_doing = Doing::on_market_run ();
  logic.m_total_time = play_time (1020);
  job.itinerary = { path.back (), plan (seat (1)) };
  road = chart (day, logic, seat (1), period);
  MOPPE_CHECK (road.aboard && road.hall == 0 && road.back);
  const auto wide = unfold (day, road, period);
  MOPPE_CHECK (wide && wide->width > 1000.f * m && wide->width < 1100.f * m);

  logic.m_doing = Doing::on_foot ();
  auto& p = day.suppers.emplace_back ();
  p.hall = 1;
  p.delivery = 5;
  p.fire.at = at_height (plan_position (842.f * m, 70.f * m), {});
  p.walk.distance = 264.f * m;
  auto& note = logic.m_hospitality.book.emplace_back ();
  note.delivery = 5;
  note.given = play_time (538);
  note.shared = play_time (880);
  auto meal = [&] { return chart (day, logic, p.fire.at, period); };
  MOPPE_CHECK (meal ().trail == &p && meal ().after_supper);
  logic.m_total_time = play_time (1920);
  MOPPE_CHECK (!meal ().service);
  logic.m_total_time = play_time (5520);
  MOPPE_CHECK (!meal ().trail);

  // The map and the fireside prompt must agree even if the haul
  // with the latest departure is the first in the survey.
  MOPPE_CHECK (!last_pickup (day, 0));
  auto early = job;
  early.homeward->depart = 1260.f * s;
  day.hauls.push_back (early);
  day.hauls.emplace_back ().unload.hall = 1;
  logic.m_total_time = play_time (1200);
  MOPPE_CHECK (last_pickup (day, 1) == &day.hauls.front ());
  MOPPE_CHECK (meal ().service == last_pickup (day, 1));
  day.hauls[1].homeward->depart = 2110.f * s;
  MOPPE_CHECK (meal ().service == &day.hauls[1]);
}

MOPPE_TEST (market_outing_needs_the_same_box_and_a_ride_home_after_supper) {
  using namespace test_lorry;
  MarketDay day;
  auto& job = day.hauls.emplace_back ();
  job.unload.hall = 1;
  job.unload.back = 1547.f * s;
  job.errands = { 0 };
  auto& meal = day.suppers.emplace_back ();
  meal.hall = 1;
  meal.ready = 1531.f * s;
  meal.leave_fire = 2146.f * s;
  meal.at_table = 2995.f * s;
  meal.leave_table = 3003.f * s;
  meal.home = 3989.f * s;
  auto& garden = day.errands.emplace_back ();
  const auto a = plan_position (100.f * m, 30.f * m);
  const auto b = plan_position (160.f * m, 30.f * m);
  job.load.passenger.points = job.unload.passenger.points = { a, b };
  garden.walk.points = { a, b };
  meal.walk.points = { b, plan_position (1441.f * m, 30.f * m) };
  meal.walk.distance = 1281.f * m;
  for (auto town : { "Coast", "Hill" }) {
    auto& h = day.halls.emplace_back ();
    h.name = town;
    h.bay.guest = displacement (1.72f * m, .52f * m, -4.25f * m);
  }

  auto visit = [&] { return Outing::find (day, "Coast"); };
  MOPPE_CHECK (!visit ());
  job.homeward.emplace ();
  job.homeward->depart = 3137.f * s;
  MOPPE_CHECK (!visit ());
  meal.errand = 0;
  auto easy = visit ();
  MOPPE_CHECK (easy && easy->pace < 1.f * control_signal[one]);
  MOPPE_CHECK (!Outing::find (day, "Hill"));
  job.homeward->depart = 2750.f * s;
  MOPPE_CHECK (!visit ());
  job.homeward->depart = 3137.f * s;
  meal.leave_fire = 1000.f * s;
  meal.at_table = 1849.f * s;
  meal.leave_table = 1857.f * s;
  meal.home = 2843.f * s;
  MOPPE_CHECK (!visit ());
  job.homeward->depart = 3900.f * s;
  MOPPE_CHECK (visit () && visit ()->pace == 1.f * control_signal[one]);
  job.load.passenger.points.clear ();
  MOPPE_CHECK (!visit ());
}
