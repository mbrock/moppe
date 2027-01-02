#include <moppe/game/action_wheel.hh>
#include <moppe/game/input_frame_adapter.hh>
#include <moppe/game/vehicle_missions.hh>
#include <moppe/gfx/tga.hh>
#include <moppe/platform/input.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

using namespace moppe;

static_assert (std::is_trivially_copyable_v<game::InputFrame>);

MOPPE_TEST (remote_replays_zoom_and_pointer_buttons_in_display_points) {
  struct Receiver : platform::Game {
    void setup (render::Renderer&, int, int) override {}
    void tick (seconds_t) override {}
    void render (render::Renderer&) override {}
    void pointer_button (platform::PointerButton b,
                         bool down,
                         points_t,
                         points_t) override {
      m_buttons.emplace_back (b, down);
    }
    void pointer_scroll (points_t x,
                         points_t y,
                         platform::wheel_travel_t delta) override {
      ++m_scrolls;
      m_x = x;
      m_y = y;
      m_ticks = delta;
    }
    void text_input (const char* utf8) override {
      m_text = utf8;
    }
    std::string m_text;
    int m_scrolls = 0;
    points_t m_x {}, m_y {};
    platform::wheel_travel_t m_ticks {};
    std::vector<std::pair<platform::PointerButton, bool>> m_buttons;
  } game;
  const auto file =
    std::filesystem::temp_directory_path () / "moppe-pointer-test.txt";
  std::ofstream (file) << "seq 1\nclick 7 11\nwait .5\n"
                          "scroll 1 4\nscroll 4 5 nan\n"
                          "scroll 400 225 -4.5\npress 10 5 middle\n"
                          "release 20 30 middle\nclick 4 3 right\n"
                          "text Södra Sjön\n";
  platform::RemoteControl remote (game, file.string ());
  remote.poll (platform::host_time (0));
  std::filesystem::remove (file);
  MOPPE_CHECK (game.m_buttons.size () == 2 && game.m_scrolls == 0);
  remote.poll (platform::host_time (.51));
  MOPPE_CHECK (game.m_scrolls == 1 && game.m_x == 400.f * u::pt &&
               game.m_y == 225.f * u::pt);
  MOPPE_CHECK (game.m_ticks == -4.5f * wheel_travel[one]);
  using Button = platform::PointerButton;
  const decltype (game.m_buttons) expected {
    { Button::Primary, true },   { Button::Primary, false },
    { Button::Middle, true },    { Button::Middle, false },
    { Button::Secondary, true }, { Button::Secondary, false }
  };
  MOPPE_CHECK (game.m_buttons == expected);
  MOPPE_CHECK (game.m_text == "Södra Sjön");
}

MOPPE_TEST (recorded_input_frame_needs_no_platform_event) {
  game::InputFrame recorded;
  recorded.turn = -0.25f * control_signal[one];
  recorded.drive = 0.75f * control_signal[one];
  recorded.boost = 0.5f * proportion[one];
  recorded.use = true;

  MOPPE_CHECK_NEAR (game::input_value (recorded.turn), -0.25f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (recorded.drive), 0.75f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (recorded.boost), 0.5f, 0.0f);
  MOPPE_CHECK (recorded.use);
}

MOPPE_TEST (walking_separates_crouch_from_forward_sprint) {
  using platform::Key;
  game::InputFrameAdapter input;
  input.key (Key::Shift, true);
  MOPPE_CHECK (!input.take_frame ({}, true).run);
  input.key (Key::W, true);
  const auto sprint = input.take_frame ({}, true);
  MOPPE_CHECK (sprint.run && !sprint.crouch);
  input.key (Key::Control, true);
  const auto low = input.take_frame ({}, true);
  MOPPE_CHECK (low.crouch && !low.run);
  MOPPE_CHECK (input.take_frame ().run);
  input.key (Key::Shift, false);
  MOPPE_CHECK (input.take_frame ({}, true).crouch);
  input.key (Key::Control, false);
  const auto walk = input.take_frame ({}, true);
  MOPPE_CHECK (!walk.crouch && !walk.run);
}

