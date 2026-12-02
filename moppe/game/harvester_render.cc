#include <moppe/game/harvester_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    namespace harvester_parts {
      struct HarvesterMeshes {
        CarMeshes car;
        render::MeshPtr crane_boom;
        render::MeshPtr crane_stick;
        render::MeshPtr harvester_head;
      };

      Mat4 machine_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
      }

      Mat4 crane_boom_frame (const CarPose& pose,
                             const HarvesterEquip& equip) {
        namespace m = harvester_model;
        return machine_frame (pose) * Mat4::translation (m::crane_base) *
               Mat4::rotation (-equip.crane_yaw, Vec3 (0.0f, 1.0f, 0.0f)) *
               Mat4::rotation (-equip.boom_pitch, Vec3 (1.0f, 0.0f, 0.0f));
      }

      Mat4 crane_stick_frame (const CarPose& pose,
                              const HarvesterEquip& equip) {
        namespace m = harvester_model;
        return crane_boom_frame (pose, equip) *
               Mat4::translation (m::crane_elbow - m::crane_base) *
               Mat4::rotation (-equip.stick_pitch, Vec3 (1.0f, 0.0f, 0.0f));
      }

      Mat4 harvester_head_frame (const CarPose& pose,
                                 const HarvesterEquip& equip) {
        namespace m = harvester_model;
        // The harvester head hangs on a free gimbal clevis below the stick
        // tip, so counter-rotate boom + stick pitch to keep it vertical.
        const radians_t plumb_pitch = equip.boom_pitch + equip.stick_pitch;
        return crane_stick_frame (pose, equip) *
               Mat4::translation (m::crane_tip - m::crane_elbow) *
               Mat4::rotation (plumb_pitch, Vec3 (1.0f, 0.0f, 0.0f)) *
               Mat4::rotation (equip.head_spin, Vec3 (0.0f, 1.0f, 0.0f));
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

  position_t harvester_head_position (const CarPose& pose,
                                      const HarvesterEquip& equip) {
    using namespace harvester_parts;
    const Mat4 head = harvester_head_frame (pose, equip);
    return position (head.transform_point (Vec3 (0.18f, -1.04f, 0.36f)));
  }

  void render_harvester (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         const HarvesterEquip& equip,
                         std::uint64_t base) {
    using namespace harvester_parts;
    namespace m = harvester_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 4.2f * scale_factor[one],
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
      .lean = -0.05f * u::rad,
      .sole_tilt = 0.40f * grade[one],
      .knee_ahead = 0.56f * scale_factor[one],
      .knee_out = 0.14f * scale_factor[one],
    };

    const HarvesterMeshes& meshes =
      model_mesh::styled_cache<HarvesterMeshes> (
        model_mesh::active_vehicle_style (),
        [&r] (const VehiclePaint* style) {
          return HarvesterMeshes {
            .car =
              CarMeshes {
                .body = { { model_mesh::bake_body (r, m::body, style) },
                          { model_mesh::bake (r, m::seats) },
                          { model_mesh::bake (r, m::column) } },
                .steering_wheel = model_mesh::bake (r, m::steering_wheel),
                .wheel = model_mesh::bake_wheel (r, m::wheel, style),
                .glass = { { model_mesh::bake (r, m::glass) } },
              },
            .crane_boom = model_mesh::bake_body (r, m::crane_boom, style),
            .crane_stick = model_mesh::bake_body (r, m::crane_stick, style),
            .harvester_head =
              model_mesh::bake_body (r, m::harvester_head, style),
          };
        });

    // Single-operator forestry cab.
    const JeepRiders riders {
      .driver = who.driver.has_value (),
      .passenger = false,
      .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
      .passenger_outfit = Outfit::blue_jacket,
    };
    render_car (r, scene.dl, pose, riders, base, model, meshes.car);

    r.draw_mesh (*meshes.crane_boom, crane_boom_frame (pose, equip), base + 20);
    r.draw_mesh (
      *meshes.crane_stick, crane_stick_frame (pose, equip), base + 21);
    r.draw_mesh (
      *meshes.harvester_head, harvester_head_frame (pose, equip), base + 22);
  }

  void render_harvester_beacons (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const HarvesterEquip& equip,
                                 const position_t& camera,
                                 seconds_t time) {
    using namespace harvester_parts;
    namespace m = harvester_model;
    if (!equip.lights_on)
      return;

    // Rotating amber forestry warning beacon (smooth sweep + bright flash).
    const float raw_phase = seconds_value (time) * 1.65f;
    const float sweep = 0.5f + 0.5f * std::sin (raw_phase * 6.2831853f);
    const proportion_t amber_k = (0.22f + 0.78f * sweep * sweep) *
                                 proportion[one];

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

    const Mat4 frame = machine_frame (pose);
    const position_t beacon_at = position (frame.transform_point (m::beacon));
    const meters_t core_r =
      (0.24f + 0.22f * amber_k.numerical_value_in (one)) * u::m;
    const meters_t bloom_r =
      (0.70f + 0.85f * amber_k.numerical_value_in (one)) * u::m;
    emit_halo (dl,
               camera,
               beacon_at,
               core_r,
               DisplayColor (1.0f, 0.86f, 0.34f),
               0.85f * amber_k);
    emit_halo (dl,
               camera,
               beacon_at,
               bloom_r,
               DisplayColor (1.0f, 0.48f, 0.04f),
               0.34f * amber_k);

    // Bright LED forestry roof work floodlights illuminating the crane work
    // area.
    for (const position_t& lamp :
         { position (frame.transform_point (m::work_light_l)),
           position (frame.transform_point (m::work_light_r)) }) {
      emit_halo (dl,
                 camera,
                 lamp,
                 0.48f * u::m,
                 DisplayColor (1.0f, 0.97f, 0.86f),
                 0.44f * proportion[one]);
      emit_halo (dl,
                 camera,
                 lamp,
                 1.05f * u::m,
                 DisplayColor (1.0f, 0.92f, 0.72f),
                 0.16f * proportion[one]);
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3110);
  }
}
