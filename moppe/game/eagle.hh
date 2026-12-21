#pragma once

#include <moppe/game/flocks.hh>

namespace moppe::game::sky::eagle {
  void settle (std::vector<Flock>&,
               const WorldGround&,
               const AnimalGround&,
               const ForestLandscape&,
               unsigned seed);
  void step (Flock&, bool fly, play_time_t, seconds_t dt);
  Pose pose (const Flock&, int member, play_time_t);
  void draw (render::DrawList&, const Pose&, bool close, radians_t glance);
}