MOPPE_TEST (input_frame_adapter_maps_keyboard_controls_and_actions) {
  game::InputFrameAdapter input;

  input.key (platform::Key::A, true);
  input.key (platform::Key::W, true);
  input.key (platform::Key::Space, true);
  game::InputFrame frame = input.take_frame ();
  MOPPE_CHECK_NEAR (game::input_value (frame.turn), -1.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.drive), 1.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.boost), 1.0f, 0.0f);

  input.key (platform::Key::A, false);
  input.key (platform::Key::W, false);
  input.key (platform::Key::Space, false);
  frame = input.take_frame ();
  MOPPE_CHECK_NEAR (game::input_value (frame.turn), 0.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.drive), 0.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.boost), 0.0f, 0.0f);

  input.key (platform::Key::E, true);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.use);
  MOPPE_CHECK (frame.use_held);
  frame = input.take_frame ();
  MOPPE_CHECK (!frame.use);
  MOPPE_CHECK (frame.use_held);
  input.key (platform::Key::E, true);
  frame = input.take_frame ();
  MOPPE_CHECK (!frame.use);
  MOPPE_CHECK (frame.use_held);
  input.key (platform::Key::E, false);
  MOPPE_CHECK (!input.take_frame ().use_held);

  input.key (platform::Key::Tab, true);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.cycle_camera);

  input.key (platform::Key::Seven, true);
  input.key (platform::Key::Five, true);
  input.key (platform::Key::R, true);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.toggle_mount);

  input.key (platform::Key::Mount, true);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.toggle_mount);
  MOPPE_CHECK (!input.take_frame ().toggle_mount);
}

MOPPE_TEST (short_taps_stay_distinct_from_waves_and_mouse_signals) {
  game::InputFrameAdapter input;
  input.wave_key (1);
  MOPPE_CHECK (!input.take_frame (.15f * u::s).wave[1]);
  MOPPE_CHECK (input.tapped (1));
  input.wave_key (0);
  MOPPE_CHECK (!input.take_frame (.1f * u::s).wave[0]);
  MOPPE_CHECK (input.take_frame (.12f * u::s).wave[0]);
  MOPPE_CHECK (!input.tapped (0));
  for (int hand : { 0, 1 }) {
    input.clear ();
    if (hand)
      input.point_hand (1, true);
    input.wave_key (hand);
    if (!hand)
      input.point_hand (1, true);
    input.point_hand (1, false);
    MOPPE_CHECK (!input.tapped (hand));
    const auto sign = input.take_frame ();
    MOPPE_CHECK (sign.signal && sign.wave[hand] && !sign.wave[1 - hand]);
    MOPPE_CHECK (!input.take_frame ().signal);
  }
  input.key (platform::Key::Z, true);
  MOPPE_CHECK (input.take_frame ().sit);
  MOPPE_CHECK (!input.take_frame ().sit);
}

MOPPE_TEST (input_frame_adapter_maps_touch_and_cinematic_controls) {
  game::InputFrameAdapter input;
  input.controls ({ .steer = 1.4f * control_signal[one],
                    .drive = -1.4f * control_signal[one],
                    .boost = 1.4f * proportion[one] });
  game::InputFrame frame = input.take_frame ();
  MOPPE_CHECK_NEAR (game::input_value (frame.turn), 1.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.drive), -1.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.boost), 1.0f, 0.0f);

  input.cinematic_key (platform::Key::E, true);
  input.cinematic_key (platform::Key::Space, true);
  frame = input.take_frame ();
  MOPPE_CHECK_NEAR (game::input_value (frame.boost), 1.0f, 0.0f);
  MOPPE_CHECK (frame.leave_cinematic);
}

MOPPE_TEST (input_frame_adapter_combines_keyboard_and_controller_controls) {
  game::InputFrameAdapter input;
  input.controls ({ .steer = 0.5f * control_signal[one],
                    .drive = 0.75f * control_signal[one],
                    .boost = 0.4f * proportion[one] });
  input.key (platform::Key::A, true);
  game::InputFrame frame = input.take_frame ();
  MOPPE_CHECK_NEAR (game::input_value (frame.turn), -1.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.drive), 0.75f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (frame.boost), 0.4f, 0.0f);

  input.key (platform::Key::A, false);
  frame = input.take_frame ();
  MOPPE_CHECK_NEAR (game::input_value (frame.turn), 0.5f, 0.0f);
}

