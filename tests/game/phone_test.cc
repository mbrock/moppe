#include <moppe/game/coins.hh>
#include <moppe/game/phone.hh>

#include <tests/test.hh>

#include <queue>
#include <set>

#include <nxtai/responses_request.hpp>

namespace {
  using namespace moppe;
  using namespace moppe::game;

  PhoneContext sample_context () {
    PhoneContext ctx;
    ctx.doing = Doing::driving (Machine::nasa_shuttle);
    ctx.speed = 880.0f * (u::km / u::h);
    ctx.altitude_agl = 3400.0f * u::m;
    ctx.elevation_asl = 3550.0f * u::m;
    ctx.nearest_place = "Vardberget";
    ctx.place_distance = 435.0f * u::m;
    ctx.dist_from_home = 5200.0f * u::m;
    ctx.clock = 11.25f * u::h;
    return ctx;
  }
}

MOPPE_TEST (phone_camera_keeps_the_draft_and_trips_once_per_photo) {
  Phone phone;
  PhoneContext ctx;
  phone.set_open (true, ctx);
  phone.text_input ("The view!");
  phone.handle_key (platform::Key::Left, true, ctx);
  MOPPE_CHECK (phone.camera () && !phone.selfie ());
  phone.handle_key (platform::Key::Space, true, ctx);
  phone.text_input (" ");
  MOPPE_CHECK (phone.selfie ());
  MOPPE_CHECK (!phone.handle_key (platform::Key::Enter, true, ctx));
  MOPPE_CHECK (phone.take_photo () && !phone.take_photo ());
  phone.handle_key (platform::Key::Escape, true, ctx);
  MOPPE_CHECK (phone.open () && !phone.camera ());
  MOPPE_CHECK (phone.draft () == "The view!");
}

MOPPE_TEST (city_previews_are_free_and_purchases_charge_once) {
  MOPPE_CHECK (balance (99) == "99 coins");
  MOPPE_CHECK (balance (100) == "$1.00");
  MOPPE_CHECK (balance (203) == "$2.03");
  Phone phone;
  PhoneContext ctx;
  ctx.has_city = true;
  phone.set_open (true, ctx);
  phone.text_input ("/city");
  const auto enter = [&] {
    return phone.handle_key (platform::Key::Enter, true, ctx);
  };
  MOPPE_CHECK (!enter ());
  for (int price = 1; price <= 3; ++price) {
    const auto item = std::size_t (price - 1);
    MOPPE_CHECK (phone.preview (ctx.city_style).active[item]);
    MOPPE_CHECK (!ctx.city_style.active[item]);
    ctx.coins = price - 1;
    MOPPE_CHECK (!enter ());
    ctx.coins = price;
    for (bool enabled : { true, false, true }) {
      const auto action = enter ();
      MOPPE_CHECK (action && action->decoration == item);
      ctx.city_style.toggle (item, ctx.coins);
      MOPPE_CHECK (ctx.coins == 0 && ctx.city_style.active[item] == enabled);
    }
    phone.handle_key (platform::Key::Down, true, ctx);
  }
}

MOPPE_TEST (taxi_keeps_bookings_out_of_chat_and_arrives_once) {
  Phone phone;
  PhoneContext ctx;
  ctx.multiplayer_online = true;
  ctx.taxi_stops = { { "Home", plan_position (15.f, 45.f) },
                     { "City", plan_position (82.f, 62.f) } };
  phone.set_open (true, ctx);
  const auto count = phone.messages ().size ();
  const auto key = [&] (platform::Key k) {
    MOPPE_CHECK (!phone.handle_key (k, true, ctx));
  };
  for (bool cancel : { true, false }) {
    phone.text_input ("/taxi");
    key (platform::Key::Enter);
    MOPPE_CHECK (phone.taxi ());
    key (platform::Key::Down);
    key (platform::Key::Enter);
    phone.tick (3.5f * u::s, ctx);
    MOPPE_CHECK (!phone.take_arrival ());
    if (cancel)
      key (platform::Key::Escape);
    phone.tick (.5f * u::s, ctx);
    const auto stop = phone.take_arrival ();
    MOPPE_CHECK (cancel ? !stop : stop && stop->at == ctx.taxi_stops[1].at);
    MOPPE_CHECK (!phone.take_arrival ());
    MOPPE_CHECK (phone.open () == cancel);
    MOPPE_CHECK (phone.messages ().size () == count);
  }
}

