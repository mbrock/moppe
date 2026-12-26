#include <moppe/game/companion.hh>
#include <moppe/game/phone.hh>
#include <moppe/game/programming_terminal.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>

namespace {
  namespace programming_terminal_test_parts {
    using namespace moppe;
    using namespace moppe::game;

    TerminalContext sample_terminal_context () {
      TerminalContext ctx;
      ctx.radar_origin = position (Vec3 (0.0f, 10.0f, 0.0f));
      ctx.player_position = position (Vec3 (0.0f, 14.0f, 0.0f));
      ctx.period = plan_extent (10000.0f * u::m, 10000.0f * u::m);
      ctx.clock = 9.5f * u::h;
      ctx.world_seed = 42u;
      ctx.animal_count = 36;
      ctx.mushroom_count = 180;

      ctx.contacts.push_back (RadarContact {
        .id = "machine:plane",
        .name = "Plane",
        .detail = "Aircraft / spacecraft transponder",
        .category = RadarCategory::vehicles,
        .world_position = position (Vec3 (800.0f, 42.0f, -600.0f)),
        .offset_from_radar = plan_displacement (800.0f * u::m, -600.0f * u::m),
        .distance = 1000.0f * u::m,
        .bearing = ProgrammingTerminal::compass_bearing (
          plan_displacement (800.0f * u::m, -600.0f * u::m)),
        .color = DisplayColor (0.20f, 0.98f, 0.88f),
      });
      ctx.contacts.push_back (RadarContact {
        .id = "herd:moose",
        .name = "Moose (3)",
        .detail = "Wild herd biosignature",
        .category = RadarCategory::wildlife,
        .world_position = position (Vec3 (-250.0f, 18.0f, -320.0f)),
        .offset_from_radar = plan_displacement (-250.0f * u::m, -320.0f * u::m),
        .distance = 406.0f * u::m,
        .bearing = ProgrammingTerminal::compass_bearing (
          plan_displacement (-250.0f * u::m, -320.0f * u::m)),
        .color = DisplayColor (1.00f, 0.78f, 0.28f),
      });
      ctx.contacts.push_back (RadarContact {
        .id = "fire:0",
        .name = "Forest fire (8 trees)",
        .detail = "Thermal wildfire signature",
        .category = RadarCategory::nature,
        .world_position = position (Vec3 (120.0f, 12.0f, 220.0f)),
        .offset_from_radar = plan_displacement (120.0f * u::m, 220.0f * u::m),
        .distance = 250.6f * u::m,
        .bearing = ProgrammingTerminal::compass_bearing (
          plan_displacement (120.0f * u::m, 220.0f * u::m)),
        .color = DisplayColor (1.00f, 0.36f, 0.16f),
      });
      return ctx;
    }
  }
}

MOPPE_TEST (radar_panel_follows_live_contacts_and_keyboard_detail_is_local) {
  using namespace programming_terminal_test_parts;
  struct ScreenRenderer final : test::TextRenderer {
    float scene_focal_pixels () const override {
      return 800;
    }
  } renderer;
  StationInstruments station;
  station.load (renderer);
  station.panels.push_back ({ Mat4::identity (), .50f * u::m, .30f * u::m, 0 });
  station.keyboards.push_back (Mat4::identity ());
  ProgrammingTerminal terminal;
  auto ctx = sample_terminal_context ();
  ctx.contacts.resize (1);
  const auto draw = [&] (meters_t distance) {
    station.draw (renderer,
                  position (Vec3 (0, 0, meters_value (distance))),
                  nullptr,
                  terminal,
                  ctx);
  };
  // The same return reflected west must move left on the glass, while the
  // fixed list marker stays put. A sweep changes its intensity over time.
  const auto echo = [&] {
    for (const auto& q : station.graphics.quads ())
      if (q.color[0] == ctx.contacts.front ().color.red && q.color[3] < 1)
        return q;
    throw std::runtime_error ("missing radar return");
  };
  draw (1.f * u::m);
  MOPPE_CHECK (renderer.meshes_drawn == 1);
  const auto east = echo ();
  MOPPE_CHECK (east.glyph[3] == 2);
  terminal.tick (.1f * u::s, ctx);
  draw (1.f * u::m);
  MOPPE_CHECK (echo ().color[3] != east.color[3]);
  ctx.contacts.front ().offset_from_radar =
    plan_displacement (-800.f * u::m, -600.f * u::m);
  draw (8.f * u::m);
  MOPPE_CHECK (renderer.meshes_drawn == 2);
  MOPPE_CHECK (echo ().origin[0] < east.origin[0]);
  MOPPE_CHECK (echo ().origin[1] == east.origin[1]);
}