MOPPE_TEST (input_frame_adapter_turns_the_head_at_the_stick_rate) {
  game::InputFrameAdapter input;
  input.controls ({ .look_x = 1.0f * control_signal[one],
                    .look_y = -0.5f * control_signal[one] });
  game::InputFrame frame = input.take_frame (0.5f * u::s);
  MOPPE_CHECK_NEAR (
    radians_value (frame.look_yaw),
    radians_value (0.5f * u::s * game::InputFrameAdapter::look_yaw_rate),
    1e-6f);
  MOPPE_CHECK_NEAR (
    radians_value (frame.look_pitch),
    radians_value (-0.25f * u::s * game::InputFrameAdapter::look_pitch_rate),
    1e-6f);
  // The mouse adds to it within the same frame.
  input.look (display_points (10.0f), display_points (0.0f));
  frame = input.take_frame (0.0f * u::s);
  MOPPE_CHECK_NEAR (radians_value (frame.look_yaw), 0.035f, 1e-6f);
  input.controls ({});
  frame = input.take_frame (1.0f * u::s);
  MOPPE_CHECK_NEAR (radians_value (frame.look_yaw), 0.0f, 0.0f);
}

MOPPE_TEST (keyboard_arrows_look_while_wasd_moves) {
  using platform::Key;
  game::InputFrameAdapter input;
  input.key (Key::Left, true);
  input.key (Key::Up, true);
  const auto step = .1f * u::s;
  const auto first = input.take_frame (step);
  MOPPE_CHECK (first.drive == 0.f && first.turn == 0.f);
  MOPPE_CHECK (first.look_yaw < 0.f * u::rad);
  MOPPE_CHECK (first.look_pitch > 0.f * u::rad);

  // The key stays held across ticks, including a controller poll.
  input.controls ({});
  input.key (Key::D, true);
  input.key (Key::W, true);
  const auto moving = input.take_frame (2 * step);
  MOPPE_CHECK (moving.drive == 1.f * control_signal[one]);
  MOPPE_CHECK (moving.turn == 1.f * control_signal[one]);
  MOPPE_CHECK (moving.look_yaw == 2 * first.look_yaw);
  MOPPE_CHECK (moving.look_pitch == 2 * first.look_pitch);

  // Opposites cancel, then releasing one restores the other.
  input.key (Key::Right, true);
  input.key (Key::Down, true);
  const auto still = input.take_frame (step);
  MOPPE_CHECK (still.look_yaw == radians_t {});
  MOPPE_CHECK (still.look_pitch == radians_t {});
  input.key (Key::Left, false);
  input.key (Key::Up, false);
  const auto opposite = input.take_frame (step);
  MOPPE_CHECK (opposite.look_yaw == -first.look_yaw);
  MOPPE_CHECK (opposite.look_pitch == -first.look_pitch);

  input.key (Key::Right, false);
  input.key (Key::Down, false);
  const auto released = input.take_frame (step);
  MOPPE_CHECK (released.look_yaw == radians_t {});
  MOPPE_CHECK (released.look_pitch == radians_t {});
  MOPPE_CHECK (released.turn == moving.turn && released.drive == moving.drive);
}

MOPPE_TEST (arrow_look_coexists_with_mouse_stick_and_dpad) {
  using platform::Key;
  game::InputFrameAdapter input;
  const auto step = .1f * u::s;
  // D-pad arrows reach the menus, with movement in the analog state.
  input.controls ({ .drive = 1.f * control_signal[one], .dpad = true });
  input.key (Key::Up, true, true);
  const auto pad = input.take_frame (step);
  MOPPE_CHECK (pad.drive == 1.f * control_signal[one]);
  MOPPE_CHECK (pad.look_pitch == radians_t {});
  input.key (Key::Up, true);
  input.key (Key::Up, false, true);
  input.controls ({ .look_x = .5f * control_signal[one] });
  input.look (display_points (0.f), display_points (-10.f));
  const auto mixed = input.take_frame (step);
  MOPPE_CHECK_NEAR (radians_value (mixed.look_yaw),
                    radians_value (.5f * step * input.look_yaw_rate),
                    1e-6f);
  MOPPE_CHECK_NEAR (radians_value (mixed.look_pitch),
                    radians_value (step * input.look_pitch_rate) + .035f,
                    1e-6f);

  input.clear_arrows ();
  const auto map = input.take_frame (step);
  MOPPE_CHECK (map.look_pitch == radians_t {} &&
               map.look_yaw == mixed.look_yaw);
  input.key (Key::Left, true);
  input.clear ();
  MOPPE_CHECK (input.take_frame (step).look_yaw == radians_t {});
}

