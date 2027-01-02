#include <moppe/game/blob_shadow.hh>
#include <moppe/game/snow.hh>
#include <moppe/game/sprites.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>

#include <algorithm>

namespace moppe {
  namespace game {
    void BlobShadow::load (render::Renderer& r) {
      m_tex = soft_disc_texture (r);
    }

    void BlobShadow::draw (render::DrawList& dl,
                           const map::SurfaceGeometry& surface,
                           const position_t& pos,
                           meters_t radius) {
      disc (dl,
            surface,
            pos,
            radius,
            30.f * u::m,
            .14f * u::m,
            .45f * proportion[one]);
    }

    void BlobShadow::under_tyre (render::DrawList& dl,
                                 const map::SurfaceGeometry& surface,
                                 const position_t& hub,
                                 meters_t radius,
                                 proportion_t weight) {
      // The wheel bodies are spheres. Their lowest point is vertically
      // below the hub even as the rider leans or a spring extends.
      const auto rubber = at_height (plan (hub), y_of (hub) - radius);
      disc (dl,
            surface,
            rubber,
            radius * 1.21f,
            radius * .62f,
            .017f * u::m,
            .82f * weight,
            true);
    }

    void BlobShadow::under_walker (render::DrawList& dl,
                                   const map::SurfaceGeometry& surface,
                                   const AvatarSkeleton& pose,
                                   position_t origin,
                                   proportion_t snow,
                                   scale_factor_t size) {
      const auto scale = size.numerical_value_in (one);
      disc (dl,
            surface,
            origin + pose.pelvis.delta_from_zero () * scale,
            .81f * u::m * scale,
            4.f * u::m * scale,
            .05f * u::m * std::min (scale, 1.f),
            .48f * proportion[one],
            true,
            snow);
      if (pose.loose_pack && figure::ScopedAvatar::has_backpack ()) {
        const auto base = pose.loose_pack->centre -
                          quantity_cast<isq::position_vector> (
                            along (pose.loose_pack->up, .283f * u::m));
        disc (dl,
              surface,
              base,
              .404f * u::m,
              .43f * u::m,
              .02f * u::m,
              .71f * proportion[one],
              true);
      }
      for (int i = 0; i < 2; ++i) {
        // Fade separately as the boot rocks over the heel, lifts,
        // and finally leaves the ground at the toe.
        const auto heel = origin + pose.heel[i].delta_from_zero () * scale;
        const auto axis = (pose.toe[i] - pose.heel[i]) * scale;
        if (pose.skis) {
          const auto along_ski =
            unit_direction (normalized (displacement_value (axis)));
          const auto centre =
            heel + quantity_cast<isq::position_vector> (axis * .63f);
          disc (dl,
                surface,
                centre,
                .117f * u::m * scale,
                .27f * u::m * scale,
                .014f * u::m * std::min (scale, 1.f),
                .78f * proportion[one],
                true,
                snow,
                &along_ski);
          continue;
        }
        for (const auto t : { .14f, .8f })
          disc (dl,
                surface,
                heel + quantity_cast<isq::position_vector> (axis * t),
                .182f * u::m * scale,
                .19f * u::m * scale,
                .018f * u::m * std::min (scale, 1.f),
                .64f * proportion[one],
                true,
                snow);
      }
    }

    void BlobShadow::disc (render::DrawList& dl,
                           const map::SurfaceGeometry& surface,
                           const position_t& pos,
                           meters_t radius,
                           meters_t reach,
                           meters_t lift,
                           proportion_t shade,
                           bool on_mesh,
                           proportion_t snow,
                           const direction_t* ski) {
      // Use the surface the boots actually stand on. A refined tile,
      // embankment or floor can sit well above the base height field.
      const auto mesh =
        on_mesh ? mov::mesh_contact (surface, plan (pos), powder_layer (snow))
                : mov::GroundContact {};
      const meters_t gy =
        on_mesh ? mesh.height : mov::ground_under (surface, pos);
      const meters_t h = position_value (pos)[1] * u::m - gy;
      if (h > reach || h < -2.0f * u::m)
        return; // too high to matter (or underground somehow)

      const proportion_t fade =
        (1.0f - (std::max (0.0f * u::m, h) / reach).numerical_value_in (one)) *
        proportion[one];
      const meters_t r =
        radius * (1.0f + 0.5f * (1.0f - fade.numerical_value_in (one)));

      // Tangent frame from the interpolated ground normal, so the
      // disc lies flat on slopes
      const auto& p = position_value (pos);
      const direction_t n =
        on_mesh ? mesh.normal
                : unit_direction (mov::ground_normal (surface, p[0], p[2]));
      const direction_t t1 = [&] {
        const Vec3 across = cross (
          direction_value (n), ski ? direction_value (*ski) : Vec3 (1, 0, 0));
        return unit_direction (normalized (
          length2 (across) < 0.01f ? cross (direction_value (n), Vec3 (0, 0, 1))
                                   : across));
      }();
      const direction_t t2 =
        unit_direction (cross (direction_value (n), direction_value (t1)));

      const meters_t extent = ski ? .98f * u::m : r;
      const position_t c =
        at_height (plan (pos), gy) +
        quantity_cast<isq::position_vector> (along (n, lift));
      const auto offset = [] (const direction_t& way, meters_t distance) {
        return quantity_cast<isq::position_vector> (along (way, distance));
      };

      const render::DrawList::Object disc (dl);
      render::DrawState soft;
      soft.blend = true;
      soft.depth_write = false;
      soft.cull = false;
      dl.state (soft);
      dl.lit (false);
      dl.set_texture (m_tex);

      dl.color (DisplayColor (0.0f, 0.0f, 0.0f),
                shade * fade.numerical_value_in (one));
      dl.begin (render::Prim::Quads);
      dl.uv (0, 0);
      dl.vertex (c - offset (t1, r) - offset (t2, extent));
      dl.uv (1, 0);
      dl.vertex (c + offset (t1, r) - offset (t2, extent));
      dl.uv (1, 1);
      dl.vertex (c + offset (t1, r) + offset (t2, extent));
      dl.uv (0, 1);
      dl.vertex (c - offset (t1, r) + offset (t2, extent));
      dl.end ();
    }
  }
}
