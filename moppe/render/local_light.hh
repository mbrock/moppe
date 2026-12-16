#pragma once

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

namespace moppe::render {
  struct LocalLight {
    position_t source;
    direction_t axis;
    meters_t reach;
    DisplayColor color;
    enum class Shape { spill, dipped, full } shape;
  };
}