MOPPE_TEST (phone_solo_chat_typing_and_contextual_reply) {
  Phone phone;
  const PhoneContext ctx = sample_context ();

  MOPPE_CHECK (!phone.open ());
  phone.set_open (true, ctx);
  MOPPE_CHECK (phone.open ());
  MOPPE_CHECK (phone.messages ().size () == 1u);
  MOPPE_CHECK (phone.messages ().front ().sender == "Freja");
  MOPPE_CHECK (phone.unread_count () == 0);

  phone.text_input ("Look at the stars!X");
  phone.handle_key (platform::Key::Backspace, true, ctx);
  MOPPE_CHECK (phone.draft () == "Look at the stars!");

  const std::optional<PhoneSendEvent> ev =
    phone.handle_key (platform::Key::Enter, true, ctx);
  MOPPE_CHECK (!ev.has_value ());
  MOPPE_CHECK (phone.draft ().empty ());
  MOPPE_CHECK (phone.messages ().size () == 2u);
  MOPPE_CHECK (phone.messages ().back ().from_self);
  MOPPE_CHECK (phone.friend_typing ());

  // Step past natural typing delay so Freja replies contextually.
  for (int i = 0; i < 40; ++i)
    phone.tick (0.1f * u::s, ctx);
  MOPPE_CHECK (!phone.friend_typing ());
  MOPPE_CHECK (phone.messages ().size () == 3u);
  MOPPE_CHECK (phone.messages ().back ().sender == "Freja");
  MOPPE_CHECK (phone.messages ().back ().text.find ("3.4 km") !=
               std::string::npos);

  // Sharing a live location pin formats nearest place, vehicle, speed & height.
  phone.share_location (ctx);
  MOPPE_CHECK (phone.messages ().back ().is_location);
  MOPPE_CHECK (phone.messages ().back ().text.find ("Pin:") == 0u);
  MOPPE_CHECK (phone.messages ().back ().text.find ("Vardberget") !=
               std::string::npos);
  for (int i = 0; i < 40; ++i)
    phone.tick (0.1f * u::s, ctx);
  MOPPE_CHECK (phone.messages ().back ().sender == "Freja");
  MOPPE_CHECK (phone.messages ().back ().text.find ("orbit") !=
               std::string::npos);

  // Drawing the phone emits valid HUD geometry without requiring a font.
  render::DrawList dl;
  render::TextList text;
  phone.draw (dl, text, nullptr, 1280.0f * u::pt, 720.0f * u::pt, ctx);
  MOPPE_CHECK (!dl.vertices ().empty ());
}

MOPPE_TEST (phone_solo_turns_are_private_and_only_latest_reply_arrives) {
  std::string request;
  std::vector<std::promise<std::string>> answers;
  Phone phone ([&] (nxtai::responses::openai_responses_request turn) {
    request = openai_responses_body (turn);
    return answers.emplace_back ().get_future ();
  });
  auto ctx = sample_context ();
  ctx.multiplayer_online = true;
  phone.send_message ("crew secret", ctx);
  phone.receive_peer_message (
    "Freja", ctx.self_jacket, "peer secret", ctx.clock);
  MOPPE_CHECK (answers.empty ());
  ctx.multiplayer_online = false;
  phone.set_open (true, ctx);
  phone.text_input ("Call me Skipper");
  phone.handle_key (platform::Key::Enter, true, ctx);
  phone.set_open (false, ctx);
  answers.at (0).set_value ("Hej Skipper!");
  phone.tick (2.f * u::s, ctx);
  MOPPE_CHECK (phone.messages ().back ().text == "Hej Skipper!");
  MOPPE_CHECK (phone.unread_count () == 1);

  ctx = {};
  ctx.nearest_place = "Åsby";
  ctx.fish_total = 2;
  phone.remember ("Kept a fish");
  phone.share_location (ctx);
  phone.send_message ("Back from the shuttle. What can I cook?", ctx);
  MOPPE_CHECK (request.find ("secret") == std::string::npos);
  MOPPE_CHECK (request.contains ("Call me Skipper"));
  MOPPE_CHECK (request.contains ("Hej Skipper!"));
  MOPPE_CHECK (request.contains ("Vardberget"));
  MOPPE_CHECK (request.contains ("Åsby"));
  MOPPE_CHECK (request.contains ("Kept a fish"));
  answers.at (1).set_value ("Too late");
  phone.tick (2.f * u::s, ctx);
  MOPPE_CHECK (phone.friend_typing ());
  answers.at (2).set_value ("");
  ctx.fish_total = 0;
  phone.tick (1.f * u::s, ctx);
  MOPPE_CHECK (phone.messages ().back ().text.starts_with ("[Offline] Fish"));
  phone.send_message ("Goodbye", ctx);
  phone.reset_for_new_world ();
  answers.at (3).set_value ("Wrong world");
  phone.tick (2.f * u::s, ctx);
  MOPPE_CHECK (phone.messages ().back ().text == "Goodbye");
  phone.send_message ("Hello", ctx);
  MOPPE_CHECK (!request.contains ("Skipper"));
  ctx.multiplayer_online = true;
  phone.tick (2.f * u::s, ctx);
  MOPPE_CHECK (!phone.friend_typing ());
  MOPPE_CHECK (phone.messages ().back ().text == "Hello");
}

