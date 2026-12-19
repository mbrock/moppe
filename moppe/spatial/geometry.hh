#pragma once

#include <moppe/gfx/math.hh>

#include <cmath>

namespace moppe::spatial {
  // A local translation. Wrap only when crossing a periodic world's
  // sampling boundary. Garden plots use the same operations unwrapped.
  inline position_t moved (const position_t& at, const displacement_t& by) {
    return at + as_move (by);
  }

  inline position_t
  moved (const position_t& at, const direction_t& way, meters_t distance) {
    return moved (at, along (way, distance));
  }

  // Level forward and its left normal, in Moppe's Y-up frame. The left
  // of +Z is +X. Project to level first if the heading has pitch.
  inline direction_t
  level_dir (const direction_t& heading,
             direction_t fallback = unit_direction (Vec3 (0, 0, 1))) {
    const auto& v = direction_value (heading);
    const auto flat = Vec3 (v[0], 0.f, v[2]);
    return length2 (flat) > 1e-6f ? unit_direction (normalized (flat))
                                  : fallback;
  }

  inline direction_t level_dir (const displacement_t& by) {
    const auto flat = displacement (x_of (by), {}, z_of (by));
    return length2 (displacement_value (flat)) > 1e-8f
             ? direction_of (flat)
             : unit_direction (Vec3 (0, 0, 1));
  }

  // Clockwise from -Z, as on a north-up plan.
  inline direction_t bearing (radians_t angle) {
    return unit_direction (Vec3 (moppe::sin (angle), 0.f, -moppe::cos (angle)));
  }

  inline direction_t left_of (const direction_t& forward) {
    const auto& d = direction_value (forward);
    return unit_direction (Vec3 (d[2], 0.f, -d[0]));
  }

  inline plan_direction_t left_of (const plan_direction_t& forward) {
    const auto& d = plan_value (forward);
    return plan_unit_direction (Vec2 (d.z (), -d.x ()));
  }

  inline plan_direction_t right_of (const plan_direction_t& forward) {
    return -left_of (forward);
  }

  // Right-handed cross section of a tube or ring with a unit axis.
  // Choose the reference away from the pole to keep verticals stable.
  struct CrossSection {
    direction_t first, second;
  };

  inline CrossSection cross_section (const direction_t& axis) {
    const auto& v = direction_value (axis);
    const auto ref = std::abs (v[1]) < .92f ? Vec3 (0, 1, 0) : Vec3 (1, 0, 0);
    const auto raw = cross (ref, v);
    const auto first =
      length2 (raw) > 1e-6f ? normalized (raw) : Vec3 (1, 0, 0);
    return { unit_direction (first), unit_direction (cross (v, first)) };
  }
}
