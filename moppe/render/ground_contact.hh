#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/render/forest_kinds.hh>

#include <cstdint>
#include <optional>

namespace moppe::render {
  // The rock material selector occupies sky_pole.w on the GPU.
  enum class RockView { off = 0, pbr = 1, relief = 2, field = 3, flat = 4 };
  enum class ContactView { off, material, field };

  // Where a solid meets the earth. The centre is the nearest periodic
  // image to the eye. A zero half-length specifies a circular section.
  struct GroundContact {
    enum class Kind : std::uint8_t { bark = 1, timber, stone };
    Kind kind = Kind::bark;
    position_t at {};
    meters_t radius {};
    direction_t along = unit_direction (Vec3 (0, 0, 1));
    meters_t half_length {};
    struct Tree {
      ForestSpecies species;
      std::uint32_t seed;
    };
    // A planted tree uses along as the plan direction of its local X.
    std::optional<Tree> tree {};
  };
}
