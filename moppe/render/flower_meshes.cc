#include <moppe/render/flower_meshes.hh>

#include <moppe/correct_math.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/canopy_visibility.hh>
#include <moppe/render/spray_lod.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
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
                     proportion_t flex_max,
                     bool cane = false) {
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
        // The narrow canes are subpixel at the changeover. A strip
        // down the remaining spine ties the leaves to the same root.
        if (cane) {
          if (n > 2)
            for (int i = 0; i + 1 < n; ++i)
              outline_quad (rings[i * sides],
                            rings[i * sides + sides / 2],
                            rings[(i + 1) * sides],
                            rings[(i + 1) * sides + sides / 2]);
        } else {
          outline_tube (rings, sides, n);
        }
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
        const auto straw = rgb (0.76f, 0.60f, 0.31f);
        const auto shadow = rgb (0.16f, 0.23f, 0.105f);
        const auto leaf = rgb (0.54f, 0.64f, 0.29f);
        const auto gold = rgb (0.94f, 0.77f, 0.54f);
        for (int i = 0; i < 6; ++i) {
          const auto a = float (i) * 2.40f * u::rad;
          const auto dir = horiz_dir (a);
          const auto base =
            shift_pt (make_pt (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                      along (dir, (0.054f + 0.047f * i) * u::m));
          const auto height = (0.94f + 0.24f * cos (a * 1.8f)) * u::m;
          const auto lean = .13f + .087f * sin (a * 1.54f);
          const auto at = [&] (float t) {
            return shift_pt (
              base, along (up, height * t) + along (dir, height * lean * t));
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
                        (0.34f - 0.028f * j + .065f * cos (b * 1.4f)) * u::m,
                        height * 0.77f,
                        (0.66f + 0.14f * cos (b)) * u::m,
                        0.015f * u::m,
                        rgb (0.29f, 0.40f, 0.14f),
                        j == 3 && i % 2 == 0 ? straw : leaf,
                        false);
          }
          // A pair of russet cattails among the loose seed plumes.
          // Use the stem outlines so they lean with the same plant and
          // keep their silhouette through the detail transition.
          if (i == 0 || i == 3) {
            const auto brown = rgb (.34f, .15f, .065f);
            const auto copper = rgb (.56f, .29f, .115f);
            const auto crown = i == 0 ? 1.16f : 1.11f;
            // Only the sausage-shaped body survives at distance.
            // The two bevels and the fine spike are subpixel there.
            add_stem ({ at (.986f), top },
                      .006f * u::m,
                      .016f * u::m,
                      7,
                      shadow,
                      brown,
                      one_p,
                      true);
            add_stem ({ top, at (crown) },
                      .016f * u::m,
                      .014f * u::m,
                      7,
                      brown,
                      copper,
                      one_p);
            add_stem ({ at (crown), at (crown + .011f) },
                      .014f * u::m,
                      .002f * u::m,
                      7,
                      copper,
                      straw,
                      one_p,
                      true);
            add_stem ({ at (crown + .011f), at (crown + .075f) },
                      .002f * u::m,
                      .0006f * u::m,
                      4,
                      straw,
                      gold,
                      one_p,
                      true);
          } else if (i % 2 == 0) {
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
      // Three small integers fit exactly in the existing float lane.
      // Keep the veins in each moving leaf's own frame, even on a
      // tilted shrub, and send the usual wind weight with them.
      std::uint32_t leaf_vertex (position_t p,
                                 direction_t n,
                                 proportion_t ao,
                                 ColorRgb col,
                                 proportion_t longitudinal,
                                 scale_factor_t across) {
        const auto id = emit (p, n, ao, col, one_p, 7);
        auto& lane = lib.vertices[id].color_flex[3];
        const auto flex = std::round (lane * 1023.0f);
        const auto x = std::round (63.0f * across.numerical_value_in (one));
        const auto y =
          std::round (127.0f * longitudinal.numerical_value_in (one));
        lane = (flex * 128.0f + y) * 128.0f + x + 63.0f;
        return id;
      }

      // The midrib arches and the two halves fall away from it. Distant
      // foliage keeps the same tip and the broadest pair of shoulders.
      void broad_leaf (const position_t& root,
                       radians_t az,
                       meters_t span,
                       grade_t lift,
                       proportion_t light,
                       Shrub species,
                       bool rusty) {
        const bool red = species == Shrub::Lingonberry;
        const bool hazel = species == Shrub::Hazel;
        const auto axis = horiz_dir (az);
        const auto across = horiz_dir (az + 0.5f * half_turn);
        const Vec3 forward = direction_value (axis);
        const Vec3 side = direction_value (across);
        const Vec3 up (0, 1, 0);
        const auto rise = lift.numerical_value_in (one);
        // A thin hazel leaf hangs from its stalk by the last third.
        const auto drip = hazel ? 0.30f : 0.0f;
        const auto width = span * (hazel ? 0.47f : (red ? 0.32f : 0.275f));
        // Hazel yellows. It never goes copper like the berry bushes.
        const auto base = rusty ? (hazel ? rgb (0.330f, 0.240f, 0.095f)
                                         : rgb (0.282f, 0.144f, 0.086f))
                                : (red ? rgb (0.105f, 0.226f, 0.083f)
                                       : rgb (0.137f, 0.25f, 0.086f));
        const auto top = rusty ? (hazel ? rgb (0.700f, 0.575f, 0.170f)
                                        : rgb (0.751f, 0.364f, 0.143f))
                               : (red ? rgb (0.46f, 0.62f, 0.223f)
                                      : rgb (0.61f, 0.694f, 0.238f));
        const auto vertex =
          [&] (proportion_t t, scale_factor_t flank, scale_factor_t roll) {
            const auto f = t.numerical_value_in (one);
            const auto u = flank.numerical_value_in (one);
            const auto bend = 0.16f * sin (f * half_turn);
            const auto to = shift_pt (
              root,
              along (axis, span * f) + along (across, width * u) +
                along (unit_direction (up),
                       span * (rise * f + bend - drip * f * f -
                               (hazel ? -0.085f : 0.056f) * std::abs (u)) +
                         width * roll.numerical_value_in (one) * u));
            const auto n = safe_dir (
              up -
              forward * (rise - 2.0f * drip * f + 0.49f * cos (f * half_turn)) +
              side *
                ((hazel ? -0.30f : 0.52f) * u - roll.numerical_value_in (one)));
            const auto l = light.numerical_value_in (one);
            const auto vein = 1.0f - std::abs (u);
            const auto tint = mix_rgb (base,
                                       top,
                                       (0.48f * f + 0.33f * l + 0.17f * vein) *
                                         blend_weight[one]);
            const auto ao = (0.50f + 0.26f * f + 0.22f * l) * proportion[one];
            return leaf_vertex (to, n, ao, tint, t, flank);
          };
        const auto roll = 0.28f * sin (3.f * az) * scale_factor[one];
        const auto a = vertex (zero_p, 0.f * scale_factor[one], roll);
        const auto tip = vertex (one_p, 0.f * scale_factor[one], roll);
        std::array<std::array<std::uint32_t, 3>, 3> rows {};
        for (int j = 0; j < 3; ++j) {
          // Hazel has two rounded basal lobes and a short pointed drip tip.
          constexpr std::array hazel_nodes { 0.07f, 0.41f, 0.76f };
          const auto t =
            (hazel ? hazel_nodes[j] : 0.22f + j * 0.285f) * proportion[one];
          // The shader cuts hazel's teeth out of a slightly wider blade.
          const auto w = j == 0   ? (red ? 0.58f : (hazel ? 0.86f : 0.79f))
                         : j == 1 ? 1.f
                                  : (red ? 0.83f : (hazel ? 0.80f : 0.67f));
          for (int k = -1; k <= 1; ++k)
            rows[j][k + 1] =
              vertex (t, float (k) * w * scale_factor[one], roll);
        }
        for (int k = 0; k < 2; ++k) {
          tri (a, rows[0][k], rows[0][k + 1]);
          for (int j = 0; j < 2; ++j)
            quad (
              rows[j][k], rows[j][k + 1], rows[j + 1][k], rows[j + 1][k + 1]);
          tri (rows[2][k], tip, rows[2][k + 1]);
        }
        outline (a, rows[1][0], rows[1][2]);
        outline (rows[1][0], tip, rows[1][2]);
      }

      // Dusty blue bilberries have a dark, sunken eye. Lingonberries
      // ripen in little glossy scarlet bunches at the ends of the stems.
      void berry (const position_t& centre,
                  radians_t az,
                  meters_t radius,
                  Shrub species) {
        const bool hip = species == Shrub::DogRose;
        const bool red = hip || species == Shrub::Lingonberry;
        const auto radial = direction_value (horiz_dir (az));
        const auto across = direction_value (horiz_dir (az + half_turn * 0.5f));
        const auto axis = safe_dir (radial * 0.57f + Vec3 (0, 0.82f, 0));
        const auto front = cross (across, direction_value (axis));
        const auto low =
          red ? rgb (0.36f, 0.025f, 0.041f) : rgb (0.081f, 0.073f, 0.119f);
        const auto high =
          red ? rgb (0.976f, 0.205f, 0.108f) : rgb (0.345f, 0.397f, 0.465f);
        const auto polar = radius * (hip ? 1.63f : 1.f);
        const auto south = emit (shift_pt (centre, along (axis, -polar)),
                                 safe_dir (-1.f * direction_value (axis)),
                                 0.56f * proportion[one],
                                 low,
                                 one_p,
                                 8);
        const auto eye =
          emit (shift_pt (centre, along (axis, polar * (hip ? 1.1f : 0.77f))),
                axis,
                0.76f * proportion[one],
                rgb (0.095f, 0.049f, 0.044f),
                one_p,
                8);
        constexpr int sides = 6;
        std::array<std::array<std::uint32_t, sides>, 3> rings {};
        for (int j = 0; j < 3; ++j) {
          const radians_t lat = (-0.52f + 0.86f * j) * u::rad;
          for (int k = 0; k < sides; ++k) {
            const radians_t angle = (float (k) / sides) * tau;
            const auto spoke = cos (angle) * front + sin (angle) * across;
            const auto dir =
              safe_dir (cos (lat) * spoke + sin (lat) * direction_value (axis));
            const auto color = mix_rgb (
              low,
              high,
              (j == 0 ? 0.26f : (j == 1 ? 0.85f : 1.f)) * blend_weight[one]);
            rings[j][k] =
              emit (shift_pt (centre,
                              along (dir, radius) +
                                along (axis, (polar - radius) * sin (lat))),
                    dir,
                    (0.73f + 0.12f * j) * proportion[one],
                    color,
                    one_p,
                    8);
          }
        }
        for (int k = 0; k < sides; ++k) {
          const int l = (k + 1) % sides;
          tri (south, rings[0][l], rings[0][k]);
          for (int j = 0; j < 2; ++j)
            quad (rings[j][k], rings[j][l], rings[j + 1][k], rings[j + 1][l]);
          tri (rings[2][k], rings[2][l], eye);
        }
      }

      void build_berry_bush (Shrub species) {
        const bool red = species == Shrub::Lingonberry;
        m_flex_height = 0.51f * u::m;
        const auto up = unit_direction (Vec3 (0, 1, 0));
        constexpr int canes = 7;
        const auto root = make_pt (0.f * u::m, -0.032f * u::m, 0.f * u::m);
        for (int i = 0; i < canes; ++i) {
          const radians_t yaw = (i * 2.400f + (red ? 0.64f : 0.f)) * u::rad;
          const auto out = horiz_dir (yaw);
          const auto side = horiz_dir (yaw + 0.5f * half_turn);
          const auto high = ((red ? 0.20f : 0.27f) + 0.043f * sin (1.7f * yaw) -
                             0.012f * (i % 3)) *
                            u::m;
          const auto reach =
            ((i == 0 ? 0.032f : 0.125f) + 0.038f * sin (3.4f * yaw)) * u::m;
          const auto crotch = shift_pt (
            root, along (up, high * 0.48f) + along (out, reach * 0.69f));
          const auto elbow =
            shift_pt (crotch,
                      along (up, high * 0.31f) + along (side, 0.024f * u::m) +
                        along (out, reach * 0.18f));
          const auto tip =
            shift_pt (elbow,
                      along (up, high * 0.37f) + along (out, reach * 0.13f) -
                        along (side, 0.028f * u::m));
          const auto fork =
            shift_pt (crotch,
                      along (up, high * 0.41f) + along (out, 0.059f * u::m) -
                        along (side, 0.048f * u::m));
          const auto bark = rgb (0.239f, 0.136f, 0.072f);
          const auto green = rgb (0.416f, 0.47f, 0.153f);
          add_stem ({ root, crotch, elbow, tip },
                    0.0031f * u::m,
                    0.00094f * u::m,
                    4,
                    bark,
                    green,
                    one_p,
                    true);
          add_stem ({ crotch, fork },
                    0.0019f * u::m,
                    0.00075f * u::m,
                    3,
                    bark,
                    green,
                    one_p,
                    true);
          const auto node =
            [] (const position_t& a, const position_t& b, proportion_t t) {
              return shift_pt (a, diff_pt (a, b) * t.numerical_value_in (one));
            };
          for (int j = 0; j < 13; ++j) {
            const radians_t az = yaw + (j * 2.43f + 0.34f) * u::rad;
            const auto span = (0.046f + 0.014f * cos (1.46f * az)) * u::m;
            const auto light =
              (0.53f + 0.35f * sin (1.68f * az)) * proportion[one];
            const auto lift = (0.27f + 0.58f * cos (1.35f * az)) * grade[one];
            const auto place =
              j < 4
                ? node (crotch, fork, (0.25f * j + 0.25f) * proportion[one])
                : (j < 8
                     ? node (crotch,
                             elbow,
                             ((j - 4) * 0.25f + 0.16f) * proportion[one])
                     : node (elbow, tip, (0.20f * (j - 7)) * proportion[one]));
            const bool copper = !red && (i == 2 || i == 5) && j > 9;
            broad_leaf (place, az, span, lift, light, species, copper);
          }
          if (i % 2 || i == 0) {
            const auto knot =
              red ? fork : node (elbow, tip, 0.71f * proportion[one]);
            for (int k = 0; k < (red ? 3 : 2); ++k) {
              const auto d =
                horiz_dir (yaw + (red ? 2.0944f : 3.1416f) * k * u::rad);
              const auto fruit =
                shift_pt (knot,
                          along (d, (0.007f + k * 0.002f) * u::m) +
                            along (up, (0.003f - 0.007f * k) * u::m));
              berry (fruit,
                     yaw + k * 1.03f * u::rad,
                     (red ? 0.0064f : 0.0084f) * (1.0f - k * 0.13f) * u::m,
                     species);
            }
          }
        }
      }

      // The open fields carry clumps of low willows. Several shoots
      // sprout from the same stool and fan out before turning upright.
      // Keep wood and the pointed, folded leaves on a common wind curve.
      void willow_leaf (position_t node,
                        radians_t yaw,
                        meters_t reach,
                        grade_t slope,
                        proportion_t sun,
                        bool turning) {
        const auto axis = horiz_dir (yaw);
        const auto side = horiz_dir (yaw + half_turn * 0.5f);
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto lift = slope.numerical_value_in (one);
        const auto roll = 0.49f * cos (1.69f * yaw) * grade[one];
        const auto l = sun.numerical_value_in (one);
        const auto tint = mix_rgb (
          turning ? rgb (0.32f, 0.255f, 0.075f) : rgb (0.103f, 0.217f, 0.110f),
          turning ? rgb (0.94f, 0.674f, 0.177f) : rgb (0.523f, 0.638f, 0.295f),
          sun.numerical_value_in (one) * blend_weight[one]);
        const auto vertex = [&] (proportion_t phase, int flank) {
          const auto f = phase.numerical_value_in (one);
          const auto bend = sin (half_turn * f);
          const auto u = flank * 0.213f * bend;
          const auto v = lift * f + 0.177f * bend - 0.27f * std::abs (u) +
                         roll.numerical_value_in (one) * u;
          const auto p =
            shift_pt (node,
                      along (axis, reach * f) + along (up, reach * v) +
                        along (side, reach * u));
          const auto normal = safe_dir (
            direction_value (up) -
            direction_value (axis) * (lift + 0.46f * cos (half_turn * f)) +
            direction_value (side) *
              (0.46f * flank - roll.numerical_value_in (one)));
          const auto occlusion =
            (0.44f + 0.27f * f + 0.28f * l) * proportion[one];
          const auto green = mix_rgb (
            tint,
            rgb (0.823f, 0.802f, 0.433f),
            (0.16f * f + (flank == 0 ? 0.07f : 0.0f)) * blend_weight[one]);
          return leaf_vertex (p,
                              normal,
                              occlusion,
                              green,
                              phase,
                              (bend * flank) * scale_factor[one]);
        };
        const auto base = vertex (zero_p, 0);
        const auto tip = vertex (one_p, 0);
        const auto rib = vertex (0.51f * proportion[one], 0);
        const auto end = vertex (0.78f * proportion[one], 0);
        for (const int flank : { -1, 1 }) {
          const auto heel = vertex (0.21f * proportion[one], flank);
          const auto shoulder = vertex (0.48f * proportion[one], flank);
          const auto lip = vertex (0.75f * proportion[one], flank);
          tri (base, heel, rib);
          tri (rib, heel, shoulder);
          quad (rib, shoulder, end, lip);
          tri (end, lip, tip);
          outline (base, shoulder, tip);
        }
      }

      void build_willow () {
        m_flex_height = 1.52f * u::m;
        const auto root = make_pt (0.f * u::m, -0.051f * u::m, 0.f * u::m);
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto bark = rgb (0.176f, 0.122f, 0.074f);
        const auto ochre = rgb (0.537f, 0.413f, 0.151f);
        for (int i = 0; i < 7; ++i) {
          const radians_t yaw = (0.64f + i * 2.4f) * u::rad;
          const auto out = horiz_dir (yaw);
          const auto side = horiz_dir (yaw + half_turn * 0.5f);
          const meters_t high =
            (0.73f + 0.123f * sin (1.91f * yaw) + (i < 2 ? 0.242f : 0.0f)) *
            u::m;
          const meters_t reach =
            ((i < 2 ? 0.122f : 0.333f) + 0.073f * sin (2.47f * yaw)) * u::m;
          const auto knee = shift_pt (
            root, along (out, reach * 0.51f) + along (up, high * 0.39f));
          const auto fork =
            shift_pt (knee,
                      along (out, reach * 0.39f) + along (side, 0.062f * u::m) +
                        along (up, high * 0.30f));
          const auto tip =
            shift_pt (fork,
                      along (out, reach * 0.10f) - along (side, 0.046f * u::m) +
                        along (up, high * 0.35f));
          const auto spur =
            shift_pt (knee,
                      along (out, reach * 0.58f) - along (side, 0.113f * u::m) +
                        along (up, high * 0.376f));
          add_stem ({ root, knee, fork, tip },
                    0.013f * u::m,
                    0.0019f * u::m,
                    5,
                    bark,
                    ochre,
                    one_p,
                    true);
          add_stem ({ knee, spur },
                    0.0065f * u::m,
                    0.0014f * u::m,
                    3,
                    bark,
                    ochre,
                    one_p,
                    true);
          for (int j = 0; j < 3; ++j) {
            const auto start = j == 2 ? fork : knee;
            const auto end = j == 0 ? spur : (j == 1 ? fork : tip);
            const auto twig = diff_pt (start, end);
            for (int k = 0; k < 6; ++k) {
              const radians_t az = yaw + (j * 1.548f + k * 2.40f) * u::rad;
              const auto at = shift_pt (start, twig * ((k + 1.0f) / 6.0f));
              const auto span = (0.104f + 0.025f * cos (1.364f * az)) * u::m;
              const auto tilt =
                (0.24f + 0.41f * sin (az * 1.79f) + (k == 5 ? 0.316f : 0.0f)) *
                grade[one];
              const auto sun =
                (0.382f + 0.174f * j + 0.162f * cos (1.62f * az)) *
                proportion[one];
              willow_leaf (
                at, az, span, tilt, sun, (i + 2 * j) % 4 == 0 && k > 0);
            }
          }
        }
      }

      // A narrow blade folded along its pale midrib. Rolling each blade
      // exposes alternating flashes of the scaly silver underside.
      void buckthorn_leaf (position_t bud,
                           radians_t yaw,
                           meters_t span,
                           grade_t lift) {
        const auto axis = horiz_dir (yaw);
        const auto side = horiz_dir (yaw + half_turn * 0.5f);
        const Vec3 up (0, 1, 0);
        const auto roll = sin (yaw * 2.36f) * grade[one];
        const auto silver =
          (0.48f + 0.44f * cos (1.71f * yaw)) * blend_weight[one];
        const auto tint = mix_rgb (
          rgb (0.27f, 0.45f, 0.33f), rgb (0.72f, 0.80f, 0.73f), silver);
        const auto vertex = [&] (proportion_t phase, int flank) {
          const auto t = phase.numerical_value_in (one);
          const auto width = span * 0.109f;
          const auto arch = span * (lift.numerical_value_in (one) * t +
                                    0.15f * sin (half_turn * t));
          const auto curl = width * (roll.numerical_value_in (one) * flank +
                                     0.43f * std::abs (flank));
          const auto p =
            shift_pt (bud,
                      along (axis, span * t) + along (side, width * flank) +
                        along (unit_direction (up), arch + curl));
          const auto n =
            safe_dir (up -
                      direction_value (axis) * (lift.numerical_value_in (one) +
                                                0.47f * cos (half_turn * t)) -
                      direction_value (side) *
                        (roll.numerical_value_in (one) + 0.43f * flank));
          const auto col = mix_rgb (tint,
                                    rgb (0.88f, 0.91f, 0.74f),
                                    (0.19f * t + (flank == 0 ? 0.13f : 0.f)) *
                                      blend_weight[one]);
          return leaf_vertex (p,
                              n,
                              (0.56f + 0.43f * t) * proportion[one],
                              col,
                              phase,
                              float (flank) * scale_factor[one]);
        };
        const auto base = vertex (zero_p, 0);
        const auto rib = vertex (0.52f * proportion[one], 0);
        const auto tip = vertex (one_p, 0);
        for (int flank : { -1, 1 }) {
          const auto heel = vertex (0.31f * proportion[one], flank);
          const auto lip = vertex (0.71f * proportion[one], flank);
          tri (base, heel, rib);
          tri (rib, heel, lip);
          tri (rib, lip, tip);
          outline (base, flank < 0 ? heel : lip, tip);
        }
      }

      // Berries clasp last year's wood. The darker attachment and tiny
      // brown style sit on opposite ends of the amber oval.
      std::uint32_t buckthorn_fruit (position_t bud,
                                     direction_t axis,
                                     meters_t radius,
                                     blend_weight_t gold) {
        const auto out = direction_value (axis);
        const auto right =
          direction_value (safe_dir (cross (out, Vec3 (0, 1, 0))));
        const auto up = cross (out, right);
        const auto centre = shift_pt (bud, along (axis, radius * 1.38f));
        const auto amber =
          mix_rgb (rgb (0.96f, 0.31f, 0.025f), rgb (1.f, 0.69f, 0.078f), gold);
        const auto base = emit (bud,
                                safe_dir (-1.f * out),
                                0.54f * proportion[one],
                                rgb (0.63f, 0.19f, 0.04f),
                                one_p,
                                8);
        const auto eye = emit (shift_pt (centre, along (axis, radius * 1.23f)),
                               axis,
                               one_p,
                               rgb (0.24f, 0.12f, 0.04f),
                               one_p,
                               8);
        constexpr int sides = 5;
        std::array<std::uint32_t, sides> belly, rim;
        for (int i = 0; i < sides; ++i) {
          const auto a = tau * (float (i) / sides);
          const auto spoke = right * cos (a) + up * sin (a);
          belly[i] =
            emit (shift_pt (centre, along (unit_direction (spoke), radius)),
                  unit_direction (spoke),
                  0.89f * proportion[one],
                  amber,
                  one_p,
                  8);
          rim[i] =
            emit (shift_pt (centre,
                            along (axis, radius * 1.04f) +
                              along (unit_direction (spoke), radius * 0.46f)),
                  safe_dir (out + spoke * 0.61f),
                  one_p,
                  amber,
                  one_p,
                  8);
        }
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          tri (base, belly[j], belly[i]);
          quad (belly[i], belly[j], rim[i], rim[j]);
          tri (rim[i], rim[j], eye);
        }
        return rim[2];
      }

      void build_sea_buckthorn () {
        m_flex_height = 1.45f * u::m;
        const auto root = make_pt (0.f * u::m, -0.064f * u::m, 0.f * u::m);
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto bark = rgb (0.24f, 0.19f, 0.15f);
        const auto twig = rgb (0.49f, 0.38f, 0.25f);
        constexpr auto spiral = 2.39996f * u::rad;
        for (int i = 0; i < 9; ++i) {
          const auto yaw = spiral * i;
          const auto out = horiz_dir (yaw);
          const auto side = horiz_dir (yaw + half_turn * 0.5f);
          const auto height = (0.81f - 0.047f * i + 0.12f * sin (yaw)) * u::m;
          const auto reach = (0.061f + 0.054f * i) * u::m;
          const auto knee = shift_pt (
            root, along (out, reach * 0.66f) + along (up, height * 0.43f));
          const auto fork = shift_pt (root,
                                      along (out, reach) + along (up, height) +
                                        along (side, 0.053f * u::m));
          add_stem ({ root, knee, fork },
                    0.019f * u::m,
                    0.005f * u::m,
                    5,
                    bark,
                    twig,
                    one_p);
          for (int j = 0; j < 4; ++j) {
            const auto a = yaw + (j - 1.5f) * 1.21f * u::rad;
            const auto start =
              shift_pt (knee, diff_pt (knee, fork) * (j / 3.f));
            const auto elbow =
              shift_pt (start,
                        along (horiz_dir (a), 0.14f * u::m) +
                          along (up, (0.089f + 0.037f * j) * u::m));
            const auto tip =
              shift_pt (elbow,
                        along (horiz_dir (a + 0.51f * u::rad), 0.079f * u::m) +
                          along (up, (0.19f + 0.067f * cos (a)) * u::m));
            add_stem ({ start, elbow, tip },
                      0.005f * u::m,
                      0.0005f * u::m,
                      4,
                      bark,
                      twig,
                      one_p,
                      true);
            const auto thorn =
              shift_pt (elbow,
                        along (horiz_dir (a - 0.76f * u::rad), 0.067f * u::m) +
                          along (up, 0.034f * u::m));
            add_stem ({ elbow, thorn },
                      0.0037f * u::m,
                      0.0001f * u::m,
                      3,
                      twig,
                      bark,
                      one_p,
                      true);
            for (int k = 0; k < 15; ++k) {
              const auto az = a + spiral * k;
              const auto bud =
                k < 4
                  ? shift_pt (start,
                              diff_pt (start, elbow) * (0.32f + 0.19f * k))
                  : shift_pt (elbow, diff_pt (elbow, tip) * (0.09f * (k - 4)));
              buckthorn_leaf (bud,
                              az,
                              (0.091f + 0.019f * sin (az * 1.6f)) * u::m,
                              (0.04f + 0.055f * k + 0.39f * cos (az * 1.31f)) *
                                grade[one]);
            }
            if ((i + j) % 3 == 0)
              continue;
            // At a distance keep the orange band around the shoot as a
            // single twisting strip through the outer shoulders of the fruit.
            std::array<std::uint32_t, 12> bunch;
            for (int k = 0; k < int (bunch.size ()); ++k) {
              const auto az = a + spiral * k;
              const auto bud =
                shift_pt (start, diff_pt (start, elbow) * (0.42f + k * 0.041f));
              const auto axis = safe_dir (direction_value (horiz_dir (az)) -
                                          Vec3 (0, 0.45f * cos (az - a), 0));
              bunch[k] = buckthorn_fruit (bud,
                                          axis,
                                          (0.010f + 0.0015f * cos (az)) * u::m,
                                          (0.48f + 0.45f * sin (1.34f * az)) *
                                            blend_weight[one]);
              if (k >= 2)
                outline (bunch[k - 2], bunch[k - 1], bunch[k]);
            }
          }
        }
      }

      // The older arms creep outwards under snow. Each carries a series
      // of upright points, blue in shade, with pale new needle tips.
      void build_juniper () {
        m_flex_height = 1.65f * u::m;
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto root = make_pt (0.f * u::m, -0.06f * u::m, 0.f * u::m);
        const auto wood = rgb (0.29f, 0.173f, 0.112f);
        const auto shade = rgb (0.075f, 0.182f, 0.154f);
        for (int i = 0; i < 11; ++i) {
          const auto yaw = i * 2.4f * u::rad;
          const auto out = horiz_dir (yaw);
          const auto spread = (0.09f + i * 0.064f) * u::m;
          const auto high =
            (0.96f - 0.069f * i + 0.14f * sin (1.7f * yaw)) * u::m;
          const auto knee = shift_pt (
            root, along (out, spread * 0.63f) + along (up, high * 0.35f));
          const auto tip =
            shift_pt (root, along (out, spread) + along (up, high));
          add_stem ({ root, knee, tip },
                    0.021f * u::m,
                    0.004f * u::m,
                    4,
                    wood,
                    shade,
                    one_p,
                    true);
          for (int j = 0; j < 16; ++j) {
            const auto node =
              j < 3
                ? shift_pt (root, diff_pt (root, knee) * (0.55f + j * 0.15f))
                : shift_pt (knee, diff_pt (knee, tip) * ((j - 3) / 12.f));
            const auto az = yaw + j * 2.4f * u::rad;
            const auto axis = horiz_dir (az);
            const auto rise = (0.23f + 0.085f * cos (1.17f * az)) * u::m;
            const auto shoot = along (up, rise) +
                               along (axis, (j == 15 ? 0.04f : 0.155f) * u::m);
            if ((i + 3 * j) % 8 == 0)
              berry (
                shift_pt (node, shoot * 0.41f + along (axis, 0.012f * u::m)),
                az,
                0.009f * u::m,
                Shrub::Juniper);
            const auto light =
              mix_rgb (rgb (0.26f, 0.397f, 0.344f),
                       rgb (0.545f, 0.627f, 0.424f),
                       (0.42f + 0.31f * sin (2.7f * az)) * blend_weight[one]);
            // Two folded combs around the shoot. Far away only the
            // shared point and the widest tooth of each comb survive.
            for (int k = 0; k < 2; ++k) {
              const auto face = az + k * half_turn * 0.5f;
              const auto n = horiz_dir (face);
              const auto fan = horiz_dir (face + half_turn * 0.5f);
              const auto vertex =
                [&] (proportion_t t, meters_t offset, ColorRgb c) {
                  const auto f = t.numerical_value_in (one);
                  const auto p =
                    shift_pt (node,
                              shoot * f + along (fan, offset) +
                                along (n, 0.012f * u::m * sin (half_turn * f)));
                  const auto side = scalar_value (offset / (0.085f * u::m));
                  const auto normal = direction_value (n) +
                                      Vec3 (0, f * .56f, 0) +
                                      direction_value (fan) * (side * .76f);
                  return leaf_vertex (p,
                                      safe_dir (normal),
                                      (0.49f + 0.5f * f) * proportion[one],
                                      c,
                                      t,
                                      side * scale_factor[one]);
                };
              const auto a = vertex (zero_p, 0.f * u::m, shade);
              const auto b = vertex (one_p, 0.f * u::m, light);
              constexpr int teeth = 9;
              std::array<std::uint32_t, teeth + 1> rib { a };
              for (int r = 1; r <= teeth; ++r)
                rib[r] =
                  vertex (r * 0.09f * proportion[one], 0.f * u::m, shade);
              for (int sign : { -1, 1 }) {
                // Older needles fill the centre behind this year's tips.
                const auto core =
                  vertex (0.45f * proportion[one], sign * 0.023f * u::m, shade);
                tri (a, core, b);
                for (int tooth = 0; tooth < teeth; ++tooth) {
                  const auto angle = face + sign * (tooth + 1) * 2.4f * u::rad;
                  const auto w =
                    sign * (0.067f - tooth * 0.0058f + 0.011f * sin (angle)) *
                    u::m;
                  const auto t =
                    (0.244f + 0.088f * tooth + 0.035f * cos (angle)) *
                    proportion[one];
                  const auto point = vertex (t, w, light);
                  tri (rib[tooth], point, rib[tooth + 1]);
                  if (tooth == 0)
                    outline (a, point, b);
                }
              }
            }
          }
        }
      }

      // Hazel stools send up smooth poles from a common base. Alternate
      // side shoots carry broad leaves in loose, overlapping fans.
      void build_hazel () {
        m_flex_height = 2.8f * u::m;
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto bark = rgb (0.23f, 0.184f, 0.128f);
        const auto young = rgb (0.437f, 0.396f, 0.169f);
        for (int i = 0; i < 9; ++i) {
          const auto yaw = i * 2.4f * u::rad;
          const auto out = horiz_dir (yaw);
          const auto root =
            shift_pt (make_pt (0.f * u::m, -0.09f * u::m, 0.f * u::m),
                      along (out, 0.083f * u::m));
          const auto reach = (0.12f + 0.09f * i) * u::m;
          const auto high =
            (1.94f - 0.086f * i + 0.23f * sin (1.81f * yaw)) * u::m;
          const auto fork = shift_pt (
            root, along (out, reach * 0.48f) + along (up, high * 0.41f));
          const auto head =
            shift_pt (root, along (out, reach) + along (up, high));
          add_stem ({ root, fork, head },
                    0.029f * u::m,
                    0.004f * u::m,
                    6,
                    bark,
                    young,
                    one_p);
          for (int j = 0; j < 8; ++j) {
            const auto node = shift_pt (fork, diff_pt (fork, head) * (j / 7.f));
            const auto az = yaw + (j * 2.4f + 0.9f) * u::rad;
            const auto branch =
              along (horiz_dir (az), (0.37f - j * 0.031f) * u::m) +
              along (up, (0.19f + 0.12f * cos (az * 1.6f)) * u::m);
            const auto end = shift_pt (node, branch);
            add_stem ({ node, shift_pt (node, branch * 0.52f), end },
                      0.008f * u::m,
                      0.0016f * u::m,
                      3,
                      bark,
                      young,
                      one_p,
                      true);
            // Leaves stand in two ranks along a shoot and its twiglets,
            // each a hand's breadth at most, smaller towards the tip.
            const auto rank = [&] (const position_t& from,
                                   const displacement_t& along_shoot,
                                   radians_t way,
                                   int leaves,
                                   int salt) {
              for (int k = 0; k < leaves; ++k) {
                const auto wild = [&] (auto rate) {
                  return sin ((rate * float (salt * 31 + k * 7 + i * 3 + j)) *
                              u::rad);
                };
                const auto t = (float (k) + 0.8f) / float (leaves);
                const auto angle =
                  way + ((k % 2 ? 1.f : -1.f) * (1.42f - 0.95f * t) +
                         0.24f * wild (1.93f)) *
                          u::rad;
                broad_leaf (
                  shift_pt (from, along_shoot * t),
                  angle,
                  (0.090f + 0.017f * wild (2.71f) - 0.018f * t * t) * u::m,
                  (-0.10f + 0.36f * wild (3.37f)) * grade[one],
                  (0.29f + j * 0.066f + 0.20f * wild (5.1f)) * proportion[one],
                  Shrub::Hazel,
                  (i == 6 && j < 3) || wild (7.7f) > 0.985f);
              }
            };
            rank (node, branch, az, 8, 1);
            for (int twig = 0; twig < 2; ++twig) {
              const auto way = az + (twig ? 0.92f : -0.86f) * u::rad;
              const auto fork_at =
                shift_pt (node, branch * (0.30f + 0.27f * twig));
              const auto sprig =
                along (horiz_dir (way), (0.21f - j * 0.012f) * u::m) +
                along (up, (0.035f + 0.07f * cos (way * 2.3f)) * u::m);
              add_stem ({ fork_at, shift_pt (fork_at, sprig) },
                        0.0038f * u::m,
                        0.0014f * u::m,
                        3,
                        bark,
                        young,
                        one_p,
                        true);
              rank (fork_at, sprig, way, 6, 2 + twig);
            }
          }
        }
      }

      // Long canes bow under the hips. The leaves are pinnate: two
      // opposed pairs and a terminal leaflet on a short stalk.
      void build_dog_rose () {
        m_flex_height = 1.62f * u::m;
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto root = make_pt (0.f * u::m, -0.056f * u::m, 0.f * u::m);
        const auto bark = rgb (0.328f, 0.135f, 0.076f);
        const auto shoot = rgb (0.456f, 0.494f, 0.161f);
        for (int i = 0; i < 10; ++i) {
          const auto yaw = i * 2.4f * u::rad;
          const auto out = horiz_dir (yaw);
          const auto side = horiz_dir (yaw + half_turn * 0.5f);
          const auto height =
            (1.34f - i * 0.071f + 0.14f * sin (1.53f * yaw)) * u::m;
          const auto reach = (0.27f + i * 0.067f) * u::m;
          std::vector<position_t> cane { root };
          for (int j = 1; j <= 7; ++j) {
            const auto arc = j * 0.293f * u::rad;
            const auto node =
              shift_pt (root,
                        along (out, (1.f - cos (arc)) * reach * 0.68f) +
                          along (up, height * sin (arc)) +
                          along (side, 0.083f * u::m * sin (arc * 3.7f)));
            cane.push_back (node);
            if (j < 2)
              continue;
            const auto az = yaw + (j % 2 ? 1.13f : -1.13f) * u::rad;
            const auto spur =
              along (horiz_dir (az), 0.112f * u::m) +
              along (up, (0.14f + 0.084f * sin (2.55f * az + arc)) * u::m);
            const auto end = shift_pt (node, spur);
            add_stem ({ node, shift_pt (node, spur * 0.63f), end },
                      0.004f * u::m,
                      0.0016f * u::m,
                      3,
                      bark,
                      shoot,
                      one_p,
                      true);
            for (int k = 0; k < 3; ++k) {
              const auto at = shift_pt (node, spur * (0.26f + 0.37f * k));
              const auto a = az + (2.4f * k + 0.51f * j) * u::rad;
              const auto stalk = along (horiz_dir (a), 0.091f * u::m) +
                                 along (up, 0.052f * u::m * sin (2.6f * a));
              add_stem ({ at, shift_pt (at, stalk) },
                        0.0017f * u::m,
                        0.0008f * u::m,
                        3,
                        shoot,
                        shoot,
                        one_p,
                        true);
              for (int l = 0; l < 5; ++l) {
                const auto base =
                  shift_pt (at, stalk * (0.30f + 0.35f * (l / 2)));
                const auto angle =
                  a + (l == 4 ? 0.f : (l % 2 ? 1.14f : -1.14f)) * u::rad;
                broad_leaf (base,
                            angle,
                            (l == 4 ? 0.075f : 0.061f) * u::m,
                            (0.15f + 0.63f * sin (2.6f * a)) * grade[one],
                            (0.38f + 0.19f * k) * proportion[one],
                            Shrub::DogRose,
                            j == 2 && i % 3 == 1);
              }
            }
            if ((i + j) % 3 == 0)
              for (int k : { -1, 1 }) {
                const auto a = az + k * 1.34f * u::rad;
                const auto hip =
                  shift_pt (end,
                            along (horiz_dir (a), 0.014f * u::m) +
                              along (up, 0.02f * u::m));
                berry (hip, a, 0.014f * u::m, Shrub::DogRose);
              }
          }
          add_stem (
            cane, 0.014f * u::m, 0.002f * u::m, 4, bark, shoot, one_p, true);
        }
      }

      // Work on the local tangent plane. The broken ends are lighter
      // than the outside of the twig and the fork sits off the ground.
      void fallen_branch () {
        const auto bark = rgb (0.467f, 0.371f, 0.275f);
        const auto peeled = rgb (0.634f, 0.515f, 0.39f);
        const auto stick = [&] (const std::vector<position_t>& path,
                                meters_t base,
                                meters_t tip,
                                int sides) {
          const auto start = std::uint32_t (lib.vertices.size ());
          add_stem (path, base, tip, sides, bark, peeled, zero_p);
          for (int end : { 0, 1 }) {
            const auto k = end ? path.size () - 1 : 0;
            const auto n =
              direction_of (diff_pt (path[end ? k - 1 : 1], path[k]));
            const auto core =
              emit (path[k], n, one_p, rgb (0.85f, 0.67f, 0.40f), zero_p, 0);
            const auto ring = std::uint32_t (start + k * sides);
            for (int j = 0; j < sides; ++j)
              tri (core, ring + j, ring + (j + 1) % sides);
          }
        };
        const auto a = make_pt (-0.31f * u::m, 0.013f * u::m, -0.096f * u::m);
        const auto b = make_pt (-0.17f * u::m, 0.015f * u::m, -0.024f * u::m);
        const auto c = make_pt (-0.09f * u::m, 0.022f * u::m, 0.002f * u::m);
        const auto d = make_pt (0.074f * u::m, 0.041f * u::m, 0.011f * u::m);
        const auto e = make_pt (0.23f * u::m, 0.016f * u::m, -0.027f * u::m);
        stick ({ a,
                 b,
                 c,
                 d,
                 e,
                 make_pt (0.284f * u::m, 0.005f * u::m, -0.076f * u::m) },
               0.016f * u::m,
               0.005f * u::m,
               7);
        const auto f = make_pt (0.018f * u::m, 0.023f * u::m, 0.126f * u::m);
        stick ({ c, f, make_pt (0.16f * u::m, 0.003f * u::m, 0.235f * u::m) },
               0.0092f * u::m,
               0.0027f * u::m,
               5);
        stick ({ f, make_pt (0.046f * u::m, 0.014f * u::m, 0.23f * u::m) },
               0.005f * u::m,
               0.001f * u::m,
               4);
        stick ({ d, make_pt (0.141f * u::m, 0.082f * u::m, -0.072f * u::m) },
               0.008f * u::m,
               0.004f * u::m,
               5);
        stick ({ b, make_pt (-0.106f * u::m, 0.018f * u::m, -0.103f * u::m) },
               0.005f * u::m,
               0.001f * u::m,
               4);
      }

      // Last autumn's birch leaves, curled up at the sides with a
      // crooked petiole and a sunken midrib in contact with the soil.
      void fallen_leaves () {
        for (int i = 0; i < 9; ++i) {
          const radians_t heading = i * 2.39f * u::rad;
          const radians_t az = 3.2f * sin (heading) * u::rad;
          const auto forward = horiz_dir (az);
          const auto side = horiz_dir (az + 0.5f * half_turn);
          const Vec3 lateral = direction_value (side);
          const Vec3 up (0, 1, 0);
          const auto tint = mix_rgb (rgb (0.41f, 0.253f, 0.155f),
                                     rgb (0.78f, 0.575f, 0.216f),
                                     (0.54f + 0.42f * cos (heading * 1.72f)) *
                                       blend_weight[one]);
          const auto base =
            shift_pt (make_pt (0.f * u::m, 0.003f * u::m, 0.f * u::m),
                      along (horiz_dir (heading), (0.028f * i) * u::m));
          const auto span = (0.058f + 0.016f * cos (az * 2.6f)) * u::m;
          const auto vertex = [&] (scale_factor_t ahead,
                                   scale_factor_t across,
                                   grade_t lift,
                                   proportion_t light) {
            const auto f = lift.numerical_value_in (one);
            const auto l = across.numerical_value_in (one);
            const auto p = shift_pt (
              base,
              along (forward, span * ahead.numerical_value_in (one)) +
                along (side, span * l) + along (unit_direction (up), span * f));
            const auto n = safe_dir (up - lateral * (1.9f * l) -
                                     direction_value (forward) * (f * 1.24f));
            const auto tone =
              mix_rgb (rgb (0.25f, 0.16f, 0.08f),
                       tint,
                       light.numerical_value_in (one) * blend_weight[one]);
            return emit (p, n, light, tone, zero_p, 9);
          };
          const auto centre = vertex (0.46f * scale_factor[one],
                                      0.f * scale_factor[one],
                                      0.f * grade[one],
                                      0.88f * proportion[one]);
          const auto root = vertex (0.f * scale_factor[one],
                                    0.f * scale_factor[one],
                                    0.049f * grade[one],
                                    0.56f * proportion[one]);
          const auto tip = vertex (1.f * scale_factor[one],
                                   0.047f * scale_factor[one],
                                   0.121f * grade[one],
                                   0.86f * proportion[one]);
          const auto tail = vertex (-0.29f * scale_factor[one],
                                    0.06f * scale_factor[one],
                                    0.105f * grade[one],
                                    0.72f * proportion[one]);
          for (int k : { -1, 1 }) {
            const auto foot = vertex (-0.03f * scale_factor[one],
                                      0.025f * k * scale_factor[one],
                                      0.05f * grade[one],
                                      0.68f * proportion[one]);
            tri (root, foot, tail);
            auto prev = root;
            for (int j = 0; j < 9; ++j) {
              const auto t = (j + 1) * 0.094f;
              const auto tooth = j % 2 == 0 ? 1.f : 0.77f;
              const auto edge = tooth * sin ((0.15f + t * 0.85f) * half_turn);
              const auto pt = vertex (
                t * scale_factor[one],
                k * 0.364f * edge * scale_factor[one],
                (0.059f + edge * (0.092f + 0.061f * k * sin (az))) * grade[one],
                (0.57f + 0.42f * edge) * proportion[one]);
              tri (centre, prev, pt);
              prev = pt;
            }
            tri (centre, prev, tip);
          }
        }
      }
    };

    // Group neighbouring sprays in 3D, rather than flattening the plant
    // onto a card. Partition leaf and stem triangles separately: their
    // shader attributes and their responses to wind are different.
    struct Thicket {
      const std::vector<FlowerVertex>& vertices;
      std::vector<std::uint32_t>& out;

      struct Face {
        std::array<std::uint32_t, 3> ids;
        position_t centre;
      };

      position_t point (std::uint32_t i) const {
        const auto& p = vertices[i].pos_part;
        return position (Vec3 (p[0], p[1], p[2]));
      }

      void fold (std::span<Face> group, int levels) {
        if (group.empty ())
          return;
        if (levels && group.size () >= 6) {
          // A stable tie-break matters on fans with a common stem.
          const auto order = [] (int axis) {
            return [axis] (const Face& a, const Face& b) {
              const auto x = position_value (a.centre)[axis];
              const auto y = position_value (b.centre)[axis];
              return x == y ? a.ids < b.ids : x < y;
            };
          };
          const auto extent = [&] (int axis) {
            auto [lo, hi] =
              std::minmax_element (group.begin (), group.end (), order (axis));
            return (position_value (hi->centre)[axis] -
                    position_value (lo->centre)[axis]) *
                   u::m;
          };
          const auto x = extent (0), y = extent (1), z = extent (2);
          const int axis = x > y ? (x > z ? 0 : 2) : (y > z ? 1 : 2);
          std::sort (group.begin (), group.end (), order (axis));
          const auto mid = group.size () / 2;
          fold (group.first (mid), levels - 1);
          fold (group.subspan (mid), levels - 1);
          return;
        }

        // Bound the cubic search by retaining each extreme, and a
        // spread of interior tips to give the fold some shorter spans.
        ProjectedArea target {};
        std::array<std::uint32_t, 25> tips {};
        tips.fill (group.front ().ids.front ());
        for (const auto& face : group) {
          const auto [a, b, c] = face.ids;
          const auto area = spray_area (point (a), point (b), point (c));
          for (int d = 0; d < 3; ++d) {
            target[d] += area[d];
            auto& lo = tips[2 * d];
            auto& hi = tips[2 * d + 1];
            const auto coordinate = [&] (std::uint32_t v) {
              return position_value (point (v))[d] * u::m;
            };
            for (auto v : face.ids) {
              if (coordinate (v) < coordinate (lo))
                lo = v;
              if (coordinate (v) > coordinate (hi))
                hi = v;
            }
          }
        }
        for (std::size_t k = 0; k < tips.size () - 6; ++k)
          tips[k + 6] =
            group[k * group.size () / (tips.size () - 6)].ids[k % 3];
        std::sort (tips.begin (), tips.end ());
        const auto end = std::unique (tips.begin (), tips.end ());
        fold_spray<4> (
          std::span (tips.begin (), end),
          [this] (auto i) { return point (i); },
          target,
          out,
          0.10f * proportion[one]);
      }

      void crown (FlowerMeshSlice original, Shrub species) {
        const position_t root {};
        std::vector<Face> leaves, wood;
        for (auto j = original.first_index;
             j < original.first_index + original.index_count;
             j += 3) {
          const auto a = out[j], b = out[j + 1], c = out[j + 2];
          const auto part = vertices[a].pos_part[3];
          if (part == 8)
            continue;
          auto& group = part == 7 ? leaves : wood;
          const position_t centre =
            root +
            ((point (a) - root) + (point (b) - root) + (point (c) - root)) /
              3.f;
          group.push_back ({ { a, b, c }, centre });
        }
        // At berry scale, one pair of woody fans and eight leaf sprays
        // suffice. Keep the actual foot and tip of a cane. A tiny stem
        // would otherwise contribute almost nothing to projected area.
        if (std::uint32_t (species) < first_tall) {
          const auto start = out.size ();
          fold (wood, 1);
          fold (leaves, 3);
          const auto height = [&] (std::uint32_t id) {
            return y_of (point (id));
          };
          const auto base = out.begin () + original.first_index;
          const auto [low, high] = std::minmax_element (
            base, base + original.index_count, [&] (auto a, auto b) {
              return height (a) < height (b);
            });
          for (auto offset : { low - base, high - base }) {
            const auto j = original.first_index + (offset / 3) * 3;
            const auto id = out[original.first_index + offset];
            if (std::find (out.begin () + start, out.end (), id) ==
                out.end ()) {
              const auto a = out[j], b = out[j + 1], c = out[j + 2];
              out.insert (out.end (), { a, b, c });
            }
          }
          return;
        }
        fold (wood, 3);
        fold (leaves,
              species == Shrub::Hazel || species == Shrub::Juniper ? 5 : 4);
      }
    };
  }

  FlowerMeshLibrary build_flower_meshes () {
    FlowerMeshLibrary lib {};
    lib.vertices.reserve (6500);
    lib.indices.reserve (32000);
    flower_detail::FlowerBuilder b { lib };
    CanopyVisibility canopy;

    auto record = [&] (auto sp, auto&& fn) {
      constexpr bool wet = std::is_same_v<decltype (sp), WaterPlant>;
      constexpr bool shrub = std::is_same_v<decltype (sp), Shrub>;
      constexpr auto base =
        shrub ? woodland_start : (wet ? flower_slice_count : 0u);
      constexpr auto count =
        shrub ? shrub_count : (wet ? water_plant_count : flower_species_count);
      const std::uint32_t first = std::uint32_t (lib.indices.size ());
      const auto base_vertex = std::uint32_t (lib.vertices.size ());
      b.m_outline.clear ();
      fn ();
      if constexpr (shrub)
        canopy.bake (std::span (lib.vertices).subspan (base_vertex),
                     std::span (lib.indices).subspan (first),
                     base_vertex);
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
    for (const auto berry : { Shrub::Bilberry, Shrub::Lingonberry })
      record (berry, [&] () { b.build_berry_bush (berry); });
    record (Shrub::Willow, [&] () { b.build_willow (); });
    record (Shrub::SeaBuckthorn, [&] () { b.build_sea_buckthorn (); });
    record (Shrub::Juniper, [&] () { b.build_juniper (); });
    record (Shrub::Hazel, [&] () { b.build_hazel (); });
    record (Shrub::DogRose, [&] () { b.build_dog_rose (); });
    // Twigs and leaves have a single close range. At a distance the
    // terrain keeps its own texture of needle litter, twigs and leaves.
    auto fallen = [&] (Fallen kind, auto draw) {
      const auto first = std::uint32_t (lib.indices.size ());
      (b.*draw) ();
      lib.slices[fallen_start + std::size_t (kind)] = {
        first, std::uint32_t (lib.indices.size ()) - first
      };
    };
    fallen (Fallen::Branch, &flower_detail::FlowerBuilder::fallen_branch);
    fallen (Fallen::Leaves, &flower_detail::FlowerBuilder::fallen_leaves);
    flower_detail::Thicket thicket { lib.vertices, lib.indices };
    for (auto i = 0u; i < shrub_count; ++i) {
      const auto first = std::uint32_t (lib.indices.size ());
      thicket.crown (lib.slices[woodland_start + shrub_count + i], Shrub (i));
      lib.slices[crown_start + i] = {
        first, std::uint32_t (lib.indices.size ()) - first
      };
    }
    return lib;
  }
}
