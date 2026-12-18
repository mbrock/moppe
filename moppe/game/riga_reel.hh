#pragma once

// Two scripted walks. Cut between fixtures, but let the normal offers,
// buttons, clock and character animations do the work at each stop.
#include <moppe/game/affordances.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/game/world_places.hh>
#include <moppe/render/renderer.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace moppe::game::riga::reel {
  inline bool selected (std::string_view script) {
    return script == "fukusima-play" || script == "kalna-play";
  }

  inline void stand (const ScriptStage& s,
                     const RigaFrame& f,
                     displacement_t where,
                     direction_t facing,
                     bool raised = false) {
    const auto at = f.world (where);
    s.session.walker ().spawn (raised ? at : s.ground.on_ground (plan (at)),
                               facing);
    s.session.logic ().m_fp_eye = s.session.walker ().eye_position ();
    s.session.settle_camera (s.ground.surface ());
    if (s.renderer)
      s.renderer->reset_temporal_state ();
  }

  inline void stage (const ScriptStage& s, std::string_view script) {
    const auto& sites = s.places.riga;
    if (script == "fukusima-play") {
      if (!sites.fukusima)
        throw std::runtime_error ("This world has no Fukušima");
      const auto& f = sites.fukusima->sauna;
      stand (
        s, f, displacement (Vec3 (6.82f, .185f, -1.23f)), -f.forward, true);
    } else {
      if (!sites.kalna)
        throw std::runtime_error ("This world has no Kalna");
      const auto f = tomato_bed (*sites.kalna, 0);
      stand (s, f, displacement (Vec3 (0, 0, 1.08f)), -f.forward);
    }
  }

  inline InputFrame play (const ScriptStage& s,
                          std::string_view script,
                          seconds_t before,
                          seconds_t now) {
    InputFrame input;
    const auto tap = [&] (seconds_t mark) {
      return before < mark && now >= mark;
    };
    const auto& state = s.session.logic ();
    const auto press = [&] (seconds_t mark,
                            std::optional<RigaAction> action = std::nullopt,
                            Button button = Button::use) {
      if (!tap (mark))
        return;
      const auto offer = affordances (s.session, s.ground.surface (), &s.around)
                           .for_button (button);
      const auto verb =
        action ? Affordance::Verb::visit_riga : Affordance::Verb::get_up;
      if (!offer || offer->refused || offer->verb != verb ||
          (action && offer->activity != *action))
        throw std::runtime_error (std::string (script) + " missed offer at " +
                                  std::to_string (seconds_value (mark)) + "s");
      std::cerr << "moppe: " << script << ' ' << seconds_value (mark) << "s "
                << (action ? label (state.m_riga, *offer, state.m_total_time)
                           : "Get up")
                << '\n';
      input.use = button == Button::use;
      input.light_fire = button == Button::fire;
    };

    // Camera moves are local to the same assembly as the action.
    const auto shot = [&] (const RigaFrame& f,
                           seconds_t start,
                           seconds_t duration,
                           displacement_t from,
                           displacement_t to,
                           displacement_t target,
                           degrees_t fov) {
      const auto t =
        std::clamp (scalar_value ((now - start) / duration), 0.f, 1.f);
      const auto rotate = [&] (displacement_t v) {
        return along (f.across (), x_of (v)) +
               displacement (meters_t {}, y_of (v), meters_t {}) +
               along (f.forward, z_of (v));
      };
      s.cameras.insert ({ f.at,
                          rotate (from + (to - from) * (t * t * (3 - 2 * t))),
                          rotate (target),
                          { fov, 1.36f * aspect_ratio[one] } });
    };
    const auto nap =
      [&] (RigaFrame f, bool kalna, seconds_t start, seconds_t duration) {
        f.forward = hammock_across (hammock (f, kalna));
        if (tap (start))
          stand (s, f, displacement (Vec3 (0, 0, .79f)), -f.forward);
        if (kalna)
          shot (f,
                start,
                duration,
                displacement (Vec3 (-2.45f, 2.12f, 4.35f)),
                displacement (Vec3 (1.6f, 2.92f, 3.36f)),
                displacement (Vec3 (0, .89f, 0)),
                46.f * u::deg);
        else
          // Stay under the sail and in front of its central support.
          shot (f,
                start,
                duration,
                displacement (Vec3 (-2.03f, 1.96f, 2.65f)),
                displacement (Vec3 (1.57f, 2.46f, 2.63f)),
                displacement (Vec3 (0, .89f, 0)),
                52.f * u::deg);
        press (start + .45f * u::s, RigaAction::sleep);
        const auto elapsed = now - start;
        if (elapsed > 3.f * u::s && elapsed < 6.f * u::s)
          input.turn = .22f * std::sin (seconds_value (elapsed) * 2.2f) *
                       control_signal[one];
        press (start + duration - 2.5f * u::s);
      };

    if (script == "fukusima-play") {
      const auto& f = *s.places.riga.fukusima;
      if (now < 3.5f * u::s) {
        shot (f.sauna,
              seconds_t {},
              3.5f * u::s,
              displacement (Vec3 (8.64f, 1.53f, -.54f)),
              displacement (Vec3 (8.14f, 1.2f, -1.34f)),
              displacement (Vec3 (6.8f, 1.06f, -2.16f)),
              56.f * u::deg);
        press (.78f * u::s, RigaAction::light);
        press (2.45f * u::s, RigaAction::feed);
      } else if (now < 11.5f * u::s) {
        if (tap (3.5f * u::s))
          stand (s,
                 f.sauna,
                 displacement (Vec3 (8.13f, .185f, -3.65f)),
                 -f.sauna.forward,
                 true);
        shot (f.sauna,
              3.5f * u::s,
              8.f * u::s,
              displacement (Vec3 (8.76f, 2.4f, -2.9f)),
              displacement (Vec3 (8.91f, 2.1f, -3.04f)),
              displacement (Vec3 (7.53f, 1.39f, -4.28f)),
              57.f * u::deg);
        press (3.95f * u::s, RigaAction::bathe);
        if (now >= 4.4f * u::s && now < 6.65f * u::s)
          input.drive = 1.f * control_signal[one];
        press (7.f * u::s, RigaAction::pour, Button::fire);
        if (tap (8.15f * u::s) &&
            state.m_riga.stove.steam < .2f * proportion[one])
          throw std::runtime_error ("Fukušima stones failed to steam");
        press (10.f * u::s);
      } else if (now < 16.5f * u::s) {
        if (tap (11.5f * u::s))
          stand (s, f.bus, displacement (Vec3 (-1.88f, 0, 0)), f.bus.across ());
        shot (f.bus,
              11.5f * u::s,
              5.f * u::s,
              displacement (Vec3 (-6.2f, 1.82f, -2.6f)),
              displacement (Vec3 (-5.7f, 1.92f, -.97f)),
              displacement (Vec3 (0, 1.42f, .04f)),
              43.f * u::deg);
        press (12.35f * u::s, RigaAction::start_record);
      } else if (now < 22.f * u::s) {
        if (tap (16.5f * u::s))
          stand (s, f.fire, displacement (Vec3 (0, 0, 1.34f)), -f.fire.forward);
        shot (f.fire,
              16.5f * u::s,
              5.5f * u::s,
              displacement (Vec3 (-3.65f, 1.45f, -1.2f)),
              displacement (Vec3 (-2.87f, 1.47f, .86f)),
              displacement (Vec3 (0, .86f, .48f)),
              44.f * u::deg);
        press (16.8f * u::s, RigaAction::light_pit, Button::fire);
      } else {
        nap (f.hammock, false, 22.f * u::s, 10.f * u::s);
      }
    } else {
      const auto& k = *s.places.riga.kalna;
      const auto bed = tomato_bed (k, 0);
      if (now < 4.5f * u::s) {
        shot (bed,
              seconds_t {},
              4.5f * u::s,
              displacement (Vec3 (2.5f, 1.15f, -2.2f)),
              displacement (Vec3 (2.4f, .94f, -1.22f)),
              displacement (Vec3 (0, .41f, .25f)),
              46.f * u::deg);
        press (.9f * u::s, RigaAction::water);
      } else if (now < 15.9f * u::s) {
        nap (k.hammock, true, 4.5f * u::s, 11.4f * u::s);
      } else {
        if (tap (15.9f * u::s))
          stage (s, script);
        shot (bed,
              15.9f * u::s,
              4.1f * u::s,
              displacement (Vec3 (1.6f, .88f, -1.02f)),
              displacement (Vec3 (2.7f, 1.2f, -1.8f)),
              displacement (Vec3 (0, .36f, .25f)),
              48.f * u::deg);
        press (17.5f * u::s, RigaAction::harvest);
      }
    }
    return input;
  }
}
