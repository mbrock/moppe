#include <moppe/game/rescue_equipment_render.hh>

#include <moppe/game/heli_bucket.hh>
#include <moppe/render/draw.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>

namespace moppe::game {
  namespace {
    namespace bucket_mesh {
      using spatial::moved;

      void draw_cable (render::DrawList& dl,
                       const position_t& from,
                       const position_t& to,
                       meters_t radius,
                       meters_t sag) {
        constexpr int pieces = 8;
        const displacement_t span_vec =
          quantity_cast<isq::displacement> (to - from);
        const meters_t span = span_vec.magnitude ();
        if (span < 0.005f * u::m)
          return;
        const direction_t axis = direction_of (span_vec);
        const auto [side_a, side_b] = spatial::cross_section (axis);
        const direction_t faces[4] = { side_a, side_b, -side_a, -side_b };
        const auto point_at = [&] (int idx) {
          const proportion_t t =
            (static_cast<float> (idx) / static_cast<float> (pieces)) *
            proportion[one];
          const meters_t drop = sag * (4.0f * t.numerical_value_in (one) *
                                       (1.0f - t.numerical_value_in (one)));
          return moved (
            from,
            span_vec * t.numerical_value_in (one) -
              displacement (Vec3 (0.0f, meters_value (drop), 0.0f)));
        };
        for (int p = 0; p < pieces; ++p) {
          const position_t a = point_at (p);
          const position_t b = point_at (p + 1);
          for (int f = 0; f < 4; ++f) {
            const displacement_t o0 = along (faces[f], radius);
            const displacement_t o1 = along (faces[(f + 1) % 4], radius);
            const direction_t n = unit_direction (
              normalized (direction_value (faces[f]) +
                          direction_value (faces[(f + 1) % 4])));
            dl.normal (n);
            dl.vertex (moved (a, o0));
            dl.vertex (moved (b, o0));
            dl.vertex (moved (b, o1));
            dl.vertex (moved (a, o0));
            dl.vertex (moved (b, o1));
            dl.vertex (moved (a, o1));
          }
        }
      }

      void draw_frustum (render::DrawList& dl,
                         const position_t& base,
                         const direction_t& up,
                         meters_t r_bot,
                         meters_t r_top,
                         meters_t height,
                         int sides,
                         DisplayColor col_a,
                         DisplayColor col_b) {
        const auto [side_a, side_b] = spatial::cross_section (up);
        const position_t top = moved (base, along (up, height));
        const meters_t dr = r_bot - r_top;
        const meters_t slope_len = libm::hypot (height, dr);
        const proportion_t nr =
          (slope_len > 1e-4f * u::m
             ? (height / slope_len).numerical_value_in (one)
             : 1.0f) *
          proportion[one];
        const proportion_t ny =
          (slope_len > 1e-4f * u::m ? (dr / slope_len).numerical_value_in (one)
                                    : 0.0f) *
          proportion[one];
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (static_cast<float> (i) / static_cast<float> (sides) * PI2) *
            u::rad;
          const radians_t a1 =
            (static_cast<float> (i + 1) / static_cast<float> (sides) * PI2) *
            u::rad;
          const direction_t d0 =
            unit_direction (direction_value (side_a) * libm::cos (a0) +
                            direction_value (side_b) * libm::sin (a0));
          const direction_t d1 =
            unit_direction (direction_value (side_a) * libm::cos (a1) +
                            direction_value (side_b) * libm::sin (a1));
          const direction_t dm = unit_direction (
            normalized (direction_value (d0) + direction_value (d1)));
          const direction_t n = unit_direction (
            normalized (direction_value (dm) * nr.numerical_value_in (one) +
                        direction_value (up) * ny.numerical_value_in (one)));
          const position_t b0 = moved (base, along (d0, r_bot));
          const position_t b1 = moved (base, along (d1, r_bot));
          const position_t t0 = moved (top, along (d0, r_top));
          const position_t t1 = moved (top, along (d1, r_top));
          dl.color ((i & 1) == 0 ? col_a : col_b);
          dl.normal (n);
          dl.vertex (b0);
          dl.vertex (b1);
          dl.vertex (t1);
          dl.vertex (b0);
          dl.vertex (t1);
          dl.vertex (t0);
        }
      }