MOPPE_TEST (programming_house_station_detection) {
  using namespace programming_terminal_test_parts;
  TrailheadBasePlan base;
  base.vehicle_garage.valid = true;
  base.vehicle_garage.at = position (Vec3 (100.0f, 20.0f, 50.0f));
  base.vehicle_garage.forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  base.period = plan_extent (10000.0f * u::m, 10000.0f * u::m);
  const meters_t fy = 20.0f * u::m + programming_house_floor_y;
  const meters_t ry = 20.0f * u::m + programming_house_roof_deck_y;

  // Front panoramic coding desk (x = -2.85, z = +3.48) -> coding workstation.
  const auto coding = programming_house_station_at (
    base, position (Vec3 (100.0f - 2.85f, meters_value (fy), 50.0f + 3.00f)));
  MOPPE_CHECK (coding.has_value ());
  MOPPE_CHECK (*coding == ComputerStationKind::coding);

  // Back Mission Control radar row (x = -1.85, z = -3.05) -> radar console.
  const auto radar = programming_house_station_at (
    base, position (Vec3 (100.0f - 1.85f, meters_value (fy), 50.0f - 2.50f)));
  MOPPE_CHECK (radar.has_value ());
  MOPPE_CHECK (*radar == ComputerStationKind::radar);

  // Rooftop beside center radar tower -> radar console.
  const auto roof = programming_house_station_at (
    base, position (Vec3 (100.0f, meters_value (ry), 50.0f + 1.0f)));
  MOPPE_CHECK (roof.has_value ());
  MOPPE_CHECK (*roof == ComputerStationKind::radar);

  // Ground floor inside garage bays -> none.
  const auto ground =
    programming_house_station_at (base, position (Vec3 (100.0f, 20.1f, 50.0f)));
  MOPPE_CHECK (!ground.has_value ());
}

MOPPE_TEST (radar_lock_dish_aim_and_discovery_on_arrival) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  TerminalContext ctx = sample_terminal_context ();

  term.open_view (ProgrammingTerminal::Tab::radar, ctx);
  MOPPE_CHECK (term.open ());

  const TerminalAction lock_act =
    term.lock_contact_by_id ("machine:plane", ctx);
  MOPPE_CHECK (lock_act.trigger_radar_pulse);
  MOPPE_CHECK (lock_act.set_map_waypoint.has_value ());
  MOPPE_CHECK (term.track ().active);
  MOPPE_CHECK (term.track ().name == "Plane");
  MOPPE_CHECK (term.dish_command ().locked_world_bearing.has_value ());
  MOPPE_CHECK (
    std::abs (
      term.dish_command ().locked_world_bearing->numerical_value_in (u::deg) -
      53.13f) < 0.6f);

  // Close terminal and travel to the Plane -> discovery logged!
  term.close ();
  ctx.player_position = position (Vec3 (795.0f, 42.0f, -595.0f));
  term.tick (0.05f * u::s, ctx);
  MOPPE_CHECK (!term.track ().active);
  MOPPE_CHECK (term.discovered_count () == 1);
  MOPPE_CHECK (term.is_discovered ("machine:plane"));
  MOPPE_CHECK (term.track ().last_found_name == "Plane");
  MOPPE_CHECK (term.track ().found_banner_age < 1.0f * u::s);
}

