// The Monster Truck and the Ice Cream Truck, drawn from their Blender
// models (tools/figure/monster_truck.py, tools/figure/ice_cream_truck.py)
// with their lamps' and party's glows.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/ice_cream_truck_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/monster_truck_model.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace fun_truck_parts {
      JeepRiders riders_of (const Riders& who) {
        return {
          .driver = who.driver.has_value (),
          .passenger = who.passenger.has_value (),
          .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
          .passenger_outfit = who.passenger.value_or (Outfit::blue_jacket),
          .passenger_avatar = who.passenger_avatar,
          .passenger_headless = who.passenger_headless,
        };
      }

      render::DrawState glow_state () {
        render::DrawState glow;
        glow.blend = true;
        glow.additive = true;
        glow.depth_test = true;
        glow.depth_write = false;
        glow.cull = false;
        return glow;
      }
    }
  }

  void render_monster_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders& who,
                             const MonsterTruckEquip&,
                             std::uint64_t base) {
    using namespace fun_truck_parts;
    namespace m = monster_truck_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 4.0f * scale_factor[one],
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
      .lean = -0.08f * u::rad,
      .sole_tilt = 0.42f * grade[one],
      .knee_ahead = 0.60f * scale_factor[one],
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
        };
      });
    render_car (r, scene.dl, pose, riders_of (who), base, model, meshes);
  }

  void render_monster_truck_glows (render::Renderer& renderer,
                                   const CarPose& pose,
                                   const MonsterTruckEquip& equip,
                                   const position_t& camera,
                                   seconds_t time) {
    using namespace fun_truck_parts;
    using namespace mesh_primitives;
    namespace m = monster_truck_model;
    if (!equip.lights_on && !equip.nitro)
      return;
    const Mat4 frame = body_frame_for (pose);
    const auto at = [&frame] (const displacement_t& p) {
      return position (frame.transform_point (displacement_value (p)));
    };
    render::DrawList dl;
    dl.state (glow_state ());
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    if (equip.lights_on) {
      for (const displacement_t& lamp : { displacement (m::roof_lamp_0),
                                          displacement (m::roof_lamp_1),
                                          displacement (m::roof_lamp_2),
                                          displacement (m::roof_lamp_3) })
        emit_halo (dl,
                   camera,
                   at (lamp),
                   0.55f * u::m,
                   DisplayColor (1.0f, 0.94f, 0.72f),
                   0.55f * proportion[one]);
      for (const displacement_t& head :
           { displacement (m::headlight_l), displacement (m::headlight_r) })
        emit_halo (dl,
                   camera,
                   at (head),
                   0.40f * u::m,
                   DisplayColor (1.0f, 0.96f, 0.82f),
                   0.40f * proportion[one]);
      for (const displacement_t& tail :
           { displacement (m::taillight_l), displacement (m::taillight_r) })
        emit_halo (dl,
                   camera,
                   at (tail),
                   0.30f * u::m,
                   DisplayColor (1.0f, 0.10f, 0.06f),
                   0.35f * proportion[one]);
      // The cyan show glow under the lifted body.
      emit_halo (dl,
                 camera,
                 at (displacement (m::underglow)),
                 1.65f * u::m,
                 DisplayColor (0.12f, 0.92f, 1.0f),
                 0.35f * proportion[one]);
    }

    // Nitro flames roaring out of both stacks.
    if (equip.nitro) {
      const scale_factor_t flicker =
        (0.84f + 0.16f * std::sin (seconds_value (time) * 34.0f)) *
        scale_factor[one];
      for (const displacement_t& stack :
           { displacement (m::exhaust_l), displacement (m::exhaust_r) }) {
        for (int k = 0; k < 3; ++k) {
          const DisplayColor fc = k == 0   ? DisplayColor (0.35f, 0.72f, 1.0f)
                                  : k == 1 ? DisplayColor (1.0f, 0.56f, 0.10f)
                                           : DisplayColor (1.0f, 0.88f, 0.24f);
          emit_halo (
            dl,
            camera,
            at (displacement (displacement_value (stack) +
                              Vec3 (0.0f, 0.12f + 0.40f * k, -0.04f * k))),
            (0.50f - 0.09f * static_cast<float> (k)) *
              flicker.numerical_value_in (one) * u::m,
            fc,
            0.85f * proportion[one]);
        }
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_ice_cream_truck (const FleetScene& scene,
                               const CarPose& pose,
                               const Riders& who,
                               const IceCreamTruckEquip& equip,
                               std::uint64_t base) {
    using namespace fun_truck_parts;
    namespace m = ice_cream_truck_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 3.5f * scale_factor[one],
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
      .knee_ahead = 0.60f * scale_factor[one],
      .knee_out = 0.12f * scale_factor[one],
    };
    struct IceCreamTruckMeshes {
      CarMeshes car;
      render::MeshPtr cone;
    };
    const IceCreamTruckMeshes& meshes =
      model_mesh::styled_cache<IceCreamTruckMeshes> (
        r,
        model_mesh::active_vehicle_style (),
        [&r] (const VehiclePaint* style) {
          return IceCreamTruckMeshes {
            .car =
              CarMeshes {
                .body = { { model_mesh::bake_body (r, m::body, style) },
                          { model_mesh::bake (r, m::seats) },
                          { model_mesh::bake (r, m::column) } },
                .steering_wheel = model_mesh::bake (r, m::steering_wheel),
                .wheel = model_mesh::bake_wheel (r, m::wheel, style),
                .glass = { { model_mesh::bake (r, m::glass) } },
              },
            .cone = model_mesh::bake (r, m::roof_cone),
          };
        });
    render_car (r, scene.dl, pose, riders_of (who), base, model, meshes.car);

    // The giant cone turns on the roof.
    const Mat4 cone_xf =
      mesh_primitives::body_frame_for (pose) *
      Mat4::translation (m::cone_base) *
      Mat4::rotation (equip.cone_spin, Vec3 (0.0f, 1.0f, 0.0f));
    r.draw_mesh (*meshes.cone, cone_xf, base + 20);
  }

  void render_ice_cream_truck_glows (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const IceCreamTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time) {
    using namespace fun_truck_parts;
    using namespace mesh_primitives;
    namespace m = ice_cream_truck_model;
    if (!equip.lights_on && equip.sparks.empty ())
      return;
    const Mat4 frame = body_frame_for (pose);
    render::DrawList dl;
    dl.state (glow_state ());
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    static const std::array<DisplayColor, 5> pastel {
      DisplayColor (1.0f, 0.42f, 0.72f), DisplayColor (0.35f, 0.96f, 0.80f),
      DisplayColor (1.0f, 0.90f, 0.25f), DisplayColor (0.45f, 0.78f, 1.0f),
      DisplayColor (1.0f, 0.56f, 0.24f),
    };

    if (equip.lights_on) {
      // The fairy lights twinkle along both eaves, every third bulb of
      // the string's sixteen.
      for (int i = 0; i < 6; ++i) {
        const proportion_t t =
          (static_cast<float> (i * 3) / 15.0f) * proportion[one];
        const displacement_t left =
          displacement (m::fairy_front + (m::fairy_back - m::fairy_front) *
                                           t.numerical_value_in (one));
        const proportion_t twinkle =
          (0.60f + 0.40f * std::sin (seconds_value (time) * 6.5f +
                                     static_cast<float> (i) * 1.4f)) *
          proportion[one];
        for (const scale_factor_t side :
             { 1.0f * scale_factor[one], -1.0f * scale_factor[one] }) {
          emit_halo (
            dl,
            camera,
            position (frame.transform_point (Vec3 (
              side.numerical_value_in (one) * displacement_value (left)[0],
              displacement_value (left)[1] - 0.02f,
              displacement_value (left)[2]))),
            0.30f * u::m,
            pastel[static_cast<std::size_t> (i) % pastel.size ()],
            (0.55f * twinkle.numerical_value_in (one)) * proportion[one]);
        }
      }
    }

    // Rainbow confetti popping from the roof cone.
    for (const ConfettiSpark& sp : equip.sparks) {
      const proportion_t life =
        std::clamp (proportion_t (sp.age / sp.lifetime), p0, p1);
      emit_halo (dl,
                 camera,
                 sp.position,
                 (0.32f + 0.22f * life.numerical_value_in (one)) * u::m,
                 pastel[sp.color_index % pastel.size ()],
                 (0.92f * (1.0f - life.numerical_value_in (one))) *
                   proportion[one]);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

}
