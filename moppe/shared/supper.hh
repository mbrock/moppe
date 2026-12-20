#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::game {
  struct AvatarSkeleton;
  struct Spoonful {
    seconds_t age = -1.f * u::s;
    bool guest = false, fish = false, mixed = false;

    bool lifted () const {
      return age >= seconds_t {} && age < 8.53f * u::s;
    }
  };

  // In the skeleton's own frame. Keep the bowl in the left hand
  // through both spoonfuls, including when a shoulder limits reach.
  position_t bowl_in_hand (const AvatarSkeleton&);
  void eat_from_bowl (AvatarSkeleton&, Spoonful);
}
