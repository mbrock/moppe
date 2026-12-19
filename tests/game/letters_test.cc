#include <moppe/game/directions.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/letters.hh>
#include <moppe/shared/fishing.hh>

#include <tests/test.hh>

#include <array>
#include <initializer_list>

using namespace moppe;

MOPPE_TEST (the_first_fish_releases_the_veto_and_withdraws_the_strike) {
  using namespace game;
  for (auto mode : { Reading::reel,
                     Reading::alternate,
                     Reading::quiet,
                     Reading::close_ups }) {
    GameLogicState state {};
    state.m_doing = Doing::on_foot ();
    auto& line = state.m_fishing.line;
    Letters book;
    book.carry (Letter::cork, mode, state);
    cast_line (line,
               position ({}),
               position (Vec3 (0, 0, 10)),
               Waters::still,
               false,
               state.m_total_time);
    int attempts = 0, pressed = 0;
    for (int tick = 0; tick < 60 * 45; ++tick) {
      auto& now = state.m_total_time;
      now += 1. / 60. * si::second;
      InputFrame input;
      input.use = line.phase == Line::Phase::biting &&
                  seconds_between (now, line.since) > .4f * u::s;
      if (input.use)
        ++attempts;
      book.direct (state, input);
      if (input.use) {
        MOPPE_CHECK (line.phase == Line::Phase::biting);
        ++pressed;
      }
      tend_line (state.m_fishing, now, input.use);
      book.observe (state);
      if (book.finished ()) {
        MOPPE_CHECK (book.filming () == (mode != Reading::quiet));
        break;
      }
    }
    const auto letter = book.read ()[0];
    MOPPE_CHECK (book.finished () && pressed == 1);
    // Many ticks of button intent in the missed window must leave
    // no pending strike for the next tick.
    MOPPE_CHECK (mode == Reading::reel ? attempts > 1 : attempts == 1);
    MOPPE_CHECK (state.m_fishing.creel.kept () == 1);
    MOPPE_CHECK (line.casts == (mode == Reading::reel ? 2 : 1));
    MOPPE_CHECK (letter.reply.contains (fish_name (line.fish.kind)));
    MOPPE_CHECK (letter.reply.contains ("let one go") ==
                 (mode == Reading::reel));
    book.dismiss ();
    MOPPE_CHECK (book.filming () == book.reel ());
    book.put_back ();
    MOPPE_CHECK (!book.carried () && book.read ()[0].reply == letter.reply);
    book.reset ();
    MOPPE_CHECK (book.read ()[0].reply.empty ());
  }
}

MOPPE_TEST (letters_can_be_put_away_during_a_veto) {
  using namespace game;
  GameLogicState state {};
  Letters letters;
  for (int n = 0; n < 20; ++n) {
    auto& line = state.m_fishing.line;
    line.phase = Line::Phase::biting;
    letters.carry (Letter::cork, Reading::reel, state);
    InputFrame input { .use = true };
    letters.direct (state, input);
    MOPPE_CHECK (!input.use);
    letters.carry (Letter::pan, Reading::quiet, state);
    letters.direct (state, input);
    MOPPE_CHECK (!input.use && !letters.finished ());
    MOPPE_CHECK (!letters.read ()[0].carried && letters.read ()[1].carried);
  }
}

MOPPE_TEST (letters_distinguish_a_manual_toss_a_lazy_cook_and_a_burnt_pan) {
  using namespace game;
  for (int choice : { 0, 1, 2 }) {
    GameLogicState state {};
    auto& camp = state.m_camp;
    camp.ate_time = play_time (-1.);
    camp.pan.on = true;
    camp.pan.since = state.m_total_time;
    state.m_doing = Doing::on_foot ();
    Letters book;
    book.carry (Letter::pan, Reading::close_ups, state);
    book.observe (state);
    MOPPE_CHECK (!book.finished ());
    state.m_total_time = play_time (4.);
    InputFrame frame;
    book.direct (state, frame);
    MOPPE_CHECK (!frame.use);
    if (choice == 0)
      camp.pan.turn_at = 4.f * u::s;
    book.observe (state);
    MOPPE_CHECK (book.filming () == (choice == 0));
    state.m_total_time = play_time (10.);
    book.observe (state);
    MOPPE_CHECK (!book.filming () && !book.finished ());
    camp.pan.on = false;
    camp.ate_cooked = (choice == 2 ? 2.f : 1.f) * proportion[one];
    camp.ate_time = state.m_total_time;
    book.observe (state);
    MOPPE_CHECK (book.finished ());
    const auto reply = book.read ()[1].reply;
    MOPPE_CHECK (reply.contains (choice == 0   ? "tossed"
                                 : choice == 1 ? "cook"
                                               : "black"));
  }
}

