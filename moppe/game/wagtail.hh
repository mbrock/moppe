#pragma once

#include <moppe/game/flocks.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game::sky::wagtail {
  inline seconds_t run_up (const Flock& f) {
    return f.site == Site::fence ? seconds_t {} : .18f * u::s;
  }

  inline seconds_t crossing (const Flock& f) {
    const auto gap = (f.seats[f.destination] - f.centre).magnitude ();
    return .24f * u::s + gap / traits (f.kind).cruise;
  }

  inline Pose pose (const Flock& f);

  inline void step (Flock& f,
                    const AnimalGround& ground,
                    std::span<const Presence> visitors,
                    bool awake,
                    seconds_t dt) {
    if (f.destination != f.perch) {
      f.lift += dt;
      if (f.lift >= run_up (f) + crossing (f)) {
        f.perch = f.destination;
        f.centre = f.seats[f.perch];
        f.safe = f.lift = {};
      }
      return;
    }

    // Measure danger at the occupied seat only. A visitor who stops at
    // the gate shouldn't send the bird shuttling back and forth.
    const auto clearance = [&] (position_t seat) {
      auto nearest = meters_t::max ();
      for (const auto& v : visitors) {
        const auto d =
          terrain::nearest_image (seat, v.position, ground.period) - v.position;
        nearest = std::min (nearest, d.magnitude () / (v.machine ? 2.f : 1.f));
      }
      return nearest;
    };
    if (awake)
      f.safe += dt;
    const auto range = clearance (f.centre);
    const auto wary = traits (f.kind).wary;
    const int home = f.site == Site::fence ? 0 : 1;
    if (f.perch == home && range >= wary + .5f * u::m)
      return;
    const auto feet = pose (f).feet;
    const auto here = clearance (feet);
    if (here < wary && f.safe > .45f * u::s) {
      auto best = here;
      for (int i : { 1, 2, 0 }) {
        if (i == f.perch)
          continue;
        const auto gap = clearance (f.seats[i]);
        if (gap > best + .12f * u::m) {
          best = gap;
          f.destination = i;
          if (i == 1 && f.perch == 0)
            break;
        }
      }
    } else if (f.perch != home && f.safe > 14.f * u::s &&
               clearance (f.seats[home]) > wary * 1.5f && here > wary) {
      f.destination = home;
    }
    if (f.destination != f.perch) {
      f.centre = feet;
      const auto d = f.seats[f.destination] - f.centre;
      f.escape = libm::atan2 (x_of (d), z_of (d));
      f.lift = dt;
    }
  }

  inline Pose pose (const Flock& f) {
    const auto& bird = traits (f.kind);
    const auto age = f.lift - run_up (f);
    const auto along_lane = f.seats[1] - f.seats[0];
    const auto heading = libm::atan2 (x_of (along_lane), z_of (along_lane));
    Pose p {};
    p.feet = f.centre;
    p.yaw = heading;
    if (f.destination == f.perch) {
      const auto t = std::fmod (seconds_value (f.safe), 2.4f);
      const auto pulse = [t] (seconds_t peak) {
        return 1.f -
               smoothstep (0.f, .19f, std::abs (t - seconds_value (peak)));
      };
      p.tail =
        (.09f - .39f * pulse (1.13f * u::s) - .26f * pulse (1.52f * u::s)) *
        u::rad;
      // Land facing forward, then pivot to watch the approach.
      if (f.perch == 2)
        p.yaw = f.escape +
                PI * smoothstep (.1f, .32f, seconds_value (f.safe)) * u::rad;
      if (f.site != Site::fence) {
        const auto back = std::fmod (seconds_value (f.safe), 4.8f) >= 2.4f;
        const auto run = smoothstep (.08f, .64f, t);
        const auto way =
          direction_of (f.seats[f.perch == 2 ? 1 : f.perch + 1] - f.centre);
        p.feet += as_move (along (way, (back ? 1.f - run : run) * .48f * u::m));
        p.yaw +=
          ((back ? PI : 0.f) + PI * smoothstep (2.19f, 2.4f, t)) * u::rad;
        p.stride = .77f * libm::sin (run * 8.f * PI * u::rad) * u::rad;
        p.pick = pulse (.81f * u::s) * 1.14f * u::rad;
      }
      return p;
    }
    p.yaw = f.escape;
    const auto gap = f.seats[f.destination] - f.centre;
    const auto run =
      along (direction_of (gap), run_up (f) * (1.3f * u::m / u::s));
    if (age < seconds_t {}) {
      const auto part = scalar_value (f.lift / run_up (f));
      p.feet += as_move (run * part);
      p.stride = .84f * libm::sin (part * 4.f * PI * u::rad) * u::rad;
      return p;
    }
    // Four beats, two beats' worth of closed-wing fall. Flare into
    // the last handspan even if that interrupts a bound.
    const auto t = scalar_value (age / crossing (f));
    const auto beats = scalar_value (age * bird.beat);
    const auto cycle = std::fmod (beats, 6.f);
    const auto tuck =
      smoothstep (3.8f, 4.45f, cycle) * (1.f - smoothstep (5.45f, 6.f, cycle));
    const auto brake = smoothstep (.7f, .94f, t);
    const auto open =
      smoothstep (0.f, .09f, t) * (1.f - smoothstep (.94f, 1.f, t));
    const auto arc = libm::sin (PI * t * u::rad) * (1.f - .75f * brake);
    const auto height = std::min (bird.height, gap.magnitude () * .14f);
    p.feet +=
      as_move (run + (gap - run) * (t + t * t * (1.f - t)) +
               displacement ({}, arc * height * (1.f - .23f * tuck), {}));
    p.retract = smoothstep (0.f, .12f, t) * (1.f - brake) * proportion[one];
    p.spread = open * (1.f - tuck * (1.f - brake)) * proportion[one];
    p.stroke =
      open * (.16f + .94f * libm::sin (beats * 2.f * PI * u::rad)) * u::rad;
    p.pitch = open * (.38f - .64f * t - .22f * tuck + .63f * brake) * u::rad;
    p.fan = open * brake * proportion[one];
    return p;
  }
}
