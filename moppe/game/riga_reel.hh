#pragma once

// Scripted walks. Cut between fixtures, but let the normal offers,
// buttons, clock and character animations do the work at each stop.
#include <moppe/game/affordances.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/hola_reel.hh>
#include <moppe/game/irrigation_reel.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/world_places.hh>
#include <moppe/game/yard_view.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_digger.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace moppe::game::riga::reel {
  inline bool selected (std::string_view script) {
    return script == "fukusima-play" || script == "kalna-play" ||
           script == "kalna-yard" || script == "kalna-sand" ||
           script == "kalna-digger" || script == "kalna-water" ||
           script == "kalna-hose" || script == "hola-play" ||
           script == "little-country";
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
    if (script == "hola-play") {
      hola_stage (s, stand);
      return;
    }
    if (script == "fukusima-play") {
      if (!sites.fukusima)
        throw std::runtime_error ("This world has no Fukušima");
      const auto& f = sites.fukusima->sauna;
      stand (
        s, f, displacement (Vec3 (6.82f, .185f, -1.23f)), -f.forward, true);
    } else {
      if (!sites.kalna)
        throw std::runtime_error ("This world has no Kalna");
      if (script == "kalna-water" || script == "kalna-hose") {
        const auto& w = sites.kalna->water;
        if (!w.installed ())
          throw std::runtime_error ("No water supply at Kalna");
        if (script == "kalna-hose") {
          // A manual control probe, starting with the coil in hand.
          const auto& tap = w.taps ()[0].base;
          stand (s, tap, displacement (Vec3 (0, 0, .81f)), -tap.forward);
          auto& p = s.session.logic ().m_riga.water;
          p.supply_open = true;
          p.hose = irrigation::Place::hand;
        } else {
          stand (s, w.well, displacement (Vec3 (0, 0, .525f)), -w.well.forward);
        }
        return;
      }
      if (script == "little-country") {
        const auto& f = sites.kalna->playhouse;
        stand (s, f, displacement (Vec3 (-.35f, 0, 1.42f)), -f.forward);
        const auto a = affordances (s.session, s.ground.surface (), &s.around)
                         .for_button (Button::use);
        if (!a || a->activity != RigaAction::sand || a->object != 2)
          throw std::runtime_error ("No opening under the playhouse");
        perform (s.session, s.ground.surface (), &s.around, *a);
        return;
      }
      if (script == "kalna-sand" || script == "kalna-digger") {
        const auto f = sand::frame (*sites.kalna);
        stand (s, f, displacement (Vec3 (0, 0, 1.33f)), -f.forward);
        if (script == "kalna-digger")
          return;
        const auto a =
          affordances (s.session, s.ground.surface (), &s.around).prompt ();
        if (!a || a->verb != Affordance::Verb::visit_riga ||
            a->activity != RigaAction::sand || a->button)
          throw std::runtime_error ("No sand within reach");
        perform (s.session, s.ground.surface (), &s.around, *a);
        return;
      }
      if (script == "kalna-yard") {
        const auto f = yard::room (*sites.kalna, yard::store);
        stand (s, f, displacement (Vec3 (4.56f, 0, 0)), -f.across ());
        return;
      }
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
    if (script == "little-country") {
      auto& p = s.session.logic ().m_sand.country;
      if (tap (2.f * u::s))
        country::action (p, country::scoop, true);
      if (tap (2.15f * u::s))
        country::action (p, country::ride_on, true);
      if (tap (3.42f * u::s))
        country::action (p, country::jump, true);
      if (tap (4.18f * u::s))
        country::action (p, country::jump, true);
      if (tap (3.82f * u::s) || tap (4.27f * u::s) || tap (11.8f * u::s) ||
          tap (20.2f * u::s))
        country::action (p, country::jump, false);
      if (tap (5.25f * u::s))
        country::action (p, country::ride_on, false);
      if (tap (5.1f * u::s))
        country::action (p, country::tap, true);
      if (tap (6.35f * u::s))
        country::action (p, country::view, true);
      // Cut to the other crossings once the operator has prepared them.
      const auto stage = [&] (country::Crossing crossing, int station) {
        country::lay (p, crossing);
        p.wide = false;
        p.bike.x = station * country::pitch;
        p.go = true;
        p.course.bucket = country::finish;
      };
      if (tap (7.f * u::s)) {
        stage (country::keep, 10);
        p.course.bed.fill (88);
      }
      if (tap (10.5f * u::s)) {
        stage (country::bridge, 18);
        p.course.planks = country::bank - country::dock - 2;
        p.course.hose = true;
        p.course.water = country::road - 6 * country::mm;
      }
      if (tap (11.30f * u::s))
        country::action (p, country::jump, true);
      if (tap (14.f * u::s)) {
        stage (country::ferry, country::dock);
        p.course.water = country::road - 6 * country::mm;
        p.go = false;
        p.course.bucket = p.bike.x;
        country::action (p, country::signal, true);
        country::action (p, country::tap, true);
      }
      if (tap (14.4f * u::s) || tap (17.75f * u::s))
        country::action (p, country::scoop, true);
      if (tap (15.4f * u::s))
        p.right = true;
      if (tap (17.7f * u::s))
        p.right = false;
      if (tap (18.75f * u::s))
        p.go = true;
      if (tap (19.75f * u::s))
        country::action (p, country::jump, true);
      // Truck around the spindle with the rider, keeping the summer
      // garden beyond the blade out of focus at this scale.
      const auto tray = sand::frame (*s.places.riga.kalna);
      const auto lens = [&] (int lead, int out, int up, int look, int field) {
        const auto x =
          p.course.crossing == country::bridge
            ? p.bike.x + std::clamp ((country::lip - p.bike.x) * .68f,
                                     -61 * country::mm,
                                     61 * country::mm)
            : p.bike.x;
        const auto y =
          p.course.crossing == country::bridge ? country::road : p.follow;
        const auto point = [&] (int dx, int dr, int dy) {
          const auto v =
            sand::detail::swing (country::angle (x + dx * country::mm),
                                 country::radius + dr * country::mm);
          return along (tray.across (), x_of (v)) +
                 along (tray.forward, z_of (v)) +
                 displacement ({}, y + dy * country::mm, {});
        };
        const auto eye = point (lead, out, up);
        const auto target = point (look, 0, 45);
        s.cameras.insert ({ tray.at,
                            eye,
                            target,
                            CaptureCameras::Lens::portrait (
                              field * u::deg, (target - eye).magnitude ()) });
      };
      const auto t = seconds_value (now);
      if (t > 1.72f && t < 3.4f)
        lens (132, 112, 26, 4, 38);
      else if (t >= 3.4f && t < 5.1f)
        lens (-40, 228, 61, 26, 38);
      else if (t >= 7 && t < 10.5f)
        lens (int (100 * (9 - t)), 278, 116, 14, 43);
      else if (t >= 10.5f && t < 14)
        lens (-22, 218, 156, 25, 39);
      else if (t >= 14 && t < 18.7f)
        lens (int (108 * (16 - t)), 497, 152, 0, 45);
      else if (t >= 18.7f)
        lens (-113, 171, 49, 24, 41);
      return input;
    }
    if (script == "kalna-sand") {
      auto& tray = s.session.logic ().m_sand;
      const auto width = s.renderer ? s.renderer->width_pts () : 1280;
      const auto height = s.renderer ? s.renderer->height_pts () : 720;
      sand::demo (tray, now, width * 1.f * u::pt, height * 1.f * u::pt);
      if (!tray.active ||
          (tap (8.3f * u::s) &&
           tray.bucket.load < .00155f * u::m * u::m * u::m) ||
          (tap (12.f * u::s) && tray.bucket.load > cubic_meters_t {}))
        throw std::runtime_error ("Sand missed the bucket or the tray");
      return input;
    }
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
          (action && offer->activity != *action)) {
        if (offer && offer->verb == Affordance::Verb::visit_riga)
          std::cerr << "moppe: received "
                    << label (state.m_riga, *offer, state.m_total_time) << '\n';
        if (script == "kalna-yard") {
          const auto& k = *s.places.riga.kalna;
          const auto frame = action == RigaAction::slide ? yard::platform (k)
                             : action == RigaAction::sit ? k.picnic
                             : mark > 12.f * u::s ? yard::room (k, yard::tunnel)
                                                  : yard::room (k, yard::store);
          const auto p =
            frame.local (s.session.walker ().position (), s.ground.period ());
          std::cerr << "moppe: feet in fixture frame "
                    << meters_value (x_of (p)) << ' ' << meters_value (y_of (p))
                    << ' ' << meters_value (z_of (p)) << '\n';
        }
        throw std::runtime_error (std::string (script) + " missed offer at " +
                                  std::to_string (seconds_value (mark)) + "s");
      }
      std::cerr << "moppe: " << script << ' ' << seconds_value (mark) << "s "
                << (action ? label (state.m_riga, *offer, state.m_total_time)
                           : "Get up")
                << '\n';
      input.use = button == Button::use;
      input.toggle_mount = button == Button::mount;
      input.hang_hammock = button == Button::hammock;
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

    if (script == "kalna-water") {
      water_visit (s, input, before, now, stand, press, shot);
      return input;
    }
    if (script == "hola-play") {
      hola_visit (s, input, before, now, stand, press, shot);
      return input;
    }
    if (script == "kalna-hose")
      return input;
    if (script == "kalna-digger") {
      const auto& k = *s.places.riga.kalna;
      const auto tray = sand::frame (k);
      auto& p = s.session.logic ().m_sand;
      using enum SandLever;
      const auto lever = [&] (SandLever key, seconds_t start, seconds_t stop) {
        sand::drive (p, key, now >= start && now < stop);
      };
      // Start on foot, mount using the normal context offer and lift
      // the first load with the keyboard. For the other two scoops use
      // the same press, aim and release gestures as the mouse.
      press (1.55f * u::s, RigaAction::sand, Button::mount);
      lever (scoop, 2.12f * u::s, 2.46f * u::s);
      lever (right, 3.63f * u::s, 4.12f * u::s);
      lever (dump, 4.47f * u::s, 4.84f * u::s);
      const auto drag = [&] (seconds_t start, displacement_t from) {
        const auto elapsed = now - start;
        if (elapsed < -.36f * u::s || elapsed > 1.84f * u::s)
          return;
        const auto to = displacement (Vec3 (.08f, .14f, -.44f));
        const auto t =
          std::clamp ((seconds_value (elapsed) - .59f) / .95f, 0.f, 1.f);
        sand::aim (
          p, tray.world (from + (to - from) * (t * t * (3.f - 2.f * t))), k);
        if (tap (start))
          sand::button (p, true, true);
        if (tap (start + 1.68f * u::s))
          sand::button (p, true, false);
      };
      drag (6.59f * u::s, displacement (Vec3 (.02f, .14f, .29f)));
      drag (10.51f * u::s, displacement (Vec3 (.08f, .14f, .16f)));
      if (tap (14.38f * u::s)) {
        if (!p.digger.riding || p.digger.tipped < .001f * u::m * u::m * u::m ||
            !p.falling.empty ())
          throw std::runtime_error (
            "Digger failed to lift and empty its bucket");
        sand::end (p);
      }

      // Keep the entire stroke in view on the first scoop. At the
      // second tip get close to the teeth. End high over the new pile.
      if (now < 1.55f * u::s)
        shot (tray,
              {},
              1.55f * u::s,
              displacement (Vec3 (2.73f, 2.22f, 1.61f)),
              displacement (Vec3 (2.27f, 1.67f, .94f)),
              displacement (Vec3 (-.14f, .61f, .31f)),
              46.f * u::deg);
      else if (now >= 7.95f * u::s && now < 10.1f * u::s)
        shot (tray,
              7.95f * u::s,
              2.15f * u::s,
              displacement (Vec3 (1.26f, .87f, .55f)),
              displacement (Vec3 (.81f, 1.02f, .76f)),
              displacement (Vec3 (-.114f, .423f, -.36f)),
              38.f * u::deg);
      else if (now >= 12.64f * u::s)
        shot (tray,
              12.64f * u::s,
              3.36f * u::s,
              displacement (Vec3 (.17f, 1.62f, .38f)),
              displacement (Vec3 (1.16f, 3.62f, 1.96f)),
              displacement (Vec3 (-.091f, .12f, .018f)),
              46.f * u::deg);
      return input;
    }
    if (script == "kalna-yard") {
      const auto& k = *s.places.riga.kalna;
      const auto store = yard::room (k, yard::store);
      const auto feet = s.session.walker ().position ();
      const auto period = s.ground.period ();
      if (now < 11.6f * u::s) {
        const auto here = store.local (feet, period);
        if (now < 5.85f * u::s) {
          shot (store,
                {},
                4.1f * u::s,
                displacement (Vec3 (8.60f, 2.67f, -2.04f)),
                displacement (Vec3 (7.5f, 2.22f, -1.08f)),
                displacement (Vec3 (3.4f, 1.14f, 0)),
                42.f * u::deg);
        } else {
          const auto focus =
            store.world (displacement (x_of (here), .84f * u::m, z_of (here)));
          shot ({ focus, store.forward },
                5.85f * u::s,
                5.75f * u::s,
                displacement (Vec3 (2.43f, 1.48f, -2.95f)),
                displacement (Vec3 (3.67f, .73f, 1.29f)),
                displacement (Vec3 (-.51f, -.07f, -.42f)),
                48.f * u::deg);
        }
        press (.74f * u::s, RigaAction::open);
        if (now > 1.85f * u::s && now < 4.1f * u::s &&
            x_of (here) > 2.53f * u::m)
          input.drive = .69f * control_signal[one];
        press (4.32f * u::s, RigaAction::lift);
        if (now > 4.88f * u::s && now < 8.1f * u::s &&
            x_of (here) < 7.28f * u::m)
          input.drive = -1.f * control_signal[one];
        if (now > 8.1f * u::s && now < 9.2f * u::s)
          input.look_yaw =
            -yaw_between (s.session.walker ().heading (), -store.forward);
        if (now > 9.f * u::s && now < 10.77f * u::s)
          input.drive = 1.f * control_signal[one];
        press (10.94f * u::s, RigaAction::park);
      } else if (now < 17.4f * u::s) {
        const auto f = yard::room (k, yard::tunnel);
        if (tap (11.6f * u::s))
          stand (s, f, displacement (Vec3 (-3.04f, 0, 0)), f.across ());
        shot (f,
              11.6f * u::s,
              5.8f * u::s,
              displacement (Vec3 (-5.06f, 2.38f, 2.79f)),
              displacement (Vec3 (-4.31f, 3.97f, .47f)),
              displacement (Vec3 (-.93f, 1.07f, 0)),
              49.f * u::deg);
        press (12.36f * u::s, RigaAction::open);
        const auto x = x_of (f.local (feet, period));
        if (now > 13.45f * u::s && x < .20f * u::m)
          input.drive = .62f * control_signal[one];
        if (tap (17.18f * u::s) && x < -.61f * u::m)
          throw std::runtime_error ("Failed to enter greenhouse");
      } else if (now < 24.9f * u::s) {
        const auto f = yard::platform (k);
        if (tap (17.4f * u::s))
          stand (s, f, displacement (Vec3 (-1.37f, 0, 2.28f)), -f.forward);
        if (now < 20.35f * u::s) {
          shot (f,
                17.4f * u::s,
                2.95f * u::s,
                displacement (Vec3 (-.97f, 2.91f, 5.08f)),
                displacement (Vec3 (-1.44f, 4.15f, 3.62f)),
                displacement (Vec3 (-1.36f, 1.49f, .22f)),
                49.f * u::deg);
        } else {
          const auto view = yard::slide_view (now - 21.63f * u::s);
          shot (f, {}, 1.f * u::s, view.eye, view.eye, view.target, view.field);
        }
        if (now > 17.73f * u::s && now < 21.3f * u::s &&
            z_of (f.local (feet, period)) > -.99f * u::m)
          input.drive = .61f * control_signal[one];
        press (21.63f * u::s, RigaAction::slide);
      } else {
        const auto seat = yard::seat (k, 2);
        if (tap (24.9f * u::s))
          stand (s, seat, displacement (Vec3 (0, 0, .72f)), -seat.forward);
        shot (seat,
              24.9f * u::s,
              4.1f * u::s,
              displacement (Vec3 (2.65f, 1.9f, .73f)),
              displacement (Vec3 (1.63f, 1.42f, 1.84f)),
              displacement (Vec3 (0, .84f, .18f)),
              48.f * u::deg);
        press (25.58f * u::s, RigaAction::sit);
      }
      return input;
    }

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