MOPPE_TEST (letters_watch_the_sun_cross_six_while_in_the_hammock) {
  using namespace game;
  for (bool stayed : { true, false }) {
    GameLogicState state {};
    auto& camp = state.m_camp;
    state.m_day_hours = clock_time (23.);
    Letters book;
    book.carry (Letter::dawn, Reading::quiet, state);
    camp.place_rest.kind = PlaceRest::Kind::bench;
    camp.hung = camp.resting = true;
    book.observe (state);
    camp.resting = false;
    book.observe (state);
    MOPPE_CHECK (!book.finished ());
    camp.place_rest.kind = PlaceRest::Kind::none;
    camp.resting = true;
    book.observe (state);
    state.m_day_hours = clock_time (25.);
    book.observe (state);
    MOPPE_CHECK (book.shot () == Letters::Shot::sky);
    state.m_day_hours = clock_time (stayed ? 30.1 : 29.99);
    book.observe (state);
    MOPPE_CHECK (!book.finished ());
    camp.resting = false;
    book.observe (state);
    MOPPE_CHECK (book.finished ());
    MOPPE_CHECK (book.read ()[2].reply.contains ("sun came up") == stayed);
  }
}

MOPPE_TEST (letters_play_a_real_toss_only_in_the_authored_take) {
  using namespace game;
  for (auto mode : { Reading::alternate,
                     Reading::reel,
                     Reading::quiet,
                     Reading::close_ups }) {
    Letters book;
    GameLogicState state {};
    book.carry (Letter::pan, mode, state);
    auto& pan = state.m_camp.pan;
    pan.on = true;
    pan.since = state.m_total_time;
    book.observe (state);
    state.m_total_time = play_time (4.1);
    InputFrame input;
    book.direct (state, input);
    MOPPE_CHECK (input.use == (mode == Reading::reel));
    input = {};
    book.direct (state, input);
    MOPPE_CHECK (!input.use);
    state.m_total_time = play_time (11.5);
    book.direct (state, input);
    MOPPE_CHECK (input.use == book.reel ());
    MOPPE_CHECK (!book.finished ());
  }
}

namespace {
  using namespace game;
  constexpr auto card = std::size_t (Letter::postcard);

  std::shared_ptr<const PostedRoute>
  letter_route (const char* name = "Ulvfors", meters_t from = 880.f * u::m) {
    auto route = std::make_shared<PostedRoute> ();
    route->name = name;
    route->distance = 125.f * u::m;
    route->line.points = {
      plan_position (from, 10.f * u::m),
      plan_position (from + route->distance, 10.f * u::m),
    };
    route->place = plan_position (from + route->distance, 60.f * u::m);
    return route;
  }

  Passage roadside () {
    return { plan_position (5, 10),
             plan_extent (1000.f * u::m, 1000.f * u::m),
             {} };
  }
}

MOPPE_TEST (an_unnamed_stop_does_not_address_or_redirect_a_postcard) {
  GameLogicState state {};
  Letters letters;
  auto visit = roadside ();
  const auto stop = letter_route ("");
  letters.carry (Letter::postcard, Reading::quiet, state, stop);
  letters.observe (state, &visit);
  state.m_total_time = play_time (2.);
  letters.observe (state, &visit);
  MOPPE_CHECK (!letters.finished () && letters.destination ().empty ());
  const auto place = letter_route ("Ålstad", 200.f * u::m);
  letters.address (place);
  letters.address (stop);
  letters.observe (state, &visit);
  state.m_total_time = play_time (5.);
  letters.observe (state, &visit);
  MOPPE_CHECK (!letters.finished () && letters.read ()[card].route == place);
  visit.here = plan_position (325, 10);
  letters.observe (state, &visit);
  state.m_total_time = play_time (6.);
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.finished () && letters.destination () == "Ålstad");
}

