#include <moppe/game/frame_view.hh>
#include <moppe/game/market_motor.hh>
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
