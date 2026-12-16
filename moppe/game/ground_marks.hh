#ifndef MOPPE_GAME_GROUND_MARKS_HH
#define MOPPE_GAME_GROUND_MARKS_HH

#include <moppe/game/pointing.hh>

namespace moppe::game::pointing_detail {
  struct ProjectedRing {
    points_t x, y;
    points_t major, minor;
    radians_t angle;
  };

  // Images of the unit circle under at + a cos(t) + b sin(t). The
  // two displacements include the local rise of the terrain.
  std::optional<ProjectedRing> project_ring (const Lens& lens,
                                             position_t at,
                                             displacement_t a,
                                             displacement_t b);
}

#endif
