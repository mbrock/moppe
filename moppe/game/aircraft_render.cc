#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/plane_model.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace aircraft_parts {
      using namespace mesh_primitives;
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
    }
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
}