MOPPE_TEST (field_jobs_pin_live_contacts_and_leave_other_locks_alone) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  auto ctx = sample_terminal_context ();
  term.open_view (ProgrammingTerminal::Tab::shell, ctx);
  term.lock_contact_by_id ("machine:plane", ctx);
  term.execute_shell_command ("jobs", ctx);
  MOPPE_CHECK (term.shell_lines ().back ().text.contains ("job flight"));
  for (const auto* cmd : { "job bus", "job grove", "job flight" }) {
    MOPPE_CHECK (!term.execute_shell_command (cmd, ctx).set_map_waypoint);
    MOPPE_CHECK (term.shell_lines ().back ().text.ends_with ("NO SIGNAL"));
    MOPPE_CHECK (term.track ().id == "machine:plane");
  }

  const auto visit = [&] (const char* command, const char* id) {
    auto& target = ctx.contacts.emplace_back ();
    target.id = id;
    target.name = id;
    target.world_position = position (Vec3 (200, 0, 0));
    ctx.player_position = position (Vec3 ());
    term.open_view (ProgrammingTerminal::Tab::shell, ctx);
    const auto act = term.execute_shell_command (command, ctx);
    MOPPE_CHECK (act.set_map_waypoint == plan (target.world_position));
    MOPPE_CHECK (act.trigger_radar_pulse && term.track ().id == id);
    term.close ();
    ctx.player_position = target.world_position;
    target.world_position = position (Vec3 (400, 0, 0));
    term.tick (.05f * u::s, ctx);
    MOPPE_CHECK (term.track ().active && !term.is_discovered (id));
    ctx.player_position = target.world_position;
    term.tick (.05f * u::s, ctx);
    MOPPE_CHECK (term.is_discovered (id));
    MOPPE_CHECK (term.shell_lines ().back ().text.ends_with ("COMPLETE"));
  };
  visit ("job bus", "bus:0");
  visit ("job grove", "mushroom:42");
  visit ("job flight", "base:airfield");
}

MOPPE_TEST (field_census_counts_distinct_herds_per_world) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  auto ctx = sample_terminal_context ();
  auto nearer = ctx.contacts[1];
  nearer.id = "herd:2";
  nearer.distance = 100.f * u::m;
  nearer.world_position = position (Vec3 (100, 0, 0));
  ctx.contacts.push_back (nearer);
  term.open_view (ProgrammingTerminal::Tab::shell, ctx);
  term.execute_shell_command ("job census", ctx);
  MOPPE_CHECK (term.track ().id == nearer.id);
  ctx.player_position = nearer.world_position;
  term.tick (.05f * u::s, ctx);
  MOPPE_CHECK (term.discovered_count () == 0);
  term.close ();
  term.tick (.05f * u::s, ctx);
  MOPPE_CHECK (term.shell_lines ().back ().text.ends_with ("1/2"));
  term.lock_contact_by_id (nearer.id, ctx);
  term.tick (.05f * u::s, ctx);
  MOPPE_CHECK (term.discovered_count () == 1);
  term.execute_shell_command ("job census", ctx);
  MOPPE_CHECK (term.track ().id == "herd:moose");
  ctx.contacts.pop_back ();
  ctx.player_position = ctx.contacts[1].world_position;
  term.tick (.05f * u::s, ctx);
  MOPPE_CHECK (term.shell_lines ().back ().text.ends_with ("COMPLETE"));
  const auto done = term.execute_shell_command ("job census", ctx);
  MOPPE_CHECK (!done.set_map_waypoint);
  term.reset_for_new_world ();
  const auto fresh = term.execute_shell_command ("job census", ctx);
  MOPPE_CHECK (fresh.set_map_waypoint.has_value ());
}

