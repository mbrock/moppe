#pragma once

#include <moppe/gfx/math.hh>

#include <cstddef>

namespace moppe::mov {
  class Boat;
}

namespace moppe::game {
  struct LakeRoute;

  struct HelmOrder {
    control_signal_t drive {};
    control_signal_t turn {};
    bool arrived = false;
  };

  // The helmsman has the same two controls as a player. Begin with
  // next = 1. The boat, including its long tail, stays in the simulation.
  HelmOrder steer_crossing (const LakeRoute& route,
                            const mov::Boat& boat,
                            plan_extent_t period,
                            bool homeward,
                            std::size_t& next);
}