MOPPE_TEST (phone_multiplayer_chat_and_unread_notifications) {
  Phone phone;
  PhoneContext ctx = sample_context ();
  ctx.multiplayer_online = true;
  ctx.peers.push_back (PhonePeerInfo {
    .player = 99u,
    .name = "Green jacket",
    .jacket = DisplayColor (0.20f, 0.72f, 0.36f),
    .doing = Doing::on_foot (),
    .distance = 180.0f * u::m,
  });

  // Incoming message while closed increments unread counter and draws toast.
  phone.receive_peer_message ("Green jacket",
                              DisplayColor (0.20f, 0.72f, 0.36f),
                              "Meet me by the launchpad!",
                              10.5f * u::h);
  MOPPE_CHECK (phone.unread_count () == 1);
  phone.tick (0.35f * u::s, ctx);
  render::DrawList toast_dl;
  render::TextList toast_text;
  phone.draw (
    toast_dl, toast_text, nullptr, 1280.0f * u::pt, 720.0f * u::pt, ctx);
  MOPPE_CHECK (!toast_dl.vertices ().empty ());

  // Opening the phone clears unread count; sending emits a wire PhoneSendEvent
  // and does not trigger solo Freja auto-replies while real peers are online.
  phone.set_open (true, ctx);
  MOPPE_CHECK (phone.unread_count () == 0);
  const std::optional<PhoneSendEvent> sent =
    phone.send_message ("On my way!", ctx);
  MOPPE_CHECK (sent.has_value ());
  MOPPE_CHECK (sent->seq == 1u);
  MOPPE_CHECK (sent->text == "On my way!");
  MOPPE_CHECK (!phone.friend_typing ());

  // Escape closes the phone cleanly.
  phone.handle_key (platform::Key::Escape, true, ctx);
  MOPPE_CHECK (!phone.open ());
}

MOPPE_TEST (phone_preserves_utf8_boundaries_at_draft_limit) {
  Phone phone;
  const PhoneContext ctx = sample_context ();
  phone.set_open (true, ctx);

  // Fill to max_draft_bytes - 1, then type a 2-byte Swedish letter ("å"):
  // it must not be split into a lone leading byte.
  const std::string fill (Phone::max_draft_bytes - 1u, 'a');
  phone.text_input (fill.c_str ());
  phone.text_input ("\xC3\xA5");
  MOPPE_CHECK (phone.draft ().size () == Phone::max_draft_bytes - 1u);

  // Direct send_message truncation must also cut cleanly before the 2-byte
  // char.
  const std::string over = fill + "\xC3\xA5" + "z";
  phone.send_message (over, ctx);
  MOPPE_CHECK (phone.messages ().back ().text.size () ==
               Phone::max_draft_bytes - 1u);

  // Stray UTF-8 continuation bytes are rejected by text_input.
  Phone stray;
  stray.set_open (true, ctx);
  stray.text_input ("\x80\xC3\xA5\xBF");
  MOPPE_CHECK (stray.draft () == "\xC3\xA5");
}