MOPPE_TEST (the_postcard_requires_a_stop_in_the_place_on_the_board) {
  GameLogicState state {};
  Letters letters;
  auto visit = roadside ();
  auto tick = [&] (play_time_t at) {
    state.m_total_time = at;
    letters.observe (state, &visit);
  };
  letters.carry (Letter::postcard, Reading::quiet, state);
  letters.address (std::make_shared<PostedRoute> ());
  tick (play_time (0.));
  tick (play_time (2.));
  MOPPE_CHECK (!letters.finished () && letters.destination ().empty ());
  letters.address (letter_route ());
  visit.speed = 8.f * u::m / u::s;
  tick (play_time (3.));
  visit.here = plan_position (52, 10);
  visit.speed = {};
  tick (play_time (4.));
  tick (play_time (25.));
  MOPPE_CHECK (!letters.finished ());
  // Walking to the actual landmark is good too. A pause cut short
  // by a second burst of movement cannot contribute to this stop.
  visit.here = plan_position (5, 59);
  tick (play_time (26.));
  tick (play_time (26.54));
  visit.speed = .8f * u::m / u::s;
  tick (play_time (26.57));
  visit.speed = {};
  tick (play_time (27.));
  tick (play_time (27.4));
  MOPPE_CHECK (!letters.finished ());
  tick (play_time (27.6));
  MOPPE_CHECK (letters.finished () && !letters.filming ());
  MOPPE_CHECK (letters.read ()[card].reply.contains ("quiet"));
}

MOPPE_TEST (the_postcard_trace_distinguishes_a_veto_a_skip_and_a_reply) {
  using Step = Letters::PostcardStep;
  const auto first = letter_route ();
  const auto second = letter_route ("Ålstad", 200.f * u::m);
  GameLogicState state {};
  auto visit = roadside ();
  std::array<Step, 24> log {};
  std::size_t count = 0;
  Letters letters ([&] (const Step& entry) { log.at (count++) = entry; });
  auto tick = [&] (play_time_t at) {
    state.m_total_time = at;
    letters.observe (state, &visit);
  };
  std::size_t cursor = 0;
  const auto expect = [&] (const auto& route,
                           play_time_t when,
                           std::initializer_list<Step::Kind> sequence) {
    for (auto kind : sequence) {
      MOPPE_CHECK (cursor < count);
      const auto& entry = log.at (cursor++);
      MOPPE_CHECK (entry.kind == kind && entry.route == route);
      MOPPE_CHECK (entry.when == when);
    }
    MOPPE_CHECK (cursor == count);
  };

  letters.carry (Letter::postcard, Reading::quiet, state, first);
  visit.speed = 8.f * u::m / u::s;
  tick (play_time (0.));
  expect (first,
          play_time (0.),
          { Step::addressed,
            Step::entered,
            Step::requested,
            Step::waiting_for_rest });
  visit.here = plan_position (52, 10);
  tick (play_time (1.));
  expect (
    first, play_time (1.), { Step::left, Step::skipped, Step::withdrawn });
  visit.speed = {};
  tick (play_time (2.));
  tick (play_time (1200.));
  MOPPE_CHECK (cursor == count && !letters.finished ());

  visit = roadside ();
  tick (play_time (1201.));
  expect (first,
          play_time (1201.),
          { Step::entered, Step::requested, Step::waiting_for_rest });
  letters.address (second);
  MOPPE_CHECK (log.at (cursor).kind == Step::addressed);
  MOPPE_CHECK (log.at (cursor++).route == second);
  expect (first, play_time (1201.), { Step::skipped, Step::withdrawn });

  visit.here = plan_position (325, 10);
  tick (play_time (1202.));
  expect (second,
          play_time (1202.),
          { Step::entered, Step::requested, Step::waiting_for_rest });
  tick (play_time (1203.));
  tick (play_time (1204.));
  expect (second,
          play_time (1203.),
          { Step::settled, Step::skipped, Step::selected, Step::written });
  MOPPE_CHECK (letters.finished () && letters.read ()[card].route == second);
}