MOPPE_TEST (right_stick_looks_through_a_round_dead_zone) {
  const auto signal = [] (float value) { return value * control_signal[one]; };
  control_signal_t x = signal (1), y = signal (1);
  platform::look_axes (signal (0.1f), signal (0.1f), x, y);
  MOPPE_CHECK_NEAR (game::input_value (x), 0.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (y), 0.0f, 0.0f);
  // Straight up stays straight up, and full travel is full rate.
  platform::look_axes (signal (0.0f), signal (1.0f), x, y);
  MOPPE_CHECK_NEAR (game::input_value (x), 0.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (y), 1.0f, 1e-6f);
  // Half travel turns well under half as fast, for fine aiming.
  platform::look_axes (signal (0.575f), signal (0.0f), x, y);
  MOPPE_CHECK (x > signal (0.0f) && x < signal (0.3f));

  // Non-finite stick inputs must map cleanly to zero rather than NaN.
  const control_signal_t nan_sig =
    signal (std::numeric_limits<float>::quiet_NaN ());
  MOPPE_CHECK_NEAR (
    game::input_value (platform::stick_axis (nan_sig)), 0.0f, 0.0f);
  platform::look_axes (nan_sig, signal (0.5f), x, y);
  MOPPE_CHECK_NEAR (game::input_value (x), 0.0f, 0.0f);
  MOPPE_CHECK_NEAR (game::input_value (y), 0.0f, 0.0f);
}

MOPPE_TEST (tga_loader_decodes_valid_and_rejects_malformed_rle_overflow) {
  const std::filesystem::path dir =
    std::filesystem::temp_directory_path () / "moppe-tga-test";
  std::filesystem::create_directories (dir);
  const auto write_bytes = [&] (const char* name,
                                const std::vector<std::uint8_t>& data) {
    const std::filesystem::path p = dir / name;
    std::ofstream out (p, std::ios::binary);
    out.write (reinterpret_cast<const char*> (data.data ()),
               static_cast<std::streamsize> (data.size ()));
    return p;
  };

  // Truncated file is rejected cleanly.
  tga_image::TGAImg img;
  const auto trunc = write_bytes ("trunc.tga", { 0, 0, 2, 0, 0 });
  MOPPE_CHECK (img.Load (trunc.string ().c_str ()) != IMG_OK);

  // RLE packet claiming 10 pixels for a 1x1 RGB image must be rejected
  // without overflowing the output buffer.
  std::vector<std::uint8_t> overflow (18, 0);
  overflow[2] = 10; // RLE RGB
  overflow[12] = 1; // width = 1
  overflow[14] = 1; // height = 1
  overflow[16] = 24;
  overflow[17] = 0x20;
  overflow.push_back (0x80u | 9u); // repeat 10 pixels
  overflow.push_back (10);
  overflow.push_back (20);
  overflow.push_back (30);
  const auto bad_rle = write_bytes ("rle-overflow.tga", overflow);
  MOPPE_CHECK (img.Load (bad_rle.string ().c_str ()) != IMG_OK);
  MOPPE_CHECK (img.GetImg () == nullptr);

  // Valid 1x1 top-origin 24-bit raw BGR image decodes to RGB.
  std::vector<std::uint8_t> good (18, 0);
  good[2] = 2; // Raw RGB
  good[12] = 1;
  good[14] = 1;
  good[16] = 24;
  good[17] = 0x20;
  good.push_back (10); // B
  good.push_back (20); // G
  good.push_back (30); // R
  const auto valid = write_bytes ("valid.tga", good);
  MOPPE_CHECK (img.Load (valid.string ().c_str ()) == IMG_OK);
  MOPPE_CHECK (img.GetWidth () == 1 && img.GetHeight () == 1 &&
               img.GetBPP () == 24);
  MOPPE_CHECK (img.GetImg () != nullptr);
  MOPPE_CHECK (img.GetImg ()[0] == 30 && img.GetImg ()[1] == 20 &&
               img.GetImg ()[2] == 10);

  std::filesystem::remove_all (dir);
}