MOPPE_TEST (phone_guards_nan_inputs_peer_truncation_and_tiny_viewports) {
  Phone phone;
  PhoneContext ctx = sample_context ();
  ctx.place_distance = 999.6f * u::m;
  const std::string pin = Phone::format_location_pin (ctx);
  MOPPE_CHECK (pin.find ("1.0 km") != std::string::npos);

  const seconds_t nan_s = seconds (std::numeric_limits<float>::quiet_NaN ());
  const platform::wheel_travel_t nan_scroll =
    std::numeric_limits<float>::quiet_NaN () * wheel_travel[one];
  PhoneContext bad_ctx = ctx;
  bad_ctx.clock = std::numeric_limits<float>::quiet_NaN () * u::h;
  bad_ctx.speed = std::numeric_limits<float>::quiet_NaN () * (u::km / u::h);
  bad_ctx.place_distance = std::numeric_limits<float>::quiet_NaN () * u::m;
  bad_ctx.altitude_agl = -50.0f * u::m;

  // Oversized peer message and empty sender are sanitized cleanly.
  const std::string huge (Phone::max_draft_bytes + 80u, 'x');
  phone.receive_peer_message (
    "   ", DisplayColor (0.3f, 0.5f, 0.8f), huge, bad_ctx.clock);
  MOPPE_CHECK (phone.messages ().size () == 1u);
  MOPPE_CHECK (phone.messages ().back ().sender == "Friend");
  MOPPE_CHECK (phone.messages ().back ().text.size () ==
               Phone::max_draft_bytes);

  // Toast draw on tiny viewport and zero/NaN viewport must not crash.
  phone.tick (0.3f * u::s, bad_ctx);
  render::DrawList dl;
  render::TextList text;
  phone.draw (dl, text, nullptr, 0.0f * u::pt, 720.0f * u::pt, bad_ctx);
  MOPPE_CHECK (dl.vertices ().empty ());
  phone.draw (dl, text, nullptr, 60.0f * u::pt, 60.0f * u::pt, bad_ctx);
  MOPPE_CHECK (!dl.vertices ().empty ());

  // Non-finite/negative tick dt and non-finite scroll do not poison state.
  phone.set_open (true, bad_ctx);
  phone.tick (nan_s, bad_ctx);
  phone.tick (-1.0f * u::s, bad_ctx);
  phone.handle_pointer_scroll (nan_scroll);
  phone.tick (0.5f * u::s, bad_ctx);
  MOPPE_CHECK (phone.visible ());

  render::DrawList open_dl;
  render::TextList open_text;
  phone.draw (
    open_dl, open_text, nullptr, 1280.0f * u::pt, 720.0f * u::pt, bad_ctx);
  MOPPE_CHECK (!open_dl.vertices ().empty ());
}

MOPPE_TEST (phone_goals_keep_drafts_and_unread_messages) {
  using platform::Key;
  Phone phone;
  const auto ctx = sample_context ();
  phone.set_open (true, ctx);
  phone.text_input ("Meet at the jetty");
  phone.handle_key (Key::Right, true, ctx);
  phone.text_input ("extra");
  MOPPE_CHECK (!phone.handle_key (Key::Enter, true, ctx));
  phone.receive_peer_message ("Rider", ctx.self_jacket, "Hi", ctx.clock);
  MOPPE_CHECK (phone.unread_count () == 1);
  phone.handle_key (Key::Tab, true, ctx);
  MOPPE_CHECK (phone.unread_count () == 0);
  MOPPE_CHECK (phone.draft () == "Meet at the jetty");
}

MOPPE_TEST (phone_games_keep_chat_and_dispatch_separate) {
  using platform::Key;
  Phone phone;
  const auto ctx = sample_context ();
  phone.set_open (true, ctx);
  phone.text_input ("hello");
  phone.handle_key (Key::Tab, true, ctx);
  phone.text_input ("er ");
  MOPPE_CHECK (!phone.handle_key (Key::Enter, true, ctx));
  MOPPE_CHECK (phone.draft () == "hello");
  phone.receive_peer_message (
    "Crew", ctx.self_jacket, "OPS [3,4] fire", ctx.clock);
  MOPPE_CHECK (phone.unread_count () == 1);
  MOPPE_CHECK (!phone.handle_key (Key::Tab, true, ctx));
  MOPPE_CHECK (phone.unread_count () == 0);
  const auto reply = phone.handle_key (Key::Tab, true, ctx);
  MOPPE_CHECK (reply && reply->accepted_pin);
  MOPPE_CHECK (phone.draft () == "hello");
}

