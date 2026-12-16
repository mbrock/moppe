#include <moppe/game/sauna.hh>

#include <tests/test.hh>

#include <limits>
#include <type_traits>

using namespace moppe;
using namespace moppe::game;

static_assert (std::is_trivially_copyable_v<Sauna>);

namespace {
  Sauna warm_sauna () {
    Sauna s;
    MOPPE_CHECK (s.apply (SaunaAction::light));
    s.advance (60.f * u::s);
    MOPPE_CHECK (s.ready ());
    return s;
  }
}

MOPPE_TEST (sauna_rounds_must_be_split_and_the_stove_has_limited_room) {
  Sauna s;
  MOPPE_CHECK (s.logs () == 2 && s.splits == 2);
  MOPPE_CHECK (s.apply (SaunaAction::feed));
  MOPPE_CHECK (s.logs () == 3 && s.splits == 1);
  MOPPE_CHECK (s.apply (SaunaAction::feed));
  MOPPE_CHECK (!s.apply (SaunaAction::feed));
  MOPPE_CHECK (s.logs () == Sauna::log_capacity && s.splits == 0);
  MOPPE_CHECK (s.apply (SaunaAction::split));
  MOPPE_CHECK (s.stack == Sauna::stack_capacity - 1 && s.splits == 2);
  MOPPE_CHECK (!s.apply (SaunaAction::feed));
  MOPPE_CHECK (s.splits == 2);
  while (s.splits < Sauna::split_capacity)
    MOPPE_CHECK (s.apply (SaunaAction::split));
  const int left = s.stack;
  MOPPE_CHECK (!s.apply (SaunaAction::split) && s.stack == left);
  s.advance (120.f * u::s, sauna_celsius (-10.f));
  MOPPE_CHECK (!s.burning () && s.stones == sauna_celsius (-10.f));
  MOPPE_CHECK (s.logs () == Sauna::log_capacity);
}

MOPPE_TEST (sauna_cold_splash_draws_water_without_inventing_steam) {
  Sauna s;
  MOPPE_CHECK (!s.can (SaunaAction::refill));
  for (int i = Sauna::bucket_capacity; i > 0; --i) {
    MOPPE_CHECK (s.ladles () == i);
    MOPPE_CHECK (s.apply (SaunaAction::pour));
    MOPPE_CHECK (s.hiss == proportion_t {} && s.steam == proportion_t {});
  }
  MOPPE_CHECK (!s.apply (SaunaAction::pour));
  MOPPE_CHECK (s.water_fill () == proportion_t {});
  MOPPE_CHECK (s.apply (SaunaAction::refill));
  MOPPE_CHECK (s.water_fill () == 1.f * proportion[one]);
}

MOPPE_TEST (sauna_starter_catches_and_warms_the_upper_bench_first) {
  for (auto outside :
       { sauna_celsius (-10.f), sauna_celsius (5.f), sauna_celsius (20.f) }) {
    Sauna s;
    MOPPE_CHECK (s.apply (SaunaAction::light) && s.burning ());
    MOPPE_CHECK (!s.apply (SaunaAction::light));
    const auto starter = s.flame;
    s.advance (35.f * u::s, outside);
    MOPPE_CHECK (!s.ready () && s.flame > starter);
    MOPPE_CHECK (s.stones > s.bench && s.bench > s.air && s.air > outside);
    s.advance (30.f * u::s, outside);
    MOPPE_CHECK (s.ready () && s.logs () == 1);
    MOPPE_CHECK (s.humidity == proportion_t {});
  }
}

MOPPE_TEST (sauna_draught_banks_the_fire_and_saves_fuel) {
  Sauna s;
  MOPPE_CHECK (s.apply (SaunaAction::toggle_draft));
  MOPPE_CHECK (s.apply (SaunaAction::light));
  s.advance (60.f * u::s);
  const auto hot = warm_sauna ();
  MOPPE_CHECK (s.burning () && !s.ready () && s.flame < hot.flame);
  MOPPE_CHECK (s.logs () > hot.logs () && s.stones < hot.stones);
  MOPPE_CHECK (s.apply (SaunaAction::toggle_draft));
  s.advance (40.f * u::s);
  MOPPE_CHECK (s.ready ());
}

