#pragma once

#include <moppe/shared/avatar.hh>

namespace moppe::game {
  // One reversible gesture between two solved poses. The side is the
  // sign of the player's offset across the machine, in its own frame.
  AvatarSkeleton pose_boarding (const AvatarSkeleton& walking,
                                const AvatarSkeleton& riding,
                                int side,
                                proportion_t progress,
                                bool cab);
}