MOPPE_TEST (glow_steers_by_touch_pauses_and_has_a_winning_route) {
  using platform::Key;
  Arcade game;
  const Arcade::Area area { {}, {}, 270.f * u::pt, 372.f * u::pt };
  for (int i = 0; i < 2; ++i)
    game.click (area, 255.f * u::pt, 15.f * u::pt);
  MOPPE_CHECK (game.game () == Arcade::Game::glow);
  game.click (area, 245.f * u::pt, 195.f * u::pt);
  game.tick (.23f * u::s);
  MOPPE_CHECK (game.player () == 41 && game.moves () == 1);
  game.key (Key::E);
  MOPPE_CHECK (game.game () == Arcade::Game::lights);
  game.tick (.46f * u::s);
  game.key (Key::Q);
  MOPPE_CHECK (game.player () == 41);
  game.key (Key::R);
  MOPPE_CHECK (game.player () == 40 && game.moves () == 0);
  constexpr std::string_view route =
    "RDDLDLLLUURRULURURURRRDDLDDRDDLRUULLUURRUULLLDLDLLUUR";
  for (char step : route) {
    MOPPE_CHECK (!game.finished ());
    game.key (step == 'R'   ? Key::Right
              : step == 'L' ? Key::Left
              : step == 'U' ? Key::Up
                            : Key::Down);
    game.tick (.23f * u::s);
  }
  MOPPE_CHECK (game.finished ());
  for (int i = 0; i < 81; ++i)
    MOPPE_CHECK (game.visible_tile (i) <= 0);
}

MOPPE_TEST (arcade_puzzles_and_computer_opponent) {
  using platform::Key;
  Arcade games;
  const Arcade::Area area {
    0.f * u::pt, 0.f * u::pt, 240.f * u::pt, 342.f * u::pt
  };
  auto pick = [&] (int i, int size = 60) {
    games.click (area,
                 float (size / 2 + i % (240 / size) * size) * u::pt,
                 float (60 + size / 2 + i / (240 / size) * size) * u::pt);
  };
  games.click (area, 15.f * u::pt, 15.f * u::pt);
  MOPPE_CHECK (games.game () == Arcade::Game::lights);
  std::array<int, 16> before;
  for (int i = 0; i < 16; ++i)
    before[i] = games.visible_tile (i);
  games.key (Key::Enter);
  for (int i = 0; i < 16; ++i)
    MOPPE_CHECK ((before[i] != games.visible_tile (i)) ==
                 (i == 0 || i == 1 || i == 4));
  games.key (Key::E);
  MOPPE_CHECK (games.game () == Arcade::Game::pairs);
  std::array<int, 9> first;
  first.fill (-1);
  for (int i = 0; i < 16; ++i) {
    pick (i);
    auto& other = first.at (games.visible_tile (i));
    if (other < 0)
      other = i;
    else if (!games.visible_tile (other)) {
      pick (i);
      pick (other);
    }
  }
  MOPPE_CHECK (games.finished ());
  games.click (area, 200.f * u::pt, 15.f * u::pt);
  MOPPE_CHECK (games.game () == Arcade::Game::three);
  pick (0, 80);
  MOPPE_CHECK (games.visible_tile (4) == 2);
  pick (4, 80);
  MOPPE_CHECK (games.moves () == 1);
  pick (1, 80);
  MOPPE_CHECK (games.visible_tile (2) == 2);
  pick (8, 80);
  MOPPE_CHECK (games.finished () && games.visible_tile (6) == 2);
  games.key (Key::R);
  MOPPE_CHECK (!games.finished () && games.moves () == 0);
  games.key (Key::E);
  MOPPE_CHECK (games.game () == Arcade::Game::grove);
  games.click (area, 15.f * u::pt, 15.f * u::pt);
  MOPPE_CHECK (games.game () == Arcade::Game::lights);
  MOPPE_CHECK (games.moves () == 1);
}

namespace {
  constexpr Arcade::Area island_area {
    0.f * u::pt, 0.f * u::pt, 250.f * u::pt, 352.f * u::pt
  };

  void tap_island (Arcade& game, int i) {
    game.click (island_area,
                float (125 + 25 * (i % 5 - i / 5)) * u::pt,
                float (180 + 18 * (i % 5 + i / 5 - 4)) * u::pt);
  }

