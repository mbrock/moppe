#ifndef MOPPE_TERRAIN_PAVEMENT_HH
#define MOPPE_TERRAIN_PAVEMENT_HH

#include <moppe/gfx/math.hh>

#include <algorithm>

namespace moppe::terrain {
  // The driver and the wear in the asphalt follow the same lane. On a
  // six-metre road leave room for the bus's overhang across the centre
  // line without taking the wheels onto the shoulder.
  constexpr meters_t paved_lane_offset (meters_t half_width) {
    return half_width >= 2.85f * u::m
             ? std::min (2.1f * u::m, .55f * half_width)
             : meters_t {};
  }
}

#endif