MOPPE_TEST (sauna_a_hot_ladle_hisses_immediately_then_reaches_the_bench) {
  Sauna s = warm_sauna ();
  const auto before = s.stones;
  MOPPE_CHECK (s.apply (SaunaAction::pour));
  MOPPE_CHECK (s.stones < before && s.ladles () == Sauna::bucket_capacity - 1);
  MOPPE_CHECK (s.hiss == 1.f * proportion[one] && s.steam == s.hiss);
  MOPPE_CHECK (s.humidity == proportion_t {});
  s.advance (1.f * u::s);
  MOPPE_CHECK (s.steam > s.hiss && s.humidity > proportion_t {});
  const auto early = s.humidity;
  s.advance (2.f * u::s);
  MOPPE_CHECK (s.humidity > early && s.steam > 0.2f * proportion[one]);
  s.advance (3.f * u::s);
  MOPPE_CHECK (s.steam < 0.1f * proportion[one] && s.hiss == proportion_t {});
  MOPPE_CHECK (s.humidity > 0.5f * proportion[one]);
  s.advance (2.f * u::s);
  MOPPE_CHECK (s.stones >= before);
}

MOPPE_TEST (sauna_rushed_ladles_exhaust_stored_heat) {
  Sauna s = warm_sauna ();
  for (int i = 0; i < Sauna::bucket_capacity; ++i) {
    s.advance (1.f * u::s);
    const auto before = s.stones;
    MOPPE_CHECK (s.apply (SaunaAction::pour) && s.stones < before);
  }
  MOPPE_CHECK (!s.ready () && s.hiss < 0.5f * proportion[one]);
  MOPPE_CHECK (!s.apply (SaunaAction::pour) && s.ladles () == 0);
  s.advance (20.f * u::s);
  MOPPE_CHECK (s.ready () && s.ladles () == 0);
}

MOPPE_TEST (sauna_an_open_door_vents_the_room_but_the_stove_recovers) {
  Sauna closed = warm_sauna ();
  MOPPE_CHECK (closed.apply (SaunaAction::pour));
  Sauna open = closed;
  MOPPE_CHECK (open.apply (SaunaAction::toggle_door));
  open.advance (6.f * u::s);
  closed.advance (6.f * u::s);
  MOPPE_CHECK (open.air < closed.air && open.bench < closed.bench);
  MOPPE_CHECK (open.humidity < 0.2f * closed.humidity);
  MOPPE_CHECK (!open.ready () && open.stones > sauna_celsius (200.f));
  MOPPE_CHECK (open.apply (SaunaAction::toggle_door));
  open.advance (10.f * u::s);
  MOPPE_CHECK (open.ready ());
}

MOPPE_TEST (sauna_a_returning_player_can_rekindle_from_coals) {
  Sauna s = warm_sauna ();
  s.advance (60.f * u::s);
  MOPPE_CHECK (!s.burning () && !s.logs () && !s.can (SaunaAction::light));
  MOPPE_CHECK (s.ready () && s.embers > 0.5f * proportion[one]);
  s.advance (60.f * u::s);
  MOPPE_CHECK (!s.ready () && s.embers > 0.1f * proportion[one]);
  Sauna late = s;
  MOPPE_CHECK (s.apply (SaunaAction::feed) && s.burning ());
  s.advance (25.f * u::s);
  MOPPE_CHECK (s.ready ());
  late.advance (960.f * u::s, sauna_celsius (-4.f));
  MOPPE_CHECK (!late.burning () && late.embers == proportion_t {});
  MOPPE_CHECK (late.bench == sauna_celsius (-4.f));
  MOPPE_CHECK (late.apply (SaunaAction::feed) && !late.burning ());
  MOPPE_CHECK (late.apply (SaunaAction::light));
}

MOPPE_TEST (sauna_elapsed_time_matches_live_play_and_copy_forks) {
  Sauna a;
  MOPPE_CHECK (a.apply (SaunaAction::light));
  Sauna b = a;
  a.advance (60.f * u::s);
  for (int frame = 0; frame < 60 * 120; ++frame)
    b.advance ((1.f / 120) * u::s);
  MOPPE_CHECK (a.air == b.air && a.bench == b.bench && a.stones == b.stones);
  MOPPE_CHECK (a.apply (SaunaAction::pour) && b.apply (SaunaAction::pour));
  a.advance (5.f * u::s);
  b.advance (-1.f * u::s);
  b.advance (std::numeric_limits<float>::infinity () * u::s);
  for (int frame = 0; frame < 5 * 60; ++frame)
    b.advance ((1.f / 60) * u::s);
  MOPPE_CHECK (a.steam == b.steam && a.humidity == b.humidity);
  MOPPE_CHECK (a.stones == b.stones && a.embers == b.embers);
  b.advance (std::numeric_limits<float>::max () * u::s);
  MOPPE_CHECK (b.stones == sauna_celsius (5.f) &&
               b.humidity == proportion_t {});
  MOPPE_CHECK (a.ready () && !b.ready ());
}
