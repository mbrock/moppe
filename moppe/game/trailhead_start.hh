#ifndef MOPPE_GAME_TRAILHEAD_START_HH
#define MOPPE_GAME_TRAILHEAD_START_HH

#include <moppe/gfx/math.hh>

namespace moppe::game {
  struct TrailheadBasePlan;
  struct WorldGround;

  // The trail's layout anchor stays fixed. Choose where the bike can
  // actually stand once the yard is graded and the shoreline is known.
  [[nodiscard]] plan_position_t
  trailhead_bike_spot (const WorldGround& ground,
                       const TrailheadBasePlan& base,
                       plan_position_t anchor,
                       plan_displacement_t beside);
}

#endif
