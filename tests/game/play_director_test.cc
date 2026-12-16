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
