#include <moppe/game/downhill_clock.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/outing_obstacles.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/way_back.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/terrain/downhill.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <utility>
#include <vector>

namespace {
  void check_course_gate (moppe::test::RoadFixture& hill,
                          const moppe::terrain::DownhillRun& run,
                          std::size_t i) {
    using namespace moppe;
    const auto& points = run.points;
    const auto d = plan_value (direction_of (points[i + 1] - points[i - 1]));
    const auto across = plan_unit_direction ({ -d.z (), d.x () });
    hill.trunks.focus (at_height (points[i], {}));
    const auto hit = [&] (meters_t offset) {
      const auto p = points[i] + along (across, offset);
      const auto base = i == terrain::downhill_start_gate ? points[i] : p;
      const auto y = hill.generated.road_surface ().ground (
        base, hill.ground ().elevation (base));
      const auto probe =
        at_height (p, meters_t (y.delta_from_zero ()) + .4f * u::m);
      return hill.trunks.collide (probe, probe, .25f * u::m).hit;
    };
    MOPPE_CHECK (hit (run.half_width - .15f * u::m));
    MOPPE_CHECK (hit (-run.half_width + .15f * u::m));
    MOPPE_CHECK (!hit ({}));
  }
}

MOPPE_TEST (downhill_outing_tiles_keep_the_lane_open_on_rebuild) {
  using namespace moppe;
  test::RoadFixture hill ([] (float, float) { return 2.f * u::m; },
                          512.f * u::m,
                          32,
                          {},
                          20.f * u::m);
  auto& field = hill.trunks;
  field.set_trunks ({}, hill.ground ().period ());
  game::Toboggan run;
  run.site = { position ({ 128, 2, 128 }), unit_direction ({ 1, 0, 0 }) };
  const auto at = [&] (Vec3 local) {
    return run.site.world (displacement (local));
  };
  const auto solid = [&] (position_t p) {
    field.focus (p);
    return field.collide (p, p, .2f * u::m).hit;
  };
  run.works.queue = run.works.kiosk = true;
  game::toboggan_obstacles (field, 1, run);
  const auto station = [&] (Vec3 offset) {
    return at (offset + Vec3 (0, meters_value (run.bed (run.start)), 0));
  };
  MOPPE_CHECK (solid (station ({ -11.45f, .6f, -67 })));
  MOPPE_CHECK (!solid (station ({ -12, .6f, -67 })));
  MOPPE_CHECK (solid (station ({ -8, 1, -67 })));
  run.works = {};
  game::toboggan_obstacles (field, 1, run);
  MOPPE_CHECK (!solid (station ({ -8, 1, -67 })));
  MOPPE_CHECK (!solid (station ({ -11.45f, .6f, -67 })));

  game::CableCar car;
  car.line.outing = 1;
  car.forward = run.site.forward;
  car.right = run.site.across ();
  car.start = run.site.at;
  car.top = at ({ 0, 0, 24 });
  car.bottom = at ({ 0, 0, 184 });
  car.span = 160.f * u::m;
  car.rise = 12.f * u::m;
  car.tower = at ({ 0, 0, 104 });
  car.generator = at ({ 0, 0, 96 });
  car.path = at ({ 9, 0, 60 });
  game::cable_obstacles (field, 2, car, hill.ground ());
  MOPPE_CHECK (solid (at ({ -2.3f, 1, 104 })));
  MOPPE_CHECK (!solid (at ({ 0, 1, 104 })));
  MOPPE_CHECK (!solid (at ({ 0, 1, 24 })));
  MOPPE_CHECK (solid (at ({ -4.4f, 1, 16 })));
  MOPPE_CHECK (solid (at ({ -6.2f, 1, 27 }))); // keeper's hut
  // The blue house turns its back corner into the lane, unlike a box
  // aligned with the cable. The gap to the next house stays clear.
  MOPPE_CHECK (solid (at ({ 9.4f, 1, 201.55f })));
  MOPPE_CHECK (!solid (at ({ 9.4f, 1, 203 })));
  // The lower clock booth stands .76 m further forward.
  MOPPE_CHECK (solid (at ({ -3.89f, 2, 21.6f })));
  MOPPE_CHECK (!solid (at ({ -3.89f, 2, 181.6f })));
  MOPPE_CHECK (solid (at ({ -3.89f, 2, 185.2f })));
  MOPPE_CHECK (!solid (at ({ 0, 1, 184 })));
  game::GameSession session (hill.params, hill.generated.surface ());
  session.start_on_foot ();
  session.walker ().spawn (run.site.at, run.site.forward);
  auto& cable = session.logic ().m_cable;
  cable = car;
  const mov::MoverScene scene (nullptr, session.physics ().id ());
  const auto below = [&] (position_t p) {
    return scene
      .cast_down (
        p + as_move (displacement ({ 0, 3, 0 })), .05f * u::m, 3.5f * u::m)
      .hit;
  };
  const auto dock = car.cabin ();
  const auto gate = run.site.world (run.sled ());
  session.sync_outing_parts (&run, hill.ground ().period (), {});
  MOPPE_CHECK (below (dock) && below (gate));
  cable.line.crossing = cable.line.duration / 2;
  run.z += 10.f * u::m;
  session.sync_outing_parts (&run, hill.ground ().period (), {});
  MOPPE_CHECK (!below (dock) && !below (gate));
  MOPPE_CHECK (below (cable.cabin ()) && below (run.site.world (run.sled ())));
  cable.line.outing = 0;
  session.sync_outing_parts (nullptr, hill.ground ().period (), {});
  MOPPE_CHECK (!below (run.site.world (run.sled ())));
  car.line.outing = 0;
  game::cable_obstacles (field, 2, car, hill.ground ());
  MOPPE_CHECK (!solid (at ({ -2.3f, 1, 104 })));
  MOPPE_CHECK (!solid (at ({ 9.4f, 1, 201.55f })));
  MOPPE_CHECK (solid (station ({ -10.8f, .5f, -64 })));
}

