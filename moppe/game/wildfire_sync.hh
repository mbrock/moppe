#ifndef MOPPE_GAME_WILDFIRE_SYNC_HH
#define MOPPE_GAME_WILDFIRE_SYNC_HH

#include <moppe/gfx/math.hh>

namespace moppe::game {
  // Compact replicated state of one burning or charred forest tree,
  // gossiped across peers and merged convergently by WildfireSystem.
  struct WildfireTreeSnapshot {
    position_t root {};
    meters_t height = 14.0f * u::m;
    proportion_t intensity = 0.0f * proportion[one];
    proportion_t fuel = 1.0f * proportion[one];
    proportion_t wetness = 0.0f * proportion[one];
    proportion_t char_mark = 0.0f * proportion[one];
    bool extinguished = false;
  };
}

#endif
