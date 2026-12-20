#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_motor.hh>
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
