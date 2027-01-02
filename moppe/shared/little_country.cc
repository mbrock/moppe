#include <moppe/gfx/signal.hh>
#include <moppe/shared/little_country.hh>
#include <moppe/shared/sand_digger.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::country {
  namespace {
    constexpr auto second = u::s;
    constexpr auto stroke_time = .92f * second;

    void restart (Play& p, meters_t x) {
      p.speed = p.rise = {};
      p.rescue = {};
      p.bike = { x, height (p.course, x) };
      p.launch = p.follow = p.bike.y;
      p.buffer = p.preload = p.air = {};
      p.sprung = p.held = false;
      p.landed = 1.f * second;
    }

  }

  void lay (Play& p, int crossing) {
    auto& c = p.course;
    const auto round = c.round + 1;
    c = {};
    c.round = round;
    c.crossing = crossing;
    c.bed.fill (88);
    if (crossing == gorge) {
      for (int centre : { 9, 23 })
        for (int i = -2; i <= 2; ++i)
          c.bed[centre + i] = 0;
    } else if (crossing == mountain) {
      for (int i = 11; i <= 27; ++i)
        c.bed[i] += std::min (135, (28 - i) * 14);
      c.bucket = 10 * pitch;
    } else if (crossing == keep) {
      c.loaded = false;
      c.bucket = castle * pitch;
      for (int i = -2; i <= 2; ++i)
        c.bed[castle + i] += 96;
    } else if (crossing == bridge || crossing == ferry) {
      c.loaded = false;
      c.bucket = (crossing == bridge ? 5 : dock) * pitch;
      for (int i = dock + 1; i < bank; ++i)
        c.bed[i] = 0;
      if (crossing == ferry)
        for (int i = bank; i <= last; ++i)
          c.bed[i] = 172;
    }
    p.checkpoint = pitch;
    restart (p, pitch);
  }

  namespace {
    bool invited (const Play& p) {
      const auto ready = [&] (const Bike& b) {
        return b.waiting && abs (b.x - p.course.bucket) < 85 * mm;
      };
      return (!p.driving && ready (p.bike)) ||
             std::any_of (
               p.friends.begin (), p.friends.begin () + p.count, ready);
    }

    void work (Play& p) {
      auto& c = p.course;
      if (c.lifting || invited (p)) {
        c.lifting = !c.lifting;
        return;
      }
      const int at = station (c.bucket);
      if (c.crossing == bridge && c.planks < bank - dock - 1) {
        if (!c.loaded && at <= 7)
          c.loaded = true;
        else if (c.loaded && std::abs (at - dock - 1 - c.planks) <= 2) {
          c.loaded = false;
          ++c.planks;
        }
        return;
      }
      if (c.crossing == ferry)
        return;
      // Spare sand sits just off the road at both ends. At the gorge
      // it spills into the cut first, rather than raising the lip too.
      if (at <= 2 || at >= last - 2) {
        c.loaded = !c.loaded;
        return;
      }
      // A full bite is broad in the middle, feathered at the shoulders.
      // The two end pads always remain usable, even in free play.
      for (int i = 3; i < last - 2; ++i) {
        const int d = std::abs (at - i);
        if (d > 3)
          continue;
        const int amount = d == 3 ? 14 : d == 2 ? 37 : 46;
        const auto base = c.crossing == keep || c.crossing == mountain ? 88 : 0;
        const auto limit = c.crossing == gorge ? 88 : 225;
        c.bed[i] =
          std::clamp (c.bed[i] + (c.loaded ? amount : -amount), base, limit);
      }
      if (c.crossing == mountain) {
        // Loose sand slumps down the cliff after each stroke. Keep the
        // shoulder broad enough to launch from, even with a shaky aim.
        const auto old = c.bed;
        for (int i = 3; i < last - 2; ++i)
          c.bed[i] = (old[i - 1] + 2 * old[i] + old[i + 1]) / 4;
      }
      c.loaded = !c.loaded;
    }

    void ride (Play& p, seconds_t dt, meters_t deck) {
      auto& b = p.bike;
      auto& c = p.course;
      p.landed = std::min (1.f * second, p.landed + dt);
      // Remember a press just before touchdown, or just past a lip.
      if (p.buffer > seconds_t {} && !p.sprung && p.air < .05f * second &&
          p.preload == seconds_t {}) {
        p.preload = pump;
        p.buffer = {};
        b.waiting = false;
      }
      p.buffer = std::max (seconds_t {}, p.buffer - dt);
      if (p.preload > seconds_t {}) {
        p.preload = std::max (seconds_t {}, p.preload - dt);
        if (p.preload == seconds_t {}) {
          // Push against the dirt while the rear tyre still has purchase.
          // A stationary hop can't buy the range of a running start.
          const auto run =
            std::min (1.f, scalar_value (abs (p.speed) / (185 * mm / second)));
          p.rise += (p.held ? 195 : 128) * (.65f + .35f * run) * mm / second;
          const auto cruise = 185 * mm / second;
          p.speed = std::clamp (p.speed, -cruise, cruise) *
                    (1.f + (p.held ? .42f : .21f) * run);
          p.sprung = true;
          b.aboard = false;
          p.launch = b.y;
          p.air = {};
        }
      }
      if (b.waiting && c.lifting && abs (b.x - c.bucket) < 85 * mm)
        b.aboard = true;
      if (b.aboard) {
        b.x = c.bucket;
        b.y = std::max (deck, height (c, b.x));
        b.tilt = {};
        p.air = {};
        p.sprung = false;
        p.follow = p.launch = b.y;
        p.speed = p.rise = {};
        if (!c.lifting)
          b.aboard = b.waiting = false;
        return;
      }
      const auto speed = (int (p.go) - int (p.back)) * 185 * mm / second;
      const auto accel =
        (p.sprung || p.air > .05f * second ? (p.back ? 92 : 0) : 480) * mm /
        second / second;
      p.speed += std::clamp (speed - p.speed, -accel * dt, accel * dt);
      const auto next = std::clamp (b.x + p.speed * dt, pitch, finish);
      const auto h = height (c, next);
      // Test the leading tyre, not the crank, against a wall. Keep the
      // grading tolerance independent of the wheelbase and the pose.
      const auto direction = p.speed < speed_t {} ? -1 : 1;
      const auto reach = axle * libm::cos (b.tilt);
      const auto lead = next + direction * reach;
      const auto limit = (c.hose ? 36 : 27) * mm;
      const auto grade = [&] (meters_t x) {
        return height (c, x + 17 * mm) - height (c, x - 17 * mm);
      };
      const auto tyre = chassis (c, b) + direction * axle * libm::sin (b.tilt);
      const bool wall = direction * grade (lead) > limit &&
                        height (c, lead) > tyre &&
                        height (c, lead) > height (c, b.x + direction * reach);
      const bool tunnel =
        c.crossing == keep && abs (next - castle * pitch) < 108 * mm;
      if (!wall && (!tunnel || h <= road + 32 * mm))
        b.x = next;
      else
        p.speed = {};
      const bool ramp = springboard (c) && b.x >= lip - pitch && b.x <= lip;
      const auto behind = height (c, b.x - reach);
      const auto ahead = height (c, b.x + reach);
      auto slope = libm::atan2 (ahead - behind, 2 * reach);
      bool tipping = false;
      if (ramp) {
        // Continue the board under the overhanging front wheel.
        if (b.x + reach > lip)
          slope = libm::atan2 (kick, pitch);
      } else if (abs (ahead - behind) > limit ||
                 abs (grade (b.x + reach)) > limit ||
                 abs (grade (b.x - reach)) > limit) {
        // A wall isn't a landing slope. Tip off the bank only as the
        // midpoint passes the edge, not when the front tyre goes over.
        constexpr auto drop = .35f * u::rad;
        const auto trailing = direction > 0 ? behind : ahead;
        const auto leading = direction > 0 ? ahead : behind;
        tipping = p.speed != speed_t {} && trailing > height (c, b.x) &&
                  trailing > leading;
        slope = tipping && trailing > leading + limit ? -direction * drop
                                                      : radians_t {};
      }
      // A glancing contact with the departing bank can push the tyre
      // clear, but can't count as a second landing or refill the jump.
      const auto ground = tipping ? height (c, b.x) : support (c, b.x, slope);
      // Once the pegs unload, neither holding nor releasing adds lift.
      constexpr auto gravity = 1820 * mm / second / second;
      b.y += (p.rise - gravity * dt / 2) * dt;
      p.rise -= gravity * dt;
      if (tunnel && b.y > road + 32 * mm) {
        b.y = road + 32 * mm;
        p.rise = {};
      }
      const auto previous = b.tilt;
      const bool on_board = ramp && !p.sprung && p.air == seconds_t {};
      if (on_board || (b.y <= ground && !(p.sprung && p.rise > speed_t {}))) {
        if (p.air > .105f * second) {
          p.impact = std::clamp (
                       scalar_value (-p.rise / (265 * mm / second)), 0.f, 1.f) *
                     proportion[one];
          p.landed = {};
        }
        p.air = {};
        p.sprung = false;
        p.launch = ground;
        b.y = ground;
        p.rise = ramp ? p.speed * (kick / pitch) : speed_t {};
        b.tilt = slope;
      } else {
        p.air += dt;
        // Let the bike come through under the rider, then match the bank.
        const auto lift = scalar_value (p.rise / (266 * mm / second));
        const auto trim = p.back ? -.12f : p.go ? .035f : 0.f;
        const auto angle = std::clamp (lift * .29f + trim, -.13f, .32f);
        const auto clearance = b.y + p.rise * (.025f * second) - ground;
        const auto reach =
          p.rise > speed_t {}
            ? 1.f
            : smoothstep (0.f, 11.f, scalar_value (clearance / mm));
        b.tilt = reach * angle * u::rad + (1.f - reach) * slope;
      }
      b.tilt = previous +
               (b.tilt - previous) * std::min (1.f, 26.f * seconds_value (dt));
      if (p.preload > seconds_t {} && b.y == ground) {
        // Last part of the stroke rolls onto the rear tyre before launch.
        const auto pull =
          smoothstep (.48f, 1.f, 1.f - scalar_value (p.preload / pump));
        b.tilt += ((ramp ? .46f : .22f) * u::rad - b.tilt) * pull;
      } else if (ahead == ground && behind == ground && p.rise <= speed_t {}) {
        const auto room = scalar_value ((b.y - ground) / axle) * u::rad;
        b.tilt = std::clamp (b.tilt, -room, room);
      }
      if (tipping)
        b.y = chassis (c, b);
      const auto line = b.y - std::clamp (b.y - p.launch, 0 * mm, 26 * mm);
      p.follow += (line - p.follow) * std::min (1.f, 14.f * seconds_value (dt));
      if (b.y < std::max (floor + 20 * mm, c.water - 8 * mm)) {
        p.rescue += dt;
        if (p.rescue > .78f * second)
          restart (p, p.checkpoint);
      } else
        p.rescue = {};
      if (b.x > 15 * pitch && c.crossing == gorge)
        p.checkpoint = 15 * pitch;
      if (b.x >= finish && b.y == ground)
        b.done = true;
    }
  }

  meters_t height (const Course& c, meters_t x) {
    // The ninth plank rests at an angle until the last one locks it flat.
    if (springboard (c) && x >= lip - pitch && x < lip + pitch / 2) {
      if (x <= lip)
        return road + kick * scalar_value ((x - lip + pitch) / pitch);
      return floor;
    }
    const auto t = std::clamp (scalar_value (x / pitch), 0.f, float (last));
    const auto i = std::min (int (t), last - 1);
    const auto top = [&] (int j) {
      return j > dock && j <= dock + c.planks ? road : floor + c.bed[j] * mm;
    };
    return top (i) + (top (i + 1) - top (i)) * (t - i);
  }

  void enter (SandPlay& tray) {
    auto& p = tray.country;
    tray.parked = tray.digger;
    tray.digger = {};
    tray.active = tray.digger.riding = p.active = true;
    if (!p.course.round)
      lay (p, gorge);
    p.age = {};
  }

  bool available (const Play& p, int button) {
    if (button < reverse || button > leave)
      return false;
    if (button == replay && p.course.crossing != garden)
      return false;
    if (button == signal && p.course.crossing < ferry)
      return false;
    if (button == view && p.driving)
      return false;
    if (button <= jump || button == signal || button == retry)
      return !p.driving;
    if (button == view || button == leave)
      return true;
    return !p.visitor;
  }

  void action (Play& p, int button, bool down) {
    if (down && !available (p, button))
      return;
    auto& c = p.course;
    auto& b = p.bike;
    if (button == reverse)
      p.back = down;
    if (button == ride_on)
      p.go = down;
    if (button == swing_left)
      p.left = down;
    if (button == swing_right)
      p.right = down;
    if (button == jump) {
      if (down && !p.held)
        p.buffer = .105f * second;
      p.held = down;
    }
    if (!down)
      return;
    if (button == signal)
      b.waiting = !b.waiting;
    if (button == swap) {
      p.yielding = p.driving && p.count != 0;
      p.driving = !p.driving;
      p.left = p.right = p.go = p.back = p.wide = false;
      c.lifting = false;
    }
    if (button == view)
      p.wide = !p.wide;
    if (button == retry)
      restart (p, p.checkpoint);
    if (button == scoop && c.stroke == seconds_t {})
      c.stroke = stroke_time;
    if (button == tap)
      c.hose = !c.hose;
    if (button == replay)
      lay (p, gorge);
  }

  static void tick (SandPlay& tray, seconds_t dt) {
    auto& p = tray.country;
    auto& c = p.course;
    p.age += dt;
    if (p.age < seconds_t {})
      return;
    if (!p.visitor) {
      if (c.stroke > seconds_t {}) {
        const auto before = c.stroke;
        c.stroke = std::max (seconds_t {}, before - dt);
        if (before > stroke_time / 2 && c.stroke <= stroke_time / 2)
          work (p);
      } else {
        c.bucket = std::clamp (c.bucket + (int (p.right) - int (p.left)) * 245 *
                                            mm / second * dt,
                               pitch,
                               finish);
      }
      const auto flow = 23 * mm / second;
      c.water = std::clamp (
        c.water + (c.hose ? flow : -2 * flow) * dt, floor, road - 3 * mm);
      bool arrived = p.driving ? p.count != 0 : p.bike.done;
      for (int i = 0; i < p.count; ++i)
        arrived &= p.friends[i].done;
      if (arrived && c.crossing < garden) {
        c.celebration += dt;
        if (c.celebration > 3 * second) {
          if (c.crossing == ferry) {
            c.crossing = garden;
            c.hose = true;
            c.lifting = false;
          } else
            lay (p, c.crossing + 1);
        }
      }
    }
    auto& d = tray.digger;
    d.yaw = d.bearing = angle (c.bucket);
    const auto dip =
      libm::sin (PI * scalar_value (c.stroke / stroke_time) * u::rad);
    const auto high = c.lifting ? .39f : .29f;
    d.boom = (high - (high + .14f) * dip * dip) * u::rad;
    d.curl = (.4f - .85f * dip) * u::rad;
    if (!p.driving) {
      const auto nose = sand::detail::mechanism (d.boom, d.curl).nose;
      ride (p, dt, sand::detail::spindle (tray) + nose.y + 5 * mm);
    }
    d.idle =
      p.left || p.right || c.stroke > seconds_t {} ? seconds_t {} : d.idle + dt;
  }

  void step (SandPlay& tray, seconds_t dt) {
    // Sand bounds the substep, but a 144 Hz frame is still shorter than
    // a tick. Keep the pump and the lip crossing on the same clock.
    constexpr auto interval = (1.f / 120) * second;
    auto& remainder = tray.country.remainder;
    remainder += dt;
    while (remainder + .000001f * second >= interval) {
      remainder -= interval;
      tick (tray, interval);
    }
  }
}