MOPPE_TEST (travel_wheel_only_offers_regions_that_were_built) {
  using A = game::WheelAction;
  for (bool river : { false, true })
    for (bool garden : { false, true }) {
      game::ActionWheel wheel;
      wheel.vehicles (game::Machine::boat,
                      { .ferry = true,
                        .lake = true,
                        .ski_run = true,
                        .sauna = true,
                        .fukusima = river,
                        .kalna = garden });
      MOPPE_CHECK (wheel.page () == game::ActionWheel::travel);
      wheel.change_page (1);
      MOPPE_CHECK (wheel.page () == game::ActionWheel::places);
      int f = 0, k = 0;
      const auto layout = wheel.layout (416.f * u::pt, 720.f * u::pt);
      for (int i = 0; i < wheel.count (); ++i) {
        const auto a = wheel.angle (i);
        MOPPE_CHECK (
          wheel.point (layout,
                       layout.x + .71f * layout.radius * libm::cos (a),
                       layout.y - .71f * layout.radius * libm::sin (a),
                       true));
        MOPPE_CHECK (wheel.index () == i);
        f += wheel.selected ().kind == A::fukusima;
        k += wheel.selected ().kind == A::kalna;
      }
      MOPPE_CHECK (f == int (river) && k == int (garden));
      for (int i = 0; i < 3; ++i) {
        MOPPE_CHECK (wheel.destinations ().fukusima == river);
        MOPPE_CHECK (wheel.destinations ().kalna == garden);
        wheel.change_page (1);
      }
      wheel.close ();
      MOPPE_CHECK (!wheel.destinations ().fukusima);
      MOPPE_CHECK (!wheel.destinations ().kalna);
      wheel.equipment (A::skates);
      MOPPE_CHECK (!wheel.destinations ().fukusima);
      MOPPE_CHECK (!wheel.destinations ().kalna);
    }
}

MOPPE_TEST (sandbox_wheel_switches_one_thing_at_a_time) {
  game::ActionWheel wheel;
  wheel.vehicles (game::Machine::jeep, { .rally = true, .driving = true });
  MOPPE_CHECK (!wheel.swap ());
  const auto l = wheel.layout (416.f * u::pt, 720.f * u::pt);
  MOPPE_CHECK (!wheel.point (l, l.x, l.y + .152f * l.radius, true));
  MOPPE_CHECK (wheel.swap ());
  MOPPE_CHECK (wheel.selected ().machine == game::Machine::jeep);
  wheel.change_page (-1);
  MOPPE_CHECK (wheel.page () == game::ActionWheel::places);
  MOPPE_CHECK (wheel.swap ());
  wheel.advance (-wheel.index ());
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::rally_start);
  wheel.close ();
  wheel.vehicles (game::Machine::jeep, {});
  MOPPE_CHECK (!wheel.swap ());
  wheel.change_page (-1);
  MOPPE_CHECK (!wheel.can_switch ());
}

MOPPE_TEST (action_wheel_has_one_wedge_per_machine_and_respects_the_ferry) {
  game::ActionWheel wheel;
  for (int i = 0; i < game::machine_count; ++i) {
    const auto machine = static_cast<game::Machine> (i);
    if (game::retired_vehicle (machine))
      continue;
    wheel.vehicles (machine, { .ferry = true, .lake = true });
    MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::vehicle);
    MOPPE_CHECK (wheel.selected ().machine == machine);
  }
  for (bool hut : { true, false })
    for (bool run : { true, false })
      for (bool lake : { true, false }) {
        for (bool ferry : { true, false }) {
          wheel.vehicles (game::Machine::bike,
                          { .ferry = ferry,
                            .lake = lake,
                            .ski_run = run,
                            .toboggan = !lake,
                            .sauna = hut });
          int saunas = 0, toboggans = 0, cable_cars = 0;
          int machines = 0, stations = 0, ferries = 0, lakes = 0, runs = 0;
          for (int page = 0; page < game::ActionWheel::page_count; ++page) {
            const auto layout = wheel.layout (416.f * u::pt, 720.f * u::pt);
            for (int i = 0; i < wheel.count (); ++i) {
              const auto a = wheel.angle (i);
              MOPPE_CHECK (
                wheel.point (layout,
                             layout.x + .74f * layout.radius * libm::cos (a),
                             layout.y - .74f * layout.radius * libm::sin (a),
                             true));
              MOPPE_CHECK (wheel.index () == i);
              const auto& kind = wheel.selected ().kind;
              machines += kind == game::WheelAction::vehicle;
              saunas += kind == game::WheelAction::sauna;
              stations += kind == game::WheelAction::station;
              ferries += kind == game::WheelAction::ferry;
              lakes += kind == game::WheelAction::lake;
              runs += kind == game::WheelAction::ski_run;
              toboggans += kind == game::WheelAction::toboggan;
              cable_cars += kind == game::WheelAction::cable_car;
            }
            const int next =
              (wheel.page () + 1) % game::ActionWheel::page_count;
            MOPPE_CHECK (!wheel.point (
              layout, layout.tab_x (next), layout.tab_y (), true));
            MOPPE_CHECK (wheel.page () == next);
          }
          MOPPE_CHECK (machines == game::machine_count - 4);
          MOPPE_CHECK (saunas == int (hut));
          MOPPE_CHECK (stations == 1 && ferries == (ferry ? 1 : 0));
          MOPPE_CHECK (lakes == (lake ? 1 : 0));
          MOPPE_CHECK (runs == (run ? 1 : 0));
          MOPPE_CHECK (toboggans == int (!lake));
          MOPPE_CHECK (cable_cars == int (run));
        }
      }
}