// Start at the map marker, ride with the throttle alone and count
// actual wheel departures and touchdowns on the finished surface.
MOPPE_TEST (downhill_ridden_on_the_suspension_without_jets) {
  using namespace moppe;
  std::vector<plan_position_t> circuit;
  for (int i = 0; i <= 420; ++i)
    circuit.push_back (plan_position (90.f + 2.f * i, 500.f));
  test::RoadFixture hill (
    [] (float x, float) { return (160.f - .1f * x) * u::m; },
    1024.f * u::m,
    128,
    0.f * u::m,
    200.f * u::m,
    {},
    std::move (circuit));
  const auto& runs = hill.generated.trails ().downhills;
  MOPPE_CHECK (!runs.empty ());
  const auto& run = runs.front ();
  MOPPE_CHECK (!run.name.empty () &&
               run.approach.back () == run.points[run.start]);
  hill.trunks.set_trunks ({}, hill.ground ().period ());
  game::outing_obstacles (hill.trunks, hill.ground ());
  check_course_gate (hill, run, terrain::downhill_start_gate);
  for (const auto& jump : run.jumps) {
    check_course_gate (hill, run, jump.lip);
    check_course_gate (hill, run, jump.landing);
  }
  const auto here = plan_position (310, 500);
  const auto arc =
    terrain::circuit_to_start (hill.generated.trails (),
                               here,
                               run.points[run.start],
                               plan_extent (1024.f * u::m, 1024.f * u::m));
  MOPPE_CHECK (!arc.empty () && arc.front () == here &&
               arc.back () == run.points[run.start]);
  const auto& surface = hill.generated.surface ();
  const auto& roads = hill.generated.road_surface ();
  mov::attach_roads (surface, &roads);
  game::GameSession session (hill.params, surface);
  session.set_mode (game::Doing::driving (game::Machine::bike));
  game::teleport_to (session, hill.ground (), run.points[run.start]);
  const auto& bike = session.bike ();
  const auto step = [&] (game::InputFrame input) {
    game::advance_game_session (
      hill.params, surface, session, input, seconds (1.f / 60.f));
  };
  game::DownhillClock clock;
  std::size_t landings = 0;
  std::size_t clean = 0;
  meters_t widest {};
  for (int frame = 0; frame < 60 * 250 && clock.laps < 2; ++frame) {
    const auto air = bike.airtime ();
    step ({ .drive = 1.f * control_signal[one] });
    if (air > .55f * u::s && bike.grounded ())
      ++landings;
    const auto p = plan (bike.position ());
    clock.step (runs,
                hill.ground ().period (),
                p,
                seconds (1.f / 60.f),
                session.logic ().m_landed_clean &&
                  session.logic ().m_landed_age <= seconds (1.f / 60.f),
                true);
    const auto lane = roads.nearest (p);
    if (!lane.benched)
      break;
    widest = std::max (widest, abs (lane.across));
    clean = std::max (clean, clock.clean);
  }
  // Manual steering takes precedence even while on the tread.
  step (
    { .turn = -.8f * control_signal[one], .drive = 1.f * control_signal[one] });
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (session.logic ().m_controls.turn == -.8f * control_signal[one]);
  MOPPE_CHECK (clock.laps == 2);
  MOPPE_CHECK (clock.echo == game::DownhillClock::Echo::Matched);
  MOPPE_CHECK (widest < run.half_width);
  MOPPE_CHECK (landings >= 6 && clean >= 6);
  MOPPE_CHECK (clock.phase == game::DownhillClock::Phase::Riding);
  MOPPE_CHECK (clock.last > 40.f * u::s);
  MOPPE_CHECK (clock.best[0] <= clock.last);
}

