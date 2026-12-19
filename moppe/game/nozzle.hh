#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::game {
  // The pressurised jet starts at the same tip the hose or truck draws.
  struct NozzlePose {
    position_t origin {};
    direction_t direction = unit_direction (Vec3 (0, 0, 1));
  };
}
