#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace moppe::game {
  // A local shooting gallery. All positions are in HUD points, so shots
  // cannot touch players, vehicles or the persistent world.
  struct TargetRange {
    struct Point {
      points_t x {}, y {};
    };
    struct Shield {
      Point at;
      points_t radius;
    };
    struct Friend {
      Point at;
      points_t radius;
      std::uint64_t player;
    };
    std::vector<Friend> friends;
    std::vector<std::uint64_t> hits;
    bool tagged = false;
    bool scored_tag = false;
    std::vector<Shield> shields;
    bool protected_at (Point p) const {
      return std::ranges::any_of (shields, [p] (const Shield& s) {
        const auto dx = p.x - s.at.x;
        const auto dy = p.y - s.at.y;
        return dx * dx + dy * dy <= s.radius * s.radius;
      });
    }
    bool active = false;
    bool rocket = false;
    bool fired_rocket = false;
    bool flying = false;
    int score = 0, shots = 0, last = 0;
    seconds_t elapsed {}, age = 2.f * u::s;
    static constexpr seconds_t flight = .32f * u::s;
    Point aim, impact;
    points_t width {}, height {};
    std::array<bool, 8> down {};
    std::array<bool, 8> broken {};

    void equip () {
      if (active)
        rocket = !rocket;
      else {
        active = true;
        rocket = false;
      }
    }

    void reset () {
      const bool weapon = rocket;
      *this = { .shields = std::move (shields),
                .active = true,
                .rocket = weapon,
                .aim = aim,
                .width = width,
                .height = height };
    }

    points_t radius () const {
      return std::min (width / 21.f, height / 13.f);
    }

    Point centre (int i) const {
      if (i < 5) {
        const auto drift = std::sin (seconds_value (elapsed) * 1.6f + i);
        return { width * (.16f + .17f * i) + radius () * drift,
                 height * (i % 2 ? .46f : .31f) };
      }
      return { width * .5f + radius () * (2.25f * (i - 6)), height * .69f };
    }

    void resolve () {
      flying = false;
      for (int i = 0; i < int (down.size ()); ++i) {
        if (down[i] || (i >= 5 && !fired_rocket))
          continue;
        const auto p = centre (i);
        if (protected_at (p))
          continue;
        const auto dx = impact.x - p.x;
        const auto dy = impact.y - p.y;
        const auto hit = radius () * (fired_rocket ? 2.6f : 1.f);
        if (dx * dx + dy * dy > hit * hit)
          continue;
        down[i] = broken[i] = true;
        last += fired_rocket                                       ? 5
                : dx * dx + dy * dy <= radius () * radius () / 9.f ? 25
                                                                   : 10;
      }
      for (const auto& peer : friends) {
        const auto dx = impact.x - peer.at.x;
        const auto dy = impact.y - peer.at.y;
        const auto reach =
          peer.radius + (fired_rocket ? radius () * 2.6f : points_t {});
        if (!protected_at (peer.at) && dx * dx + dy * dy <= reach * reach)
          hits.push_back (peer.player);
      }
      score += last;
    }

    bool fire () {
      if (!active || protected_at (aim) || width <= points_t {} ||
          height <= points_t {} || age < (fired_rocket ? .85f : .18f) * u::s)
        return false;
      scored_tag = false;
      ++shots;
      age = {};
      last = 0;
      impact = aim;
      broken.fill (false);
      flying = fired_rocket = rocket;
      if (!flying)
        resolve ();
      return true;
    }

    void tick (seconds_t dt) {
      if (!active)
        return;
      elapsed += dt;
      age += dt;
      if (flying && age >= flight)
        resolve ();
    }
  };
}