// A 200 m rectangle crossing the world seam.
MOPPE_TEST (downhill_clock_follows_gate_crossings_and_rejects_shortcuts) {
  using namespace moppe;
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  std::vector<terrain::DownhillRun> runs (1);
  auto& run = runs.front ();
  for (int i = 0; i <= 100; ++i)
    run.points.push_back (plan_position (
      496.f + 2.f * std::clamp (std::min (i, 75 - i), 0, 25),
      50.f + 2.f * std::clamp (std::min (i - 25, 100 - i), 0, 25)));
  using Clock = game::DownhillClock;
  Clock clock;
  const auto ride = [&] (int from, int to, int step, seconds_t dt) {
    for (int i = from; i <= to; i += step)
      clock.step (
        runs, period, terrain::wrap (run.points[i % 100], period), dt, false);
  };
  clock.step (runs, period, run.points[run.start], .1f * u::s, false);
  MOPPE_CHECK (clock.phase == Clock::Phase::Ready);
  clock.step (runs, period, run.points[50], .1f * u::s, false);
  MOPPE_CHECK (clock.phase == Clock::Phase::Idle);
  ride (6, 12, 2, .2f * u::s);
  ride (10, 12, 2, .2f * u::s);
  MOPPE_CHECK (clock.laps == 0);
  ride (14, 112, 2, .2f * u::s);
  MOPPE_CHECK (clock.laps == 1);
  MOPPE_CHECK_NEAR (seconds_value (clock.last), 10.4f, .001f);
  // The last 0.1 s of the crossing tick belongs to lap two.
  ride (113, 211, 1, .15f * u::s);
  MOPPE_CHECK (clock.laps == 2);
  MOPPE_CHECK_NEAR (seconds_value (clock.last), 14.95f, .001f);
  MOPPE_CHECK_NEAR (seconds_value (clock.best[0]), 10.4f, .001f);
  MOPPE_CHECK (clock.echo == Clock::Echo::Off);

  // A world with only a rally circuit can still host the outing.
  run.rally = true;
  clock = {};
  for (int i = 6; i <= 211; ++i)
    clock.step (runs,
                period,
                run.points[i % 100],
                .125f * u::s,
                false,
                false,
                false,
                true);
  MOPPE_CHECK (clock.echo == Clock::Echo::Matched);
  run.rally = false;

  // Equal totals, different rhythms. A delay at the first blue posts
  // can't be bought back with a fast straight on the return leg.
  run.jumps = { { 14, 20 }, { 65, 70 } };
  clock = {};
  for (int i = 6; i <= 114; ++i)
    clock.step (runs, period, run.points[i % 100], .125f * u::s, false, true);
  const auto original = clock.first_lap ();
  MOPPE_CHECK (original && original->marks[2] == 12.5f * u::s);
  // The leader leaves while the other rider is still on lap one.
  // Ride the leader's rhythm on lap two, not the slower local pace.
  Clock follower;
  for (int i = 6; i <= 211; ++i) {
    const auto tick = (i <= 111 ? .25f : .125f) * u::s;
    follower.step (runs, period, run.points[i % 100], tick, false, true);
    if (i == 70)
      follower.answer (*original);
    if (i == 111) {
      MOPPE_CHECK (follower.reading (run).contains ("Friend"));
      MOPPE_CHECK (follower.first_lap ()->marks[2] == 25.f * u::s);
    }
  }
  MOPPE_CHECK (follower.echo == Clock::Echo::Matched);
  follower.step (runs, period, run.points[12], .1f * u::s, false, true, true);
  MOPPE_CHECK (follower.echo == Clock::Echo::Quiet);

  auto solo = clock;
  auto other = *original;
  other.marks[0] += 3.f * u::s;
  other.marks[2] += 4.f * u::s;
  ++other.course;
  clock.answer (other);
  MOPPE_CHECK (!clock.reading (run).contains ("Friend"));
  --other.course;
  clock.answer (other);
  clock.answer (*original);
  MOPPE_CHECK (clock.reading (run).contains ("Friend"));
  MOPPE_CHECK (clock.first_lap ()->marks == original->marks);
  for (int i = 115; i <= 211; ++i) {
    for (auto* rider : { &clock, &solo })
      rider->step (
        runs, period, run.points[i % 100], .125f * u::s, false, true);
    if (i == 120)
      solo.answer (other);
  }
  MOPPE_CHECK (solo.echo == Clock::Echo::Matched);
  MOPPE_CHECK (!clock.paired[0] && clock.paired[1] && !clock.paired[2]);

  for (const auto delay : { 2.f * u::s, 2.125f * u::s }) {
    clock = {};
    for (int i = 6; i <= 211; ++i) {
      auto tick = .125f * u::s;
      if (i == 118)
        tick += delay;
      if (i > 120 && i <= 152)
        tick -= delay / 32.f;
      clock.step (runs, period, run.points[i % 100], tick, false, true);
      if (i == 111)
        MOPPE_CHECK (clock.echo == Clock::Echo::Answering);
    }
    MOPPE_CHECK (clock.last == 12.5f * u::s);
    const bool matched = delay == 2.f * u::s;
    MOPPE_CHECK (clock.paired[0] == matched);
    MOPPE_CHECK (clock.paired[1] && clock.paired[2]);
    MOPPE_CHECK (clock.echo ==
                 (matched ? Clock::Echo::Matched : Clock::Echo::Missed));
    clock.step (runs, period, run.points[12], .1f * u::s, false, true, true);
    MOPPE_CHECK (clock.reading (run).empty () == matched);
    if (matched) {
      MOPPE_CHECK (clock.echo == Clock::Echo::Quiet);
      ride (13, 211, 1, .125f * u::s);
      MOPPE_CHECK (clock.laps == 4 && clock.echo == Clock::Echo::Off);
    }
  }
}

