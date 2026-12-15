#ifndef MOPPE_GAME_HELICOPTER_RENDER_HH
#define MOPPE_GAME_HELICOPTER_RENDER_HH

#include <moppe/game/fleet_render.hh>

namespace moppe::game {
  // The crew and controls, airframe and two independent rotor hubs.
  void render_helicopter (const FleetScene& scene,
                          const HelicopterPose& helicopter,
                          const Riders& who,
                          uint64_t motion_base);
}

#endif
