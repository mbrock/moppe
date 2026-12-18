#pragma once

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

namespace moppe::render {
  struct LocalLight {
    position_t source;
    direction_t axis;
    meters_t reach;
    DisplayColor color;
    // Negative for omnidirectional fire, positive for projectors.
    enum class Shape { fire = -1, spill, dipped, full } shape;
    // Linear light reaching the ground and air, independent of how
    // bright the lamp face appears directly to the eye.
    scale_factor_t intensity = 1.f * scale_factor[one];
    // The part of the assembly offset lost when forming the world
    // position. Add it back after subtracting the camera for the lens.
    displacement_t residual {};
    bool lens = true; // Fixtures and open flames model their own glow.
  };
}
