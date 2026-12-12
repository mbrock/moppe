// The NASA Space Shuttle orbiter Discovery, modelled by
// tools/figure/nasa_shuttle.py: its moving parts -- the payload bay doors,
// the Canadarm, the split rudder, the elevons, and the gear and its doors
// -- placed by the equipment's state about the hinges the model marks, and
// the glows of its main and OMS engines, its thrusters, its lights, and
// the launchpad's deluge steam.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/nasa_shuttle_model.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace nasa_parts {
      using namespace mesh_primitives;
      namespace m = nasa_shuttle_model;

      struct NasaShuttleMeshes {
        render::MeshPtr body;
        render::MeshPtr door_l;
        render::MeshPtr door_r;
        render::MeshPtr arm_upper;
        render::MeshPtr arm_lower;
        render::MeshPtr rudder_l;
        render::MeshPtr rudder_r;
        render::MeshPtr elevon_l;
        render::MeshPtr elevon_r;
        render::MeshPtr nose_gear;
        render::MeshPtr main_gear;
        render::MeshPtr nose_door_l;
        render::MeshPtr nose_door_r;
        render::MeshPtr main_door_l;
        render::MeshPtr main_door_r;
      };

      const NasaShuttleMeshes& shuttle_meshes (render::Renderer& r) {
        return model_mesh::styled_cache<NasaShuttleMeshes> (
          r,
          model_mesh::active_vehicle_style (),
          [&r] (const VehiclePaint* style) {
            return NasaShuttleMeshes {
              .body = model_mesh::bake_body (r, m::body, style),
              .door_l = model_mesh::bake (r, m::door_l),
              .door_r = model_mesh::bake (r, m::door_r),
              .arm_upper = model_mesh::bake (r, m::arm_upper),
              .arm_lower = model_mesh::bake (r, m::arm_lower),
              .rudder_l = model_mesh::bake (r, m::rudder_l),
              .rudder_r = model_mesh::bake (r, m::rudder_r),
              .elevon_l = model_mesh::bake (r, m::elevon_l),
              .elevon_r = model_mesh::bake (r, m::elevon_r),
              .nose_gear = model_mesh::bake (r, m::nose_gear),
              .main_gear = model_mesh::bake (r, m::main_gear),
              .nose_door_l = model_mesh::bake (r, m::nose_door_l),
              .nose_door_r = model_mesh::bake (r, m::nose_door_r),
              .main_door_l = model_mesh::bake (r, m::main_door_l),
              .main_door_r = model_mesh::bake (r, m::main_door_r),
            };
          });
      }

      // A part's frame turned by `angle` about the line through `pivot`
      // along `axis`, both in model space.
      Mat4 hinged (const displacement_t& pivot,
                   const direction_t& axis,
                   radians_t angle) {
        return Mat4::translation (displacement_value (pivot)) *
               Mat4::rotation (angle, direction_value (axis));
      }

      // The way from one of the model's points to another.
      direction_t toward (const displacement_t& from,
                          const displacement_t& to) {
        return unit_direction (normalized (displacement_value (to - from)));
      }

      // Thin 4-sided cord / riser prism between two world points.
      void emit_cord (render::DrawList& dl,
                      const position_t& a,
                      const position_t& b,
                      meters_t thick,
                      DisplayColor color) {
        const displacement_t axis = quantity_cast<isq::displacement> (b - a);
        if (axis.magnitude () < 1e-3f * u::m)
          return;
        const direction_t dir = direction_of (axis);
        const auto& dv = direction_value (dir);
        const direction_t ref = std::fabs (dv[0]) > 0.90f ? axis_z : axis_x;
        const direction_t u_dir =
          unit_direction (normalized (cross (dv, direction_value (ref))));
        const direction_t v_dir =
          unit_direction (cross (dv, direction_value (u_dir)));
        const std::array<direction_t, 4> faces { u_dir, v_dir, -u_dir, -v_dir };
        dl.color (color);
        dl.begin (render::Prim::Triangles);
        for (std::size_t f = 0; f < 4; ++f) {
          const direction_t next = faces[(f + 1) % 4];
          const direction_t n = unit_direction (
            normalized (direction_value (faces[f]) + direction_value (next)));
          const displacement_t o0 = along (faces[f], thick);
          const displacement_t o1 = along (next, thick);
          const position_t a0 = a + quantity_cast<isq::position_vector> (o0);
          const position_t b0 = b + quantity_cast<isq::position_vector> (o0);
          const position_t b1 = b + quantity_cast<isq::position_vector> (o1);
          const position_t a1 = a + quantity_cast<isq::position_vector> (o1);
          dl.normal (direction_value (n));
          dl.vertex (position_value (a0));
          dl.vertex (position_value (b0));
          dl.vertex (position_value (b1));
          dl.vertex (position_value (a0));
          dl.vertex (position_value (b1));
          dl.vertex (position_value (a1));
        }
        dl.end ();
      }

      // Iconic NASA International Orange & White striped ring-sail parachute
      // dome with 16 gores, open apex vent, taut Kevlar shroud lines, and main
      // riser anchored back to the Space Shuttle Orbiter.
      void emit_nasa_canopy (render::DrawList& dl,
                             const position_t& anchor,
                             const position_t& confluence,
                             const direction_t& axis,
                             meters_t shroud_length,
                             meters_t radius,
                             meters_t dome_depth,
                             proportion_t inflate,
                             seconds_t time,
                             bool pilot_chute) {
        if (inflate <= 0.02f * proportion[one])
          return;
        const auto& av = direction_value (axis);
        const direction_t ref = std::fabs (av[1]) > 0.90f ? axis_z : world_up;
        const direction_t u_dir =
          unit_direction (normalized (cross (av, direction_value (ref))));
        const direction_t v_dir =
          unit_direction (cross (av, direction_value (u_dir)));

        const proportion_t inf = std::clamp (inflate, p0, p1);
        const meters_t r_now =
          radius * (0.22f + 0.78f * inf.numerical_value_in (one));
        const meters_t depth_now =
          dome_depth * (0.35f + 0.65f * inf.numerical_value_in (one));
        const position_t skirt_center =
          confluence +
          quantity_cast<isq::position_vector> (along (axis, shroud_length));

        // Heavy braided main riser from orbiter hardpoint to confluence ring.
        const DisplayColor riser_col (0.20f, 0.22f, 0.25f);
        const DisplayColor cord_col (0.76f, 0.75f, 0.72f);
        emit_cord (dl,
                   anchor,
                   confluence,
                   pilot_chute ? 0.022f * u::m : 0.055f * u::m,
                   riser_col);

        constexpr int gores = 16;
        constexpr int rings = 5;
        const DisplayColor nasa_orange (0.93f, 0.31f, 0.07f);
        const DisplayColor nasa_white (0.96f, 0.96f, 0.94f);
        const DisplayColor vent_trim (0.84f, 0.24f, 0.06f);

        const auto dome_pt = [&] (int r_i, int g_i) -> position_t {
          const proportion_t t =
            (static_cast<float> (r_i) / rings) * proportion[one];
          // Hemispherical ring-sail profile with open apex vent (r = 0.16 R).
          const radians_t elev = (t.numerical_value_in (one) * 1.40f) * u::rad;
          const radians_t ang =
            tau * (static_cast<float> (g_i % gores) / gores);
          const scale_factor_t flutter =
            (1.0f + 0.028f * (1.0f - t.numerical_value_in (one)) *
                      std::sin (seconds_value (time) * 5.8f +
                                radians_value (ang) * 3.0f)) *
            scale_factor[one];
          const meters_t ring_r =
            r_now * libm::cos (elev) * flutter.numerical_value_in (one);
          const meters_t ring_h = depth_now * libm::sin (elev);
          return skirt_center + quantity_cast<isq::position_vector> (
                                  along (axis, ring_h) +
                                  along (u_dir, ring_r * libm::cos (ang)) +
                                  along (v_dir, ring_r * libm::sin (ang)));
        };

        // 16 taut suspension shroud lines from confluence to canopy skirt.
        for (int g = 0; g < gores; ++g) {
          const position_t rim = dome_pt (0, g);
          emit_cord (dl,
                     confluence,
                     rim,
                     pilot_chute ? 0.012f * u::m : 0.020f * u::m,
                     cord_col);
        }

        // Lit double-sided ring-sail canopy gores.
        dl.begin (render::Prim::Quads);
        for (int r_i = 0; r_i < rings; ++r_i) {
          for (int g = 0; g < gores; ++g) {
            const position_t p00 = dome_pt (r_i, g);
            const position_t p10 = dome_pt (r_i, g + 1);
            const position_t p11 = dome_pt (r_i + 1, g + 1);
            const position_t p01 = dome_pt (r_i + 1, g);
            const direction_t n = unit_direction (
              normalized (cross (position_value (p10) - position_value (p00),
                                 position_value (p01) - position_value (p00))));
            DisplayColor col = nasa_white;
            if (!pilot_chute) {
              // Authentic NASA Apollo / Shuttle ring-sail pattern: alternating
              // International Orange & white radial panels with a bold white
              // concentric sail band and orange skirt rim.
              if (r_i == 0)
                col = (g % 2 == 0) ? nasa_orange : nasa_white;
              else if (r_i == 2)
                col = nasa_white;
              else if (r_i == rings - 1)
                col = (g % 2 == 0) ? vent_trim : nasa_white;
              else
                col = ((g % 2 == 0) ^ (r_i == 3 && (g % 4 == 0))) ? nasa_orange
                                                                  : nasa_white;
            }
            dl.color (col);
            dl.normal (direction_value (n));
            dl.vertex (position_value (p00));
            dl.vertex (position_value (p10));
            dl.vertex (position_value (p11));
            dl.vertex (position_value (p01));
          }
        }
        dl.end ();
      }

      void draw_shuttle_parachutes (render::DrawList& dl,
                                    const Mat4& frame,
                                    const HelicopterPose& pose,
                                    const NasaShuttleEquip& equip,
                                    seconds_t time) {
        const proportion_t open = std::clamp (equip.chute_open, p0, p1);
        if (open <= 0.02f * proportion[one])
          return;
        const proportion_t trail = std::clamp (equip.chute_trail, p0, p1);
        const proportion_t overhead_w =
          open * (1.0f - trail.numerical_value_in (one));
        const proportion_t drag_w = open * trail.numerical_value_in (one);

        const auto world_at = [&] (const displacement_t& local) {
          return position (frame.transform_point (displacement_value (local)));
        };

        render::DrawState st;
        st.cull = false;
        dl.state (st);
        dl.lit (true);
        dl.fogged (true);
        dl.material (p0, 0.86f * proportion[one], p0, 0.25f * proportion[one]);

        const direction_t fwd = pose.forward;
        const direction_t up = world_up;
        const direction_t right = unit_direction (
          normalized (cross (direction_value (fwd), direction_value (up))));

        // 1) Airborne triple NASA recovery parachutes clustered overhead.
        if (overhead_w > 0.02f * proportion[one]) {
          const position_t dorsal =
            world_at (displacement (Vec3 (0.0f, 3.05f, -0.95f)));
          const radians_t sway =
            (0.055f * std::sin (seconds_value (time) * 1.45f)) * u::rad;
          const direction_t cluster_up = unit_direction (
            normalized (direction_value (up) - direction_value (fwd) * 0.14f +
                        direction_value (right) * radians_value (sway)));
          const position_t swivel =
            dorsal +
            quantity_cast<isq::position_vector> (along (
              cluster_up, 4.4f * u::m * overhead_w.numerical_value_in (one)));
          // 3 symmetric canopy domes arrayed 120 deg apart overhead.
          for (int k = 0; k < 3; ++k) {
            const radians_t phi =
              (0.52f + static_cast<float> (k) * (2.0f * PI / 3.0f)) * u::rad;
            const direction_t spread = unit_direction (
              normalized (direction_value (right) * libm::cos (phi) +
                          direction_value (fwd) * libm::sin (phi)));
            const direction_t dome_axis =
              unit_direction (normalized (direction_value (cluster_up) * 0.83f +
                                          direction_value (spread) * 0.56f));
            emit_nasa_canopy (dl,
                              dorsal,
                              swivel,
                              dome_axis,
                              10.2f * u::m *
                                overhead_w.numerical_value_in (one),
                              5.1f * u::m,
                              3.3f * u::m,
                              overhead_w,
                              time,
                              false);
          }
        }

        // 2) Authentic Space Shuttle 40-ft tail-cone ring-sail drag chute +
        // trailing white pilot chute streaming behind the vertical stabilizer.
        if (drag_w > 0.02f * proportion[one]) {
          const position_t tail_box =
            world_at (displacement (Vec3 (0.0f, 3.68f, -6.85f)));
          const radians_t bob =
            (0.06f * std::sin (seconds_value (time) * 3.1f)) * u::rad;
          const direction_t wake_axis = unit_direction (normalized (
            -direction_value (fwd) +
            direction_value (up) *
              (0.21f + 0.04f * std::cos (seconds_value (time) * 2.3f)) +
            direction_value (right) * radians_value (bob)));
          const position_t confluence =
            tail_box +
            quantity_cast<isq::position_vector> (
              along (wake_axis, 8.2f * u::m * drag_w.numerical_value_in (one)));
          emit_nasa_canopy (dl,
                            tail_box,
                            confluence,
                            wake_axis,
                            8.6f * u::m * drag_w.numerical_value_in (one),
                            4.5f * u::m,
                            2.9f * u::m,
                            drag_w,
                            time,
                            false);
          // Trailing small white pilot/drogue chute behind the main apex vent.
          const position_t apex =
            confluence +
            quantity_cast<isq::position_vector> (
              along (wake_axis,
                     (8.6f + 2.9f) * u::m * drag_w.numerical_value_in (one)));
          const position_t pilot_conf =
            apex + quantity_cast<isq::position_vector> (along (
                     wake_axis, 2.2f * u::m * drag_w.numerical_value_in (one)));
          emit_nasa_canopy (dl,
                            apex,
                            pilot_conf,
                            wake_axis,
                            2.4f * u::m * drag_w.numerical_value_in (one),
                            1.15f * u::m,
                            0.85f * u::m,
                            drag_w,
                            time,
                            true);
        }

        dl.state (render::DrawState ());
      }
    }
  }

  void render_nasa_shuttle (const FleetScene& scene,
                            const HelicopterPose& pose,
                            const Riders&,
                            const NasaShuttleEquip& equip,
                            std::uint64_t base) {
    using namespace nasa_parts;
    const NasaShuttleMeshes& meshes = shuttle_meshes (scene.r);
    render::Renderer& r = scene.r;
    const Mat4 frame = body_frame_for (pose);
    r.draw_mesh (*meshes.body, frame, base + 1);

    // The bay doors swing out and over about their sills.
    const proportion_t bay = std::clamp (equip.bay_doors, p0, p1);
    const radians_t door_open = (2.28f * bay.numerical_value_in (one)) * u::rad;
    r.draw_mesh (*meshes.door_l,
                 frame *
                   hinged (displacement (m::door_l_hinge), axis_z, -door_open),
                 base + 2);
    r.draw_mesh (*meshes.door_r,
                 frame *
                   hinged (displacement (m::door_r_hinge), axis_z, door_open),
                 base + 3);

    // The arm lifts from its shoulder once the doors are well open, and
    // bends at its elbow.
    const proportion_t arm_deploy = std::clamp (
      ((bay.numerical_value_in (one) - 0.25f) / 0.75f) * proportion[one],
      p0,
      p1);
    const Mat4 shoulder =
      frame *
      Mat4::translation (displacement_value (displacement (m::shoulder))) *
      Mat4::rotation ((0.18f * arm_deploy.numerical_value_in (one)) * u::rad,
                      direction_value (world_up)) *
      Mat4::rotation ((0.72f * arm_deploy.numerical_value_in (one)) * u::rad,
                      direction_value (axis_x));
    r.draw_mesh (*meshes.arm_upper, shoulder, base + 4);
    const Mat4 elbow =
      shoulder *
      Mat4::translation (displacement_value (displacement (m::elbow) -
                                             displacement (m::shoulder))) *
      Mat4::rotation ((-0.52f * arm_deploy.numerical_value_in (one)) * u::rad,
                      direction_value (axis_x)) *
      Mat4::rotation ((-0.45f * arm_deploy.numerical_value_in (one)) * u::rad,
                      direction_value (world_up));
    r.draw_mesh (*meshes.arm_lower, elbow, base + 5);

    // The rudder's halves turn together to steer and apart to brake.
    const proportion_t brake = std::clamp (equip.speedbrake, p0, p1);
    const radians_t split = (0.62f * brake.numerical_value_in (one)) * u::rad;
    const radians_t rudder_yaw =
      (-0.18f * equip.rcs_yaw.numerical_value_in (one)) * u::rad;
    const displacement_t rudder_hinge = displacement (m::rudder_hinge);
    const direction_t rudder_axis =
      toward (rudder_hinge, displacement (m::rudder_top));
    r.draw_mesh (*meshes.rudder_l,
                 frame * hinged (rudder_hinge, rudder_axis, rudder_yaw - split),
                 base + 6);
    r.draw_mesh (*meshes.rudder_r,
                 frame * hinged (rudder_hinge, rudder_axis, rudder_yaw + split),
                 base + 7);

    // Each elevon about its hinge line, run toward the model's left.
    r.draw_mesh (*meshes.elevon_l,
                 frame * hinged (displacement (m::elevon_l_hinge),
                                 toward (displacement (m::elevon_l_hinge),
                                         displacement (m::elevon_l_tip)),
                                 equip.elevon_pitch + equip.elevon_roll),
                 base + 8);
    r.draw_mesh (*meshes.elevon_r,
                 frame * hinged (displacement (m::elevon_r_hinge),
                                 toward (displacement (m::elevon_r_tip),
                                         displacement (m::elevon_r_hinge)),
                                 equip.elevon_pitch - equip.elevon_roll),
                 base + 9);

    // The gear doors open first; the legs swing down past them.
    const proportion_t gear = std::clamp (equip.gear_down, p0, p1);
    const radians_t doors_open =
      (1.5f * std::clamp (4.0f * gear.numerical_value_in (one), 0.0f, 1.0f)) *
      u::rad;
    r.draw_mesh (
      *meshes.nose_door_l,
      frame * hinged (displacement (m::nose_door_l_hinge), axis_z, doors_open),
      base + 13);
    r.draw_mesh (
      *meshes.nose_door_r,
      frame * hinged (displacement (m::nose_door_r_hinge), axis_z, -doors_open),
      base + 14);
    r.draw_mesh (
      *meshes.main_door_l,
      frame * hinged (displacement (m::main_door_l_hinge), axis_z, doors_open),
      base + 15);
    r.draw_mesh (
      *meshes.main_door_r,
      frame * hinged (displacement (m::main_door_r_hinge), axis_z, -doors_open),
      base + 16);
    if (gear > 0.04f * proportion[one]) {
      const radians_t stow =
        (1.48f * (p1 - gear).numerical_value_in (one)) * u::rad;
      r.draw_mesh (*meshes.nose_gear,
                   frame *
                     hinged (displacement (m::nose_trunnion), axis_x, stow),
                   base + 10);
      r.draw_mesh (*meshes.main_gear,
                   frame *
                     hinged (displacement (m::main_trunnion_l), axis_x, -stow),
                   base + 11);
      r.draw_mesh (*meshes.main_gear,
                   frame *
                     hinged (displacement (m::main_trunnion_r), axis_x, -stow),
                   base + 12);
    }

    draw_shuttle_parachutes (scene.dl, frame, pose, equip, scene.time);
  }

  void render_nasa_shuttle_glows (render::Renderer& renderer,
                                  const HelicopterPose& pose,
                                  const NasaShuttleEquip& equip,
                                  const position_t& camera,
                                  seconds_t time) {
    using namespace nasa_parts;
    const proportion_t th = std::clamp (equip.throttle, p0, p1);
    const proportion_t bay = std::clamp (equip.bay_doors, p0, p1);
    const proportion_t gear = std::clamp (equip.gear_down, p0, p1);
    const bool rcs_active =
      abs (equip.rcs_pitch) > 0.10f * control_signal[one] ||
      abs (equip.rcs_yaw) > 0.10f * control_signal[one];
    if (th < 0.03f * proportion[one] && !equip.lights_on && !rcs_active &&
        equip.plume.empty () && bay < 0.15f * proportion[one])
      return;

    const Mat4 frame = body_frame_for (pose);
    const auto world_at = [&] (const displacement_t& local) {
      return position (frame.transform_point (displacement_value (local)));
    };

    // Launchpad water-deluge steam & high-altitude contrails (standard alpha
    // blend so overlapping vapor billows stay soft without HDR bloom blowout).
    if (!equip.plume.empty ()) {
      render::DrawList steam_dl;
      render::DrawState smoke;
      smoke.blend = true;
      smoke.additive = false;
      smoke.depth_test = true;
      smoke.depth_write = false;
      smoke.cull = false;
      steam_dl.state (smoke);
      steam_dl.lit (false);
      steam_dl.fogged (true);
      steam_dl.set_texture (glow_disc (renderer));
      steam_dl.begin (render::Prim::Quads);
      for (const ShuttlePlumePuff& p : equip.plume) {
        const proportion_t life = std::clamp (
          proportion_t (p.age / std::max (0.01f * u::s, p.lifetime)), p0, p1);
        const meters_t rad = p.start_radius + (p.end_radius - p.start_radius) *
                                                life.numerical_value_in (one);
        const proportion_t alpha =
          ((p.steam ? 0.34f : 0.24f) * (p1 - life).numerical_value_in (one) *
           (0.30f +
            0.70f * std::min (1.0f, 5.0f * life.numerical_value_in (one)))) *
          proportion[one];
        const DisplayColor col = p.steam ? DisplayColor (0.94f, 0.93f, 0.90f)
                                         : DisplayColor (0.92f, 0.95f, 0.99f);
        // The chase camera flies through this trail. A flat disc filling the
        // view for one frame reads as a flash across the landscape.
        const meters_t distance =
          quantity_cast<isq::displacement> (camera - p.position).magnitude ();
        const auto visibility = band (4.0f * rad, 12.0f * rad, distance) *
                                band (0.0f * u::s, 0.18f * u::s, p.age);
        emit_halo (steam_dl,
                   camera,
                   p.position,
                   rad,
                   col,
                   alpha * visibility.numerical_value_in (one));
      }
      steam_dl.end ();
      if (!steam_dl.empty ())
        renderer.draw_list (steam_dl);
    }

    render::DrawList dl;
    render::DrawState glow;
    glow.blend = true;
    glow.additive = true;
    glow.depth_test = true;
    glow.depth_write = false;
    glow.cull = false;
    dl.state (glow);
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    // A nozzle's exit and the way its exhaust leaves, from the throat.
    struct Nozzle {
      displacement_t exit;
      direction_t dir;
    };
    const auto nozzle = [] (const displacement_t& throat,
                            const displacement_t& exit) {
      return Nozzle { exit, toward (throat, exit) };
    };

    if (th >= 0.03f * proportion[one]) {
      const proportion_t burn_boost =
        (equip.main_burn ? 1.0f : 0.0f) * proportion[one];
      const scale_factor_t flicker =
        (0.92f + 0.08f * std::sin (seconds_value (time) * 47.0f) *
                   std::cos (seconds_value (time) * 29.0f)) *
        scale_factor[one];
      const std::array<Nozzle, 3> bells {
        nozzle (displacement (m::ssme_top), displacement (m::ssme_top_exit)),
        nozzle (displacement (m::ssme_l), displacement (m::ssme_l_exit)),
        nozzle (displacement (m::ssme_r), displacement (m::ssme_r_exit)),
      };
      const int diamonds = equip.main_burn ? 5 : 3;
      const meters_t plume_len = (2.8f + 4.8f * th.numerical_value_in (one) +
                                  3.2f * burn_boost.numerical_value_in (one)) *
                                 flicker.numerical_value_in (one) * u::m;
      for (int b = 0; b < 3; ++b) {
        const Nozzle& bp = bells[static_cast<std::size_t> (b)];
        emit_halo (dl,
                   camera,
                   world_at (bp.exit),
                   (0.68f + 0.52f * th.numerical_value_in (one) +
                    0.35f * burn_boost.numerical_value_in (one)) *
                     u::m,
                   DisplayColor (0.64f, 0.80f, 1.00f),
                   (0.50f + 0.42f * th.numerical_value_in (one)) *
                     proportion[one]);
        for (int k = 0; k < diamonds; ++k) {
          const proportion_t frac =
            ((static_cast<float> (k) + 0.45f) / static_cast<float> (diamonds)) *
            proportion[one];
          const scale_factor_t pulse =
            (0.90f + 0.10f * std::sin (seconds_value (time) * 62.0f -
                                       static_cast<float> (k) * 1.9f +
                                       static_cast<float> (b) * 1.2f)) *
            scale_factor[one];
          const position_t pt = world_at (
            bp.exit +
            along (bp.dir, plume_len * frac.numerical_value_in (one)));
          emit_halo (dl,
                     camera,
                     pt,
                     (0.92f + 0.85f * frac.numerical_value_in (one)) *
                       (0.55f + 0.55f * th.numerical_value_in (one)) *
                       pulse.numerical_value_in (one) * u::m,
                     DisplayColor (0.46f, 0.66f, 1.00f),
                     (0.36f * th.numerical_value_in (one) *
                      (1.0f - 0.58f * frac.numerical_value_in (one))) *
                       proportion[one]);
          emit_halo (dl,
                     camera,
                     pt,
                     (0.46f - 0.16f * frac.numerical_value_in (one)) *
                       (0.65f + 0.55f * th.numerical_value_in (one) +
                        0.35f * burn_boost.numerical_value_in (one)) *
                       pulse.numerical_value_in (one) * u::m,
                     equip.main_burn ? DisplayColor (1.00f, 0.90f, 0.72f)
                                     : DisplayColor (0.86f, 0.92f, 1.00f),
                     (0.68f * th.numerical_value_in (one) *
                      (1.0f - 0.48f * frac.numerical_value_in (one))) *
                       proportion[one]);
        }
      }

      if (th > 0.35f * proportion[one] || equip.main_burn) {
        const proportion_t oms_p =
          equip.main_burn
            ? p1
            : std::clamp (((th.numerical_value_in (one) - 0.35f) / 0.65f) *
                            proportion[one],
                          p0,
                          p1);
        for (const Nozzle& oms :
             { nozzle (displacement (m::oms_l), displacement (m::oms_l_exit)),
               nozzle (displacement (m::oms_r),
                       displacement (m::oms_r_exit)) }) {
          for (int k = 0; k < 3; ++k) {
            const meters_t d = (0.15f + 0.85f * static_cast<float> (k)) * u::m;
            emit_halo (dl,
                       camera,
                       world_at (oms.exit + along (oms.dir, d)),
                       (0.42f + 0.22f * static_cast<float> (k)) *
                         oms_p.numerical_value_in (one) * u::m,
                       k == 0 ? DisplayColor (1.00f, 0.78f, 0.58f)
                              : DisplayColor (0.88f, 0.52f, 0.88f),
                       (0.48f * oms_p.numerical_value_in (one) *
                        (1.0f - 0.28f * static_cast<float> (k))) *
                         proportion[one]);
          }
        }
      }
    }

    const auto emit_rcs_jet = [&] (const displacement_t& port,
                                   const direction_t& jet_dir,
                                   proportion_t strength) {
      const proportion_t s = std::clamp (strength, p0, p1);
      if (s < 0.12f * proportion[one])
        return;
      for (int k = 0; k < 3; ++k) {
        const meters_t d = (0.22f + 0.55f * static_cast<float> (k)) * u::m;
        emit_halo (dl,
                   camera,
                   world_at (port + along (jet_dir, d)),
                   (0.24f + 0.22f * static_cast<float> (k)) *
                     s.numerical_value_in (one) * u::m,
                   DisplayColor (0.86f, 0.94f, 1.00f),
                   (0.38f * s.numerical_value_in (one) *
                    (1.0f - 0.28f * static_cast<float> (k))) *
                     proportion[one]);
      }
    };
    const proportion_t yaw_mag =
      abs (equip.rcs_yaw).numerical_value_in (one) * proportion[one];
    if (equip.rcs_yaw > 0.12f * control_signal[one]) {
      emit_rcs_jet (displacement (m::rcs_nose_l), axis_x, yaw_mag);
      emit_rcs_jet (displacement (m::rcs_aft_r), -axis_x, yaw_mag);
    } else if (equip.rcs_yaw < -0.12f * control_signal[one]) {
      emit_rcs_jet (displacement (m::rcs_nose_r), -axis_x, yaw_mag);
      emit_rcs_jet (displacement (m::rcs_aft_l), axis_x, yaw_mag);
    }
    if (equip.rcs_pitch < -0.12f * control_signal[one]) {
      const proportion_t pmag =
        abs (equip.rcs_pitch).numerical_value_in (one) * proportion[one];
      emit_rcs_jet (displacement (m::rcs_up_l), world_up, pmag);
      emit_rcs_jet (displacement (m::rcs_up_r), world_up, pmag);
    }

    if (equip.lights_on) {
      const proportion_t strobe =
        std::pow (0.5f + 0.5f * std::sin (seconds_value (time) * 6.8f), 6.0f) *
        proportion[one];
      emit_halo (dl,
                 camera,
                 world_at (displacement (m::light_port)),
                 (0.44f + 0.34f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.16f, 0.12f),
                 (0.40f + 0.45f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 world_at (displacement (m::light_starboard)),
                 (0.44f + 0.34f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (0.16f, 1.0f, 0.40f),
                 (0.40f + 0.45f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 world_at (displacement (m::strobe)),
                 (0.42f + 0.52f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.96f, 0.90f),
                 (0.28f + 0.62f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      if (gear > 0.65f * proportion[one]) {
        emit_halo (dl,
                   camera,
                   world_at (displacement (m::landing_light)),
                   0.95f * u::m,
                   DisplayColor (1.0f, 0.94f, 0.78f),
                   (0.58f * gear.numerical_value_in (one)) * proportion[one]);
      }
    }
    if (bay > 0.25f * proportion[one]) {
      const proportion_t glow_b = std::clamp (
        ((bay.numerical_value_in (one) - 0.25f) / 0.75f) * proportion[one],
        p0,
        p1);
      for (const displacement_t& light :
           { displacement (m::bay_light_f), displacement (m::bay_light_a) })
        emit_halo (dl,
                   camera,
                   world_at (light),
                   1.55f * u::m,
                   DisplayColor (1.0f, 0.92f, 0.76f),
                   (0.26f * glow_b.numerical_value_in (one)) * proportion[one]);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }
}
