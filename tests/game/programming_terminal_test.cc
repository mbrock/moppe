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
        .id = "machine:ufo",
        .name = "UFO",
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
  struct ScreenRenderer final : test::RecordingRenderer {
    float scene_focal_pixels () const override {
      return 800;
    }
    render::GlyphSetPtr
    create_glyph_set (const render::SlugGlyphData&) override {
      return std::make_shared<render::GlyphSet> ();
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

  const TerminalAction lock_act = term.lock_contact_by_id ("machine:ufo", ctx);
  MOPPE_CHECK (lock_act.trigger_radar_pulse);
  MOPPE_CHECK (lock_act.set_map_waypoint.has_value ());
  MOPPE_CHECK (term.track ().active);
  MOPPE_CHECK (term.track ().name == "UFO");
  MOPPE_CHECK (term.dish_command ().locked_world_bearing.has_value ());
  MOPPE_CHECK (
    std::abs (
      term.dish_command ().locked_world_bearing->numerical_value_in (u::deg) -
      53.13f) < 0.6f);

  // Close terminal and travel to the UFO -> discovery logged!
  term.close ();
  ctx.player_position = position (Vec3 (795.0f, 42.0f, -595.0f));
  term.tick (0.05f * u::s, ctx);
  MOPPE_CHECK (!term.track ().active);
  MOPPE_CHECK (term.discovered_count () == 1);
  MOPPE_CHECK (term.is_discovered ("machine:ufo"));
  MOPPE_CHECK (term.track ().last_found_name == "UFO");
  MOPPE_CHECK (term.track ().found_banner_age < 1.0f * u::s);
}

MOPPE_TEST (computer_shell_commands_and_controls) {
  using namespace programming_terminal_test_parts;
  ProgrammingTerminal term;
  TerminalContext ctx = sample_terminal_context ();
  term.open_view (ProgrammingTerminal::Tab::shell, ctx);

  const TerminalAction scan_act = term.execute_shell_command ("scan ufo", ctx);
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

  const TerminalAction weather_act =
    term.execute_shell_command ("weather storm", ctx);
  MOPPE_CHECK (weather_act.set_weather_override.has_value ());
  MOPPE_CHECK (*weather_act.set_weather_override == SkyKind::storm);

  term.execute_shell_command ("radar-speed 2.5", ctx);
  MOPPE_CHECK (
    std::abs (term.dish_command ().spin_multiplier.numerical_value_in (one) -
              2.5f) < 1e-3f);

  const TerminalAction msg_act =
    term.execute_shell_command ("message Hello from house!", ctx);
  MOPPE_CHECK (msg_act.broadcast_message.has_value ());
  MOPPE_CHECK (*msg_act.broadcast_message == "Hello from house!");

  term.execute_shell_command ("compile", ctx);
  for (int i = 0; i < 60; ++i)
    term.tick (0.05f * u::s, ctx);
  MOPPE_CHECK (!term.shell_lines ().empty ());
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

  // Rendering all 4 tabs produces valid DrawList geometry.
  for (int t = 0; t < 4; ++t) {
    term.set_tab (static_cast<ProgrammingTerminal::Tab> (t));
    render::DrawList dl;
    render::TextList text;
    term.draw (dl, text, nullptr, 1280.0f * u::pt, 720.0f * u::pt, ctx);
    MOPPE_CHECK (!dl.empty ());
  }
}