MOPPE_TEST (computer_shell_commands_and_controls) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  TerminalContext ctx = sample_terminal_context ();
  term.open_view (ProgrammingTerminal::Tab::shell, ctx);

  const TerminalAction scan_act =
    term.execute_shell_command ("scan plane", ctx);
  MOPPE_CHECK (scan_act.trigger_radar_pulse);

  const TerminalAction track_act =
    term.execute_shell_command ("track moose", ctx);
  MOPPE_CHECK (track_act.set_map_waypoint.has_value ());
  MOPPE_CHECK (term.track ().active);
  MOPPE_CHECK (term.track ().id == "herd:moose");

  term.execute_shell_command ("time", ctx);
  MOPPE_CHECK (term.shell_lines ().back ().text == "World time: 09:30");
  ctx.clock = 14.25f * u::h;
  for (const char* cmd : { "time 22.5", "time freeze", "time resume" }) {
    term.execute_shell_command (cmd, ctx);
    const auto& lines = term.shell_lines ();
    MOPPE_CHECK (lines.at (lines.size () - 2).text.contains ("read-only"));
    MOPPE_CHECK (lines.back ().text == "World time: 14:15");
  }

  ctx.clock = 23.5f * u::h;
  ctx.outlook = { SkyKind::clear, SkyKind::fair, SkyKind::mist, SkyKind::rain };
  term.execute_shell_command ("weather storm", ctx);
  const auto& log = term.shell_lines ();
  MOPPE_CHECK (log.at (log.size () - 2).text.contains ("read-only"));
  MOPPE_CHECK (log.back ().text.starts_with ("23:30 clear"));
  MOPPE_CHECK (log.back ().text.contains ("01:30 fair"));
  MOPPE_CHECK (log.back ().text.ends_with ("05:30 rain"));

  term.execute_shell_command ("radar-speed 2.5", ctx);
  MOPPE_CHECK (
    std::abs (term.dish_command ().spin_multiplier.numerical_value_in (one) -
              2.5f) < 1e-3f);

  const TerminalAction msg_act =
    term.execute_shell_command ("message Hello from house!", ctx);
  MOPPE_CHECK (msg_act.broadcast_message.has_value ());
  MOPPE_CHECK (*msg_act.broadcast_message == "OPS: Hello from house!");

  term.execute_shell_command ("compile", ctx);
  for (int i = 0; i < 60; ++i)
    term.tick (0.05f * u::s, ctx);
  MOPPE_CHECK (!term.shell_lines ().empty ());
}

MOPPE_TEST (ops_tracks_crew_and_dispatches_a_fixed_phone_pin) {
  using namespace programming_terminal_test_parts;
  using Key = platform::Key;
  ProgrammingTerminal term;
  auto ctx = sample_terminal_context ();
  ctx.contacts.push_back (RadarContact {
    .id = "peer:5", .name = "Green jacket", .detail = "On foot" });
  term.open_view (ProgrammingTerminal::Tab::ops, ctx);
  MOPPE_CHECK (!term.handle_key (Key::Enter, true, ctx).broadcast_message);
  MOPPE_CHECK (
    term.handle_key (Key::Down, true, ctx).set_map_waypoint.has_value ());
  MOPPE_CHECK (term.track ().id == "fire:0");
  term.handle_key (Key::Down, true, ctx);
  MOPPE_CHECK (term.track ().id == "peer:5");
  ctx.contacts.back ().world_position = position (Vec3 (-43, 120, 12107));
  ctx.contacts.back ().detail = "Glider";
  term.tick (.05f * u::s, ctx);
  MOPPE_CHECK (term.track ().detail == "Glider");
  MOPPE_CHECK (x_of (plan (term.track ().target_position)) == -43.f * u::m);
  const auto pin = term.handle_key (Key::Enter, true, ctx).broadcast_message;
  MOPPE_CHECK (pin && pin->starts_with ("OPS [9957,2107] Green jacket"));
  ctx.contacts.pop_back ();
  MOPPE_CHECK (!term.execute_shell_command ("dispatch", ctx).broadcast_message);
  term.tick (.05f * u::s, ctx);
  MOPPE_CHECK (!term.track ().active);

  Phone sender, receiver;
  PhoneContext online;
  online.multiplayer_online = true;
  const auto chat = sender.send_message ("Stand by", online);
  const auto sent = sender.send_message (*pin, online);
  MOPPE_CHECK (chat && sent && sent->seq == chat->seq + 1);
  CompanionSnapshot snapshot;
  snapshot.chat_seq = sent->seq;
  snapshot.chat_text = sent->text;
  const auto packet = decode (encode (snapshot));
  MOPPE_CHECK (packet.has_value ());
  receiver.receive_peer_message (
    "Blue jacket", online.self_jacket, packet->chat_text, online.clock);
  MOPPE_CHECK (receiver.messages ().back ().is_location);
  MOPPE_CHECK (!receiver.handle_key (Key::Tab, true, online));
  receiver.set_open (true, online);
  receiver.text_input ("draft");
  const auto reply = receiver.handle_key (Key::Tab, true, online);
  MOPPE_CHECK (reply && reply->accepted_pin);
  MOPPE_CHECK (x_of (*reply->accepted_pin) == 9957.f * u::m);
  MOPPE_CHECK (z_of (*reply->accepted_pin) == 2107.f * u::m);
  MOPPE_CHECK (reply->text == "En route [9957,2107] On foot");
  MOPPE_CHECK (receiver.draft () == "draft");
  MOPPE_CHECK (!receiver.handle_key (Key::Tab, true, online));
  for (auto bad : { "OPS [3,4]",
                    "OPS [-1,2] test",
                    "OPS [4,nan] test",
                    "OPS [999999999999,8] test" }) {
    receiver.receive_peer_message (
      "Blue jacket", online.self_jacket, bad, online.clock);
    MOPPE_CHECK (!receiver.handle_key (Key::Tab, true, online));
  }
}

