#include <moppe/game/police_car_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace police_car_parts {
      // How brightly a rotating beacon shows: its reflector turns 2.2
      // times a second (22 turns in the 10 s the clock wraps at), and the
      // lamp flares as the beam sweeps past.
      proportion_t sweep (seconds_t time, radians_t turn) {
        const radians_per_second_t spin = 13.823f * u::rad / u::s;
        const seconds_t wrapped =
          std::fmod (seconds_value (time), 10.0f) * u::s;
        const radians_t angle = radians_t (spin * wrapped) + turn;
        const proportion_t facing =
          std::max (cos (angle), 0.0f) * proportion[one];
        const proportion_t beam (facing * facing * facing * facing);
        return 0.18f * proportion[one] + 0.82f * beam;
      }
    }
  }

  void render_police_car (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          std::uint64_t base) {
    namespace m = police_car_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 3.0f * scale_factor[one],
      .steering_hub = displacement (m::steering_hub),
      .steering_column = displacement (m::steering_column),
      .grip_left = displacement (m::grip_left),
      .grip_right = displacement (m::grip_right),
      .seat_driver = displacement (m::seat_driver),
      .seat_passenger = displacement (m::seat_passenger),
      .pedal_left = displacement (m::pedal_left),
      .pedal_right = displacement (m::pedal_right),
      .footrest_left = displacement (m::footrest_left),
      .footrest_right = displacement (m::footrest_right),
      .wheels = { displacement (m::wheel_fl),
                  displacement (m::wheel_fr),
                  displacement (m::wheel_rl),
                  displacement (m::wheel_rr) },
      .lean = -0.12f * u::rad,
      .sole_tilt = 0.46f * grade[one],
      .knee_ahead = 0.62f * scale_factor[one],
      .knee_out = 0.57f * scale_factor[one],
    };
    const CarMeshes& meshes = model_mesh::styled_cache<CarMeshes> (
      r, model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return CarMeshes {
          .body = { { model_mesh::bake_body (r, m::body, style) },
                    { model_mesh::bake (r, m::seats) },
                    { model_mesh::bake (r, m::column) } },
          .steering_wheel = model_mesh::bake (r, m::steering_wheel),
          .wheel = model_mesh::bake_wheel (r, m::wheel, style),
          .glass = { { model_mesh::bake (r, m::glass) } },
          .speedometer = CarMeshes::Gauge { model_mesh::bake (r, m::needle),
                                            displacement (m::spindle) },
          .compass = CarMeshes::Gauge { model_mesh::bake (r, m::compass),
                                        displacement (m::card) },
        };
      });
    const JeepRiders riders {
      .driver = who.driver.has_value (),
      .passenger = who.passenger.has_value (),
      .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
      .passenger_outfit = who.passenger.value_or (Outfit::blue_jacket),
      .passenger_avatar = who.passenger_avatar,
      .passenger_headless = who.passenger_headless,
      .passenger_body = who.passenger_body,
    };
    render_car (r, scene.dl, pose, riders, base, model, meshes);
  }

  void render_police_car_lights (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const PoliceCarEquip& equip,
                                 const position_t& camera,
                                 seconds_t time,
                                 std::uint64_t motion_id) {
    using namespace police_car_parts;
    using namespace mesh_primitives;
    namespace m = police_car_model;
    if (!equip.beacons)
      return;

    // Inside the cabin the roof occludes both beacons. Keep their light
    // in the world without a metre-wide blue disc crossing the windows.
    const displacement_t eye = camera - pose.position;
    if (abs (dot (eye, pose.forward)) < 1.15f * u::m &&
        dot (eye, pose.up) < 1.10f * u::m &&
        abs (dot (eye,
                  unit_direction (cross (direction_value (pose.up),
                                         direction_value (pose.forward))))) <
          .79f * u::m)
      return;

    SpriteBatch batch (renderer);
    auto& dl = batch.list ();

    const Mat4 frame =
      model_mesh::body_frame (pose.position, pose.forward, pose.up) *
      Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                     pose.scale.numerical_value_in (one));
    const auto at = [&frame] (const displacement_t& p) {
      return position (frame.transform_point (displacement_value (p)));
    };
    // The two blue domes on the roof bar turn half a turn apart.
    const DisplayColor blue (0.16f, 0.36f, 1.0f);
    const DisplayColor white_blue (0.72f, 0.84f, 1.0f);
    const struct {
      displacement_t lamp;
      radians_t turn;
    } domes[] = { { displacement (m::beacon_l), 0.0f * u::rad },
                  { displacement (m::beacon_r), 3.1416f * u::rad } };
    for (const auto& dome : domes) {
      const proportion_t lit = sweep (time, dome.turn);
      emit_halo (
        dl, camera, at (dome.lamp), 0.26f * u::m, white_blue, 0.85f * lit);
      emit_halo (dl, camera, at (dome.lamp), 1.5f * u::m, blue, 0.32f * lit);
    }

    batch.draw (motion_id);
  }
}
