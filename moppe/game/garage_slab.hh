#ifndef MOPPE_GAME_GARAGE_SLAB_HH
#define MOPPE_GAME_GARAGE_SLAB_HH

#include <moppe/game/trailhead_base.hh>

namespace moppe::game::garage_slab {
  // The concrete extends farther on the staircase side. Keep the
  // foundation, mesh, gravel skirt and walkable floor on one outline.
  inline constexpr meters_t left = -vehicle_garage_half_width - .40f * u::m;
  inline constexpr meters_t right = vehicle_garage_half_width + 1.85f * u::m;
  inline constexpr meters_t back = -vehicle_garage_half_depth;
  inline constexpr meters_t front =
    vehicle_garage_half_depth + vehicle_garage_apron_depth;
  inline constexpr meters_t lip = front + .52f * u::m;
  inline constexpr meters_t centre_x = (left + right) * .5f;
  inline constexpr meters_t centre_z = (back + lip) * .5f;
  inline constexpr meters_t half_x = (right - left) * .5f;
  inline constexpr meters_t half_z = (lip - back) * .5f;

  constexpr meters_t height (meters_t floor, meters_t z) {
    return z > front ? floor - .05f * (z - front) : floor;
  }
}

#endif