MOPPE_TEST (ops_pointer_can_dispatch_a_fire_beyond_the_first_page) {
  using namespace programming_terminal_test_parts;
  auto ctx = sample_terminal_context ();
  for (int i = 1; i <= 4; ++i) {
    auto fire = ctx.contacts.back ();
    fire.id = "fire:" + std::to_string (i);
    fire.distance += 500.f * u::m;
    ctx.contacts.push_back (fire);
  }
  ctx.active_fire_clusters = 5;
  ProgrammingTerminal term;
  term.open_view (ProgrammingTerminal::Tab::ops, ctx);
  const auto click = [&] (int x, int y) {
    return term.handle_pointer_button (platform::PointerButton::Primary,
                                       true,
                                       static_cast<float> (x) * u::pt,
                                       static_cast<float> (y) * u::pt,
                                       1120.f * u::pt,
                                       700.f * u::pt,
                                       ctx);
  };
  click (510, 145);
  click (300, 190);
  MOPPE_CHECK (term.track ().id == "fire:4");
  MOPPE_CHECK (
    click (655, 420).broadcast_message.value ().starts_with ("OPS [120,220]"));
  MOPPE_CHECK (click (800, 420).clear_map_waypoint);
  MOPPE_CHECK (
    click (910, 420).broadcast_message.value ().contains ("5 fires"));
}

MOPPE_TEST (computer_snake_game_and_draw_all_tabs) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  const TerminalContext ctx = sample_terminal_context ();
  term.open_view (ProgrammingTerminal::Tab::snake, ctx);

  // Steer down and tick until snake runs into the bottom wall.
  term.handle_key (platform::Key::Down, true, ctx);
  for (int i = 0; i < 240 && !term.snake_game_over (); ++i)
    term.tick (0.05f * u::s, ctx);
  MOPPE_CHECK (term.snake_game_over ());

  // Space restarts cleanly.
  term.handle_key (platform::Key::Space, true, ctx);
  MOPPE_CHECK (!term.snake_game_over ());
  MOPPE_CHECK (term.snake_score () == 0);

  term.handle_key (platform::Key::Five, true, ctx);
  MOPPE_CHECK (term.active_tab () == ProgrammingTerminal::Tab::games);
  term.handle_key (platform::Key::Tab, true, ctx);
  MOPPE_CHECK (term.active_tab () == ProgrammingTerminal::Tab::radar);

  // Rendering all 5 tabs produces valid DrawList geometry.
  for (int t = 0; t < 5; ++t) {
    term.set_tab (static_cast<ProgrammingTerminal::Tab> (t));
    render::DrawList dl;
    render::TextList text;
    term.draw (dl, text, nullptr, 1280.0f * u::pt, 720.0f * u::pt, ctx);
    MOPPE_CHECK (!dl.empty ());
  }
}

MOPPE_TEST (computer_shell_edits_multibyte_names_at_the_input_limit) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  const auto ctx = sample_terminal_context ();
  term.open_view (ProgrammingTerminal::Tab::shell, ctx);
  term.text_input ("message Dā");
  term.handle_key (platform::Key::Backspace, true, ctx);
  MOPPE_CHECK (term.shell_input () == "message D");
  auto fill = term.max_input_bytes - term.shell_input ().size () - 1;
  term.text_input (std::string (fill, 'a').c_str ());
  term.text_input ("ā");
  MOPPE_CHECK (term.shell_input ().size () == term.max_input_bytes - 1);
  term.text_input ("s");
  MOPPE_CHECK (term.shell_input ().ends_with ("as"));
}
