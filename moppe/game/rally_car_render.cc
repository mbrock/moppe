#include <moppe/game/rally_car_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/game/sprite_geometry.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/model_mesh.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    namespace rally_car_parts {
      Mat4 car_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
      }

      using mesh_primitives::emit_halo;
    }
  }

  void render_rally_car (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         std::uint64_t base) {
    namespace m = rally_car_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 3.2f * scale_factor[one],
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
      .lean = -0.14f * u::rad,
      .sole_tilt = 0.48f * grade[one],
      .knee_ahead = 0.62f * scale_factor[one],
      .knee_out = 0.14f * scale_factor[one],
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

  void render_rally_car_lights (render::Renderer& renderer,
                                const CarPose& pose,
                                const RallyCarEquip& equip,
                                const position_t& camera,
                                seconds_t time,
                                std::uint64_t motion_id) {
    using namespace rally_car_parts;
    namespace m = rally_car_model;
    if (!equip.lights_on && !equip.turbo)
      return;

    SpriteBatch batch (renderer, SpriteBatch::Kind::glow);
    auto& dl = batch.list ();

    const Mat4 frame = car_frame (pose);
    if (equip.lights_on) {
      // The four halogens sit in opaque buckets. A camera-facing halo
      // used to shine out of their backs into the driver's eyes.
      for (const displacement_t& pod : { displacement (m::pod_ll),
                                         displacement (m::pod_l),
                                         displacement (m::pod_r),
                                         displacement (m::pod_rr) }) {
        const position_t at =
          position (frame.transform_point (displacement_value (pod)));
        const displacement_t delta = camera - at;
        const auto distance = delta.magnitude ();
        if (distance < .1f * u::m)
          continue;
        const auto facing = dot (direction_value (direction_of (delta)),
                                 direction_value (pose.forward));
        if (facing <= 0.f)
          continue;
        const auto weight = smoothstep (0.f, .68f, facing) * proportion[one];
        const auto radius = .084f * u::m + .0025f * distance;
        mesh_primitives::emit_disc (dl,
                                    pose.forward,
                                    at,
                                    radius,
                                    DisplayColor (1.0f, 0.97f, 0.82f),
                                    .89f * weight);
        mesh_primitives::emit_disc (dl,
                                    pose.forward,
                                    at,
                                    3.2f * radius,
                                    DisplayColor (1.0f, 0.88f, 0.56f),
                                    .16f * weight);
      }
    }

    if (equip.turbo) {
      // Twin-exhaust turbo boost flame jet + anti-lag flicker!
      constexpr radians_per_second_t pulse_rate = 48.f * u::rad / u::s;
      constexpr radians_per_second_t beat_rate = 29.f * u::rad / u::s;
      const proportion_t pulse =
        (0.72f + 0.28f * sin (time * pulse_rate) * cos (time * beat_rate)) *
        proportion[one];
      const direction_t back = -pose.forward;
      for (const displacement_t& pipe :
           { displacement (m::exhaust_l), displacement (m::exhaust_r) }) {
        const position_t mouth =
          position (frame.transform_point (displacement_value (pipe)));
        const position_t plume =
          mouth +
          quantity_cast<isq::position_vector> (along (
            back, (0.20f + 0.16f * pulse.numerical_value_in (one)) * u::m));
        emit_halo (dl,
                   camera,
                   mouth,
                   (0.18f + 0.08f * pulse.numerical_value_in (one)) * u::m,
                   DisplayColor (0.55f, 0.84f, 1.0f),
                   0.92f * proportion[one]);
        emit_halo (dl,
                   camera,
                   plume,
                   (0.32f + 0.18f * pulse.numerical_value_in (one)) * u::m,
                   DisplayColor (1.0f, 0.44f, 0.06f),
                   0.78f * proportion[one]);
      }
    }

    batch.draw (motion_id);
  }
}