  // Try the 70 shortest routes across the island using only visible tiles.
  bool can_connect (Arcade game, int at = 0, int incoming = 0) {
    if (game.finished ())
      return true;
    if (at == 24)
      return false;
    for (int step : { 1, 5 }) {
      if ((step == 1 && at % 5 == 4) || at + step > 24)
        continue;
      Arcade branch = game;
      if (game.game () == Arcade::Game::span) {
        if (!game.visible_tile (at))
          tap_island (branch, at);
      } else if (at) {
        const int ports = incoming | (step == 1 ? 2 : 4);
        for (int n = 0; n < 4 && branch.visible_tile (at) != ports; ++n)
          tap_island (branch, at);
        if (!branch.finished () && branch.visible_tile (at) != ports)
          continue;
      }
      if (can_connect (branch, at + step, step == 1 ? 8 : 1))
        return true;
    }
    return false;
  }

  bool can_walk_to_win (const Arcade& game) {
    using platform::Key;
    std::queue<Arcade> todo;
    std::set<std::pair<int, unsigned>> seen;
    todo.push (game);
    while (!todo.empty ()) {
      Arcade state = std::move (todo.front ());
      todo.pop ();
      if (state.finished ())
        return true;
      unsigned items = 0;
      for (int i = 0; i < 25; ++i)
        if (state.visible_tile (i) == 2)
          items |= 1u << i;
      if (!seen.emplace (state.player (), items).second)
        continue;
      for (auto k : { Key::Up, Key::Right, Key::Down, Key::Left }) {
        Arcade next = state;
        next.key (k);
        if (next.moves () > state.moves ())
          todo.push (std::move (next));
      }
    }
    return false;
  }
}

MOPPE_TEST (arcade_islands_build_dig_and_switch_pages) {
  using platform::Key;
  Arcade game;
  for (int i = 0; i < 25; ++i) {
    const int v = game.visible_tile (i);
    tap_island (game, i);
    MOPPE_CHECK (game.visible_tile (i) == (v + 1) % 5);
  }
  game.key (Key::B);
  tap_island (game, 12);
  tap_island (game, 12);
  MOPPE_CHECK (game.elevation (12) == 2);
  game.click (island_area, 228.f * u::pt, 288.f * u::pt);
  game.click (island_area, 125.f * u::pt, 166.f * u::pt);
  MOPPE_CHECK (game.elevation (12) == 1);
  game.click (island_area, 22.f * u::pt, 288.f * u::pt);
  tap_island (game, 12);
  MOPPE_CHECK (!game.elevation (12) && !game.visible_tile (12));
  game.key (Key::E);
  MOPPE_CHECK (game.game () == Arcade::Game::dig);
  for (int i = 0; i < 25; ++i)
    MOPPE_CHECK (game.visible_tile (i) == -1);
  tap_island (game, 12);
  tap_island (game, 12);
  MOPPE_CHECK (game.moves () == 1);
  for (int i = 0; i < 25; ++i)
    tap_island (game, i);
  MOPPE_CHECK (game.finished () && game.moves () <= 16);
  game.click (island_area, 235.f * u::pt, 15.f * u::pt);
  MOPPE_CHECK (game.game () == Arcade::Game::push);
  game.click (island_area, 15.f * u::pt, 15.f * u::pt);
  MOPPE_CHECK (game.game () == Arcade::Game::dig && game.finished ());
}

MOPPE_TEST (arcade_generated_islands_have_playable_solutions) {
  using platform::Key;
  Arcade game;
  game.key (Key::E);
  for (auto which : { Arcade::Game::span,
                      Arcade::Game::ice,
                      Arcade::Game::push,
                      Arcade::Game::flow }) {
    game.key (Key::E);
    MOPPE_CHECK (game.game () == which);
    for (int n = 0; n < 12; ++n) {
      MOPPE_CHECK (!game.finished () && !game.moves ());
      if (which == Arcade::Game::span || which == Arcade::Game::flow) {
        MOPPE_CHECK (can_connect (game));
      } else {
        MOPPE_CHECK (can_walk_to_win (game));
        const int start = game.player ();
        for (int x : { 22, 228 })
          for (int y : { 82, 288 })
            if (!game.moves ())
              game.click (island_area, float (x) * u::pt, float (y) * u::pt);
        MOPPE_CHECK (game.moves () == 1 && game.player () != start);
        game.key (Key::Backspace);
        MOPPE_CHECK (!game.moves () && game.player () == start);
      }
      game.key (Key::R);
    }
  }
}
