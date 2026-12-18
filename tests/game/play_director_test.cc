#include <moppe/game/doing.hh>
#include <moppe/game/input_frame_adapter.hh>
#include <moppe/game/play_director.hh>
#include <tests/test.hh>

namespace moppe::game::test {
  MOPPE_TEST (play_director_keeps_the_shot_and_releases_the_shared_clock) {
    PlayDirector director;
    PlayState state {
      .menu = true, .pointing = true, .script = true, .demo = true
    };
    auto plan = director.read (state);
    MOPPE_CHECK (plan.scene == PlayScene::point);
    MOPPE_CHECK (plan.pilot == Pilot::paused);
    MOPPE_CHECK (director.read (state) == plan);

    state.connected = true;
    plan = director.read (state);
    MOPPE_CHECK (plan.scene == PlayScene::point);
    MOPPE_CHECK (plan.pilot == Pilot::coast);
    state.menu = false;
    MOPPE_CHECK (director.read (state).pilot == Pilot::walk);
    state.script = false;
    MOPPE_CHECK (director.read (state).pilot == Pilot::demo);
    state.demo = false;
    MOPPE_CHECK (director.read (state).pilot == Pilot::player);
    state.menu = true;
    state.connected = false;
    MOPPE_CHECK (director.read (state).pilot == Pilot::paused);
  }

  MOPPE_TEST (the_map_borrows_the_pointer_while_the_rider_keeps_the_bars) {
    PlayDirector director;
    PlayState state { .pointing = true };
    MOPPE_CHECK (director.read (state).pointing ());
    state.reading_map = true;
    const auto reading = director.read (state);
    MOPPE_CHECK (!reading.pointing ());
    MOPPE_CHECK (reading.guiding ());
    MOPPE_CHECK (reading.pilot == Pilot::player);
    state.dialog = true;
    MOPPE_CHECK (!director.read (state).guiding ());
    state.dialog = false;
    state.rescue = true;
    MOPPE_CHECK (!director.read (state).guiding ());
    state.rescue = false;
    state.reading_map = false;
    MOPPE_CHECK (director.read (state).pointing ());
  }

  MOPPE_TEST (a_postcard_borrows_the_lens_but_cannot_keep_the_bars) {
    PlayDirector director;
    const auto film = director.read ({ .filming = true, .pointing = true });
    MOPPE_CHECK (film.scene == PlayScene::letter);
    SteeringState state { .guiding = film.guiding () };
    MOPPE_CHECK (director.guidance (state) == Guidance::cancel);
    state.postcard = true;
    MOPPE_CHECK (director.guidance (state) == Guidance::keep);
    state.manual = true;
    MOPPE_CHECK (director.guidance (state) == Guidance::cancel);
    state.manual = false;
    MOPPE_CHECK (director.guidance (state) == Guidance::keep);
    state.mode_changed = true;
    MOPPE_CHECK (director.guidance (state) == Guidance::cancel);
  }

  MOPPE_TEST (a_wheelie_takes_the_bars_but_a_look_does_not) {
    using platform::Key;
    PlayDirector director;
    InputFrameAdapter controls;
    const auto guidance = [&] (bool foot) {
      const auto input = controls.take_frame (.01f * u::s);
      MOPPE_CHECK (input.look_yaw != radians_t {});
      return director.guidance (
        { .manual = SteeringState::manual_control (
            input, foot ? Doing::on_foot () : Doing::driving (Machine::bike)),
          .hang_on_foot = foot && input.hang_hammock,
          .guiding = true });
    };
    controls.key (Key::Right, true);
    MOPPE_CHECK (guidance (false) == Guidance::keep);
    controls.key (Key::R, true);
    MOPPE_CHECK (guidance (false) == Guidance::cancel);
    MOPPE_CHECK (guidance (false) == Guidance::cancel);
    controls.key (Key::R, false);
    MOPPE_CHECK (guidance (false) == Guidance::keep);
    controls.key (Key::Shift, true);
    MOPPE_CHECK (guidance (true) == Guidance::keep);
    MOPPE_CHECK (guidance (false) == Guidance::cancel);
    controls.key (Key::Shift, false);
    controls.key (Key::B, true);
    MOPPE_CHECK (guidance (true) == Guidance::cancel);
    MOPPE_CHECK (guidance (true) == Guidance::keep);
  }

  MOPPE_TEST (the_pump_and_beacons_leave_the_truck_parked) {
    using platform::Key;
    InputFrameAdapter controls;
    const auto truck = Doing::driving (Machine::fire_truck);
    const auto bike = Doing::driving (Machine::bike);
    for (const auto key : { Key::E, Key::R }) {
      controls.key (key, true);
      const auto down = controls.take_frame (.01f * u::s);
      MOPPE_CHECK (!SteeringState::manual_control (down, truck));
      MOPPE_CHECK (SteeringState::manual_control (down, bike));
      controls.key (key, false);
    }
    InputFrame input;
    input.use = true;
    input.drive = 1.f * control_signal[one];
    MOPPE_CHECK (SteeringState::manual_control (input, truck));
  }

  MOPPE_TEST (point_guidance_matches_every_route_cancellation_case) {
    PlayDirector director;
    for (unsigned mask = 0; mask < 64; ++mask) {
      const SteeringState state { .manual = bool (mask & 1),
                                  .mode_changed = bool (mask & 2),
                                  .cycle_camera = bool (mask & 4),
                                  .hang_on_foot = bool (mask & 8),
                                  .postcard = bool (mask & 16),
                                  .guiding = bool (mask & 32) };
      const bool cancel = state.manual || (!state.guiding && !state.postcard) ||
                          state.mode_changed || state.cycle_camera ||
                          state.hang_on_foot;
      const auto expected = cancel ? Guidance::cancel : Guidance::keep;
      MOPPE_CHECK (director.guidance (state) == expected);
      MOPPE_CHECK (director.guidance (state) == expected);
    }
  }

  MOPPE_TEST (play_director_resumes_the_next_live_scene_after_a_cut) {
    PlayDirector director;
    PlayState state { .air_mail = true,
                      .opening = true,
                      .rescue = true,
                      .customizing = true,
                      .returning = true,
                      .filming = true,
                      .pointing = true };
    const auto scene = [&] { return director.read (state).scene; };
    MOPPE_CHECK (scene () == PlayScene::air_mail);
    state.air_mail = false;
    MOPPE_CHECK (scene () == PlayScene::opening);
    state.opening = false;
    MOPPE_CHECK (scene () == PlayScene::rescue);
    state.rescue = false;
    MOPPE_CHECK (scene () == PlayScene::customizer);
    state.customizing = false;
    MOPPE_CHECK (scene () == PlayScene::return_trip);
    MOPPE_CHECK (!director.read (state).in_field ());
    state.returning = false;
    MOPPE_CHECK (scene () == PlayScene::letter);
    MOPPE_CHECK (director.read (state).in_field ());
    state.studio = true;
    MOPPE_CHECK (scene () == PlayScene::field);
    state.studio = false;
    state.filming = false;
    MOPPE_CHECK (scene () == PlayScene::point);
    state.moon = true;
    MOPPE_CHECK (scene () == PlayScene::moon);
    MOPPE_CHECK (director.read ({}).scene == PlayScene::field);
  }
}