      void draw_disc (render::DrawList& dl,
                      const position_t& center,
                      const direction_t& up,
                      meters_t radius,
                      int sides,
                      DisplayColor color) {
        const auto [side_a, side_b] = spatial::cross_section (up);
        dl.color (color);
        dl.normal (up);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (static_cast<float> (i) / static_cast<float> (sides) * PI2) *
            u::rad;
          const radians_t a1 =
            (static_cast<float> (i + 1) / static_cast<float> (sides) * PI2) *
            u::rad;
          const direction_t d0 =
            unit_direction (direction_value (side_a) * libm::cos (a0) +
                            direction_value (side_b) * libm::sin (a0));
          const direction_t d1 =
            unit_direction (direction_value (side_a) * libm::cos (a1) +
                            direction_value (side_b) * libm::sin (a1));
          dl.vertex (center);
          dl.vertex (moved (center, along (d0, radius)));
          dl.vertex (moved (center, along (d1, radius)));
        }
      }
    }
  }

  void draw_heli_bucket (render::DrawList& dl, const BucketPose& bucket) {
    using namespace bucket_mesh;
    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);

    // 1. Main steel cargo cable from belly hook down to control head ring.
    const meters_t span =
      quantity_cast<isq::displacement> (bucket.hook - bucket.ring).magnitude ();
    const meters_t slack = std::max (0.0f * u::m, bucket.line - span);
    dl.color (DisplayColor (0.20f, 0.21f, 0.23f));
    draw_cable (dl,
                bucket.hook,
                bucket.ring,
                0.026f * u::m,
                std::min (0.45f * slack, 1.6f * u::m));

    // Heavy anodized steel swivel / control head at top of bridle.
    const position_t head_bot =
      moved (bucket.ring, along (bucket.up, -0.14f * u::m));
    draw_frustum (dl,
                  head_bot,
                  bucket.up,
                  0.14f * u::m,
                  0.10f * u::m,
                  0.26f * u::m,
                  8,
                  DisplayColor (0.28f, 0.30f, 0.33f),
                  DisplayColor (0.22f, 0.24f, 0.27f));

    // Bucket geometry swells subtly when brimming with water.
    const meters_t r_top = HeliBucket::top_radius *
                           (.88f + .16f * bucket.fill.numerical_value_in (one));
    const meters_t r_mid = .94f * r_top;
    const meters_t r_bot =
      HeliBucket::bottom_radius *
      (0.94f + 0.08f * bucket.fill.numerical_value_in (one));
    const position_t bucket_bot = moved (
      bucket.centre, along (bucket.up, -HeliBucket::bucket_height * 0.5f));
    const position_t bucket_mid =
      moved (bucket_bot, along (bucket.up, HeliBucket::bucket_height * 0.45f));
    const position_t bucket_top =
      moved (bucket_bot, along (bucket.up, HeliBucket::bucket_height));

    // 2. Six taut suspension shroud cables from the control head to the rim.
    const auto [side_a, side_b] = spatial::cross_section (bucket.up);
    dl.color (DisplayColor (0.26f, 0.27f, 0.29f));
    for (int i = 0; i < 6; ++i) {
      const radians_t a = (static_cast<float> (i) / 6.0f * PI2) * u::rad;
      const direction_t radial =
        unit_direction (direction_value (side_a) * libm::cos (a) +
                        direction_value (side_b) * libm::sin (a));
      const position_t attach =
        moved (bucket_top, along (radial, r_top * 0.96f));
      draw_cable (dl, head_bot, attach, 0.015f * u::m, 0.0f * u::m);
    }

    // 3. Collapsible hi-vis rescue-orange Bambi Bucket shell (two-tier curved
    // profile with subtle vertical fabric pleat shading).
    const DisplayColor orange_hi (0.94f, 0.31f, 0.06f);
    const DisplayColor orange_lo (0.82f, 0.24f, 0.04f);
    draw_frustum (dl,
                  bucket_bot,
                  bucket.up,
                  r_bot,
                  r_mid,
                  HeliBucket::bucket_height * 0.45f,
                  14,
                  orange_hi,
                  orange_lo);
    draw_frustum (dl,
                  bucket_mid,
                  bucket.up,
                  r_mid,
                  r_top,
                  HeliBucket::bucket_height * 0.55f,
                  14,
                  orange_hi,
                  orange_lo);

    // High-visibility yellow safety band & dark cinch webbing strap around
    // belly.
    const position_t band_base =
      moved (bucket_bot, along (bucket.up, HeliBucket::bucket_height * 0.56f));
    draw_frustum (dl,
                  band_base,
                  bucket.up,
                  r_mid * 1.015f,
                  r_top * 1.005f,
                  0.16f * u::m,
                  14,
                  DisplayColor (0.96f, 0.80f, 0.10f),
                  DisplayColor (0.88f, 0.72f, 0.08f));
    const position_t strap_base =
      moved (bucket_bot, along (bucket.up, HeliBucket::bucket_height * 0.38f));
    draw_frustum (dl,
                  strap_base,
                  bucket.up,
                  r_mid * 0.99f,
                  r_mid * 1.015f,
                  0.09f * u::m,
                  14,
                  DisplayColor (0.14f, 0.15f, 0.16f),
                  DisplayColor (0.18f, 0.19f, 0.20f));

    // Rigid buoyancy float collar around the top rim.
    const position_t collar_bot =
      moved (bucket_top, along (bucket.up, -0.10f * u::m));
    draw_frustum (dl,
                  collar_bot,
                  bucket.up,
                  r_top * 1.05f,
                  r_top * 1.03f,
                  0.13f * u::m,
                  14,
                  DisplayColor (0.98f, 0.58f, 0.08f),
                  DisplayColor (0.92f, 0.50f, 0.06f));

    // Dark interior floor / shadow when empty, or shimmering deep aqua water
    // surface rising toward the rim as the bucket fills!
    if (bucket.fill > 0.03f * proportion[one]) {
      const auto line = .20f * proportion[one] + .72f * bucket.fill;
      const meters_t water_h =
        HeliBucket::bucket_height * line.numerical_value_in (one);
      const meters_t water_r =
        r_bot + (r_top - r_bot) * line.numerical_value_in (one) * .94f;
      draw_disc (dl,
                 moved (bucket_bot, along (bucket.up, water_h)),
                 bucket.up,
                 water_r,
                 14,
                 DisplayColor (0.16f, 0.54f, 0.68f));
    } else {
      draw_disc (dl,
                 moved (bucket_bot, along (bucket.up, 0.12f * u::m)),
                 bucket.up,
                 r_bot * 0.92f,
                 12,
                 DisplayColor (0.22f, 0.09f, 0.04f));
    }

    // 4. Bottom dump valve / rubber discharge sock (flares open when dumping!).
    const meters_t sock_len = bucket.dumping ? 0.52f * u::m : 0.34f * u::m;
    const meters_t sock_bot_r = bucket.dumping ? 0.44f * u::m : 0.22f * u::m;
    const position_t sock_bot =
      moved (bucket_bot, along (bucket.up, -sock_len));
    draw_frustum (dl,
                  sock_bot,
                  bucket.up,
                  sock_bot_r,
                  r_bot * 0.96f,
                  sock_len,
                  12,
                  DisplayColor (0.16f, 0.17f, 0.19f),
                  DisplayColor (0.12f, 0.13f, 0.15f));
    if (!bucket.dumping)
      draw_disc (dl,
                 sock_bot,
                 -bucket.up,
                 sock_bot_r,
                 12,
                 DisplayColor (0.12f, 0.13f, 0.14f));

    dl.end ();
    dl.state (render::DrawState ());
  }
}
