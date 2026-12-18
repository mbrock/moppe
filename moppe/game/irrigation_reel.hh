#pragma once

// A guided take of the real Kalna controls. Cut from station to station,
// with the normal walking capsule and hose simulation between the cuts.
#include <moppe/game/affordances.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/world_places.hh>

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace moppe::game::riga::reel {
  inline void water_visit (const ScriptStage& s,
                           InputFrame& input,
                           seconds_t before,
                           seconds_t now,
                           auto stand,
                           auto press,
                           auto shot) {
    auto& play = s.session.logic ().m_riga;
    const auto& p = play.water;
    const auto& k = *s.places.riga.kalna;
    const auto& w = k.water;
    const auto store = yard::room (k, yard::store);
    const auto& first = w.taps[0].base;
    const auto& rear = w.taps[1].base;
    const auto& kitchen = w.taps[2].base;
    const auto period = s.ground.period ();
    const auto feet = s.session.walker ().position ();
    const auto t = seconds_value (now);
    const auto mark = [&] (seconds_t cue) {
      return before < cue && now >= cue;
    };
    const auto act = [&] (seconds_t cue, Button button = Button::use) {
      press (cue, RigaAction::irrigate, button);
    };
    const auto turn = [&] (direction_t facing) {
      input.look_yaw = -yaw_between (s.session.walker ().heading (), facing);
    };
    const auto view = [&] (RigaFrame f,
                           seconds_t start,
                           seconds_t span,
                           Vec3 from,
                           Vec3 to,
                           Vec3 look,
                           degrees_t field) {
      shot (f,
            start,
            span,
            displacement (from),
            displacement (to),
            displacement (look),
            field);
    };
    const auto require = [&] (bool result, std::string_view action) {
      if (!result)
        throw std::runtime_error ("kalna-water missed " + std::string (action) +
                                  " at " + std::to_string (t) + " s");
    };

    play.nozzle = {};
    if (t < 4.93f) {
      if (t < 1.94f)
        view (w.well,
              {},
              1.94f * u::s,
              { 2.26f, 1.56f, -.69f },
              { 2.07f, 1.65f, -.44f },
              { 0, .798f, .29f },
              54.f * u::deg);
      else if (t < 3.49f)
        view (w.well,
              1.94f * u::s,
              1.55f * u::s,
              { -1.22f, 1.27f, .009f },
              { -1.07f, 1.46f, -.32f },
              { 0, .19f, .11f },
              45.f * u::deg);
      else
        view (w.well,
              3.49f * u::s,
              1.44f * u::s,
              { -1.61f, 2.11f, -1.015f },
              { -1.88f, 2.25f, -.92f },
              { 0, .754f, .303f },
              53.f * u::deg);
      act (.42f * u::s);
      act (1.84f * u::s);
      act (3.53f * u::s, Button::hammock);
    } else if (t < 11.55f) {
      if (mark (4.93f * u::s)) {
        require (p.supply_open && !p.lid_open, "street valve");
        stand (s,
               store,
               displacement (Vec3 (4.56f, 0, .49f)),
               -store.across (),
               false);
      }
      const auto here = store.local (feet, period);
      const auto x = x_of (here);
      if (t < 7.61f)
        view (store,
              4.93f * u::s,
              2.68f * u::s,
              { 8.19f, 2.11f, -1.675f },
              { 7.11f, 2.22f, -.844f },
              { 3.19f, 1.22f, .33f },
              49.f * u::deg);
      else if (t < 9.91f)
        view (store,
              7.61f * u::s,
              2.30f * u::s,
              { .85f, 1.78f, -.11f },
              { 1.11f, 1.61f, .165f },
              { 2.556f, 1.384f, .774f },
              46.f * u::deg);
      else
        view (store,
              9.91f * u::s,
              1.64f * u::s,
              { 5.79f, 1.38f, 1.56f },
              { 6.27f, 1.544f, 1.8f },
              { 3.19f, 1.041f, .472f },
              49.f * u::deg);
      press (5.41f * u::s, RigaAction::open, Button::use);
      if (t >= 6.46f && t < 8.11f && x > 2.68f * u::m)
        input.drive = .75f * control_signal[one];
      if (t >= 8.11f && t < 8.42f)
        turn (store.forward);
      act (8.53f * u::s);
      if (t >= 9.94f) {
        turn (store.across ());
        if (x < 4.34f * u::m)
          input.drive = .87f * control_signal[one];
      }
    } else if (t < 27.93f) {
      if (mark (11.55f * u::s)) {
        require (p.carrying () && !p.fitting, "hose rack");
        stand (
          s, first, displacement (Vec3 (0, 0, .798f)), -first.forward, false);
      }
      const auto here = first.local (feet, period);
      const auto across = first.across ();
      const auto aisle = unit_direction (normalized (
        -direction_value (across) - .08f * direction_value (first.forward)));
      if (t < 14.81f) {
        view (first,
              11.55f * u::s,
              3.26f * u::s,
              { -2.47f, 1.56f, -.167f },
              { -2.151f, 1.321f, .058f },
              { .04f, .918f, .368f },
              50.f * u::deg);
      } else if (t < 20.83f) {
        if (t < 18.39f)
          view (first,
                14.81f * u::s,
                3.58f * u::s,
                { 3.86f, 3.74f, 4.63f },
                { 2.65f, 2.92f, 4.16f },
                { 2.33f, .695f, .27f },
                53.f * u::deg);
        else
          view (first,
                18.39f * u::s,
                2.44f * u::s,
                { 2.27f, 1.27f, -2.25f },
                { 2.06f, 1.045f, -1.974f },
                { 2.56f, .896f, .37f },
                40.f * u::deg);
        turn (aisle);
        if (t < 17.38f && x_of (here) < 3.66f * u::m)
          input.drive = -.94f * control_signal[one];
      } else if (t < 23.45f) {
        view (first,
              20.83f * u::s,
              2.62f * u::s,
              { 7.14f, 2.51f, 6.53f },
              { 8.06f, 2.84f, 6.71f },
              { 6.54f, 1.94f, -1.88f },
              52.f * u::deg);
      } else {
        if (t < 25.52f)
          view (first,
                23.45f * u::s,
                2.07f * u::s,
                { 2.75f, 3.71f, 4.27f },
                { 1.08f, 3.19f, 3.66f },
                { 1.45f, .73f, .45f },
                49.f * u::deg);
        else
          view (first,
                25.52f * u::s,
                2.41f * u::s,
                { -1.85f, 1.44f, -.06f },
                { -1.67f, 1.18f, .577f },
                { .035f, .81f, .388f },
                44.f * u::deg);
        if (t < 25.32f) {
          turn (aisle);
          if (x_of (here) > .16f * u::m)
            input.drive = .96f * control_signal[one];
        } else {
          turn (-first.forward);
        }
      }
      act (12.07f * u::s);
      act (13.47f * u::s, Button::mount);
      if (t >= 17.42f && t < 20.83f) {
        const auto bed = tomato_bed (k, 0);
        play.nozzle.aim = bed.world (displacement (
          Vec3 (.237f * std::sin (t * 3.6f), 0, .068f * std::cos (t * 2.3f))));
        input.use_held = true;
      }
      if (mark (20.72f * u::s)) {
        require (p.spraying && p.fitting == 0, "first tap");
        require (play.beds[0].watered, "tomatoes");
        std::cerr << "moppe: kalna-water hit first bed, "
                  << meters_value (p.paid_out) << " m paid out\n";
      }
      if (t >= 20.83f && t < 23.35f) {
        play.nozzle.aim = first.world (
          displacement (Vec3 (10.4f,
                              1.41f + .94f * std::sin (t * 3.13f),
                              -5.24f + 2.42f * std::sin (t * 2.45f))));
        input.use_held = true;
      }
      act (25.62f * u::s, Button::mount);
      act (26.77f * u::s, Button::hammock);
    } else if (t < 36.44f) {
      if (mark (27.93f * u::s)) {
        require (!p.fitting && !p.tap_open[0], "front disconnect");
        stand (
          s, rear, displacement (Vec3 (0, 0, .709f)), -rear.forward, false);
      }
      if (t < 31.32f)
        view (rear,
              27.93f * u::s,
              3.39f * u::s,
              { 2.54f, 1.764f, 2.09f },
              { 1.81f, 1.259f, 1.077f },
              { -.29f, .908f, .194f },
              53.f * u::deg);
      else
        view (rear,
              31.32f * u::s,
              5.12f * u::s,
              { .884f, 3.35f, 5.44f },
              { 2.451f, 3.18f, 6.089f },
              { 1.54f, .888f, .21f },
              56.f * u::deg);
      act (28.42f * u::s);
      act (29.84f * u::s, Button::mount);
      if (t >= 31.26f && t < 32.39f)
        input.drive = -.94f * control_signal[one];
      if (t >= 32.48f && t < 34.92f) {
        play.nozzle.aim = rear.world (
          displacement (Vec3 (3.47f + .62f * std::sin (t * 4.f), .92f, -.22f)));
        input.use_held = true;
      }
      if (mark (34.67f * u::s))
        require (p.spraying && p.fitting == 1, "rear tap");
      act (35.07f * u::s, Button::fire);
    } else {
      if (mark (36.44f * u::s)) {
        require (!p.carrying () && !p.spraying && p.fitting == 1,
                 "grounded nozzle");
        stand (s,
               kitchen,
               displacement (Vec3 (0, 0, 1.125f)),
               -kitchen.forward,
               false);
      }
      if (t < 39.16f)
        view (kitchen,
              36.44f * u::s,
              2.72f * u::s,
              { -2.01f, 1.91f, 1.44f },
              { -1.67f, 1.77f, 1.14f },
              { 0, 1.184f, .678f },
              46.f * u::deg);
      else if (t < 42.07f)
        view (kitchen,
              39.16f * u::s,
              2.91f * u::s,
              { .62f, 1.88f, .679f },
              { .457f, 1.73f, .711f },
              { 0, 1.038f, .505f },
              46.f * u::deg);
      else if (t < 44.37f)
        view (kitchen,
              42.07f * u::s,
              2.30f * u::s,
              { .706f, 1.714f, .881f },
              { .906f, 1.626f, .82f },
              { -.012f, 1.119f, .547f },
              43.f * u::deg);
      else if (t < 46.14f)
        view (kitchen,
              44.37f * u::s,
              1.77f * u::s,
              { 1.953f, 1.803f, 1.714f },
              { 2.083f, 1.753f, 1.635f },
              { .039f, 1.045f, .725f },
              52.f * u::deg);
      else
        view (kitchen,
              46.14f * u::s,
              1.86f * u::s,
              { .87f, 1.238f, 1.454f },
              { .82f, .842f, 1.543f },
              { .139f, .724f, .812f },
              48.f * u::deg);
      act (36.91f * u::s);
      act (41.67f * u::s, Button::hammock);
      act (44.52f * u::s);
      act (45.82f * u::s, Button::fire);
      if (mark (47.4f * u::s)) {
        require (p.washed && p.drain_open && !p.tap_open[2], "washing up");
        std::cerr << "moppe: kalna-water draining, "
                  << scalar_value (p.water_in_tub /
                                   (.001f * u::m * u::m * u::m))
                  << " litres remain\n";
      }
    }
  }
}
