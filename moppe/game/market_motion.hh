#pragma once

#include <moppe/game/market_company.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::market::company {
  using spatial::moved;
  constexpr auto m = u::m;
  constexpr auto s = u::s;
  inline const auto up = unit_direction (Vec3 (0, 1, 0));

  template <typename Q>
  auto ease (Q a, Q b, Q x) {
    auto f = std::clamp (scalar_value ((x - a) / (b - a)), 0.f, 1.f);
    return f * f * (3.f - 2.f * f);
  }

  inline direction_t
  turn (direction_t a, direction_t b, blend_weight_t weight) {
    const auto& d = direction_value (a);
    const auto& z = direction_value (b);
    const auto angle =
      std::atan2 (d[2] * z[0] - d[0] * z[2], d[0] * z[0] + d[2] * z[2]);
    const auto sweep = angle * weight.numerical_value_in (one);
    return unit_direction (d * std::cos (sweep) +
                           direction_value (spatial::left_of (a)) *
                             std::sin (sweep));
  }

  struct Progress {
    meters_t distance {};
    speed_t speed {};
  };
  inline Progress
  walk (meters_t length, seconds_t duration, seconds_t elapsed) {
    // A moment to get the load up to pace. Integrating the speed
    // exactly puts the feet at the bench on the scheduled beat.
    const auto edge = std::min (.91f * s, duration / 3);
    const auto peak = length / (duration - edge);
    const auto t = std::clamp (elapsed, seconds_t {}, duration);
    const auto ramp = std::min ({ t, duration - t, edge });
    const auto fraction = scalar_value (ramp / edge);
    const auto area = .5f * ramp * fraction;
    const auto into =
      t < edge ? area
               : (t > duration - edge ? duration - edge - area : t - edge / 2);
    return { std::clamp (meters_t (peak * into), meters_t {}, length),
             peak * fraction };
  }

  struct Track {
    const SiteTrail& walk;
    const std::vector<meters_t>& stations;
    direction_t facing;
    plan_position_t at (meters_t d) const {
      const auto& path = walk.points;
      if (d <= meters_t {})
        return path.front ();
      if (d >= walk.distance)
        return path.back ();
      const auto& t = stations;
      const auto k = std::size_t (std::ranges::upper_bound (t, d) - t.begin ());
      auto a = path[k - 1], z = path[k];
      return a + (z - a) * scalar_value ((d - t[k - 1]) / (t[k] - t[k - 1]));
    }
    plan_position_t point (meters_t d) const {
      // Round the kink within a boot's width. Use a short chord
      // for the turn so shoulders start to follow before the feet.
      const auto r =
        std::clamp (std::min (d, walk.distance - d), meters_t {}, .416f * m);
      const auto here = at (d);
      return here + ((at (d - r) - here) + (at (d + r) - here)) * .25f;
    }
    direction_t tangent (meters_t d) const {
      const auto a = at (d - .51f * m), b = at (d + .55f * m);
      return spatial::level_dir (at_height (b, {}) - at_height (a, {}));
    }
    direction_t heading (meters_t d) const {
      auto h = tangent (d);
      return turn (
        h,
        facing,
        ease (walk.distance - .89f * m, walk.distance - .05f * m, d) *
          blend_weight[one]);
    }
  };

}
