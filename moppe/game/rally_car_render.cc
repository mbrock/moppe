#include <moppe/game/rally_car_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    namespace rally_car_parts {
      Mat4 car_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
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
      model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return CarMeshes {
          .body = { { model_mesh::bake_body (r, m::body, style) },
                    { model_mesh::bake (r, m::seats) },
                    { model_mesh::bake (r, m::column) } },
          .steering_wheel = model_mesh::bake (r, m::steering_wheel),
          .wheel = model_mesh::bake_wheel (r, m::wheel, style),
          .glass = { { model_mesh::bake (r, m::glass) } },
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
    render_car (r, scene.dl, pose, riders, base, model, meshes);
  }

  void render_rally_car_lights (render::Renderer& renderer,
                                const CarPose& pose,
                                const RallyCarEquip& equip,
                                const position_t& camera,
                                seconds_t time) {
    using namespace rally_car_parts;
    namespace m = rally_car_model;
    if (!equip.lights_on && !equip.turbo)
      return;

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

    const Mat4 frame = car_frame (pose);
    if (equip.lights_on) {
      // Quad bonnet rally spotlight pods (warm high-intensity halogen glints).
      for (const displacement_t& pod : { displacement (m::pod_ll),
                                         displacement (m::pod_l),
                                         displacement (m::pod_r),
                                         displacement (m::pod_rr) }) {
        const position_t at =
          position (frame.transform_point (displacement_value (pod)));
        emit_halo (dl,
                   camera,
                   at,
                   0.34f * u::m,
                   DisplayColor (1.0f, 0.97f, 0.82f),
                   0.55f * proportion[one]);
        emit_halo (dl,
                   camera,
                   at,
                   0.82f * u::m,
                   DisplayColor (1.0f, 0.88f, 0.56f),
                   0.18f * proportion[one]);
      }
      for (const displacement_t& head :
           { displacement (m::headlight_l), displacement (m::headlight_r) })
        emit_halo (dl,
                   camera,
                   position (frame.transform_point (displacement_value (head))),
                   0.42f * u::m,
                   DisplayColor (1.0f, 0.95f, 0.78f),
                   0.34f * proportion[one]);
      for (const displacement_t& tail :
           { displacement (m::taillight_l), displacement (m::taillight_r) })
        emit_halo (dl,
                   camera,
                   position (frame.transform_point (displacement_value (tail))),
                   0.34f * u::m,
                   DisplayColor (1.0f, 0.10f, 0.06f),
                   0.36f * proportion[one]);
    }

    if (equip.turbo) {
      // Twin-exhaust turbo boost flame jet + anti-lag flicker!
      const float t = seconds_value (time);
      const proportion_t pulse =
        (0.72f + 0.28f * std::sin (t * 48.0f) * std::cos (t * 29.0f)) *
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

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3120);
  }
}
