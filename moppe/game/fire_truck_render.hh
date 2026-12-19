#ifndef MOPPE_GAME_FIRE_TRUCK_RENDER_HH
#define MOPPE_GAME_FIRE_TRUCK_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe::game {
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

  // Additive blue strobe halos for the fire truck.
  void render_fire_truck_beacons (render::Renderer& renderer,
                                  const CarPose& pose,
                                  const FireTruckEquip& equip,
                                  const position_t& camera,
                                  seconds_t time,
                                  std::uint64_t motion_id = 0);
}

#endif
