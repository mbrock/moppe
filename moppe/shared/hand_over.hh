#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::game {
  struct AvatarSkeleton;
  // Target relative to the walker's feet. A handle can have two
  // owners for an instant, each with a separate grip along the bail.
  void take_handle (AvatarSkeleton&, int hand, displacement_t, blend_weight_t);
}
