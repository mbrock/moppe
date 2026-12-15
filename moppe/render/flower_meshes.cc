#include <moppe/render/flower_meshes.hh>

#include <moppe/correct_math.hh>
#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace moppe::render {
  namespace flower_detail {
    inline constexpr radians_t tau = PI2 * u::rad;
    inline constexpr radians_t half_turn = PI * u::rad;
    inline constexpr proportion_t zero_p = 0.0f * proportion[one];
    inline constexpr proportion_t one_p = 1.0f * proportion[one];

    struct ColorRgb {
      proportion_t r;
      proportion_t g;
      proportion_t b;
    };

    ColorRgb rgb (float r, float g, float b) noexcept {
      return {
        std::clamp (r, 0.0f, 1.0f) * proportion[one],
        std::clamp (g, 0.0f, 1.0f) * proportion[one],
        std::clamp (b, 0.0f, 1.0f) * proportion[one],
      };
    }

    ColorRgb mix_rgb (ColorRgb a, ColorRgb b, blend_weight_t w) noexcept {
      const float t = w.numerical_value_in (one);
      return rgb (
        a.r.numerical_value_in (one) +
          (b.r.numerical_value_in (one) - a.r.numerical_value_in (one)) * t,
        a.g.numerical_value_in (one) +
          (b.g.numerical_value_in (one) - a.g.numerical_value_in (one)) * t,
        a.b.numerical_value_in (one) +
          (b.b.numerical_value_in (one) - a.b.numerical_value_in (one)) * t);
    }

    position_t make_pt (meters_t x, meters_t y, meters_t z) noexcept {
      return position (
        Vec3 (meters_value (x), meters_value (y), meters_value (z)));
    }

    position_t shift_pt (const position_t& p,
                         const displacement_t& d) noexcept {
      return p + quantity_cast<isq::position_vector> (d);
    }

    displacement_t diff_pt (const position_t& a, const position_t& b) noexcept {
      return quantity_cast<isq::displacement> (b - a);
    }

    direction_t safe_dir (const Vec3& v) noexcept {
      const float len = length (v);
      return unit_direction (len > 1e-6f ? v * (1.0f / len)
                                         : Vec3 (0.0f, 1.0f, 0.0f));
    }

    direction_t horiz_dir (radians_t az) noexcept {
      return unit_direction (Vec3 (cos (az), 0.0f, sin (az)));
    }

    struct FlowerBuilder {
      FlowerMeshLibrary& lib;
      // Use a subset of the original indices at a distance. Stem bends,
      // petal tips and centres then have identical positions, colour and
      // flex in both draws, even on a nodding harebell in the wind.
      std::vector<std::uint32_t> m_outline {};

      void outline (std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        m_outline.insert (m_outline.end (), { a, b, c });
      }

      void outline_quad (std::uint32_t a,
                         std::uint32_t b,
                         std::uint32_t c,
                         std::uint32_t d) {
        outline (a, b, c);
        outline (b, d, c);
      }

      void
      outline_tube (const std::vector<std::uint32_t>& rings, int sides, int n) {
        constexpr int segments = 3;
        // Keep the spine and the branches. On a near-pixel stem
        // a triangle in cross section is enough.
        for (int i = 0; i + 1 < n; ++i)
          for (int j = 0; j < segments; ++j) {
            const int a = sides * j / segments;
            const int b = sides * ((j + 1) % segments) / segments;
            outline_quad (rings[i * sides + a],
                          rings[i * sides + b],
                          rings[(i + 1) * sides + a],
                          rings[(i + 1) * sides + b]);
          }
      }

      meters_t m_flex_height = 0.40f * u::m;

      proportion_t flex_for_point (const position_t& p) const noexcept {
        const meters_t y = position_value (p)[1] * u::m;
        const meters_t h = std::max (m_flex_height, 0.05f * u::m);
        const proportion_t u =
          std::clamp (meters_value (y) / meters_value (h), 0.0f, 1.0f) *
          proportion[one];
        return cr::pow (u.numerical_value_in (one), 1.65f) * proportion[one];
      }

      std::uint32_t emit (const position_t& p,
                          const direction_t& normal,
                          proportion_t ao,
                          ColorRgb col,
                          proportion_t /*flex_hint*/,
                          std::uint8_t part) {
        const std::uint32_t id = std::uint32_t (lib.vertices.size ());
        const Vec3 pm = position_value (p);
        const Vec3 nv = direction_value (normal);
        const proportion_t flex = flex_for_point (p);
        FlowerVertex v {};
        v.pos_part = { pm[0], pm[1], pm[2], float (part) };
        v.norm_ao = { nv[0], nv[1], nv[2], ao.numerical_value_in (one) };
        v.color_flex = {
          col.r.numerical_value_in (one),
          col.g.numerical_value_in (one),
          col.b.numerical_value_in (one),
          flex.numerical_value_in (one),
        };
        lib.vertices.push_back (v);
        return id;
      }

      void tri (std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        lib.indices.push_back (a);
        lib.indices.push_back (b);
        lib.indices.push_back (c);
      }

      void quad (std::uint32_t a,
                 std::uint32_t b,
                 std::uint32_t c,
                 std::uint32_t d) {
        tri (a, b, c);
        tri (b, d, c);
      }

      // Smooth curved cylindrical stem tube.
      void add_stem (const std::vector<position_t>& spine,
                     meters_t r_base,
                     meters_t r_tip,
                     int sides,
                     ColorRgb c_base,
                     ColorRgb c_tip,
                     proportion_t flex_max) {
        const int n = int (spine.size ());
        if (n < 2)
          return;
        std::vector<std::uint32_t> rings;
        rings.reserve (std::size_t (n) * sides);
        direction_t tang = direction_of (diff_pt (spine[0], spine[1]));
        const Vec3 ref = std::abs (direction_value (tang)[1]) < 0.92f
                           ? Vec3 (0.0f, 1.0f, 0.0f)
                           : Vec3 (1.0f, 0.0f, 0.0f);
        direction_t u_ax = safe_dir (cross (direction_value (tang), ref));
        direction_t v_ax =
          safe_dir (cross (direction_value (tang), direction_value (u_ax)));
        for (int i = 0; i < n; ++i) {
          if (i > 0) {
            const displacement_t seg = i + 1 < n
                                         ? diff_pt (spine[i - 1], spine[i + 1])
                                         : diff_pt (spine[i - 1], spine[i]);
            tang = direction_of (seg);
            const Vec3 tv = direction_value (tang);
            u_ax = safe_dir (direction_value (u_ax) -
                             tv * dot (direction_value (u_ax), tv));
            v_ax = safe_dir (cross (tv, direction_value (u_ax)));
          }
          const proportion_t t = (float (i) / float (n - 1)) * proportion[one];
          const blend_weight_t wt =
            t.numerical_value_in (one) * blend_weight[one];
          const meters_t r =
            r_base + (r_tip - r_base) * t.numerical_value_in (one);
          const ColorRgb col = mix_rgb (c_base, c_tip, wt);
          const proportion_t ao =
            (0.56f + 0.36f * t.numerical_value_in (one)) * proportion[one];
          const proportion_t flex =
            (flex_max.numerical_value_in (one) * t.numerical_value_in (one) *
             t.numerical_value_in (one)) *
            proportion[one];
          for (int s = 0; s < sides; ++s) {
            const radians_t ang = tau * (float (s) / float (sides));
            const direction_t rad =
              safe_dir (direction_value (u_ax) * cos (ang) +
                        direction_value (v_ax) * sin (ang));
            rings.push_back (emit (
              shift_pt (spine[i], along (rad, r)), rad, ao, col, flex, 0u));
          }
        }
        outline_tube (rings, sides, n);
        for (int i = 0; i + 1 < n; ++i) {
          for (int s = 0; s < sides; ++s) {
            const int sn = (s + 1) % sides;
            quad (rings[i * sides + s],
                  rings[i * sides + sn],
                  rings[(i + 1) * sides + s],
                  rings[(i + 1) * sides + sn]);
          }
        }
      }

      // Sculpted 3D curved botanical blade (used for petals, sepals, leaves).
      // 5 stations along length x 5 columns across width with smooth camber,
      // parabolic cup, arch, optional bilobed heart notch, and smooth normals.
      void add_curved_petal (const position_t& origin,
                             const direction_t& axis_out,
                             const direction_t& axis_up,
                             meters_t length,
                             meters_t max_width,
                             meters_t cup_lift,
                             meters_t tip_droop,
                             meters_t cross_cup,
                             scale_factor_t peak_at,
                             proportion_t tip_notch,
                             ColorRgb col_base,
                             ColorRgb col_tip,
                             proportion_t flex,
                             std::uint8_t part,
                             proportion_t tip_roundness = zero_p) {
        const direction_t side = safe_dir (
          cross (direction_value (axis_up), direction_value (axis_out)));
        const direction_t true_up =
          safe_dir (cross (direction_value (axis_out), direction_value (side)));
        const std::array<proportion_t, 5> ts {
          zero_p,
          0.25f * proportion[one],
          0.56f * proportion[one],
          0.84f * proportion[one],
          one_p,
        };
        const std::array<scale_factor_t, 5> ss {
          -1.0f * scale_factor[one], -0.5f * scale_factor[one],
          0.0f * scale_factor[one],  0.5f * scale_factor[one],
          1.0f * scale_factor[one],
        };
        std::array<std::array<std::uint32_t, 5>, 5> grid {};
        for (int r = 0; r < 5; ++r) {
          const proportion_t t = ts[r];
          const scale_factor_t base_profile =
            (t <= 0.001f * proportion[one]
               ? 0.16f
               : (t >= 0.999f * proportion[one]
                    ? (tip_notch > 0.01f * proportion[one]
                         ? 0.44f
                         : (0.12f +
                            0.36f * tip_roundness.numerical_value_in (one)))
                    : cr::pow (sin (cr::pow (t.numerical_value_in (one),
                                             peak_at.numerical_value_in (one)) *
                                    half_turn),
                               0.70f -
                                 0.18f *
                                   tip_roundness.numerical_value_in (one)))) *
            scale_factor[one];
          const meters_t hw =
            max_width *
            (0.5f * std::max (base_profile.numerical_value_in (one), 0.06f));
          const meters_t y_curve =
            cup_lift * sin (t.numerical_value_in (one) * half_turn) -
            tip_droop *
              (t.numerical_value_in (one) * t.numerical_value_in (one));
          const ColorRgb col = mix_rgb (
            col_base,
            col_tip,
            std::clamp (t.numerical_value_in (one) * 1.15f, 0.0f, 1.0f) *
              blend_weight[one]);
          const proportion_t ao =
            (0.64f + 0.36f * t.numerical_value_in (one)) * proportion[one];
          for (int c = 0; c < 5; ++c) {
            const scale_factor_t s = ss[c];
            // Smooth rounded obovate tip curve for broad petals (buttercup,
            // wood anemone), or bilobed heart-cleft notch (red campion, daisy).
            meters_t tip_shift = 0.0f * u::m;
            if (r == 4) {
              if (tip_notch > 0.01f * proportion[one]) {
                const proportion_t center_w =
                  std::max (
                    0.0f, 1.0f - std::abs (s.numerical_value_in (one)) * 1.4f) *
                  proportion[one];
                tip_shift =
                  -length * (0.28f * tip_notch.numerical_value_in (one) *
                             center_w.numerical_value_in (one));
              } else if (tip_roundness > 0.01f * proportion[one]) {
                tip_shift =
                  -length *
                  (0.14f * tip_roundness.numerical_value_in (one) *
                   s.numerical_value_in (one) * s.numerical_value_in (one));
              }
            }
            const meters_t edge_cup =
              cross_cup *
              (s.numerical_value_in (one) * s.numerical_value_in (one)) *
              sin (std::min (t.numerical_value_in (one) * 1.05f, 1.0f) *
                   half_turn);
            const position_t p = shift_pt (
              origin,
              along (axis_out,
                     length * t.numerical_value_in (one) + tip_shift) +
                along (side, hw * s.numerical_value_in (one)) +
                along (true_up, y_curve + edge_cup));
            const direction_t n = safe_dir (
              direction_value (true_up) +
              direction_value (side) * (-s.numerical_value_in (one) * 0.34f) +
              direction_value (axis_out) *
                ((t.numerical_value_in (one) - 0.35f) * 0.30f));
            grid[r][c] = emit (p, n, ao, col, flex, part);
          }
        }
        // A broad leaf needs just its tips and its widest rib. For
        // petals, keep the rim along both edges. Jumping straight to
        // the tip loses a third of the area of a cupped buttercup.
        if (part == 2) {
          for (int r = 0; r < 4; ++r)
            outline_quad (
              grid[r][0], grid[r][4], grid[r + 1][0], grid[r + 1][4]);
        } else if (part == 0) {
          outline (grid[0][2], grid[2][4], grid[2][0]);
          outline (grid[2][0], grid[2][4], grid[4][2]);
        }
        for (int r = 0; r < 4; ++r) {
          for (int c = 0; c < 4; ++c) {
            quad (
              grid[r][c], grid[r][c + 1], grid[r + 1][c], grid[r + 1][c + 1]);
          }
        }
      }

      // Subdivided hemispherical floret cushion / central disc dome.
      void add_dome (const position_t& center,
                     const direction_t& axis_up,
                     meters_t radius,
                     meters_t height,
                     int sides,
                     ColorRgb col_edge,
                     ColorRgb col_top,
                     proportion_t flex,
                     std::uint8_t part) {
        const Vec3 ref = std::abs (direction_value (axis_up)[1]) < 0.92f
                           ? Vec3 (0.0f, 1.0f, 0.0f)
                           : Vec3 (1.0f, 0.0f, 0.0f);
        const direction_t u_ax =
          safe_dir (cross (direction_value (axis_up), ref));
        const direction_t v_ax =
          safe_dir (cross (direction_value (axis_up), direction_value (u_ax)));
        const std::array<proportion_t, 3> rings_t {
          zero_p,
          0.52f * proportion[one],
          0.86f * proportion[one],
        };
        std::vector<std::uint32_t> ring_v;
        ring_v.reserve (3u * sides);
        for (int r = 0; r < 3; ++r) {
          const proportion_t t = rings_t[r];
          const radians_t lat =
            t.numerical_value_in (one) * (0.48f * half_turn);
          const meters_t rr = radius * cos (lat);
          const meters_t yy = height * sin (lat);
          const ColorRgb col = mix_rgb (
            col_edge, col_top, t.numerical_value_in (one) * blend_weight[one]);
          const proportion_t ao =
            (0.72f + 0.28f * t.numerical_value_in (one)) * proportion[one];
          for (int s = 0; s < sides; ++s) {
            const radians_t az = tau * (float (s) / float (sides));
            const direction_t radial =
              safe_dir (direction_value (u_ax) * cos (az) +
                        direction_value (v_ax) * sin (az));
            const position_t p =
              shift_pt (center, along (radial, rr) + along (axis_up, yy));
            const direction_t n =
              safe_dir (direction_value (radial) * cos (lat) +
                        direction_value (axis_up) * (0.45f + sin (lat)));
            ring_v.push_back (emit (p, n, ao, col, flex, part));
          }
        }
        const std::uint32_t apex =
          emit (shift_pt (center, along (axis_up, height)),
                axis_up,
                one_p,
                col_top,
                flex,
                part);
        const int facets = std::min (sides, 7);
        for (int i = 0; i < facets; ++i)
          outline (ring_v[i * sides / facets],
                   ring_v[((i + 1) % facets) * sides / facets],
                   apex);
        for (int r = 0; r < 2; ++r) {
          for (int s = 0; s < sides; ++s) {
            const int sn = (s + 1) % sides;
            quad (ring_v[r * sides + s],
                  ring_v[r * sides + sn],
                  ring_v[(r + 1) * sides + s],
                  ring_v[(r + 1) * sides + sn]);
          }
        }
        for (int s = 0; s < sides; ++s) {
          const int sn = (s + 1) % sides;
          tri (ring_v[2 * sides + s], ring_v[2 * sides + sn], apex);
        }
      }

      // True 3D hollow 5-lobed Nordic Harebell (Campanula) bell blossom!
      void add_harebell_corolla (const position_t& attach,
                                 const direction_t& hang_dir,
                                 meters_t bell_len,
                                 meters_t bell_rad,
                                 proportion_t flex) {
        const Vec3 ref = std::abs (direction_value (hang_dir)[1]) < 0.92f
                           ? Vec3 (0.0f, 1.0f, 0.0f)
                           : Vec3 (1.0f, 0.0f, 0.0f);
        const direction_t u_ax =
          safe_dir (cross (direction_value (hang_dir), ref));
        const direction_t v_ax =
          safe_dir (cross (direction_value (hang_dir), direction_value (u_ax)));

        // 5-pointed star green calyx sepals clasping the base of the bell.
        const ColorRgb sepal_base = rgb (0.20f, 0.36f, 0.14f);
        const ColorRgb sepal_tip = rgb (0.30f, 0.48f, 0.18f);
        for (int k = 0; k < 5; ++k) {
          const radians_t az = tau * (float (k) / 5.0f) + 0.31f * u::rad;
          const direction_t rad = safe_dir (direction_value (u_ax) * cos (az) +
                                            direction_value (v_ax) * sin (az));
          const direction_t s_out = safe_dir (
            direction_value (rad) * 0.72f + direction_value (hang_dir) * 0.69f);
          add_curved_petal (attach,
                            s_out,
                            rad,
                            bell_len * 0.36f,
                            bell_rad * 0.24f,
                            0.002f * u::m,
                            0.003f * u::m,
                            0.001f * u::m,
                            0.45f * scale_factor[one],
                            zero_p,
                            sepal_base,
                            sepal_tip,
                            flex,
                            1u);
        }

        // 15-sided bell tube splitting smoothly into 5 flared recurved lobes!
        constexpr int sides = 15;
        const std::array<proportion_t, 5> stations {
          0.02f * proportion[one],
          0.26f * proportion[one],
          0.56f * proportion[one],
          0.82f * proportion[one],
          one_p,
        };
        const std::array<scale_factor_t, 5> rad_profile {
          0.22f * scale_factor[one], 0.62f * scale_factor[one],
          0.86f * scale_factor[one], 1.05f * scale_factor[one],
          1.34f * scale_factor[one],
        };
        const ColorRgb throat = rgb (0.28f, 0.30f, 0.76f);
        const ColorRgb rim = rgb (0.56f, 0.58f, 0.96f);
        std::vector<std::uint32_t> rings;
        rings.reserve (5u * sides);
        for (int r = 0; r < 5; ++r) {
          const proportion_t t = stations[r];
          const ColorRgb col = mix_rgb (
            throat, rim, t.numerical_value_in (one) * blend_weight[one]);
          const proportion_t ao =
            (0.58f + 0.42f * t.numerical_value_in (one)) * proportion[one];
          for (int s = 0; s < sides; ++s) {
            const radians_t az = tau * (float (s) / float (sides));
            const direction_t radial =
              safe_dir (direction_value (u_ax) * cos (az) +
                        direction_value (v_ax) * sin (az));
            // Every 3rd vertex (s % 3 == 0) is a pointed bell petal lobe tip;
            // vertices between lobes form scalloped notches along the rim.
            const int mod3 = s % 3;
            const scale_factor_t lobe_tip =
              (mod3 == 0 ? 1.0f : 0.0f) * scale_factor[one];
            const meters_t along_m =
              bell_len *
              (r == 4 ? (0.76f + 0.28f * lobe_tip.numerical_value_in (one))
                      : t.numerical_value_in (one));
            const meters_t rad_m =
              bell_rad * rad_profile[r].numerical_value_in (one) *
              (r == 4 ? (0.94f + 0.22f * lobe_tip.numerical_value_in (one))
                      : 1.0f);
            const position_t p = shift_pt (
              attach, along (hang_dir, along_m) + along (radial, rad_m));
            const direction_t n =
              safe_dir (direction_value (radial) * 0.85f +
                        direction_value (hang_dir) * (r == 4 ? -0.35f : 0.25f));
            rings.push_back (emit (p, n, ao, col, flex, 2u));
          }
        }
        // Keep the five tips and the open bell between them.
        for (int r : { 0, 2 })
          for (int s = 0; s < sides; s += 3) {
            const int sn = (s + 3) % sides;
            outline_quad (rings[r * sides + s],
                          rings[r * sides + sn],
                          rings[(r + 2) * sides + s],
                          rings[(r + 2) * sides + sn]);
          }
        for (int r = 0; r < 4; ++r) {
          for (int s = 0; s < sides; ++s) {
            const int sn = (s + 1) % sides;
            quad (rings[r * sides + s],
                  rings[r * sides + sn],
                  rings[(r + 1) * sides + s],
                  rings[(r + 1) * sides + sn]);
          }
        }

        // Delicate pale-cream central pistil hanging inside the open bell.
        const std::vector<position_t> style_pts {
          shift_pt (attach, along (hang_dir, bell_len * 0.12f)),
          shift_pt (attach, along (hang_dir, bell_len * 0.78f)),
        };
        add_stem (style_pts,
                  0.0014f * u::m,
                  0.0022f * u::m,
                  4,
                  rgb (0.78f, 0.80f, 0.62f),
                  rgb (0.96f, 0.94f, 0.72f),
                  flex);
      }

      void build_oxeye_daisy () {
        m_flex_height = 0.48f * u::m;
        const ColorRgb stem_lo = rgb (0.20f, 0.36f, 0.13f);
        const ColorRgb stem_hi = rgb (0.30f, 0.48f, 0.17f);
        const std::vector<position_t> spine {
          make_pt (0.0f * u::m, -0.015f * u::m, 0.0f * u::m),
          make_pt (0.007f * u::m, 0.11f * u::m, 0.004f * u::m),
          make_pt (0.016f * u::m, 0.24f * u::m, 0.009f * u::m),
          make_pt (0.021f * u::m, 0.37f * u::m, 0.012f * u::m),
          make_pt (0.019f * u::m, 0.48f * u::m, 0.010f * u::m),
        };
        add_stem (
          spine, 0.0050f * u::m, 0.0033f * u::m, 6, stem_lo, stem_hi, one_p);

        // Two slender cauline leaves curving off the stalk.
        for (int lf = 0; lf < 2; ++lf) {
          const radians_t az = (lf == 0 ? 0.6f : 3.7f) * u::rad;
          const direction_t ldir =
            safe_dir (direction_value (horiz_dir (az)) * 0.84f +
                      Vec3 (0.0f, 0.54f, 0.0f));
          add_curved_petal (spine[lf == 0 ? 1 : 2],
                            ldir,
                            unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
                            0.068f * u::m,
                            0.020f * u::m,
                            0.008f * u::m,
                            0.016f * u::m,
                            0.003f * u::m,
                            0.62f * scale_factor[one],
                            zero_p,
                            stem_lo,
                            stem_hi,
                            (lf == 0 ? 0.28f : 0.56f) * proportion[one],
                            0u);
        }

        const position_t head = spine.back ();
        const direction_t head_up = safe_dir (Vec3 (-0.12f, 0.98f, -0.10f));
        const Vec3 ref = Vec3 (1.0f, 0.0f, 0.0f);
        const direction_t hx =
          safe_dir (cross (direction_value (head_up), ref));
        const direction_t hz =
          safe_dir (cross (direction_value (head_up), direction_value (hx)));

        // Cupped green involucral calyx underneath.
        add_dome (shift_pt (head, along (head_up, 0.004f * u::m)),
                  safe_dir (direction_value (head_up) * -1.0f),
                  0.015f * u::m,
                  0.009f * u::m,
                  10,
                  stem_hi,
                  stem_lo,
                  one_p,
                  1u);

        // 14 radiating sculpted white ray petals with natural slight variation.
        const ColorRgb petal_base = rgb (0.90f, 0.92f, 0.78f);
        const ColorRgb petal_tip = rgb (0.99f, 0.99f, 0.96f);
        constexpr int petals = 14;
        for (int k = 0; k < petals; ++k) {
          const radians_t az = tau * (float (k) / float (petals)) +
                               0.05f * sin (float (k) * 2.7f * u::rad) * u::rad;
          const direction_t rad = safe_dir (direction_value (hx) * cos (az) +
                                            direction_value (hz) * sin (az));
          const scale_factor_t pitch_var =
            (0.06f + 0.09f * sin (float (k) * 3.1f * u::rad)) *
            scale_factor[one];
          const direction_t pdir = safe_dir (
            direction_value (rad) +
            direction_value (head_up) * pitch_var.numerical_value_in (one));
          const meters_t plen =
            (0.042f + 0.0050f * cos (float (k) * 4.3f * u::rad)) * u::m;
          add_curved_petal (shift_pt (head, along (rad, 0.011f * u::m)),
                            pdir,
                            head_up,
                            plen,
                            0.0135f * u::m,
                            0.0048f * u::m,
                            0.0095f * u::m,
                            0.0020f * u::m,
                            0.65f * scale_factor[one],
                            0.16f * proportion[one],
                            petal_base,
                            petal_tip,
                            one_p,
                            2u,
                            0.45f * proportion[one]);
        }

        // Domed saffron-golden central floret disc.
        add_dome (shift_pt (head, along (head_up, 0.002f * u::m)),
                  head_up,
                  0.0165f * u::m,
                  0.0105f * u::m,
                  12,
                  rgb (0.86f, 0.62f, 0.08f),
                  rgb (0.99f, 0.84f, 0.14f),
                  one_p,
                  3u);
      }

      void build_buttercup () {
        m_flex_height = 0.39f * u::m;
        const ColorRgb stem_lo = rgb (0.20f, 0.37f, 0.12f);
        const ColorRgb stem_hi = rgb (0.31f, 0.50f, 0.16f);
        const std::vector<position_t> main_stem {
          make_pt (0.0f * u::m, -0.015f * u::m, 0.0f * u::m),
          make_pt (0.006f * u::m, 0.09f * u::m, -0.004f * u::m),
          make_pt (0.014f * u::m, 0.20f * u::m, -0.007f * u::m),
          make_pt (0.020f * u::m, 0.30f * u::m, -0.005f * u::m),
          make_pt (0.017f * u::m, 0.39f * u::m, 0.002f * u::m),
        };
        add_stem (main_stem,
                  0.0042f * u::m,
                  0.0025f * u::m,
                  5,
                  stem_lo,
                  stem_hi,
                  one_p);

        const std::vector<position_t> side_stem {
          main_stem[2],
          make_pt (-0.020f * u::m, 0.28f * u::m, 0.024f * u::m),
          make_pt (-0.040f * u::m, 0.35f * u::m, 0.042f * u::m),
        };
        add_stem (side_stem,
                  0.0026f * u::m,
                  0.0018f * u::m,
                  4,
                  stem_hi,
                  stem_hi,
                  one_p);

        // Basal 3-lobed buttercup leaves.
        for (int lf = 0; lf < 3; ++lf) {
          const radians_t az = tau * (float (lf) / 3.0f) + 0.4f * u::rad;
          const direction_t ldir =
            safe_dir (direction_value (horiz_dir (az)) * 0.88f +
                      Vec3 (0.0f, 0.48f, 0.0f));
          add_curved_petal (main_stem[1],
                            ldir,
                            unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
                            0.056f * u::m,
                            0.030f * u::m,
                            0.006f * u::m,
                            0.014f * u::m,
                            0.004f * u::m,
                            0.55f * scale_factor[one],
                            0.25f * proportion[one],
                            stem_lo,
                            stem_hi,
                            0.22f * proportion[one],
                            0u);
        }

        auto add_buttercup_head = [&] (const position_t& center,
                                       const direction_t& head_up,
                                       scale_factor_t sz) {
          const float sc = sz.numerical_value_in (one);
          const Vec3 ref = Vec3 (1.0f, 0.0f, 0.0f);
          const direction_t hx =
            safe_dir (cross (direction_value (head_up), ref));
          const direction_t hz =
            safe_dir (cross (direction_value (head_up), direction_value (hx)));
          const ColorRgb p_base = rgb (0.94f, 0.64f, 0.04f);
          const ColorRgb p_tip = rgb (1.00f, 0.86f, 0.10f);
          for (int k = 0; k < 5; ++k) {
            const radians_t az = tau * (float (k) / 5.0f) + 0.18f * u::rad;
            const direction_t rad = safe_dir (direction_value (hx) * cos (az) +
                                              direction_value (hz) * sin (az));
            // Plump, rounded obovate glossy buttercup saucer petals!
            const direction_t pdir =
              safe_dir (direction_value (rad) * 0.84f +
                        direction_value (head_up) * 0.54f);
            add_curved_petal (
              shift_pt (center, along (rad, 0.003f * sc * u::m)),
              pdir,
              head_up,
              0.032f * sc * u::m,
              0.030f * sc * u::m,
              -0.0035f * sc * u::m,
              -0.0065f * sc * u::m,
              0.0060f * sc * u::m,
              0.64f * scale_factor[one],
              zero_p,
              p_base,
              p_tip,
              one_p,
              2u,
              0.95f * proportion[one]);
          }
          add_dome (shift_pt (center, along (head_up, 0.002f * sc * u::m)),
                    head_up,
                    0.0085f * sc * u::m,
                    0.0075f * sc * u::m,
                    8,
                    rgb (0.96f, 0.72f, 0.08f),
                    rgb (0.64f, 0.72f, 0.22f),
                    one_p,
                    3u);
        };

        add_buttercup_head (main_stem.back (),
                            safe_dir (Vec3 (-0.10f, 0.98f, 0.12f)),
                            1.0f * scale_factor[one]);
        add_buttercup_head (side_stem.back (),
                            safe_dir (Vec3 (-0.34f, 0.88f, 0.32f)),
                            0.80f * scale_factor[one]);
      }

      void build_harebell () {
        m_flex_height = 0.44f * u::m;
        const ColorRgb stem_lo = rgb (0.18f, 0.34f, 0.14f);
        const ColorRgb stem_hi = rgb (0.28f, 0.44f, 0.18f);
        // Slender arching stalk curving gracefully into a nodding crook.
        const std::vector<position_t> arch {
          make_pt (0.0f * u::m, -0.015f * u::m, 0.0f * u::m),
          make_pt (0.009f * u::m, 0.12f * u::m, 0.003f * u::m),
          make_pt (0.025f * u::m, 0.25f * u::m, 0.007f * u::m),
          make_pt (0.048f * u::m, 0.37f * u::m, 0.012f * u::m),
          make_pt (0.076f * u::m, 0.435f * u::m, 0.016f * u::m),
          make_pt (0.098f * u::m, 0.428f * u::m, 0.018f * u::m),
        };
        add_stem (
          arch, 0.0031f * u::m, 0.0017f * u::m, 5, stem_lo, stem_hi, one_p);

        // Secondary delicate nodding pedicel branching off mid-stem.
        const std::vector<position_t> side_arch {
          arch[3],
          make_pt (0.016f * u::m, 0.365f * u::m, -0.028f * u::m),
          make_pt (-0.008f * u::m, 0.345f * u::m, -0.048f * u::m),
        };
        add_stem (side_arch,
                  0.0020f * u::m,
                  0.0014f * u::m,
                  4,
                  stem_hi,
                  stem_hi,
                  one_p);

        add_harebell_corolla (arch.back (),
                              safe_dir (Vec3 (0.45f, -0.88f, 0.14f)),
                              0.042f * u::m,
                              0.020f * u::m,
                              one_p);
        add_harebell_corolla (side_arch.back (),
                              safe_dir (Vec3 (-0.40f, -0.85f, -0.34f)),
                              0.033f * u::m,
                              0.016f * u::m,
                              0.85f * proportion[one]);
      }

      void build_red_campion () {
        m_flex_height = 0.48f * u::m;
        const ColorRgb stem_lo = rgb (0.24f, 0.36f, 0.15f);
        const ColorRgb stem_hi = rgb (0.38f, 0.40f, 0.20f);
        const std::vector<position_t> stalk {
          make_pt (0.0f * u::m, -0.015f * u::m, 0.0f * u::m),
          make_pt (0.005f * u::m, 0.14f * u::m, 0.005f * u::m),
          make_pt (0.012f * u::m, 0.30f * u::m, 0.010f * u::m),
          make_pt (0.014f * u::m, 0.46f * u::m, 0.008f * u::m),
        };
        add_stem (
          stalk, 0.0048f * u::m, 0.0031f * u::m, 5, stem_lo, stem_hi, one_p);

        const std::vector<position_t> fork {
          stalk[2],
          make_pt (-0.024f * u::m, 0.39f * u::m, -0.020f * u::m),
          make_pt (-0.040f * u::m, 0.44f * u::m, -0.032f * u::m),
        };
        add_stem (
          fork, 0.0030f * u::m, 0.0022f * u::m, 4, stem_hi, stem_hi, one_p);

        // Opposite pair of oval green stem leaves.
        for (int side_i = 0; side_i < 2; ++side_i) {
          const radians_t az = (side_i == 0 ? 0.35f : 3.49f) * u::rad;
          const direction_t ldir =
            safe_dir (direction_value (horiz_dir (az)) * 0.85f +
                      Vec3 (0.0f, 0.52f, 0.0f));
          add_curved_petal (stalk[1],
                            ldir,
                            unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
                            0.062f * u::m,
                            0.028f * u::m,
                            0.006f * u::m,
                            0.012f * u::m,
                            0.004f * u::m,
                            0.52f * scale_factor[one],
                            zero_p,
                            stem_lo,
                            stem_hi,
                            0.32f * proportion[one],
                            0u);
        }

        auto add_campion_head = [&] (const position_t& base,
                                     const direction_t& head_up,
                                     scale_factor_t sz) {
          const float sc = sz.numerical_value_in (one);
          const Vec3 ref = Vec3 (1.0f, 0.0f, 0.0f);
          const direction_t hx =
            safe_dir (cross (direction_value (head_up), ref));
          const direction_t hz =
            safe_dir (cross (direction_value (head_up), direction_value (hx)));
          const position_t top =
            shift_pt (base, along (head_up, 0.018f * sc * u::m));
          // Inflated reddish-green tubular calyx.
          add_stem (
            { base, shift_pt (base, along (head_up, 0.009f * sc * u::m)), top },
            0.0045f * sc * u::m,
            0.0068f * sc * u::m,
            8,
            rgb (0.36f, 0.34f, 0.18f),
            rgb (0.54f, 0.24f, 0.26f),
            one_p);
          // 5 spreading deeply bilobed (heart-notched) rose-magenta petals!
          const ColorRgb p_base = rgb (0.98f, 0.84f, 0.90f);
          const ColorRgb p_tip = rgb (0.92f, 0.28f, 0.56f);
          for (int k = 0; k < 5; ++k) {
            const radians_t az = tau * (float (k) / 5.0f) + 0.22f * u::rad;
            const direction_t rad = safe_dir (direction_value (hx) * cos (az) +
                                              direction_value (hz) * sin (az));
            const direction_t pdir =
              safe_dir (direction_value (rad) * 0.94f +
                        direction_value (head_up) * 0.34f);
            add_curved_petal (shift_pt (top, along (rad, 0.003f * sc * u::m)),
                              pdir,
                              head_up,
                              0.033f * sc * u::m,
                              0.026f * sc * u::m,
                              0.0040f * sc * u::m,
                              0.0075f * sc * u::m,
                              0.0025f * sc * u::m,
                              0.68f * scale_factor[one],
                              0.92f * proportion[one],
                              p_base,
                              p_tip,
                              one_p,
                              2u);
          }
          add_dome (shift_pt (top, along (head_up, 0.001f * sc * u::m)),
                    head_up,
                    0.0045f * sc * u::m,
                    0.0035f * sc * u::m,
                    6,
                    rgb (0.98f, 0.92f, 0.94f),
                    rgb (0.98f, 0.88f, 0.62f),
                    one_p,
                    3u);
        };

        add_campion_head (stalk.back (),
                          safe_dir (Vec3 (0.14f, 0.97f, 0.16f)),
                          1.0f * scale_factor[one]);
        add_campion_head (fork.back (),
                          safe_dir (Vec3 (-0.32f, 0.90f, -0.28f)),
                          0.84f * scale_factor[one]);
      }

      void build_wood_anemone () {
        m_flex_height = 0.24f * u::m;
        const ColorRgb stem_lo = rgb (0.28f, 0.24f, 0.18f);
        const ColorRgb stem_hi = rgb (0.24f, 0.42f, 0.15f);
        const std::vector<position_t> stalk {
          make_pt (0.0f * u::m, -0.012f * u::m, 0.0f * u::m),
          make_pt (0.006f * u::m, 0.075f * u::m, 0.003f * u::m),
          make_pt (0.013f * u::m, 0.15f * u::m, 0.006f * u::m),
          make_pt (0.018f * u::m, 0.24f * u::m, 0.007f * u::m),
        };
        add_stem (
          stalk, 0.0030f * u::m, 0.0020f * u::m, 5, stem_lo, stem_hi, one_p);

        // A low fan around the flowering stem. Spread from the same
        // root so both index sets part underfoot without sliding.
        const auto crown = make_pt (0.0f * u::m, 0.006f * u::m, 0.0f * u::m);
        for (int i = 0; i < 5; ++i) {
          const radians_t az = 2.4f * float (i) * u::rad;
          const direction_t leaf =
            safe_dir (direction_value (horiz_dir (az)) +
                      Vec3 (0.0f, 0.47f + 0.20f * cos (az), 0.0f));
          add_curved_petal (crown,
                            leaf,
                            unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
                            (0.092f + 0.018f * sin (az)) * u::m,
                            0.046f * u::m,
                            0.017f * u::m,
                            0.017f * u::m,
                            0.003f * u::m,
                            0.80f * scale_factor[one],
                            0.64f * proportion[one],
                            rgb (0.22f, 0.25f, 0.10f),
                            rgb (0.46f, 0.50f, 0.19f),
                            zero_p,
                            0u);
        }

        // A whorl of three lobed bracts halfway up.
        for (int lf = 0; lf < 3; ++lf) {
          const radians_t az = tau * (float (lf) / 3.0f) + 0.52f * u::rad;
          const direction_t ldir =
            safe_dir (direction_value (horiz_dir (az)) * 0.92f +
                      Vec3 (0.0f, 0.38f, 0.0f));
          add_curved_petal (stalk[2],
                            ldir,
                            unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
                            0.065f * u::m,
                            0.032f * u::m,
                            0.007f * u::m,
                            0.016f * u::m,
                            0.003f * u::m,
                            0.55f * scale_factor[one],
                            0.38f * proportion[one],
                            rgb (0.18f, 0.36f, 0.12f),
                            rgb (0.28f, 0.48f, 0.16f),
                            0.55f * proportion[one],
                            0u);
        }

        // Delicate 6-petal star-cupped ivory-white woodland blossom with soft
        // blush tint and golden stamen cushion!
        const position_t head = stalk.back ();
        const direction_t head_up = safe_dir (Vec3 (0.18f, 0.96f, 0.16f));
        const Vec3 ref = Vec3 (1.0f, 0.0f, 0.0f);
        const direction_t hx =
          safe_dir (cross (direction_value (head_up), ref));
        const direction_t hz =
          safe_dir (cross (direction_value (head_up), direction_value (hx)));
        const ColorRgb p_base = rgb (0.98f, 0.90f, 0.92f);
        const ColorRgb p_tip = rgb (1.00f, 0.99f, 0.96f);
        for (int k = 0; k < 6; ++k) {
          const radians_t az = tau * (float (k) / 6.0f);
          const direction_t rad = safe_dir (direction_value (hx) * cos (az) +
                                            direction_value (hz) * sin (az));
          const scale_factor_t tier_lift =
            ((k & 1) == 0 ? 0.36f : 0.48f) * scale_factor[one];
          const direction_t pdir = safe_dir (
            direction_value (rad) * 0.90f +
            direction_value (head_up) * tier_lift.numerical_value_in (one));
          add_curved_petal (shift_pt (head, along (rad, 0.003f * u::m)),
                            pdir,
                            head_up,
                            0.036f * u::m,
                            0.022f * u::m,
                            0.0024f * u::m,
                            0.0044f * u::m,
                            0.0048f * u::m,
                            0.56f * scale_factor[one],
                            zero_p,
                            p_base,
                            p_tip,
                            one_p,
                            2u,
                            0.72f * proportion[one]);
        }
        add_dome (shift_pt (head, along (head_up, 0.002f * u::m)),
                  head_up,
                  0.0085f * u::m,
                  0.0065f * u::m,
                  8,
                  rgb (0.94f, 0.78f, 0.16f),
                  rgb (0.99f, 0.90f, 0.28f),
                  one_p,
                  3u);
      }

      // The reference plane of these plants is the water, not the bed.
      // Let the open seam reach all the way to the petiole. Raised veins
      // radiate from it, dipping back to a bronze rim on the water.
      void lily_pad (position_t centre,
                     meters_t radius,
                     radians_t turn,
                     bool copper) {
        const auto top = unit_direction (Vec3 (0, 1, 0));
        const auto middle =
          copper ? rgb (0.49f, 0.43f, 0.16f) : rgb (0.46f, 0.53f, 0.21f);
        const auto edge =
          copper ? rgb (0.64f, 0.48f, 0.18f) : rgb (0.51f, 0.57f, 0.21f);
        const auto vein =
          copper ? rgb (0.65f, 0.53f, 0.22f) : rgb (0.58f, 0.66f, 0.26f);
        const auto centre_id =
          emit (centre, top, 0.81f * proportion[one], middle, zero_p, 4);
        // The flex lane holds rib distance on a pad. Wave motion and
        // contact with the player move the whole rosette together.
        lib.vertices[centre_id].color_flex[3] = 0.0f;
        constexpr int rays = 24;
        std::array<std::uint32_t, rays + 1> rib, rim, edge_id;
        for (int j = 0; j <= rays; ++j) {
          const auto a =
            0.105f * u::rad + (tau - 0.21f * u::rad) * (float (j) / rays);
          const auto ray = horiz_dir (turn + a);
          const meters_t length =
            radius * (1.0f - 0.14f * cos (a) - 0.08f * cos (a * 2.0f) +
                      0.025f * sin (a * 5.0f) + 0.022f * cos (a * 7.0f));
          const auto rise = radius * (0.043f + 0.026f * cos (a * 3.0f));
          const auto n =
            safe_dir (Vec3 (0, 1, 0) + direction_value (ray) * 0.12f);
          const auto lift = j % 2 == 0 ? 1.0f : 0.65f;
          rib[j] = emit (
            shift_pt (centre,
                      along (ray, 0.58f * length) + along (top, rise * lift)),
            n,
            one_p,
            j % 2 == 0 ? vein : middle,
            zero_p,
            4);
          rim[j] = emit (
            shift_pt (centre, along (ray, length) + along (top, rise * 0.17f)),
            n,
            one_p,
            edge,
            zero_p,
            4);
          const auto fold =
            along (ray, 1.032f * length) - along (top, 0.008f * u::m);
          edge_id[j] = emit (shift_pt (centre, fold),
                             n,
                             0.53f * proportion[one],
                             rgb (0.24f, 0.16f, 0.052f),
                             zero_p,
                             4);
          const auto stripe = j % 2 == 0 ? 0.0f : 1.0f;
          for (const auto id : { rib[j], rim[j], edge_id[j] })
            lib.vertices[id].color_flex[3] = stripe;
          if (j > 0) {
            quad (rim[j], rim[j - 1], edge_id[j], edge_id[j - 1]);
            tri (centre_id, rib[j], rib[j - 1]);
            quad (rib[j], rib[j - 1], rim[j], rim[j - 1]);
            if (j % 3 == 0)
              outline (centre_id, rim[j], rim[j - 3]);
          }
        }
      }

      void build_water_lily (bool flowering) {
        m_flex_height = 4.0f * u::m;
        // Two offset whorls. Keep the centre open for the flower.
        for (int i = 0; i < 6; ++i) {
          const auto a = 2.4f * float (i) * u::rad;
          const meters_t span = (0.103f + 0.034f * i) * u::m;
          const meters_t y = (0.003f + 0.0008f * (6 - i)) * u::m;
          const auto p = shift_pt (make_pt (0 * u::m, y, 0 * u::m),
                                   along (horiz_dir (a), span));
          lily_pad (p,
                    (0.083f + 0.023f * sin (a) + 0.003f * i) * u::m,
                    a + half_turn + 0.52f * sin (a * 3.0f) * u::rad,
                    i == 3 || (flowering && i == 5));
        }
        if (!flowering)
          return;
        const auto head = make_pt (0 * u::m, 0.019f * u::m, 0 * u::m);
        add_stem (
          { make_pt (0.063f * u::m, -0.37f * u::m, -0.046f * u::m), head },
          0.008f * u::m,
          0.015f * u::m,
          4,
          rgb (0.22f, 0.27f, 0.12f),
          rgb (0.43f, 0.46f, 0.05f),
          zero_p);
        const auto up = unit_direction (Vec3 (0, 1, 0));
        for (int ring = 0; ring < 2; ++ring) {
          for (int j = 0; j < 8; ++j) {
            const auto a = (float (j) + ring * 0.5f) * tau / 8.0f;
            const auto radial = horiz_dir (a);
            const auto axis = safe_dir (direction_value (radial) +
                                        Vec3 (0, ring ? 1.28f : 0.48f, 0));
            add_curved_petal (shift_pt (head, along (radial, 0.009f * u::m)),
                              axis,
                              up,
                              (ring ? 0.054f : 0.076f) * u::m,
                              0.035f * u::m,
                              0.003f * u::m,
                              0.002f * u::m,
                              0.006f * u::m,
                              0.48f * scale_factor[one],
                              zero_p,
                              rgb (0.98f, 0.76f, 0.24f),
                              rgb (1.0f, 0.99f, 0.87f),
                              zero_p,
                              2u);
          }
        }
        add_dome (head,
                  up,
                  0.018f * u::m,
                  0.021f * u::m,
                  9,
                  rgb (0.83f, 0.42f, 0.02f),
                  rgb (1.0f, 0.79f, 0.08f),
                  zero_p,
                  3u);
      }

      // A jointed reed blade bends out from the culm, then over under
      // its own weight. The low detail draw keeps the arch and tip.
      void reed_blade (position_t base,
                       radians_t heading,
                       meters_t reach,
                       meters_t rise,
                       meters_t droop,
                       meters_t width,
                       ColorRgb low,
                       ColorRgb high,
                       bool plume) {
        const auto dir = horiz_dir (heading);
        const auto side = horiz_dir (heading + half_turn * 0.5f);
        const auto up = unit_direction (Vec3 (0, 1, 0));
        constexpr int arch = 8;
        const int steps = plume ? 4 : arch;
        std::array<std::uint32_t, arch + 1> left, mid, right;
        for (int j = 0; j <= steps; ++j) {
          const auto t = float (j) / float (steps);
          const auto p = shift_pt (base,
                                   along (dir, reach * t * t) +
                                     along (up, (rise - droop * t * t) * t));
          const auto s = sin (half_turn * t);
          const meters_t w = width * (0.82f * s + 0.49f * (1.0f - t) + 0.02f);
          const auto n = safe_dir (
            direction_value (up) * meters_value (reach * t * 2.0f) -
            direction_value (dir) * meters_value (rise - 3.0f * droop * t * t));
          const auto tint = mix_rgb (low, high, t * blend_weight[one]);
          const auto ao = (0.76f + t * 0.24f) * proportion[one];
          const auto part = plume ? 6u : 5u;
          const auto fold = direction_value (side) * (0.48f - 0.72f * t);
          left[j] = emit (shift_pt (p, along (side, -w)),
                          safe_dir (direction_value (n) + fold),
                          ao,
                          tint,
                          one_p,
                          part);
          right[j] = emit (shift_pt (p, along (side, w)),
                           safe_dir (direction_value (n) - fold),
                           ao,
                           tint,
                           one_p,
                           part);
          if (!plume)
            mid[j] = emit (shift_pt (p, along (n, -w * 0.25f)),
                           n,
                           ao,
                           mix_rgb (tint, high, 0.32f * blend_weight[one]),
                           one_p,
                           part);
          if (j == 0)
            continue;
          if (plume)
            quad (left[j - 1], right[j - 1], left[j], right[j]);
          else {
            quad (left[j - 1], mid[j - 1], left[j], mid[j]);
            quad (mid[j - 1], right[j - 1], mid[j], right[j]);
          }
        }
        if (plume)
          outline (left[1], right[1], left[steps]);
        else {
          outline_quad (left[0], right[0], left[4], right[4]);
          outline (left[4], right[4], left[arch]);
        }
      }

      void build_reeds () {
        m_flex_height = 1.18f * u::m;
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto straw = rgb (0.76f, 0.64f, 0.32f);
        const auto shadow = rgb (0.23f, 0.29f, 0.085f);
        const auto leaf = rgb (0.67f, 0.70f, 0.25f);
        const auto gold = rgb (0.99f, 0.86f, 0.58f);
        for (int i = 0; i < 6; ++i) {
          const auto a = float (i) * 2.40f * u::rad;
          const auto dir = horiz_dir (a);
          const auto base =
            shift_pt (make_pt (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                      along (dir, (0.054f + 0.047f * i) * u::m));
          const auto height = (1.0f + 0.21f * cos (a * 1.8f)) * u::m;
          const auto at = [&] (float t) {
            return shift_pt (
              base, along (up, height * t) + along (dir, height * 0.145f * t));
          };
          const auto top = at (1.0f);
          // Keep the stalk below water until it intersects the bed.
          add_stem ({ at (-0.68f), at (0.45f), top },
                    0.009f * u::m,
                    0.005f * u::m,
                    4,
                    shadow,
                    straw,
                    one_p);
          for (int j = 0; j < 4; ++j) {
            const auto b = a + j * 2.95f * u::rad;
            reed_blade (at (j * 0.23f - 0.04f),
                        b,
                        (0.30f - 0.018f * j) * u::m,
                        height * 0.77f,
                        (0.66f + 0.14f * cos (b)) * u::m,
                        0.015f * u::m,
                        rgb (0.40f, 0.45f, 0.10f),
                        j == 3 && i % 2 == 0 ? straw : leaf,
                        false);
          }
          if (i % 2 == 0) {
            for (int k = 0; k < 9; ++k)
              reed_blade (at (0.934f + k * 0.009f),
                          a + 1.96f * cos (float (k) * 2.4f * u::rad) * u::rad,
                          (0.048f + 0.028f * cos (k * 1.4f * u::rad)) * u::m,
                          (0.14f + 0.013f * k) * u::m,
                          0.029f * u::m,
                          0.0075f * u::m,
                          rgb (0.75f, 0.55f, 0.24f),
                          gold,
                          true);
          }
        }
      }
    };
  }

  FlowerMeshLibrary build_flower_meshes () {
    FlowerMeshLibrary lib {};
    lib.vertices.reserve (6500);
    lib.indices.reserve (32000);
    flower_detail::FlowerBuilder b { lib };

    auto record = [&] (auto sp, auto&& fn) {
      constexpr bool wet = std::is_same_v<decltype (sp), WaterPlant>;
      constexpr auto base = wet ? flower_slice_count : 0u;
      constexpr auto count = wet ? water_plant_count : flower_species_count;
      const std::uint32_t first = std::uint32_t (lib.indices.size ());
      b.m_outline.clear ();
      fn ();
      lib.slices[base + std::size_t (sp)] = {
        first, std::uint32_t (lib.indices.size ()) - first
      };
      lib.slices[base + count + std::size_t (sp)] = {
        std::uint32_t (lib.indices.size ()), std::uint32_t (b.m_outline.size ())
      };
      lib.indices.insert (
        lib.indices.end (), b.m_outline.begin (), b.m_outline.end ());
    };

    record (FlowerSpecies::OxeyeDaisy, [&] () { b.build_oxeye_daisy (); });
    record (FlowerSpecies::Buttercup, [&] () { b.build_buttercup (); });
    record (FlowerSpecies::Harebell, [&] () { b.build_harebell (); });
    record (FlowerSpecies::RedCampion, [&] () { b.build_red_campion (); });
    record (FlowerSpecies::WoodAnemone, [&] () { b.build_wood_anemone (); });
    record (WaterPlant::Reeds, [&] () { b.build_reeds (); });
    record (WaterPlant::Lily, [&] () { b.build_water_lily (false); });
    record (WaterPlant::LilyInBloom, [&] () { b.build_water_lily (true); });
    return lib;
  }
}
