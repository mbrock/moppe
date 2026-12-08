#include <moppe/game/police_car_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/gfx/mat4.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    namespace police_car_parts {
      // The blue lights' pattern over one 0.8 s cycle: each half of the
      // roof bar double-flashes in turn, and the grille strobes
      // quad-flash between them.
      bool flash (seconds_t phase, seconds_t start) {
        const seconds_t t = phase - start;
        return (t >= 0.0f * u::s && t < 0.07f * u::s) ||
               (t >= 0.12f * u::s && t < 0.19f * u::s);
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
      const seconds_t phase = std::fmod (seconds_value (time), 0.8f) * u::s;
      const DisplayColor blue (0.16f, 0.36f, 1.0f);
      const DisplayColor white_blue (0.72f, 0.84f, 1.0f);
      const struct {
        displacement_t a, b;
        seconds_t start;
      } halves[] = {
        { displacement (m::beacon_ll),
          displacement (m::beacon_l),
          0.0f * u::s },
        { displacement (m::beacon_rr),
          displacement (m::beacon_r),
          0.4f * u::s },
      };
      for (const auto& half : halves) {
        if (!flash (phase, half.start))
          continue;
        for (const displacement_t& lamp : { half.a, half.b }) {
          emit_halo (dl,
                     camera,
                     at (lamp),
                     0.32f * u::m,
                     white_blue,
                     0.85f * proportion[one]);
          emit_halo (dl,
                     camera,
                     at (lamp),
                     1.6f * u::m,
                     blue,
                     0.30f * proportion[one]);
        }
      }
      // The strobes flash in the gaps between the roof bar's halves.
      const struct {
        displacement_t lamp;
        seconds_t start;
      } strobes[] = { { displacement (m::strobe_l), 0.2f * u::s },
                      { displacement (m::strobe_r), 0.6f * u::s } };
      for (const auto& strobe : strobes) {
        if (!flash (phase, strobe.start))
          continue;
        emit_halo (dl,
                   camera,
                   at (strobe.lamp),
                   0.22f * u::m,
                   white_blue,
                   0.90f * proportion[one]);
        emit_halo (dl,
                   camera,
                   at (strobe.lamp),
                   0.9f * u::m,
                   blue,
                   0.28f * proportion[one]);
      }
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3130);
  }
}