MOPPE_TEST (changing_the_address_withdraws_a_pending_postmark) {
  Letters letters;
  GameLogicState state {};
  letters.carry (Letter::postcard, Reading::quiet, state);
  auto visit = roadside ();
  letters.address (letter_route ());
  visit.bridge = true;
  letters.observe (state, &visit);
  const auto second = letter_route ("Ålstad", 200.f * u::m);
  state.m_total_time = play_time (.51);
  letters.address (second);
  visit.bridge = false;
  letters.observe (state, &visit);
  state.m_total_time = play_time (5.);
  letters.observe (state, &visit);
  MOPPE_CHECK (!letters.finished ());
  MOPPE_CHECK (letters.read ()[card].next.contains ("Ålstad"));
  visit.here = plan_position (325, 10);
  letters.observe (state, &visit);
  MOPPE_CHECK (!letters.finished ());
  state.m_total_time = play_time (6.);
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.finished ());
  const auto page = letters.read ()[card];
  MOPPE_CHECK (page.reply.contains ("Ålstad"));
  MOPPE_CHECK (page.route == second && page.reply.contains ("quiet"));
  letters.address (letter_route ());
  MOPPE_CHECK (letters.destination () == "Ålstad");
  letters.put_back ();
  MOPPE_CHECK (letters.read ()[card].route == second);
  letters.carry (Letter::postcard, Reading::quiet, state, second);
  MOPPE_CHECK (letters.destination ().empty ());
  letters.carry (Letter::postcard, Reading::quiet, state, letter_route ());
  MOPPE_CHECK (letters.destination () == "Ulvfors");
  MOPPE_CHECK (letters.read ()[card].reply.empty ());
  letters.put_back ();
  MOPPE_CHECK (letters.read ()[card].reply == page.reply);
  letters.reset ();
  MOPPE_CHECK (!letters.read ()[card].route);
}

MOPPE_TEST (a_postcard_remembers_real_traffic_and_a_bridge_across_the_seam) {
  Letters letters;
  GameLogicState state {};
  state.m_doing = Doing::driving (Machine::bike);
  state.m_day_hours = clock_time (26.25);
  letters.carry (Letter::postcard, Reading::close_ups, state);
  letters.address (letter_route ());
  auto visit = roadside ();
  visit.here = plan_position (893, 10);
  visit.waiting = true;
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.shot () == Letters::Shot::yielding);
  state.m_total_time = play_time (6.);
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.shot () == Letters::Shot::waiting);
  visit.waiting = false;
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.shot () == Letters::Shot::rolling);
  visit.here = plan_position (954, 10);
  visit.bridge = true;
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.shot () == Letters::Shot::crossing);
  MOPPE_CHECK (!letters.filming ());
  visit = roadside ();
  state.m_total_time = play_time (16.);
  letters.observe (state, &visit);
  state.m_total_time = play_time (17.);
  letters.observe (state, &visit);
  MOPPE_CHECK (letters.finished () && letters.filming () && letters.cut ());
  MOPPE_CHECK (letters.shot () == Letters::Shot::arrival);
  const auto reply = letters.read ()[card].reply;
  MOPPE_CHECK (reply.contains ("Ulvfors, 02.15"));
  MOPPE_CHECK (reply.contains ("bridge") && reply.contains ("waited"));
  MOPPE_CHECK (letters.note ().contains ("Ulvfors"));
  MOPPE_CHECK (letters.caption ().contains ("bridge") &&
               reply.ends_with (letters.caption ()));
  state.m_total_time = play_time (19.4);
  letters.observe (state, &visit);
  MOPPE_CHECK (!letters.filming () && letters.cut ());
}

MOPPE_TEST (the_road_take_never_supplies_input_or_stamps_an_overflight) {
  Letters letters;
  GameLogicState state {};
  auto visit = roadside ();
  auto tick = [&] (play_time_t at) {
    state.m_total_time = at;
    InputFrame frame { .use = true };
    letters.direct (state, frame);
    MOPPE_CHECK (frame.use);
    letters.observe (state, &visit);
  };
  letters.carry (Letter::postcard, Reading::reel, state);
  letters.address (letter_route ());
  visit.near_ground = false;
  tick (play_time (0.));
  tick (play_time (5.));
  visit.near_ground = true;
  visit.waiting = true;
  tick (play_time (7.));
  tick (play_time (9.));
  MOPPE_CHECK (!letters.finished ());
  visit.waiting = false;
  tick (play_time (10.));
  MOPPE_CHECK (!letters.finished ());
  tick (play_time (11.));
  tick (play_time (20.));
  MOPPE_CHECK (letters.finished () && letters.filming ());
}
