#ifndef MOPPE_GAME_HARVESTER_RENDER_HH
#define MOPPE_GAME_HARVESTER_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe::game {
  // Crane articulation, saw operation, and work-light state of the forest
  // machine (skogsmaskin).
  struct HarvesterEquip {
    radians_t crane_yaw = 0.0f * u::rad;
    radians_t boom_pitch = 0.0f * u::rad;
    radians_t stick_pitch = 0.0f * u::rad;
    radians_t head_spin = 0.0f * u::rad;
    bool cutting = false;
    bool lights_on = true;
  };

  // World-space position of the harvester head's chainsaw bar tip, for
  // sawdust/woodchip emission and reach queries.
  position_t harvester_head_position (const CarPose& pose,
                                      const HarvesterEquip& equip);

  void render_harvester (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         const HarvesterEquip& equip,
                         std::uint64_t base);

  // Additive amber rotating roof beacon and LED work-light halos.
  void render_harvester_beacons (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const HarvesterEquip& equip,
                                 const position_t& camera,
                                 seconds_t time);
}

#endif
