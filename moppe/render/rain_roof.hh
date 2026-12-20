#pragma once

#include <moppe/gfx/math.hh>

#include <array>

namespace moppe::render {
  // A small number of local roof spans, in metres relative to the
  // eye. Rain falls in a 44 m cell around it. The atmosphere beyond
  // the eaves must remain visible to someone standing in the dry.
  struct RainRoof {
    displacement_t ridge {};
    direction_t across = unit_direction (Vec3 (1, 0, 0));
    meters_t half_width {}, half_length {}, fall {};
  };
  using RainRoofs = std::array<RainRoof, 8>;
}