MOPPE_TEST (action_wheel_ignores_held_sticks_and_retains_a_choice_in_the_hub) {
  game::ActionWheel wheel;
  wheel.equipment (game::WheelAction::skates, true);
  const auto full = 1.f * control_signal[one];
  MOPPE_CHECK (wheel.open () && wheel.controller ());
  wheel.stick (full, {});
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::skates);
  wheel.stick ({}, {});
  wheel.stick (.35f * full, {});
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::skates);
  wheel.stick (full, {});
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::pogo);
  wheel.stick (-.02f * full, full);
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::pogo);
  wheel.stick ({}, {});
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::pogo);
  wheel.equipment (game::WheelAction::skis);
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::skis);
  wheel.equipment (game::WheelAction::boots);
  MOPPE_CHECK (wheel.selected ().kind == game::WheelAction::boots);
  const auto view = wheel.layout (850.f * u::pt, 440.f * u::pt);
  MOPPE_CHECK (!wheel.point (view, view.x, view.y, true));
  MOPPE_CHECK (!wheel.point (view, view.x + view.radius * 1.3f, view.y, true));
  wheel.close ();
  MOPPE_CHECK (!wheel.open ());
}

MOPPE_TEST (dpad_follows_the_choices_at_the_door_and_the_woodpile) {
  using namespace game;
  using A = ActionWheel::Arrow;
  using W = WheelAction;
  ActionWheel wheel;
  auto wood = std::make_shared<ActionSheet> ();
  wood->options = { { W::log, "Split wood" }, { W::back, "Back" } };
  wheel.offer (wood, true);
  wheel.arrow (A::right);
  MOPPE_CHECK (wheel.selected ().kind == W::back);
  wheel.arrow (A::left);
  wheel.arrow (A::left);
  MOPPE_CHECK (wheel.selected ().kind == W::log);

  auto door = std::make_shared<ActionSheet> ();
  door->options = { { W::sauna, "Go inside" },
                    { W::door, "Open door" },
                    { W::back, "Back" } };
  wheel.offer (door, true);
  wheel.arrow (A::left);
  MOPPE_CHECK (wheel.selected ().kind == W::back);
  wheel.arrow (A::right);
  MOPPE_CHECK (wheel.selected ().kind == W::door);
  wheel.arrow (A::up);
  MOPPE_CHECK (wheel.selected ().kind == W::sauna);
}

MOPPE_TEST (every_wedge_can_be_reached_with_just_the_dpad) {
  using namespace game;
  using A = ActionWheel::Arrow;
  for (int n = 2; n <= 12; ++n) {
    auto sheet = std::make_shared<ActionSheet> ();
    sheet->options.assign (n, { WheelAction::chair, "Sit" });
    ActionWheel wheel;
    wheel.offer (sheet, true);
    for (int start = 0; start < n; ++start) {
      // Visit each reachable highlight, without the stick or bumpers.
      std::vector<int> seen { start };
      for (std::size_t j = 0; j < seen.size (); ++j)
        for (auto key : { A::up, A::right, A::down, A::left }) {
          wheel.advance (seen[j] - wheel.index ());
          wheel.arrow (key);
          if (std::ranges::find (seen, wheel.index ()) == seen.end ())
            seen.push_back (wheel.index ());
        }
      MOPPE_CHECK (int (seen.size ()) == n);
    }
  }
}

