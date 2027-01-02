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
      if (b.waiting && c.lifting && abs (b.x - c.bucket) < 85 * mm)
        b.aboard = true;
      if (b.aboard) {
        b.x = c.bucket;
        b.y = std::max (deck, height (c, b.x));
        b.tilt = {};
        p.speed = p.rise = {};
        if (!c.lifting)
          b.aboard = b.waiting = false;
        return;
      }
      const auto speed = (int (p.go) - int (p.back)) * 185 * mm / second;
      const auto accel = 480 * mm / second / second;
      p.speed += std::clamp (speed - p.speed, -accel * dt, accel * dt);
      const auto next = std::clamp (b.x + p.speed * dt, pitch, finish);
      const auto h = height (c, next);
      const auto ahead = height (c, next + 17 * mm);
      const auto behind = height (c, next - 17 * mm);
      const auto steep = abs (ahead - behind) > (c.hose ? 36 : 27) * mm;
      const bool tunnel =
        c.crossing == keep && abs (next - castle * pitch) < 108 * mm;
      if ((!tunnel || h <= road + 32 * mm) &&
          (h <= b.y || (!steep && h < b.y + 5 * mm)))
        b.x = next;
      else
        p.speed = {};
      const auto ground = height (c, b.x);
      p.rise -= 710 * mm / second / second * dt;
      b.y += p.rise * dt;
      if (tunnel && b.y > road + 32 * mm) {
        b.y = road + 32 * mm;
        p.rise = {};
      }
      const auto previous = b.tilt;
      if (b.y <= ground) {
        b.y = ground;
        p.rise = {};
        // At a loading lip the fork supports the front wheel. Its
        // probe otherwise sees the bottom of the channel below it.
        const bool on_lip = b.waiting && behind == ground && ahead < ground;
        b.tilt = on_lip ? radians_t {} : libm::atan2 (ahead - behind, 34 * mm);
      } else {
        b.tilt = libm::atan2 (p.rise, 500 * mm / second);
      }
      b.tilt = previous + (b.tilt - previous) * (14.f * seconds_value (dt));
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
    if (!down)
      return;
    if (button == jump && (b.aboard || b.y <= height (c, b.x) + 2 * mm)) {
      p.rise = 255 * mm / second;
      b.waiting = b.aboard = false;
    }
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

  void step (SandPlay& tray, seconds_t dt) {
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
}