MOPPE_TEST (rally_grid_and_two_laps_on_throttle_alone) {
  using namespace moppe;
  std::vector<plan_position_t> circuit;
  for (int i = 0; i <= 420; ++i)
    circuit.push_back (plan_position (90.f + 2.f * i, 500.f));
  test::RoadFixture hill (
    [] (float x, float) { return (160.f - .04f * x) * u::m; },
    1024.f * u::m,
    128,
    0.f * u::m,
    200.f * u::m,
    {},
    std::move (circuit));
  const auto& runs = hill.generated.trails ().downhills;
  MOPPE_CHECK (!runs.empty () && runs.back ().rally);
  MOPPE_CHECK (runs.back ().jumps.empty ());
  hill.trunks.set_trunks ({}, hill.ground ().period ());
  game::outing_obstacles (hill.trunks, hill.ground ());
  check_course_gate (hill, runs.back (), terrain::downhill_start_gate);
  check_course_gate (hill, runs.back (), 21);
  const auto& surface = hill.generated.surface ();
  const auto& roads = hill.generated.road_surface ();
  mov::attach_roads (surface, &roads);
  game::GameSession session (hill.params, surface);
  game::PlacesPlan places {};
  game::Parking parking;
  parking.park_rally_car ({ session, hill.ground (), places, hill.trunks, {} });
  session.set_mode (game::Doing::driving (game::Machine::rally_car));
  game::DownhillClock clock;
  meters_t widest {};
  const auto dt = seconds (1.f / 60.f);
  for (int frame = 0; frame < 60 * 190 && clock.laps < 2; ++frame) {
    game::advance_game_session (hill.params,
                                surface,
                                session,
                                { .drive = 1.f * control_signal[one] },
                                dt);
    const auto p = plan (session.rally_car ().position ());
    clock.step (runs, hill.ground ().period (), p, dt, false);
    const auto lane = roads.nearest (p);
    if (!lane.benched)
      break;
    widest = std::max (widest, abs (lane.across));
  }
  game::advance_game_session (
    hill.params,
    surface,
    session,
    { .turn = -.8f * control_signal[one], .drive = 1.f * control_signal[one] },
    dt);
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (session.logic ().m_controls.turn == -.8f * control_signal[one]);
  MOPPE_CHECK (clock.laps == 2);
  MOPPE_CHECK (widest < 1.5f * u::m);
  MOPPE_CHECK (clock.last < 80.f * u::s);
}
