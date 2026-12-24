#pragma once

#include <moppe/game/bike_model.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <numbers>

namespace moppe::game::vehicle_transforms {
  inline Mat4 steering_rotation (radians_t fork) {
    // Let the inside grip dip as it comes back. A vertical pivot
    // swings the front axle sideways out of the chassis plane.
    return Mat4::rotation (-fork,
                           bike_model::fork_top - bike_model::steering_head);
  }

  inline Mat4 steering_frame (const Mat4& frame, radians_t fork) {
    return frame * Mat4::translation (bike_model::steering_head) *
           steering_rotation (fork);
  }

  // Rotate between two offsets in the bike's yz plane.
  inline Mat4 turn_about_x (const displacement_t& from,
                            const displacement_t& to) {
    const radians_t angle = libm::atan2 (z_of (to), y_of (to)) -
                            libm::atan2 (z_of (from), y_of (from));
    return Mat4::rotation (angle, Vec3 (1, 0, 0));
  }

  struct RearSuspension {
    displacement_t axle;
    Mat4 rotation;
  };

  // The tyre and the garment solve must use the same swung hub.
  inline RearSuspension rear_suspension (meters_t drop) {
    const auto pivot = displacement (bike_model::swingarm_pivot);
    const auto arm = displacement (bike_model::rear_axle) - pivot;
    const auto reach = arm.magnitude ();
    const auto y = std::clamp (y_of (arm) - drop, -.95f * reach, .95f * reach);
    const auto z = -sqrt (reach * reach - y * y);
    const auto swung = displacement (meters_t {}, y, z);
    return { pivot + swung, turn_about_x (arm, swung) };
  }

  struct BikeFrames {
    Mat4 steering, sliders, front_wheel;
    Mat4 swingarm, rear_wheel, shock_body, shock_shaft, spring;
  };

  inline BikeFrames bike_frames (const Mat4& frame,
                                 radians_t steer,
                                 radians_t wheel_spin,
                                 meters_t front_drop,
                                 meters_t rear_drop) {
    const auto at = [] (const displacement_t& offset) {
      return Mat4::translation (displacement_value (offset));
    };
    const Mat4 spin = Mat4::rotation (wheel_spin, Vec3 (1, 0, 0));
    BikeFrames parts;
    // The sliders and front wheel telescope along the steered forks.
    parts.steering = steering_frame (frame, steer);
    const direction_t fork = unit_direction (
      normalized (bike_model::front_axle - bike_model::fork_top));
    const displacement_t axle =
      displacement (bike_model::front_axle - bike_model::steering_head) +
      along (fork, -front_drop / direction_value (fork)[1]);
    parts.sliders = parts.steering * at (axle);
    parts.front_wheel = parts.sliders * spin;

    // The swingarm carries the wheel and the shock's foot.
    const displacement_t pivot = displacement (bike_model::swingarm_pivot);
    const auto [rear_axle, swing] = rear_suspension (rear_drop);
    parts.swingarm = frame * at (pivot) * swing;
    parts.rear_wheel = frame * at (rear_axle) * swing * spin;

    const displacement_t top = displacement (bike_model::shock_top);
    const displacement_t bottom = displacement (bike_model::shock_bottom);
    const displacement_t foot = pivot + displacement (swing.transform_vector (
                                          displacement_value (bottom - pivot)));
    const Mat4 aim = turn_about_x (bottom - top, foot - top);
    parts.shock_body = frame * at (top) * aim;
    parts.shock_shaft = frame * at (foot) * aim;

    // The seats of the spring stay on their respective collars. All
    // travel goes into the pitch of the winding, preserving its radius.
    const displacement_t start = displacement (bike_model::spring_top);
    const displacement_t end = displacement (bike_model::spring_bottom);
    const meters_t rest = (end - start).magnitude ();
    const meters_t change =
      (foot - top).magnitude () - (bottom - top).magnitude ();
    const scale_factor_t pitch =
      ((rest + change) / rest).numerical_value_in (one) * scale_factor[one];
    const displacement_t vertical =
      displacement (meters_t {}, 1.f * u::m, meters_t {});
    parts.spring = parts.shock_body * at (start - top) *
                   turn_about_x (vertical, bottom - top) *
                   Mat4::scaling (Vec3 (1, pitch.numerical_value_in (one), 1)) *
                   turn_about_x (bottom - top, vertical);
    return parts;
  }

  inline Mat4
  nozzle_frame (const Mat4& frame, displacement_t nozzle, degrees_t angle) {
    return frame * Mat4::translation (displacement_value (nozzle)) *
           Mat4::rotation (angle, Vec3 (1, 0, 0));
  }

  inline Mat4 steering_wheel (const Mat4& frame,
                              displacement_t hub,
                              displacement_t column,
                              radians_t turn) {
    return frame * Mat4::translation (displacement_value (hub)) *
           Mat4::rotation (turn, direction_value (direction_of (column - hub)));
  }

  // Wheel order: front left, front right, rear left, rear right.
  inline Mat4 car_wheel (const Mat4& frame,
                         int wheel,
                         displacement_t hub,
                         meters_t drop,
                         radians_t steer,
                         radians_t spin) {
    const Vec3 up (0, 1, 0);
    Mat4 turn = wheel < 2 ? Mat4::rotation (-steer, up) : Mat4::identity ();
    // The model's wheel is a right-hand one; turning the left ones
    // about also reverses their local roll axis.
    if (wheel % 2 == 0) {
      turn = turn * Mat4::rotation (std::numbers::pi_v<float> * u::rad, up);
      spin = -spin;
    }
    hub -= displacement (meters_t {}, drop, meters_t {});
    return frame * Mat4::translation (displacement_value (hub)) * turn *
           Mat4::rotation (spin, Vec3 (1, 0, 0));
  }
}
