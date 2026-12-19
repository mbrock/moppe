#pragma once

#include <moppe/game/nozzle.hh>
#include <moppe/gfx/mat4.hh>

namespace moppe::game {
  struct CarPose;
  struct FireTruckEquip;

  // Rigid transforms of the cab and the yaw and pitch pivots, shared by
  // the roof monitor, the stream origin and the truck meshes.
  Mat4 truck_frame (const CarPose&);
  struct CannonFrames {
    Mat4 turret, barrel;
  };
  CannonFrames cannon_frames (const CarPose&, const FireTruckEquip&);

  NozzlePose fire_truck_nozzle_pose (const CarPose& pose,
                                     const FireTruckEquip& equip);

  // World-space anchor of the rear booster hose reel on the pump panel.
  position_t fire_truck_hose_reel_position (const CarPose& pose);
}
