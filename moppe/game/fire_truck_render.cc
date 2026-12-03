#include <moppe/game/fire_truck_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    namespace fire_truck_parts {
      Mat4 truck_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
      }

      Mat4 cannon_turret_frame (const CarPose& pose,
                                const FireTruckEquip& equip) {
        namespace m = fire_truck_model;
        return truck_frame (pose) * Mat4::translation (m::cannon_base) *
               Mat4::rotation (-equip.cannon_yaw, Vec3 (0.0f, 1.0f, 0.0f));
      }

      Mat4 cannon_barrel_frame (const CarPose& pose,
                                const FireTruckEquip& equip) {
        namespace m = fire_truck_model;
        const radians_t pitch =
          equip.cannon_pitch.numerical_value_in (u::rad) * u::rad;
        return cannon_turret_frame (pose, equip) *
               Mat4::translation (m::barrel_pivot - m::cannon_base) *
               Mat4::rotation (-pitch, Vec3 (1.0f, 0.0f, 0.0f));
      }

      void emit_halo (render::DrawList& dl,
                      const position_t& camera,
                      const position_t& center,
                      meters_t radius,
                      DisplayColor color,
                      proportion_t alpha) {
        const displacement_t to_cam =
          quantity_cast<isq::displacement> (camera - center);
        const meters_t dist = to_cam.magnitude ();
        if (dist < 0.01f * u::m || alpha <= 0.004f * proportion[one])
          return;
        const direction_t view = direction_of (to_cam);
        const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const direction_t raw_right = unit_direction (
          cross (direction_value (world_up), direction_value (view)));
        const direction_t right =
          length2 (direction_value (raw_right)) < 1e-5f
            ? unit_direction (Vec3 (1.0f, 0.0f, 0.0f))
            : unit_direction (normalized (direction_value (raw_right)));
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (right)));
        const displacement_t r_vec = along (right, radius);
        const displacement_t u_vec = along (up, radius);
        const auto shift = [] (const position_t& p, const displacement_t& d) {
          return position_value (p + quantity_cast<isq::position_vector> (d));
        };
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (shift (center, -r_vec - u_vec));
        dl.uv (1.0f, 0.0f);
        dl.vertex (shift (center, r_vec - u_vec));
        dl.uv (1.0f, 1.0f);
        dl.vertex (shift (center, r_vec + u_vec));
        dl.uv (0.0f, 1.0f);
        dl.vertex (shift (center, -r_vec + u_vec));
      }
    }
  }

  NozzlePose fire_truck_nozzle_pose (const CarPose& pose,
                                     const FireTruckEquip& equip) {
    using namespace fire_truck_parts;
    namespace m = fire_truck_model;
    const Mat4 barrel = cannon_barrel_frame (pose, equip);
    const displacement_t tip_local =
      displacement (m::nozzle_tip - m::barrel_pivot);
    const position_t origin =
      position (barrel.transform_point (displacement_value (tip_local)));
    const direction_t dir = unit_direction (
      normalized (barrel.transform_vector (Vec3 (0.0f, 0.0f, 1.0f))));
    return { .origin = origin, .direction = dir };
  }

  position_t fire_truck_hose_reel_position (const CarPose& pose) {
    using namespace fire_truck_parts;
    // Matches the red booster hose reel on the rear pump panel
    // (tools/figure/fire_truck.py: reel_c = (0.46, 1.44, -3.23)).
    const Mat4 frame = truck_frame (pose);
    return position (frame.transform_point (Vec3 (0.46f, 1.44f, -3.23f)));
  }

  void render_fire_truck (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          const FireTruckEquip& equip,
                          std::uint64_t base) {
    using namespace fire_truck_parts;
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
      render::MeshPtr turret;
      render::MeshPtr barrel;
    };
    const FireTruckMeshes& meshes = model_mesh::styled_cache<FireTruckMeshes> (
      model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return FireTruckMeshes {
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
      });

    const JeepRiders riders {
      .driver = who.driver.has_value (),
      .passenger = who.passenger.has_value (),
      .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
      .passenger_outfit = who.passenger.value_or (Outfit::blue_jacket),
      .passenger_avatar = who.passenger_avatar,
      .passenger_headless = who.passenger_headless,
    };
    render_car (r, scene.dl, pose, riders, base, model, meshes.car);

    r.draw_mesh (*meshes.turret, cannon_turret_frame (pose, equip), base + 20);
    r.draw_mesh (*meshes.barrel, cannon_barrel_frame (pose, equip), base + 21);
  }

  void render_fire_truck_beacons (render::Renderer& renderer,
                                  const CarPose& pose,
                                  const FireTruckEquip& equip,
                                  const position_t& camera,
                                  seconds_t time) {
    using namespace fire_truck_parts;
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

    static const render::TexturePtr disc = make_soft_disc_texture (renderer);
    static render::DrawList dl;
    dl.clear ();
    render::DrawState glow;
    glow.blend = true;
    glow.additive = true;
    glow.depth_write = false;
    glow.cull = false;
    dl.state (glow);
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (disc.get ());
    dl.begin (render::Prim::Quads);

    const Mat4 frame = truck_frame (pose);
    const auto draw_strobe = [&] (const position_t& at,
                                  proportion_t k,
                                  scale_factor_t size) {
      const meters_t core_r = (0.24f + 0.22f * k.numerical_value_in (one)) *
                              size.numerical_value_in (one) * u::m;
      const meters_t bloom_r = (0.75f + 0.80f * k.numerical_value_in (one)) *
                               size.numerical_value_in (one) * u::m;
      emit_halo (
        dl, camera, at, core_r, DisplayColor (0.72f, 0.92f, 1.0f), 0.82f * k);
      emit_halo (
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

    // Warm projector headlight glints and crisp red tail-light halos.
    for (const position_t& head :
         { position (frame.transform_point (m::headlight_left)),
           position (frame.transform_point (m::headlight_right)) })
      emit_halo (dl,
                 camera,
                 head,
                 0.46f * u::m,
                 DisplayColor (1.0f, 0.95f, 0.78f),
                 0.30f * proportion[one]);
    for (const position_t& tail :
         { position (frame.transform_point (m::taillight_left)),
           position (frame.transform_point (m::taillight_right)) })
      emit_halo (dl,
                 camera,
                 tail,
                 0.32f * u::m,
                 DisplayColor (1.0f, 0.14f, 0.08f),
                 0.28f * proportion[one]);

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3100);
  }
}