MOPPE_TEST (main_menu_protects_the_current_world_and_remembers_focus) {
  using namespace game;
  ActionWheel wheel;
  wheel.main_menu (false);
  MOPPE_CHECK (wheel.menu_open () && wheel.count () == 4);
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::resume);
  MOPPE_CHECK (!wheel.navigate (wheel.selected ()));
  const auto full = 1.f * control_signal[one];
  for (auto action : { WheelAction::quit, WheelAction::new_world }) {
    wheel.stick ({}, {});
    if (action == WheelAction::quit)
      wheel.stick ({}, -full);
    else
      wheel.stick (-full, {});
    MOPPE_CHECK (wheel.selected ().kind == action);
    MOPPE_CHECK (wheel.navigate (wheel.selected ()));
    MOPPE_CHECK (wheel.page () == ActionWheel::confirm);
    wheel.stick (full, {});
    MOPPE_CHECK (wheel.selected ().kind == WheelAction::back);
    MOPPE_CHECK (wheel.navigate (wheel.selected ()));
    MOPPE_CHECK (wheel.selected ().kind == action);
    MOPPE_CHECK (wheel.navigate (wheel.selected ()));
    wheel.stick ({}, {});
    wheel.stick (full, {});
    MOPPE_CHECK (wheel.selected ().kind == action);
    MOPPE_CHECK (!wheel.navigate (wheel.selected ()));
    MOPPE_CHECK (wheel.navigate (std::nullopt));
  }
  wheel.main_menu (false,
                   ActionWheel::WorldSettings { 17.f * u::h, {}, false });
  wheel.arrow (ActionWheel::Arrow::left);
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::customize);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.menu_open () && wheel.page () == ActionWheel::world);
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::weather);
  wheel.arrow (ActionWheel::Arrow::down);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::mountains);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.settings->landscape.levels[Landscape::mountains] ==
               Landscape::high);
  wheel.advance (-1);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::town);
  MOPPE_CHECK (wheel.navigate (std::nullopt));
  wheel.advance (-3);
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::create_world);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::back);
  MOPPE_CHECK (wheel.action (1).kind == WheelAction::new_world);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::create_world);
  MOPPE_CHECK (wheel.navigate (std::nullopt));
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::new_world);
  MOPPE_CHECK (wheel.navigate (std::nullopt));
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::customize);
  // The keyboard shortcut arrives without first aiming at a wedge.
  wheel.main_menu (false, ActionWheel::WorldSettings {});
  MOPPE_CHECK (wheel.navigate (WheelAction::new_world));
  MOPPE_CHECK (wheel.action (1).kind == WheelAction::new_world);
  MOPPE_CHECK (wheel.navigate (std::nullopt));
  MOPPE_CHECK (!wheel.navigate (std::nullopt));
  wheel.close ();
  MOPPE_CHECK (!wheel.menu_open ());
}

MOPPE_TEST (controls_guide_follows_the_device_and_screen_orientation) {
  using namespace game;
  ActionWheel wheel;
  const auto full = 1.f * control_signal[one];
  wheel.main_menu (true);
  wheel.stick ({}, {});
  wheel.stick (full, {});
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::controls);
  MOPPE_CHECK (wheel.navigate (wheel.selected ()));
  MOPPE_CHECK (wheel.page () == ActionWheel::guide);
  MOPPE_CHECK (wheel.index () == ActionWheel::gamepad);
  wheel.stick ({}, {});
  for (int i = 0; i < 10; ++i)
    wheel.stick (full, {});
  MOPPE_CHECK (wheel.index () == ActionWheel::basics);
  MOPPE_CHECK (wheel.navigate (std::nullopt));
  for (bool tall : { false, true }) {
    const auto w = (tall ? 390.f : 1024.f) * u::pt;
    const auto h = (tall ? 844.f : 540.f) * u::pt;
    const auto l = wheel.layout (w, h);
    MOPPE_CHECK (wheel.point (l, l.x + .7f * l.radius, l.y, true));
    MOPPE_CHECK (wheel.navigate (wheel.selected ()));
    MOPPE_CHECK (wheel.index () == ActionWheel::basics);
    const auto guide = wheel.guide_layout (w, h);
    MOPPE_CHECK (guide.portrait == tall);
    for (int i = 0; i < ActionWheel::chapter_count; ++i) {
      MOPPE_CHECK (!wheel.guide_point (guide, guide.tab_x (i), guide.tab_y ()));
      MOPPE_CHECK (wheel.index () == i);
    }
    MOPPE_CHECK (wheel.guide_point (guide, guide.back_x (), guide.footer_y ()));
    MOPPE_CHECK (wheel.navigate (wheel.selected ()));
    MOPPE_CHECK (wheel.selected ().kind == WheelAction::controls);
  }
  MOPPE_CHECK (platform::key_named ("§") == platform::Key::Cheat);
}

