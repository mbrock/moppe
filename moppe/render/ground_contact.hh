#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/render/forest_kinds.hh>

#include <cstdint>
#include <optional>

namespace moppe::render {
  // The rock material selector occupies sky_pole.w on the GPU.
  enum class RockView { off = 0, pbr = 1, relief = 2, field = 3, flat = 4 };
  enum class ContactView { off, material, field };

  // The floor is this far below the old surface, the two shoulders
  // this far above it. Interpolate both in metres along a wheel mark.
  struct RutSection {
    meters_t depth {};
    meters_t berm {};
    friend bool operator== (const RutSection&, const RutSection&) = default;
  };

  // The portion of a wheel's passage still visible in loose soil.
  // The two endpoints share one periodic image near this frame's eye.
  struct TyreMark {
    plan_position_t from, to;
    meters_t station {};
    meters_t half_width {};
    proportion_t skid {};
    RutSection entry {}, exit {};

    friend bool operator== (const TyreMark&, const TyreMark&) = default;
  };

  // Where a solid meets the earth. The centre is the nearest periodic
  // image to the eye. A zero half-length specifies a circular section.
  struct GroundContact {
    // A footing ends at at.y. Unlike a pile it can sit entirely under
    // a road. Its contour must disappear above the bearing surface.
    enum class Kind : std::int8_t { stem = -1, footing, bark, timber, stone };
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
