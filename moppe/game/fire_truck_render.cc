#include <moppe/game/fire_truck_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/fire_truck.hh>
#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/sprite_geometry.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/model_mesh.hh>

#include <cmath>

namespace moppe::game {
  void render_fire_truck (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          const FireTruckEquip& equip,
                          std::uint64_t base) {
    namespace m = fire_truck_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 4.5f * scale_factor[one],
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
      .lean = -0.06f * u::rad,
      .sole_tilt = 0.42f * grade[one],
      .knee_ahead = 0.58f * scale_factor[one],
      .knee_out = 0.14f * scale_factor[one],
    };
    struct FireTruckMeshes {
      CarMeshes car;
      CarMeshes distant;
      render::MeshPtr turret;
      render::MeshPtr barrel;
    };
    const FireTruckMeshes& meshes = model_mesh::styled_cache<FireTruckMeshes> (
      r, model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        FireTruckMeshes truck {
          .car =
            CarMeshes {
              .body = { { model_mesh::bake_body (r, m::body, style) },
                        { model_mesh::bake (r, m::seats) },
                        { model_mesh::bake (r, m::column) } },
              .steering_wheel = model_mesh::bake (r, m::steering_wheel),
              .wheel = model_mesh::bake_wheel (r, m::wheel, style),
              .glass = { { model_mesh::bake (r, m::glass) } },
            },
          .turret = model_mesh::bake_body (r, m::cannon_turret, style),
          .barrel = model_mesh::bake_body (r, m::cannon_barrel, style),
        };
        truck.distant = truck.car;
        truck.distant.wheel = model_mesh::bake_wheel (r, m::wheel_far, style);
        truck.car.body.push_back ({ model_mesh::bake (r, m::lockers) });
        truck.distant.body.push_back ({ model_mesh::bake (r, m::lockers_far) });
        return truck;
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
    // Measure to the near flank, not the axle centre. Merge the folds
    // below four scene pixels per slat, when the tread is subpixel too.
    constexpr meters_t slat_pitch = .086f * u::m;
    constexpr meters_t half_width = 1.16f * u::m;
    const auto focal = r.scene_focal_pixels ();
    const auto reach = (half_width + slat_pitch * focal / 4) *
                       pose.scale.numerical_value_in (one);
    const bool far =
      focal > 0 && (pose.position - scene.dl.origin ()).magnitude () > reach;
    render_car (r,
                scene.dl,
                pose,
                riders,
                base,
                model,
                far ? meshes.distant : meshes.car);

    const auto cannon = cannon_frames (pose, equip);
    r.draw_mesh (*meshes.turret, cannon.turret, base + 20);
    r.draw_mesh (*meshes.barrel, cannon.barrel, base + 21);
  }

  void render_fire_truck_beacons (render::Renderer& renderer,
                                  const CarPose& pose,
                                  const FireTruckEquip& equip,
                                  const position_t& camera,
                                  seconds_t time,
                                  std::uint64_t motion_id) {
    namespace m = fire_truck_model;
    if (!equip.lights_on)
      return;
    // Swedish double-flash alternating LED strobe pattern (cross-diagonal
    // front & rear beacons).
    const auto strobe = [] (proportion_t phase) {
      const proportion_t p = (phase.numerical_value_in (one) -
                              std::floor (phase.numerical_value_in (one))) *
                             proportion[one];
      const bool hit =
        (p < 0.08f * proportion[one]) ||
        (p > 0.14f * proportion[one] && p < 0.22f * proportion[one]);
      return (hit ? 1.0f : 0.12f) * proportion[one];
    };
    const proportion_t left_k =
      strobe ((seconds_value (time) * 1.45f) * proportion[one]);
    const proportion_t right_k =
      strobe ((seconds_value (time) * 1.45f + 0.5f) * proportion[one]);

    SpriteBatch batch (renderer, SpriteBatch::Kind::glow);
    auto& dl = batch.list ();

    const Mat4 frame = truck_frame (pose);
    const auto draw_strobe = [&] (const position_t& at,
                                  proportion_t k,
                                  scale_factor_t size) {
      const meters_t core_r = (0.24f + 0.22f * k.numerical_value_in (one)) *
                              size.numerical_value_in (one) * u::m;
      const meters_t bloom_r = (0.75f + 0.80f * k.numerical_value_in (one)) *
                               size.numerical_value_in (one) * u::m;
      mesh_primitives::emit_halo (
        dl, camera, at, core_r, DisplayColor (0.72f, 0.92f, 1.0f), 0.82f * k);
      mesh_primitives::emit_halo (
        dl, camera, at, bloom_r, DisplayColor (0.10f, 0.42f, 1.0f), 0.32f * k);
    };

    draw_strobe (position (frame.transform_point (m::beacon_left)),
                 left_k,
                 1.0f * scale_factor[one]);
    draw_strobe (position (frame.transform_point (m::beacon_right)),
                 right_k,
                 1.0f * scale_factor[one]);
    draw_strobe (position (frame.transform_point (m::rear_beacon_left)),
                 right_k,
                 0.58f * scale_factor[one]);
    draw_strobe (position (frame.transform_point (m::rear_beacon_right)),
                 left_k,
                 0.58f * scale_factor[one]);

    batch.draw (motion_id);
  }
}
