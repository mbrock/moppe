#include <moppe/game/car_render.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::game {
  namespace {
    Mat4 steering_turn (const CarPose& car, const CarModel& model) {
      const direction_t column =
        direction_of (model.steering_column - model.steering_hub);
      const radians_t turn { model.steering_ratio * car.steer };
      return Mat4::rotation (turn, direction_value (column));
    }

    // The hiker in a front seat: the driver holding the wheel with feet
    // at the pedals, the passenger with hands on their knees. Solve in
    // cabin space. At 70 km even the width of a finger is only a couple
    // of float steps, so turning a corner would shake the hands loose.
    AvatarSkeleton seated (const CarPose& car,
                           const CarModel& model,
                           bool driving,
                           proportion_t wave = {},
                           const BodyPose& passenger = {}) {
      // The hips above the seat and the
      // ankles above the pedals; the passenger's hands, on their knees,
      // aside, ahead of, and above the hips.
      const meters_t hip_rise = 0.09f * u::m;
      const meters_t ankle_rise = 0.085f * u::m;
      const meters_t hand_aside = 0.13f * u::m;
      const meters_t hand_ahead = 0.33f * u::m;
      const meters_t hand_rise = 0.10f * u::m;

      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      const direction_t facing = unit_direction (Vec3 (0, 0, 1));
      const direction_t left = unit_direction (Vec3 (1, 0, 0));
      const displacement_t seat =
        driving ? model.seat_driver : model.seat_passenger;
      // The figure's first arm and leg are those on its -x side, which
      // is the car's right.
      const displacement_t foot[2] = {
        driving ? model.pedal_right : model.footrest_right,
        driving ? model.pedal_left : model.footrest_left
      };
      const position_t pelvis =
        position (displacement_value (seat)) +
        quantity_cast<isq::position_vector> (along (up, hip_rise));

      HoldPose hold;
      hold.wearing_pack = false;
      hold.facing = facing;
      hold.up = up;
      hold.pelvis = pelvis;
      hold.lean = model.lean;
      hold.gaze = direction_value (facing);
      hold.head_up = direction_value (up);
      hold.sole = unit_direction (normalized (
        direction_value (facing) +
        direction_value (up) * model.sole_tilt.numerical_value_in (one)));
      hold.instep = unit_direction (normalized (
        direction_value (up) -
        direction_value (facing) * model.sole_tilt.numerical_value_in (one)));

      hold.body = driving ? car.body : passenger;
      if (driving) {
        if (hold.body.active) {
          // Look through the turn while keeping the shoulders in the
          // seat. A tired chin settles closer to the collar on exhale.
          const auto brace = hold.body.tension.numerical_value_in (one);
          const auto tired = hold.body.fatigue.numerical_value_in (one);
          const auto breath = scalar_value (breathing_wave (hold.body, {}));
          const auto speed = car.velocity.magnitude ();
          const auto turn = std::tanh (radians_value (car.steer) * 2.4f) *
                            scalar_value (speed / (speed + 2.3f * u::m / u::s));
          hold.lean += (.13f * brace + .075f * tired - .026f * breath) * u::rad;
          hold.gaze =
            normalized (hold.gaze - direction_value (left) * (.41f * turn) -
                        direction_value (up) *
                          (.057f * brace + .079f * tired - .018f * breath));
          hold.head_up =
            normalized (hold.head_up + direction_value (left) * (.092f * turn));
        }
        const position_t hub =
          position (displacement_value (model.steering_hub));
        const direction_t column =
          direction_of (model.steering_column - model.steering_hub);
        const meters_t radius =
          length (displacement_value (model.grip_left - model.grip_right)) *
          0.5f * u::m;
        hold_steering_wheel (hold,
                             hub,
                             column,
                             radius,
                             radians_t (model.steering_ratio * car.steer));
      }
      // Each cab has its own clearance under the rim. Only the
      // driver needs to open their knees around the column.
      const auto out = driving
                         ? model.knee_out
                         : std::min (model.knee_out, .16f * scale_factor[one]);
      for (int i = 0; i < 2; ++i) {
        const scale_factor_t side = (i == 0 ? -1.0f : 1.0f) * scale_factor[one];
        if (!driving) {
          hold.relax[i] = .70f * blend_weight[one];
          hold.wrist[i] =
            pelvis +
            quantity_cast<isq::position_vector> (
              along (left, side.numerical_value_in (one) * hand_aside)) +
            quantity_cast<isq::position_vector> (along (facing, hand_ahead)) +
            quantity_cast<isq::position_vector> (along (up, hand_rise));
        }
        hold.elbow_pole[i] =
          direction_value (left) * side.numerical_value_in (one) *
            model.elbow_out.numerical_value_in (one) -
          direction_value (up) *
            (.6f + .29f * hold.body.tension.numerical_value_in (one)) -
          direction_value (facing) * 0.2f;
        hold.ankle[i] =
          position (displacement_value (foot[i])) +
          quantity_cast<isq::position_vector> (along (up, ankle_rise));
        hold.knee_pole[i] =
          direction_value (up) +
          direction_value (facing) * model.knee_ahead.numerical_value_in (one) +
          direction_value (left) * (side * out).numerical_value_in (one);
      }
      if (wave > proportion_t {}) {
        // Raise the right hand beside the head, sweep twice, then settle
        // it back on the knee. Keep the elbow outside the torso.
        const auto t = wave.numerical_value_in (one);
        const auto edge = std::min (1.f, 5.f * std::min (t, 1.f - t));
        const auto lift = edge * edge * (3.f - 2.f * edge);
        const auto sweep = std::sin (4.f * std::numbers::pi_v<float> * t);
        const auto raised =
          held_shoulder (hold, 0) +
          quantity_cast<isq::position_vector> (
            along (left, (-.22f + .12f * sweep) * u::m) +
            along (up, .29f * u::m) + along (facing, .18f * u::m));
        hold.wrist[0] +=
          quantity_cast<isq::position_vector> ((raised - hold.wrist[0]) * lift);
        hold.relax[0] *= 1.f - lift;
      }
      return pose_holding (hold);
    }

    // Keep the wheels, hinges and gauge about a shared origin until
    // camera subtraction, just like the occupants on the draw stack.
    Mat4 car_frame (const CarPose& car) {
      return model_mesh::body_frame ({}, car.forward, car.up) *
             Mat4::scaling (Vec3 (1, 1, 1) *
                            car.scale.numerical_value_in (one));
    }
  }

  AvatarSkeleton seated_driver (const CarPose& car, const CarModel& model) {
    return seated (car, model, true);
  }

  void seat_car_passenger (render::DrawList& dl,
                           const CarPose& car,
                           const CarModel& model,
                           Outfit outfit,
                           const AvatarCustomization* avatar,
                           bool headless,
                           proportion_t wave,
                           const BodyPose& vitals) {
    const Mat4 frame = car_frame (car);
    const figure::ScopedAvatar avatar_guard (avatar);
    const figure::ScopedHeadless head_guard (headless);
    dl.push ();
    dl.translate (car.position);
    dl.mult (frame);
    figure::draw (dl, seated (car, model, false, wave, vitals), outfit);
    dl.pop ();
  }

  void render_car (render::Renderer& r,
                   render::DrawList& dl,
                   const CarPose& car,
                   JeepRiders riders,
                   uint64_t motion_base,
                   const CarModel& model,
                   const CarMeshes& meshes) {
    const Mat4 frame = car_frame (car);
    if (riders.driver || riders.passenger) {
      dl.push ();
      dl.translate (car.position);
      dl.mult (frame);
      if (riders.driver)
        figure::draw (dl, seated (car, model, true), riders.driver_outfit);
      if (riders.passenger) {
        const figure::ScopedAvatar passenger_guard (riders.passenger_avatar);
        const figure::ScopedHeadless passenger_head (riders.passenger_headless);
        figure::draw (dl,
                      seated (car, model, false, {}, riders.passenger_body),
                      riders.passenger_outfit);
      }
      dl.pop ();
    }

    uint64_t motion_part = motion_base;
    const auto draw_part = [&] (const render::Mesh& mesh,
                                const Mat4& transform) {
      r.draw_mesh_at (mesh, { transform, car.position }, ++motion_part);
    };
    const auto draw_parts = [&] (const std::vector<CarMeshes::Part>& parts) {
      for (const CarMeshes::Part& part : parts) {
        Mat4 at = frame;
        if (part.hinge)
          at = frame * Mat4::translation (displacement_value (*part.hinge));
        if (part.door_side * car.door > radians_t {})
          at = at * Mat4::rotation (-car.door, Vec3 (0, 1, 0));
        draw_part (*part.mesh, at);
      }
    };
    draw_parts (meshes.body);
    draw_part (*meshes.steering_wheel,
               frame *
                 Mat4::translation (displacement_value (model.steering_hub)) *
                 steering_turn (car, model));

    const direction_t x_axis = unit_direction (Vec3 (1, 0, 0));
    const direction_t y_axis = unit_direction (Vec3 (0, 1, 0));
    const radians_t about = 3.14159265f * u::rad;
    for (int wheel = 0; wheel < 4; ++wheel) {
      if (wheel >= 2 && !meshes.draw_rear_wheels)
        continue;
      const bool left_side = wheel % 2 == 0;
      Mat4 turn = Mat4::identity ();
      if (wheel < 2)
        turn = Mat4::rotation (-car.steer, direction_value (y_axis));
      // The model's wheel is a right-hand one; the left-hand ones are
      // turned about, which turns their roll about with them.
      if (left_side)
        turn = turn * Mat4::rotation (about, direction_value (y_axis));
      const radians_t roll = left_side ? -car.wheel_spin : car.wheel_spin;
      const displacement_t hub =
        model.wheels[wheel] -
        displacement (Vec3 (0, meters_value (car.wheel_drop[wheel]), 0));
      draw_part (wheel >= 2 && meshes.rear_wheel ? *meshes.rear_wheel
                                                 : *meshes.wheel,
                 frame * Mat4::translation (displacement_value (hub)) * turn *
                   Mat4::rotation (roll, direction_value (x_axis)));
    }
    if (meshes.spare) {
      draw_part (*meshes.wheel,
                 frame *
                   Mat4::translation (displacement_value (*meshes.spare)) *
                   Mat4::rotation (-0.5f * about, direction_value (y_axis)));
    }
    const auto turn = [&] (const CarMeshes::Gauge& gauge, radians_t angle) {
      draw_part (*gauge.moving,
                 frame *
                   Mat4::translation (displacement_value (gauge.spindle)) *
                   Mat4::rotation (angle, Vec3 (0, 0, 1)));
    };
    // The parked fleet needs no moving pointers in an empty cab.
    // Keep the glass on the same motion IDs when the driver gets in.
    if (!riders.driver && !riders.passenger) {
      motion_part +=
        meshes.speedometer.has_value () + meshes.compass.has_value ();
    } else {
      // The scale in bodywork.speedometer runs from -120 to +120 degrees.
      if (meshes.speedometer) {
        const speed_t speed = std::abs (dot (velocity_value (car.velocity),
                                             direction_value (car.forward))) *
                              (u::m / u::s);
        constexpr speed_t limit = (160.0f * (u::km / u::h)).in (u::m / u::s);
        const proportion_t reading = std::min (speed, limit) / limit;
        const radians_t sweep ((240.0f * u::deg).in (u::rad) * reading);
        turn (*meshes.speedometer, sweep);
      }
      if (meshes.compass) {
        // Map north is -Z. Rotate the card against the heading to bring
        // the direction of travel under the fixed index at twelve.
        const auto& f = direction_value (car.forward);
        turn (*meshes.compass, -libm::atan2 (f[0], -f[2]));
      }
    }
    draw_parts (meshes.glass);
  }
}
