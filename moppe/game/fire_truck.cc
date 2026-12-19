#include <moppe/game/fire_truck.hh>

#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/shared/model_mesh.hh>

namespace moppe::game {
  Mat4 truck_frame (const CarPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
           Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                          pose.scale.numerical_value_in (one));
  }

  CannonFrames cannon_frames (const CarPose& pose,
                              const FireTruckEquip& equip) {
    namespace m = fire_truck_model;
    const auto turret = truck_frame (pose) *
                        Mat4::translation (m::cannon_base) *
                        Mat4::rotation (-equip.cannon_yaw, Vec3 (0, 1, 0));
    const radians_t pitch =
      equip.cannon_pitch.numerical_value_in (u::rad) * u::rad;
    return { turret,
             turret * Mat4::translation (m::barrel_pivot - m::cannon_base) *
               Mat4::rotation (-pitch, Vec3 (1, 0, 0)) };
  }

  NozzlePose fire_truck_nozzle_pose (const CarPose& pose,
                                     const FireTruckEquip& equip) {
    namespace m = fire_truck_model;
    const Mat4 barrel = cannon_frames (pose, equip).barrel;
    const displacement_t tip_local =
      displacement (m::nozzle_tip - m::barrel_pivot);
    const position_t origin =
      position (barrel.transform_point (displacement_value (tip_local)));
    const direction_t dir = unit_direction (
      normalized (barrel.transform_vector (Vec3 (0.0f, 0.0f, 1.0f))));
    return { .origin = origin, .direction = dir };
  }

  position_t fire_truck_hose_reel_position (const CarPose& pose) {
    // Matches the red booster hose reel on the rear pump panel
    // (tools/figure/fire_truck.py: reel_c = (0.46, 1.44, -3.23)).
    const Mat4 frame = truck_frame (pose);
    return position (frame.transform_point (Vec3 (0.46f, 1.44f, -3.23f)));
  }
}
