#include <moppe/game/police_car_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/gfx/mat4.hh>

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
      .knee_out = 0.12f * scale_factor[one],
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

  void render_police_car_lights (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const PoliceCarEquip& equip,
                                 const position_t& camera,
                                 seconds_t time) {
    using namespace police_car_parts;
    using namespace mesh_primitives;
    namespace m = police_car_model;
    if (!equip.lights_on && !equip.beacons)
      return;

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
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    const Mat4 frame =
      model_mesh::body_frame (pose.position, pose.forward, pose.up) *
      Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                     pose.scale.numerical_value_in (one));
    const auto at = [&frame] (const displacement_t& p) {
      return position (frame.transform_point (displacement_value (p)));
    };
    if (equip.lights_on) {
      for (const displacement_t& head :
           { displacement (m::headlight_l), displacement (m::headlight_r) }) {
        emit_halo (dl,
                   camera,
                   at (head),
                   0.30f * u::m,
                   DisplayColor (1.0f, 0.98f, 0.92f),
                   0.60f * proportion[one]);
        emit_halo (dl,
                   camera,
                   at (head),
                   0.75f * u::m,
                   DisplayColor (0.86f, 0.92f, 1.0f),
                   0.16f * proportion[one]);
      }
      for (const displacement_t& tail :
           { displacement (m::taillight_l), displacement (m::taillight_r) })
        emit_halo (dl,
                   camera,
                   at (tail),
                   0.32f * u::m,
                   DisplayColor (1.0f, 0.08f, 0.05f),
                   0.40f * proportion[one]);
    }

    if (equip.beacons) {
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
        emit_halo (dl,
                   camera,
                   at (dome.lamp),
                   0.26f * u::m,
                   white_blue,
                   0.85f * lit);
        emit_halo (dl,
                   camera,
                   at (dome.lamp),
                   1.5f * u::m,
                   blue,
                   0.32f * lit);
      }
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3130);
  }
}
