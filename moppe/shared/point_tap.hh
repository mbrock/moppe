#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::game {
  // Compare screen locations, before picking again. Following the walker
  // can put entirely different ground under a stationary pointer.
  struct PointTap {
    seconds_t time = -1.f * u::s;
    points_t x {}, y {};

    bool repeated (PointTap next, bool touch) const {
      const auto elapsed = next.time - time;
      const auto slop = (touch ? 30.f : 16.f) * u::pt;
      return time >= seconds_t {} && elapsed >= seconds_t {} &&
             elapsed <= .42f * u::s && hypot (next.x - x, next.y - y) <= slop;
    }
  };
}
