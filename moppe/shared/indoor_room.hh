#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::game {
  // A room the camera stays inside while the subject is in it: an
  // upright box about `centre` (on its floor), `half_x` along `x` (a
  // horizontal unit vector) and `half_z` across, from `floor` to
  // `ceiling` over the centre.
  struct IndoorRoom {
    position_t centre {};
    direction_t x = unit_direction (Vec3 (1, 0, 0));
    meters_t half_x = 0.0f * u::m;
    meters_t half_z = 0.0f * u::m;
    meters_t floor = 0.0f * u::m;
    meters_t ceiling = 0.0f * u::m;
    // In adventure view remove the lid instead of shortening the boom.
    bool cutaway = false;
  };
}
