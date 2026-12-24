#pragma once

#include <moppe/gfx/signal.hh>

#include <algorithm>

namespace moppe::game {
  inline blend_weight_t settle_glance (radians_t aside,
                                       seconds_t idle,
                                       speed_t speed,
                                       seconds_t elapsed) {
    const seconds_t wait =
      (0.6f + 1.4f * smoothstep (0.15f, 1.2f, radians_value (aside))) * u::s;
    const damping_t rate = 1.3f *
                           smoothstep (seconds_value (wait),
                                       seconds_value (wait) + 1.0f,
                                       seconds_value (idle)) *
                           smoothstep (0.5f, 6.0f, speed_value (speed)) / u::s;
    return smoothing_alpha (rate, elapsed);
  }

  inline blend_weight_t ride_widening (kilometres_per_hour_t kmh) {
    return (0.27f + std::clamp (
                      (kmh.numerical_value_in (u::km / u::h) - 18.0f) / 135.0f,
                      0.0f,
                      1.0f) *
                      0.73f) *
           blend_weight[one];
  }
}
