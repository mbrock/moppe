#pragma once

#include <moppe/gfx/math.hh>

#include <array>
#include <cstddef>

namespace moppe {
  // One camp per player. Keep the warm ground independent of the
  // flickering light, camera distance and time of day.
  struct SnowMelt {
    struct Patch {
      plan_position_t center {};
      meters_t radius {};
    };
    std::array<Patch, 8> patches {};
    std::size_t count {};

    void add (position_t hearth, meters_t radius) {
      if (radius > meters_t {} && count < patches.size ())
        patches[count++] = { plan (hearth), radius };
    }
  };
}
