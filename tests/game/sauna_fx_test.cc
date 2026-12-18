#include <moppe/game/frame_view.hh>
#include <moppe/game/sauna_fx.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_room.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/render/draw.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>

using namespace moppe;
using namespace moppe::game;

namespace {
  struct SaunaEffects {
    SaunaSite site;
    SaunaRoom room;
    FrameView frame;
    render::DrawList draw;
    test::RecordingRenderer renderer;

    SaunaEffects () {
      site.at = position (Vec3 (47911.2f, 241.71f, 68318.8f));
      site.forward = unit_direction (Vec3 (0, 0, 1));
      frame.camera.position = site.at;
    }

    struct Reach {
      meters_t high {}, front {};
    };

    Reach sample (bool cutaway = true) {
      draw.clear (site.at);
      draw_sauna_effects (draw, site, room, frame, cutaway, renderer);
      Reach reach;
      for (const auto& v : draw.vertices ()) {
        if (v.color.a < 10)
          continue;
        reach.high = std::max (reach.high, v.py * u::m);
        reach.front = std::max (reach.front, v.pz * u::m);
      }
      return reach;
    }
  };
}

MOPPE_TEST (sauna_steam_leaves_the_stones_before_reaching_the_ceiling) {
  SaunaEffects s;
  s.room.heat.steam = s.room.heat.hiss = 1.f * proportion[one];
  s.room.splash = .13f * u::s;
  s.frame.environment.time = s.room.splash;
  const auto early = s.sample ().high;
  MOPPE_CHECK (early >= y_of (sauna_layout::water_strike));
  MOPPE_CHECK (early < y_of (sauna_layout::water_strike) + .3f * u::m);
  s.room.splash = s.frame.environment.time = 1.15f * u::s;
  MOPPE_CHECK (s.sample ().high > 1.70f * u::m);

  s.room.heat.steam = s.room.heat.hiss = {};
  s.room.heat.humidity = 1.f * proportion[one];
  MOPPE_CHECK (s.sample ().front < sauna_layout::half_depth);
  s.room.heat.door_open = true;
  s.room.door = 1.f * proportion[one];
  s.room.latch = .02f * u::s;
  MOPPE_CHECK (s.sample ().front < sauna_layout::half_depth);
  s.room.latch = 1.8f * u::s;
  MOPPE_CHECK (s.sample ().front > sauna_layout::half_depth);
}

MOPPE_TEST (sauna_cutaway_keeps_the_fire_and_omits_chimney_smoke) {
  SaunaEffects s;
  s.sample (false);
  MOPPE_CHECK (s.draw.empty ());
  MOPPE_CHECK (s.room.heat.apply (SaunaAction::light));
  s.room.heat.advance (30.f * u::s);
  MOPPE_CHECK (s.sample (false).high > y_of (sauna_layout::flue));
  const auto cut = s.sample ().high;
  MOPPE_CHECK (cut > .2f * u::m && cut < .65f * u::m);
  for (const auto& r : s.draw.runs ())
    MOPPE_CHECK (r.state.blend && r.state.depth_test && !r.state.depth_write);
}

MOPPE_TEST (sauna_banked_coals_keep_glowing_behind_the_closed_damper) {
  SaunaEffects s;
  s.room.heat.embers = 1.f * proportion[one];
  const auto shines_through_drawer = [&] {
    for (const auto& v : s.draw.vertices ())
      if (v.py * u::m < .18f * u::m && v.color.a > 10)
        return true;
    return false;
  };
  s.sample ();
  MOPPE_CHECK (shines_through_drawer ());
  s.room.heat.draft_open = false;
  s.sample ();
  MOPPE_CHECK (!shines_through_drawer ());
  const auto has_coals = std::any_of (
    s.draw.runs ().begin (), s.draw.runs ().end (), [] (const auto& run) {
      return !run.state.additive && run.count > 0;
    });
  MOPPE_CHECK (has_coals);
}

MOPPE_TEST (sauna_splint_tracks_the_hand_until_the_fire_catches) {
  SaunaEffects s;
  auto& gesture = s.room.stove;
  MOPPE_CHECK (gesture.start (s.room.heat, SaunaAction::light));
  s.sample ();
  MOPPE_CHECK (s.draw.empty ());
  const auto step = .001f * u::s;
  MOPPE_CHECK (!gesture.step (gesture.contact () - step));
  const auto spark = s.sample ().high;
  MOPPE_CHECK (spark > .25f * u::m && !s.room.heat.burning ());
  MOPPE_CHECK (gesture.step (step * 2) == SaunaAction::light);
  MOPPE_CHECK (s.room.heat.apply (SaunaAction::light));
  s.room.load = {};
  MOPPE_CHECK (abs (s.sample ().high - spark) < .02f * u::m);
  gesture.step (.9f * u::s);
  s.room.heat.advance (.9f * u::s);
  MOPPE_CHECK (s.sample ().high > spark);
}
