#include <moppe/game/fishing.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/letters.hh>

#include <tests/test.hh>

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
