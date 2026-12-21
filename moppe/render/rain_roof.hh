#pragma once

#include <moppe/gfx/math.hh>

#include <array>
#include <optional>

namespace moppe::render {
  // Every span along a paved arcade shares the same stone courses.
  // The axis stays fixed even where the eaves turn into the next bay.
  struct FlagstoneBond {
    plan_displacement_t origin {};
    direction_t across = unit_direction (Vec3 (1, 0, 0));
  };

  // A small number of local roof spans, in metres relative to the
  // eye. Rain falls in a 44 m cell around it. The atmosphere beyond
  // the eaves must remain visible to someone standing in the dry.
  struct RainRoof {
    displacement_t ridge {};
    direction_t across = unit_direction (Vec3 (1, 0, 0));
    meters_t half_width {}, half_length {}, fall {};
    std::optional<FlagstoneBond> paving;
  };
  using RainRoofs = std::array<RainRoof, 8>;
}
