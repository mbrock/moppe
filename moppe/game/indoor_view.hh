#pragma once

#include <moppe/game/chase_camera.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

#include <cmath>

namespace moppe::game::indoor {
  // Both the adventure camera and finite garden orbits use this framing.
  constexpr auto boom = 4.8f * u::m;
  constexpr auto elevation = 45.f * u::deg;

  inline bool contains (const ChaseCamera::Room& room,
                        plan_extent_t period,
                        position_t at) {
    const auto delta = at - terrain::nearest_image (room.centre, at, period);
    if (y_of (delta) < room.floor - .5f * u::m || y_of (delta) > room.ceiling)
      return false;
    const auto d = displacement_value (delta);
    const auto x = direction_value (room.x);
    return std::abs (dot (d, x)) * u::m <= room.half_x &&
           std::abs (d[2] * x[0] - d[0] * x[2]) * u::m <= room.half_z;
  }

  inline render::Cutaway cutaway (const ChaseCamera::Room& room,
                                  position_t camera,
                                  plan_extent_t period) {
    const auto centre = terrain::nearest_image (room.centre, camera, period);
    const auto& x = direction_value (room.x);
    return {
      .centre = at_height (plan (centre), y_of (centre) + room.floor),
      .forward = unit_direction (Vec3 (-x[2], 0, x[0])),
      .half_x = room.half_x,
      .half_z = room.half_z,
      .height = room.ceiling - room.floor,
      .amount = 1.f * proportion[one],
    };
  }
}
