#ifndef MOPPE_GAME_FIRE_TRUCK_RENDER_HH
#define MOPPE_GAME_FIRE_TRUCK_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe::game {
  // Aim and emergency-light state of the fire truck's roof water cannon.
  struct FireTruckEquip {
    radians_t cannon_yaw = 0.0f * u::rad;
    inclination_t cannon_pitch = 0.14f * inclination[u::rad];
    bool spraying = false;
    bool lights_on = true;
  };

  // World-space nozzle tip and firing direction for the roof water monitor.
  struct NozzlePose {
    position_t origin {};
    direction_t direction = unit_direction (Vec3 (0, 0, 1));
  };

  NozzlePose fire_truck_nozzle_pose (const CarPose& pose,
                                     const FireTruckEquip& equip);

  // World-space anchor of the rear booster hose reel on the pump panel.
  position_t fire_truck_hose_reel_position (const CarPose& pose);

  void render_fire_truck (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          const FireTruckEquip& equip,
                          std::uint64_t base);

  // Additive blue strobe halos and headlight glows for the fire truck.
  void render_fire_truck_beacons (render::Renderer& renderer,
                                  const CarPose& pose,
                                  const FireTruckEquip& equip,
                                  const position_t& camera,
                                  seconds_t time);
}

#endif