MOPPE_TEST (gamepad_stick_clicks_and_dpad_send_one_edge_and_release_cleanly) {
  using namespace platform;
  struct Host : Game {
    void setup (render::Renderer&, int, int) override {}
    void tick (seconds_t) override {}
    void render (render::Renderer&) override {}
    void gamepad_key (Key k, bool down) override {
      if (down)
        pressed.push_back (k);
      else
        released.push_back (k);
    }
    std::vector<Key> pressed, released;
  } game;
  GamepadMapper pad (game);
  GamepadReading reading;
  reading.left_click = true;
  reading.right_click = true;
  reading.menu = true;
  reading.view = true;
  reading.dpad_right = true;
  const auto state = pad.map (reading);
  pad.map (reading);
  MOPPE_CHECK (state.dpad && state.steer == 1.f * control_signal[one]);
  const std::vector<Key> keys {
    Key::Right, Key::B, Key::Cheat, Key::Escape, Key::L
  };
  MOPPE_CHECK (game.pressed == keys);
  pad.release ();
  MOPPE_CHECK (game.released == keys);
  for (auto k : { Key::Escape,
                  Key::Q,
                  Key::R,
                  Key::Tab,
                  Key::B,
                  Key::Space,
                  Key::Cheat })
    MOPPE_CHECK (touch_key (touch_character (k)) == k);
}

MOPPE_TEST (remote_pad_replays_view_selection_and_both_sticks) {
  using namespace platform;
  struct Host : Game {
    void setup (render::Renderer&, int, int) override {}
    void tick (seconds_t) override {}
    void render (render::Renderer&) override {}
    void gamepad_key (Key k, bool down) override {
      edges.emplace_back (k, down);
    }
    std::vector<std::pair<Key, bool>> edges;
  } game;
  const auto file =
    std::filesystem::temp_directory_path () / "moppe-pad-test.txt";
  std::ofstream (file) << "seq 1\npad 0 0 0 0 view\nwait .1\n"
                          "pad 1 -1 -1 0 a\nwait .1\npad off\n";
  RemoteControl remote (game, file.string ());
  remote.poll (host_time (0));
  std::filesystem::remove (file);
  MOPPE_CHECK (game.edges.size () == 1);
  remote.poll (host_time (.11));
  const auto* c = remote.controls ();
  MOPPE_CHECK (c && c->steer == 1.f * control_signal[one]);
  MOPPE_CHECK (c->drive == -1.f * control_signal[one]);
  MOPPE_CHECK (c->look_x == -1.f * control_signal[one]);
  remote.poll (host_time (.21));
  MOPPE_CHECK (!remote.controls ());
  const decltype (game.edges) expected {
    { Key::L, true },  { Key::E, true },  { Key::Restart, true },
    { Key::L, false }, { Key::E, false }, { Key::Restart, false }
  };
  MOPPE_CHECK (game.edges == expected);
}

MOPPE_TEST (input_frame_adapter_tracks_left_and_right_hand_pointing) {
  game::InputFrameAdapter input;
  auto frame = input.take_frame ();
  MOPPE_CHECK (!frame.point_hand[0] && !frame.point_hand[1]);

  input.point_hand (0, true);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.point_hand[0] && !frame.point_hand[1]);

  // Both hands can point at the same time and stay held across ticks.
  input.point_hand (1, true);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.point_hand[0] && frame.point_hand[1]);
  frame = input.take_frame ();
  MOPPE_CHECK (frame.point_hand[0] && frame.point_hand[1]);

  input.point_hand (0, false);
  frame = input.take_frame ();
  MOPPE_CHECK (!frame.point_hand[0] && frame.point_hand[1]);

  input.clear ();
  frame = input.take_frame ();
  MOPPE_CHECK (!frame.point_hand[0] && !frame.point_hand[1]);
}
