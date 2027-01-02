#include <moppe/game/downhill_clock.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/way_back.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/terrain/downhill.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <utility>
#include <vector>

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
