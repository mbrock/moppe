#include <moppe/game/yard.hh>

#include <moppe/game/game_session.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::yard {
  namespace {
    constexpr auto mm = .001f * u::m;
    displacement_t offset (int x, int y, int z) {
      return displacement (x * mm, y * mm, z * mm);
    }
    constexpr auto full = 1.f * proportion[one];
  }

  void take (GameSession& s, const KalnaSite& k, plan_extent_t period) {
    auto& play = s.logic ().m_riga.yard;
    auto f = barrow (k, play);
    f.at = terrain::nearest_image (f.at, s.walker ().position (), period);
    play.pushing = true;
    play.pulling_out = !play.parked;
    play.parked = f;
    s.walker ().spawn (f.world (displacement ({}, {}, -stance)), f.forward);
  }

  void park (YardPlay& play) {
    play.pushing = false;
    play.pulling_out = false;
  }

  void start_slide (GameSession& s, const KalnaSite& k, plan_extent_t period) {
    auto& play = s.logic ().m_riga.yard;
    play.sliding = true;
    play.ride = {};
    auto lip = slide (k, {});
    lip.at = terrain::nearest_image (lip.at, s.walker ().position (), period);
    s.walker ().spawn (lip.at, lip.forward);
  }

  void step (GameSession& s,
             const Surroundings& around,
             InputFrame& input,
             seconds_t dt) {
    auto& logic = s.logic ();
    auto& play = logic.m_riga.yard;
    const auto period =
      around.places ? around.places->period : plan_extent_t {};
    if (!around.riga || !around.riga->kalna)
      return;
    const auto& k = *around.riga->kalna;
    for (auto& door : play.doors)
      door.advance (dt);
    sand::step (logic.m_sand, dt);
    if (logic.m_doing != Doing::on_foot () || logic.m_on_moon ||
        logic.m_camp.resting || logic.m_game_over) {
      if (logic.m_sand.active)
        sand::end (logic.m_sand);
      play.sliding = false;
      park (play);
      return;
    }
    if (play.sliding) {
      input = {};
      play.ride = std::min (ride_time, play.ride + dt);
      const auto pose = slide (k, play.ride);
      const auto at =
        terrain::nearest_image (pose.at, s.walker ().position (), period);
      s.walker ().spawn (at, pose.forward);
      play.sliding = play.ride < ride_time;
    }
    if (logic.m_sand.active)
      input = {};
    if (!play.pushing)
      return;
    // Keep both hands on the handles. Back a parked wheelbarrow out
    // until the wheel clears the jamb, yielding to any steering input.
    input.run = false;
    input.boost = {};
    if (play.pulling_out) {
      const auto p = room (k, store).local (s.walker ().position (), period);
      if (x_of (p) > 5680 * mm || abs (input_value (input.drive)) > .1f ||
          abs (input_value (input.turn)) > .1f ||
          abs (input.look_yaw) > .005f * u::rad)
        play.pulling_out = false;
      else
        input.drive = -.9f * control_signal[one];
    }
    const auto limit = 2.2f * u::rad / u::s * dt;
    input.look_yaw = std::clamp (
      input.look_yaw + limit * input_value (input.turn), -limit, limit);
    input.turn = {};
    if (input.drive > control_signal_t {})
      input.drive *= .64f;
  }

  void follow (GameSession& s, const WorldGround& ground, const KalnaSite& k) {
    auto& play = s.logic ().m_riga.yard;
    if (!play.pushing || !play.parked)
      return;
    auto& f = *play.parked;
    auto& walker = s.walker ();
    const auto feet = walker.position ();
    f.at = terrain::nearest_image (f.at, feet, ground.period ());
    if (walker.swimming () || (feet - f.at).magnitude () > 2.f * u::m) {
      park (play);
      return;
    }
    RigaFrame next { feet, walker.heading () };
    const auto want = next.world (displacement ({}, {}, stance));
    const auto shell = room (k, store);
    const auto support = [&] (position_t at) {
      const auto p = shell.local (at, ground.period ());
      if (abs (x_of (p)) < 3029 * mm && abs (z_of (p)) < 1162 * mm)
        return y_of (k.container.at) + 162 * mm;
      return y_of (ground.on_ground (plan (at)));
    };
    next.at = want;
    const auto tyre = support (wheel (next).at);
    const auto rest = support (next.world (offset (0, 0, -196)));
    // Keep the tyre on the ground through the lip of the container.
    // The rubber feet land 711 mm behind the axle once set down.
    next.at = at_height (plan (want), tyre);
    bool blocked =
      abs (tyre - y_of (f.at)) > 310 * mm || abs (tyre - rest) > 310 * mm;
    // The full tray, not just the walker's feet, has to fit. Sweep its
    // front and rear through each turn as well as over straight runs.
    for (int z : { -280, 300 }) {
      const auto old = f.world (offset (0, 490, z));
      const auto to = next.world (offset (0, 490, z));
      if ((to - old).magnitude () > .01f * mm &&
          ground.trunks.cast_mover (old, {}, {}, 319 * mm, to - old) < full)
        blocked = true;
    }
    if (blocked) {
      const auto last = f.world (displacement ({}, {}, -stance));
      walker.spawn (at_height (plan (last), support (last)), f.forward);
      return;
    }
    play.footing = std::atan2 (meters_value (rest - tyre), .711f) * u::rad;
    const auto distance = dot (next.forward, wheel (next).at - wheel (f).at);
    play.wheel =
      fmod (play.wheel + (distance / radius).numerical_value_in (one) * u::rad,
            2.f * PI * u::rad);
    f = next;
  }
}
