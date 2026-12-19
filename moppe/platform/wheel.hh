#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <cmath>

namespace moppe::platform {
  using wheel_travel_t = mp_units::quantity<wheel_travel[one], float>;

  // Wheel mice send whole ticks. Trackpads can send a gesture in many
  // fractional ticks. Exponential scaling lets those events compose and
  // the per-event limit keeps a single device spike under control.
  inline scale_factor_t wheel_zoom (wheel_travel_t delta,
                                    scale_factor_t per_tick,
                                    wheel_travel_t limit = 6.f *
                                                           wheel_travel[one]) {
    if (!std::isfinite (delta.numerical_value_in (one)))
      return 1.f * scale_factor[one];
    return std::pow (
             per_tick.numerical_value_in (one),
             std::clamp (delta, -limit, limit).numerical_value_in (one)) *
           scale_factor[one];
  }
}
