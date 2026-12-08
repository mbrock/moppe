// The Lego X-Wing, the bush plane, and the UFO, drawn from their Blender
// models (tools/figure/{x_wing,plane,ufo}.py), and their lights.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/plane_model.hh>
#include <moppe/game/ufo_model.hh>
#include <moppe/game/x_wing_model.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace aircraft_parts {
      using namespace mesh_primitives;
      // The X-Wing: its body and four S-foils, each turned about the
      // fore-and-aft axis through its hinge to open into attack position.
      struct XWingFoil {
        const model_mesh::Mesh* mesh;
        displacement_t hinge;
        displacement_t muzzle;
        displacement_t nozzle;
        // Which way the foil turns as it opens: the upper foils rise, the
        // lower ones fall.
        scale_factor_t opens;
      };

      // Built on first use: the model's points are inline variables, which
      // a table at namespace scope may be initialized before.
      const std::array<XWingFoil, 4>& x_wing_foils () {
        static const std::array<XWingFoil, 4> foils {
          { { &x_wing_model::foil_upper_left,
              displacement (x_wing_model::hinge_upper_left),
              displacement (x_wing_model::muzzle_upper_left),
              displacement (x_wing_model::nozzle_upper_left),
              1.0f * scale_factor[one] },
            { &x_wing_model::foil_lower_left,
              displacement (x_wing_model::hinge_lower_left),
              displacement (x_wing_model::muzzle_lower_left),
              displacement (x_wing_model::nozzle_lower_left),
              -1.0f * scale_factor[one] },
            { &x_wing_model::foil_upper_right,
              displacement (x_wing_model::hinge_upper_right),
              displacement (x_wing_model::muzzle_upper_right),
              displacement (x_wing_model::nozzle_upper_right),
              -1.0f * scale_factor[one] },
            { &x_wing_model::foil_lower_right,
              displacement (x_wing_model::hinge_lower_right),
              displacement (x_wing_model::muzzle_lower_right),
              displacement (x_wing_model::nozzle_lower_right),
              1.0f * scale_factor[one] } }
        };
        return foils;
      }

      // A foil's frame in model space, `open` of the way to attack
      // position.
      Mat4 x_wing_foil_frame (const XWingFoil& foil, proportion_t open) {
        const radians_t spread =
          (0.32f * std::clamp (open, p0, p1).numerical_value_in (one)) * u::rad;
        return Mat4::translation (displacement_value (foil.hinge)) *
               Mat4::rotation (foil.opens.numerical_value_in (one) * spread,
                               Vec3 (0.0f, 0.0f, 1.0f));
      }

      // A point given in model space with the foils closed, where it is
      // with them `open`.
      displacement_t x_wing_foil_point (const XWingFoil& foil,
                                        proportion_t open,
                                        const displacement_t& closed) {
        return displacement (
          x_wing_foil_frame (foil, open)
            .transform_point (displacement_value (closed - foil.hinge)));
      }

      struct XWingMeshes {
        render::MeshPtr body;
        std::array<render::MeshPtr, 4> foils;
      };

      const XWingMeshes& x_wing_meshes (render::Renderer& r) {
        return model_mesh::styled_cache<XWingMeshes> (
          r,
          model_mesh::active_vehicle_style (),
          [&r] (const VehiclePaint* style) {
            XWingMeshes m;
            m.body = model_mesh::bake_body (r, x_wing_model::body, style);
            for (std::size_t i = 0; i < x_wing_foils ().size (); ++i)
              m.foils[i] = model_mesh::bake (r, *x_wing_foils ()[i].mesh);
            return m;
          });
      }

      // The plane: its airframe, and the propeller turning about its hub.
      struct PlaneMeshes {
        render::MeshPtr body;
        render::MeshPtr propeller;
      };

      const PlaneMeshes& plane_meshes (render::Renderer& r) {
        return model_mesh::styled_cache<PlaneMeshes> (
          r,
          model_mesh::active_vehicle_style (),
          [&r] (const VehiclePaint* style) {
            PlaneMeshes m;
            m.body = model_mesh::bake_body (r, plane_model::body, style);
            m.propeller = model_mesh::bake (r, plane_model::propeller);
            return m;
          });
      }

      // The UFO: its hull, and the ring of lamps turning round its rim.
      struct UfoMeshes {
        render::MeshPtr hull;
        render::MeshPtr rim;
      };

      const UfoMeshes& ufo_meshes (render::Renderer& r) {
        return model_mesh::styled_cache<UfoMeshes> (
          r,
          model_mesh::active_vehicle_style (),
          [&r] (const VehiclePaint* style) {
            UfoMeshes m;
            m.hull = model_mesh::bake_body (r, ufo_model::body, style);
            m.rim = model_mesh::bake (r, ufo_model::rim);
            return m;
          });
      }

      // The ring of lamps `angle` round from where the model has it.
      Mat4 ufo_rim_frame (radians_t angle) {
        return Mat4::rotation (angle, Vec3 (0.0f, 1.0f, 0.0f));
      }
    }
  }

  std::array<displacement_t, 4> x_wing_muzzles (proportion_t wings_open) {
    using namespace aircraft_parts;
    std::array<displacement_t, 4> out;
    for (std::size_t i = 0; i < x_wing_foils ().size (); ++i)
      out[i] = x_wing_foil_point (
        x_wing_foils ()[i], wings_open, x_wing_foils ()[i].muzzle);
    return out;
  }

  void render_x_wing (const FleetScene& scene,
                      const HelicopterPose& pose,
                      const Riders&,
                      const XWingEquip& equip,
                      std::uint64_t base) {
    using namespace aircraft_parts;
    const XWingMeshes& meshes = x_wing_meshes (scene.r);
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    for (std::size_t i = 0; i < x_wing_foils ().size (); ++i)
      scene.r.draw_mesh (
        *meshes.foils[i],
        frame * x_wing_foil_frame (x_wing_foils ()[i], equip.wings_open),
        base + 2 + i);
  }

  void render_x_wing_glows (render::Renderer& renderer,
                            const HelicopterPose& pose,
                            const XWingEquip& equip,
                            const position_t& camera,
                            seconds_t time) {
    using namespace aircraft_parts;
    const proportion_t power =
      std::clamp (equip.wings_open, 0.15f * proportion[one], p1);
    if (power < 0.05f * proportion[one] && equip.bolts.empty ())
      return;

    const Mat4 frame = body_frame_for (pose);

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

    if (power >= 0.05f * proportion[one]) {
      const scale_factor_t flicker =
        (0.88f + 0.12f * std::sin (seconds_value (time) * 28.0f)) *
        scale_factor[one];
      for (const XWingFoil& foil : x_wing_foils ()) {
        const displacement_t tail_closed =
          foil.nozzle -
          along (axis_z, (0.5f + 0.6f * power.numerical_value_in (one)) * u::m);
        const position_t nozzle =
          position (frame.transform_point (displacement_value (
            x_wing_foil_point (foil, equip.wings_open, foil.nozzle))));
        const position_t tail =
          position (frame.transform_point (displacement_value (
            x_wing_foil_point (foil, equip.wings_open, tail_closed))));
        emit_halo (dl,
                   camera,
                   nozzle,
                   (0.42f + 0.36f * power.numerical_value_in (one)) *
                     flicker.numerical_value_in (one) * u::m,
                   DisplayColor (1.0f, 0.34f, 0.48f),
                   (0.45f + 0.48f * power.numerical_value_in (one)) *
                     proportion[one]);
        emit_halo (dl,
                   camera,
                   tail,
                   (0.28f + 0.25f * power.numerical_value_in (one)) *
                     flicker.numerical_value_in (one) * u::m,
                   DisplayColor (1.0f, 0.65f, 0.24f),
                   (0.32f + 0.42f * power.numerical_value_in (one)) *
                     proportion[one]);
      }
    }

    // Red laser bolts from the wingtip cannons.
    for (const LaserBolt& b : equip.bolts) {
      const direction_t dir =
        b.velocity.magnitude () > 1e-3f * (u::m / u::s)
          ? unit_direction (normalized (velocity_value (b.velocity)))
          : axis_z;
      for (int k = 0; k < 4; ++k) {
        const position_t pt =
          b.position - quantity_cast<isq::position_vector> (
                         along (dir, static_cast<float> (k) * 0.48f * u::m));
        emit_halo (dl,
                   camera,
                   pt,
                   (0.34f - 0.04f * static_cast<float> (k)) * u::m,
                   DisplayColor (1.0f, 0.14f, 0.10f),
                   0.92f * proportion[one]);
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_plane (const FleetScene& scene,
                     const HelicopterPose& pose,
                     const Riders&,
                     const PlaneEquip& equip,
                     std::uint64_t base) {
    using namespace aircraft_parts;
    const PlaneMeshes& meshes = plane_meshes (scene.r);
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    scene.r.draw_mesh (
      *meshes.propeller,
      frame * Mat4::translation (plane_model::prop_hub) *
        Mat4::rotation (equip.prop_angle, Vec3 (0.0f, 0.0f, 1.0f)),
      base + 2);
  }

  void render_plane_glows (render::Renderer& renderer,
                           const HelicopterPose& pose,
                           const PlaneEquip& equip,
                           const position_t& camera,
                           seconds_t time) {
    using namespace aircraft_parts;
    if (!equip.lights_on && equip.smoke.empty () &&
        equip.prop_blur < 0.05f * proportion[one])
      return;

    const Mat4 frame = body_frame_for (pose);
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

    if (equip.lights_on) {
      const proportion_t strobe =
        std::pow (0.5f + 0.5f * std::sin (seconds_value (time) * 8.0f), 4.0f) *
        proportion[one];
      // Port (+X) red & starboard (-X) green wingtip aviation lights + warm
      // nose landing lamp + tailfin anti-collision beacon!
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (plane_model::nav_left)),
                 (0.45f + 0.35f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.16f, 0.12f),
                 (0.42f + 0.48f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (plane_model::nav_right)),
                 (0.45f + 0.35f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (0.18f, 1.0f, 0.42f),
                 (0.42f + 0.48f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (plane_model::landing_lamp)),
                 0.72f * u::m,
                 DisplayColor (1.0f, 0.94f, 0.76f),
                 0.62f * proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (plane_model::beacon)),
                 (0.38f + 0.36f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.24f, 0.14f),
                 (0.30f + 0.55f * strobe.numerical_value_in (one)) *
                   proportion[one]);
    }

    // Soft spinning propeller disc sheen when the engine is revved up.
    if (equip.prop_blur >= 0.05f * proportion[one]) {
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (plane_model::prop_hub +
                                                  Vec3 (0.0f, 0.0f, 0.07f))),
                 1.12f * u::m,
                 DisplayColor (0.88f, 0.88f, 0.85f),
                 (0.18f * equip.prop_blur.numerical_value_in (one)) *
                   proportion[one]);
    }

    // Billowing bright white skywriting smoke puffs trailing behind the plane!
    for (const PlaneSmokePuff& p : equip.smoke) {
      const proportion_t life =
        std::clamp (proportion_t (p.age / p.lifetime), p0, p1);
      const meters_t rad =
        (0.55f + 1.65f * life.numerical_value_in (one)) * u::m;
      const proportion_t alpha =
        (0.52f * (1.0f - life.numerical_value_in (one))) * proportion[one];
      emit_halo (
        dl, camera, p.position, rad, DisplayColor (0.96f, 0.97f, 1.0f), alpha);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_ufo (const FleetScene& scene,
                   const HelicopterPose& pose,
                   const Riders&,
                   const UfoEquip& equip,
                   std::uint64_t base) {
    using namespace aircraft_parts;
    const UfoMeshes& meshes = ufo_meshes (scene.r);
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.hull, frame, base + 1);
    scene.r.draw_mesh (
      *meshes.rim, frame * ufo_rim_frame (equip.rim_angle), base + 2);
  }

  void render_ufo_glows (render::Renderer& renderer,
                         const HelicopterPose& pose,
                         const UfoEquip& equip,
                         const position_t& camera,
                         seconds_t time) {
    using namespace aircraft_parts;
    if (!equip.lights_on && equip.beam_power < 0.04f * proportion[one])
      return;
    const Mat4 frame = body_frame_for (pose);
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

    static const std::array<DisplayColor, 3> neon {
      DisplayColor (0.14f, 0.96f, 1.0f),
      DisplayColor (1.0f, 0.22f, 0.90f),
      DisplayColor (0.45f, 1.0f, 0.22f),
    };

    if (equip.lights_on) {
      // Rotating colorful neon saucer rim lights + emerald cockpit glow!
      for (int i = 0; i < 12; ++i) {
        const radians_t a =
          equip.rim_angle + tau * (static_cast<float> (i) / 12.0f);
        const proportion_t pulse =
          (0.65f + 0.35f * std::sin (seconds_value (time) * 9.0f +
                                     static_cast<float> (i) * 1.1f)) *
          proportion[one];
        emit_halo (dl,
                   camera,
                   position ((frame * ufo_rim_frame (a))
                               .transform_point (ufo_model::rim_lamp +
                                                 Vec3 (0.08f, 0.0f, 0.0f))),
                   0.48f * u::m,
                   neon[static_cast<std::size_t> (i) % neon.size ()],
                   (0.68f * pulse.numerical_value_in (one)) * proportion[one]);
      }
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (ufo_model::dome)),
                 1.45f * u::m,
                 DisplayColor (0.20f, 1.0f, 0.65f),
                 0.28f * proportion[one]);
    }

    // Shimmering translucent cyan-emerald TRACTOR BEAM extending straight down!
    if (equip.beam_power >= 0.04f * proportion[one]) {
      const proportion_t bp = equip.beam_power;
      for (int k = 0; k < 10; ++k) {
        const proportion_t frac =
          (static_cast<float> (k) / 9.0f) * proportion[one];
        const meters_t drop =
          0.35f * u::m + 12.5f * u::m * frac.numerical_value_in (one);
        const position_t pt = position (position_value (pose.position) -
                                        Vec3 (0.0f, meters_value (drop), 0.0f));
        const meters_t rad =
          (1.15f + 2.45f * frac.numerical_value_in (one)) * u::m;
        const proportion_t alpha =
          (0.46f * bp.numerical_value_in (one) *
           (1.0f - 0.55f * frac.numerical_value_in (one))) *
          proportion[one];
        emit_halo (
          dl, camera, pt, rad, DisplayColor (0.18f, 1.0f, 0.78f), alpha);
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }
}
