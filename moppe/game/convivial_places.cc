#include <moppe/game/convivial_places.hh>

#include <moppe/color.hh>
#include <moppe/correct_math.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>

namespace moppe::game {
  namespace {
    namespace cp {
      const direction_t k_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t k_north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

      direction_t level_dir (const direction_t& d) {
        const auto& v = direction_value (d);
        const auto flat = Vec3 (v[0], 0.0f, v[2]);
        return length2 (flat) > 1e-6f ? unit_direction (normalized (flat))
                                      : k_north;
      }

      direction_t left_of (const direction_t& forward) {
        const auto& f = direction_value (forward);
        return unit_direction (Vec3 (f[2], 0.0f, -f[0]));
      }

      direction_t from_plan (const plan_direction_t& d) {
        const auto& p = plan_value (d);
        return level_dir (unit_direction (Vec3 (p.x (), 0.0f, p.z ())));
      }

      Mat4 prop_frame (const position_t& origin,
                       const direction_t& forward,
                       scale_factor_t scale) {
        const direction_t fwd = level_dir (forward);
        const direction_t lft = left_of (fwd);
        const auto s = scale.numerical_value_in (one);
        return Mat4::translation (position_value (origin)) *
               Mat4::basis (direction_value (lft) * s,
                            direction_value (k_up) * s,
                            direction_value (fwd) * s);
      }

      void emit_tri (render::DrawList& dl,
                     const position_t& a,
                     const position_t& b,
                     const position_t& c) {
        const auto& pa = position_value (a);
        const auto& pb = position_value (b);
        const auto& pc = position_value (c);
        const auto n = cross (pb - pa, pc - pa);
        if (length2 (n) < 1e-12f)
          return;
        dl.normal (normalized (n));
        dl.vertex (pa);
        dl.vertex (pb);
        dl.vertex (pc);
      }

      position_t shift (const position_t& p, const displacement_t& d) {
        return position (position_value (p) + displacement_value (d));
      }

      // Oriented box in local prop metres, centered at `center`, with axes
      // `(ax, ay, az)` and full extents `(sx, sy, sz)`.
      void emit_box (render::DrawList& dl,
                     DisplayColor colour,
                     const position_t& center,
                     const direction_t& ax,
                     const direction_t& ay,
                     const direction_t& az,
                     const spatial_extent_t& size) {
        dl.color (colour);
        const displacement_t ex = along (ax, 0.5f * x_of (size));
        const displacement_t ey = along (ay, 0.5f * y_of (size));
        const displacement_t ez = along (az, 0.5f * z_of (size));
        const position_t v000 = shift (center, -ex - ey - ez);
        const position_t v100 = shift (center, ex - ey - ez);
        const position_t v010 = shift (center, -ex + ey - ez);
        const position_t v110 = shift (center, ex + ey - ez);
        const position_t v001 = shift (center, -ex - ey + ez);
        const position_t v101 = shift (center, ex - ey + ez);
        const position_t v011 = shift (center, -ex + ey + ez);
        const position_t v111 = shift (center, ex + ey + ez);
        dl.begin (render::Prim::Triangles);
        // +Z front, -Z back
        emit_tri (dl, v001, v101, v111);
        emit_tri (dl, v001, v111, v011);
        emit_tri (dl, v100, v000, v010);
        emit_tri (dl, v100, v010, v110);
        // +X left, -X right
        emit_tri (dl, v101, v100, v110);
        emit_tri (dl, v101, v110, v111);
        emit_tri (dl, v000, v001, v011);
        emit_tri (dl, v000, v011, v010);
        // +Y top, -Y bottom
        emit_tri (dl, v011, v111, v110);
        emit_tri (dl, v011, v110, v010);
        emit_tri (dl, v000, v100, v101);
        emit_tri (dl, v000, v101, v001);
        dl.end ();
      }

      void emit_aligned_box (render::DrawList& dl,
                             DisplayColor colour,
                             meters_t cx,
                             meters_t cy,
                             meters_t cz,
                             meters_t sx,
                             meters_t sy,
                             meters_t sz) {
        emit_box (
          dl,
          colour,
          position (Vec3 (meters_value (cx),
                          meters_value (cy),
                          meters_value (cz))),
          unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
          k_up,
          k_north,
          spatial_extent_in_metres (Vec3 (meters_value (sx),
                                          meters_value (sy),
                                          meters_value (sz))));
      }

      // Faceted N-sided vertical cylinder/prism centered at `(cx, y0..y1, cz)`.
      void emit_prism (render::DrawList& dl,
                       DisplayColor colour,
                       meters_t cx,
                       meters_t y0,
                       meters_t y1,
                       meters_t cz,
                       meters_t r_bot,
                       meters_t r_top,
                       int sides) {
        dl.color (colour);
        const position_t bot =
          position (Vec3 (meters_value (cx), meters_value (y0), meters_value (cz)));
        const position_t top =
          position (Vec3 (meters_value (cx), meters_value (y1), meters_value (cz)));
        dl.begin (render::Prim::Triangles);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (2.0f * std::numbers::pi_v<float> * static_cast<float> (i) /
             static_cast<float> (sides)) *
            u::rad;
          const radians_t a1 =
            (2.0f * std::numbers::pi_v<float> * static_cast<float> (i + 1) /
             static_cast<float> (sides)) *
            u::rad;
          const auto c0 = cr::cos (radians_value (a0));
          const auto s0 = cr::sin (radians_value (a0));
          const auto c1 = cr::cos (radians_value (a1));
          const auto s1 = cr::sin (radians_value (a1));
          const position_t b0 =
            shift (bot, displacement (c0 * r_bot, 0.0f * u::m, s0 * r_bot));
          const position_t b1 =
            shift (bot, displacement (c1 * r_bot, 0.0f * u::m, s1 * r_bot));
          const position_t t0 =
            shift (top, displacement (c0 * r_top, 0.0f * u::m, s0 * r_top));
          const position_t t1 =
            shift (top, displacement (c1 * r_top, 0.0f * u::m, s1 * r_top));
          emit_tri (dl, b0, b1, t1);
          emit_tri (dl, b0, t1, t0);
          emit_tri (dl, top, t0, t1);
          emit_tri (dl, bot, b1, b0);
        }
        dl.end ();
      }

      // ---- 1. Oriented ViewBench (faces +Z vista) ----
      void build_view_bench (render::DrawList& dl) {
        constexpr DisplayColor stone_pad { 0.50f, 0.49f, 0.46f };
        constexpr DisplayColor timber_dark { 0.31f, 0.23f, 0.16f };
        constexpr DisplayColor timber_warm { 0.48f, 0.37f, 0.25f };
        constexpr DisplayColor timber_seat { 0.54f, 0.43f, 0.30f };
        // Two heavy timber leg blocks + snug granite footings sunk below grade.
        for (const meters_t lx : { -0.78f * u::m, 0.78f * u::m }) {
          emit_aligned_box (dl,
                            stone_pad,
                            lx,
                            -0.22f * u::m,
                            0.0f * u::m,
                            0.24f * u::m,
                            0.52f * u::m,
                            0.56f * u::m);
          emit_aligned_box (dl,
                            timber_dark,
                            lx,
                            0.08f * u::m,
                            0.0f * u::m,
                            0.14f * u::m,
                            0.74f * u::m,
                            0.46f * u::m);
          // Slightly reclined backrest stanchion on -Z side.
          const direction_t lean_up =
            unit_direction (normalized (Vec3 (0.0f, 0.96f, -0.26f)));
          const direction_t lean_fwd =
            unit_direction (normalized (Vec3 (0.0f, 0.26f, 0.96f)));
          emit_box (
            dl,
            timber_dark,
            position (Vec3 (meters_value (lx), 0.66f, -0.25f)),
            unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
            lean_up,
            lean_fwd,
            spatial_extent_in_metres (Vec3 (0.10f, 0.56f, 0.09f)));
        }
        // Under-seat stretcher beam.
        emit_aligned_box (dl,
                          timber_dark,
                          0.0f * u::m,
                          0.26f * u::m,
                          -0.02f * u::m,
                          1.60f * u::m,
                          0.10f * u::m,
                          0.10f * u::m);
        // Thick two-plank Nordic timber seat.
        emit_aligned_box (dl,
                          timber_seat,
                          0.0f * u::m,
                          0.46f * u::m,
                          0.11f * u::m,
                          2.02f * u::m,
                          0.07f * u::m,
                          0.21f * u::m);
        emit_aligned_box (dl,
                          timber_warm,
                          0.0f * u::m,
                          0.46f * u::m,
                          -0.12f * u::m,
                          2.02f * u::m,
                          0.07f * u::m,
                          0.21f * u::m);
        // Wide backrest plank facing +Z vista.
        const direction_t lean_up =
          unit_direction (normalized (Vec3 (0.0f, 0.96f, -0.26f)));
        const direction_t lean_fwd =
          unit_direction (normalized (Vec3 (0.0f, 0.26f, 0.96f)));
        emit_box (dl,
                  timber_seat,
                  position (Vec3 (0.0f, 0.84f, -0.28f)),
                  unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
                  lean_up,
                  lean_fwd,
                  spatial_extent_in_metres (Vec3 (2.02f, 0.24f, 0.06f)));
        // Small overlook bollard post beside the bench.
        emit_aligned_box (dl,
                          timber_dark,
                          -1.26f * u::m,
                          0.34f * u::m,
                          0.08f * u::m,
                          0.14f * u::m,
                          1.16f * u::m,
                          0.14f * u::m);
      }

      // ---- 2. Sheltered Campsite (vindskydd lean-to + fire ring + bench) ----
      void build_campsite (render::DrawList& dl) {
        constexpr DisplayColor log_dark { 0.30f, 0.22f, 0.15f };
        constexpr DisplayColor log_mid { 0.44f, 0.33f, 0.22f };
        constexpr DisplayColor deck_pine { 0.55f, 0.44f, 0.30f };
        constexpr DisplayColor roof_tar { 0.19f, 0.17f, 0.15f };
        constexpr DisplayColor stone_col { 0.52f, 0.50f, 0.47f };
        constexpr DisplayColor birch_bark { 0.78f, 0.75f, 0.69f };
        // Foundation plinth + elevated sleeping deck centered at z = -2.6 m.
        emit_aligned_box (dl,
                          log_dark,
                          0.0f * u::m,
                          -0.15f * u::m,
                          -2.60f * u::m,
                          3.20f * u::m,
                          0.58f * u::m,
                          2.10f * u::m);
        emit_aligned_box (dl,
                          deck_pine,
                          0.0f * u::m,
                          0.20f * u::m,
                          -2.55f * u::m,
                          3.28f * u::m,
                          0.12f * u::m,
                          2.20f * u::m);
        // Four sturdy corner posts sunk deep into terrain.
        for (const meters_t px : { -1.52f * u::m, 1.52f * u::m }) {
          emit_aligned_box (dl,
                            log_dark,
                            px,
                            0.95f * u::m,
                            -1.58f * u::m,
                            0.16f * u::m,
                            2.50f * u::m,
                            0.16f * u::m);
          emit_aligned_box (dl,
                            log_dark,
                            px,
                            0.62f * u::m,
                            -3.58f * u::m,
                            0.16f * u::m,
                            1.85f * u::m,
                            0.16f * u::m);
        }
        // Stacked timber back wall + half side wind-baffles.
        for (int row = 0; row < 6; ++row) {
          const meters_t y = (0.36f + 0.19f * static_cast<float> (row)) * u::m;
          const DisplayColor c = (row % 2 == 0) ? log_mid : log_dark;
          emit_aligned_box (dl,
                            c,
                            0.0f * u::m,
                            y,
                            -3.58f * u::m,
                            3.12f * u::m,
                            0.18f * u::m,
                            0.16f * u::m);
          for (const meters_t sx : { -1.52f * u::m, 1.52f * u::m })
            emit_aligned_box (dl,
                              c,
                              sx,
                              y,
                              -2.75f * u::m,
                              0.15f * u::m,
                              0.18f * u::m,
                              1.65f * u::m);
        }
        // Sloped Nordic shingled lean-to roof (higher toward +Z fire ring).
        const direction_t roof_up =
          unit_direction (normalized (Vec3 (0.0f, 0.94f, -0.34f)));
        const direction_t roof_fwd =
          unit_direction (normalized (Vec3 (0.0f, 0.34f, 0.94f)));
        emit_box (dl,
                  roof_tar,
                  position (Vec3 (0.0f, 1.90f, -2.56f)),
                  unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
                  roof_up,
                  roof_fwd,
                  spatial_extent_in_metres (Vec3 (3.76f, 0.16f, 2.75f)));
        // Front fascia beam under roof overhang.
        emit_aligned_box (dl,
                          log_dark,
                          0.0f * u::m,
                          2.14f * u::m,
                          -1.56f * u::m,
                          3.42f * u::m,
                          0.14f * u::m,
                          0.14f * u::m);
        // Split-log bench on far side of fire ring (z = +1.75 m).
        for (const meters_t bx : { -0.72f * u::m, 0.72f * u::m })
          emit_prism (dl,
                      log_dark,
                      bx,
                      -0.30f * u::m,
                      0.34f * u::m,
                      1.75f * u::m,
                      0.14f * u::m,
                      0.13f * u::m,
                      7);
        emit_aligned_box (dl,
                          deck_pine,
                          0.0f * u::m,
                          0.39f * u::m,
                          1.75f * u::m,
                          1.88f * u::m,
                          0.12f * u::m,
                          0.32f * u::m);
        // Stacked split birch firewood pile tucked beside the shelter.
        for (int row = 0; row < 3; ++row)
          for (int col = 0; col < 3; ++col)
            emit_aligned_box (
              dl,
              (row + col) % 2 == 0 ? birch_bark : deck_pine,
              (1.96f + 0.14f * static_cast<float> (col)) * u::m,
              (0.10f + 0.13f * static_cast<float> (row)) * u::m,
              -2.35f * u::m,
              0.12f * u::m,
              0.11f * u::m,
              0.56f * u::m);
        // Low granite stepping stones between shelter and fire ring.
        for (const meters_t sz : { -1.05f * u::m, -0.58f * u::m })
          emit_prism (dl,
                      stone_col,
                      0.0f * u::m,
                      -0.18f * u::m,
                      0.04f * u::m,
                      sz,
                      0.32f * u::m,
                      0.29f * u::m,
                      6);
      }

      // ---- 3. Village / Crossroads Fountain ----
      void build_fountain (render::DrawList& dl) {
        constexpr DisplayColor granite_dark { 0.44f, 0.44f, 0.42f };
        constexpr DisplayColor granite_light { 0.62f, 0.61f, 0.58f };
        constexpr DisplayColor water_col { 0.16f, 0.56f, 0.72f };
        constexpr DisplayColor iron_col { 0.18f, 0.19f, 0.20f };
        // Stepped octagonal stone apron plinth sunk into slope.
        emit_prism (dl,
                    granite_dark,
                    0.0f * u::m,
                    -0.45f * u::m,
                    0.12f * u::m,
                    0.0f * u::m,
                    2.05f * u::m,
                    1.98f * u::m,
                    8);
        // Lower solid stone basin base.
        emit_prism (dl,
                    granite_light,
                    0.0f * u::m,
                    0.10f * u::m,
                    0.46f * u::m,
                    0.0f * u::m,
                    1.66f * u::m,
                    1.62f * u::m,
                    8);
        // Open alpine-teal water pool recessed inside the octagonal curb.
        emit_prism (dl,
                    water_col,
                    0.0f * u::m,
                    0.44f * u::m,
                    0.56f * u::m,
                    0.0f * u::m,
                    1.44f * u::m,
                    1.44f * u::m,
                    8);
        // Eight perimeter granite curb segments forming the open basin rim.
        const direction_t up_y = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        for (int i = 0; i < 8; ++i) {
          const radians_t a = (2.0f * std::numbers::pi_v<float> *
                               (static_cast<float> (i) + 0.5f) / 8.0f) *
                              u::rad;
          const auto ca = cr::cos (radians_value (a));
          const auto sa = cr::sin (radians_value (a));
          const direction_t out_dir = unit_direction (Vec3 (ca, 0.0f, sa));
          const direction_t tan_dir = unit_direction (Vec3 (-sa, 0.0f, ca));
          emit_box (dl,
                    granite_light,
                    position (Vec3 (ca * 1.48f, 0.56f, sa * 1.48f)),
                    tan_dir,
                    up_y,
                    out_dir,
                    spatial_extent_in_metres (Vec3 (1.28f, 0.24f, 0.24f)));
          emit_box (dl,
                    granite_dark,
                    position (Vec3 (ca * 1.50f, 0.69f, sa * 1.50f)),
                    tan_dir,
                    up_y,
                    out_dir,
                    spatial_extent_in_metres (Vec3 (1.34f, 0.06f, 0.29f)));
        }
        // Central carved stone column + cap + iron water spouts.
        emit_prism (dl,
                    granite_dark,
                    0.0f * u::m,
                    0.10f * u::m,
                    1.36f * u::m,
                    0.0f * u::m,
                    0.38f * u::m,
                    0.28f * u::m,
                    8);
        emit_prism (dl,
                    granite_light,
                    0.0f * u::m,
                    1.34f * u::m,
                    1.52f * u::m,
                    0.0f * u::m,
                    0.42f * u::m,
                    0.22f * u::m,
                    8);
        emit_aligned_box (dl,
                          iron_col,
                          0.0f * u::m,
                          1.12f * u::m,
                          0.0f * u::m,
                          1.08f * u::m,
                          0.07f * u::m,
                          0.07f * u::m);
        emit_aligned_box (dl,
                          iron_col,
                          0.0f * u::m,
                          1.12f * u::m,
                          0.0f * u::m,
                          0.07f * u::m,
                          0.07f * u::m,
                          1.08f * u::m);
      }

      // ---- 4. Sunlit Convivial Garden ----
      void build_garden (render::DrawList& dl) {
        constexpr DisplayColor rail_wood { 0.43f, 0.34f, 0.24f };
        constexpr DisplayColor bed_wood { 0.34f, 0.25f, 0.17f };
        constexpr DisplayColor rich_soil { 0.21f, 0.16f, 0.12f };
        constexpr DisplayColor herb_green { 0.25f, 0.45f, 0.22f };
        constexpr DisplayColor sage_green { 0.35f, 0.52f, 0.29f };
        constexpr DisplayColor stone_step { 0.56f, 0.55f, 0.51f };
        constexpr std::array<DisplayColor, 4> blooms { {
          { 0.90f, 0.68f, 0.16f },
          { 0.55f, 0.34f, 0.72f },
          { 0.85f, 0.30f, 0.22f },
          { 0.93f, 0.90f, 0.80f },
        } };
        // Rustic split-rail corner & intermediate posts on 7.2 x 7.2 m square
        // with open entry on +Z.
        const std::array<std::array<meters_t, 2>, 9> posts { {
          { -3.6f * u::m, -3.6f * u::m },
          { 0.0f * u::m, -3.6f * u::m },
          { 3.6f * u::m, -3.6f * u::m },
          { -3.6f * u::m, 0.0f * u::m },
          { 3.6f * u::m, 0.0f * u::m },
          { -3.6f * u::m, 3.6f * u::m },
          { -1.2f * u::m, 3.6f * u::m },
          { 1.2f * u::m, 3.6f * u::m },
          { 3.6f * u::m, 3.6f * u::m },
        } };
        for (const auto& pt : posts)
          emit_aligned_box (dl,
                            bed_wood,
                            pt[0],
                            0.28f * u::m,
                            pt[1],
                            0.12f * u::m,
                            1.36f * u::m,
                            0.12f * u::m);
        for (const meters_t ry : { 0.44f * u::m, 0.82f * u::m }) {
          // Back rail (-Z)
          emit_aligned_box (dl,
                            rail_wood,
                            0.0f * u::m,
                            ry,
                            -3.6f * u::m,
                            7.2f * u::m,
                            0.08f * u::m,
                            0.06f * u::m);
          // Side rails (-X, +X)
          for (const meters_t sx : { -3.6f * u::m, 3.6f * u::m })
            emit_aligned_box (dl,
                              rail_wood,
                              sx,
                              ry,
                              0.0f * u::m,
                              0.06f * u::m,
                              0.08f * u::m,
                              7.2f * u::m);
          // Front rails flanking open entry gap (+Z)
          for (const meters_t fx : { -2.4f * u::m, 2.4f * u::m })
            emit_aligned_box (dl,
                              rail_wood,
                              fx,
                              ry,
                              3.6f * u::m,
                              2.4f * u::m,
                              0.08f * u::m,
                              0.06f * u::m);
        }
        // Four raised timber planter beds with foliage & blooms.
        int b_idx = 0;
        for (const meters_t bx : { -1.85f * u::m, 1.85f * u::m }) {
          for (const meters_t bz : { -1.55f * u::m, 1.45f * u::m }) {
            emit_aligned_box (dl,
                              bed_wood,
                              bx,
                              0.04f * u::m,
                              bz,
                              2.30f * u::m,
                              0.64f * u::m,
                              1.40f * u::m);
            emit_aligned_box (dl,
                              rich_soil,
                              bx,
                              0.34f * u::m,
                              bz,
                              2.10f * u::m,
                              0.10f * u::m,
                              1.20f * u::m);
            for (int k = -1; k <= 1; ++k) {
              const meters_t ox = bx + static_cast<float> (k) * 0.62f * u::m;
              emit_prism (dl,
                          (k + b_idx) % 2 == 0 ? herb_green : sage_green,
                          ox,
                          0.36f * u::m,
                          0.62f * u::m,
                          bz,
                          0.34f * u::m,
                          0.16f * u::m,
                          6);
              emit_prism (
                dl,
                blooms[static_cast<std::size_t> ((b_idx + k + 4) % 4)],
                ox,
                0.56f * u::m,
                0.70f * u::m,
                bz + (k % 2 == 0 ? 0.10f : -0.10f) * u::m,
                0.15f * u::m,
                0.08f * u::m,
                5);
            }
            ++b_idx;
          }
        }
        // Stone stepping path down the central cross-walk.
        for (int s = -2; s <= 3; ++s)
          emit_prism (dl,
                      stone_step,
                      0.0f * u::m,
                      -0.16f * u::m,
                      0.04f * u::m,
                      static_cast<float> (s) * 1.05f * u::m,
                      0.38f * u::m,
                      0.35f * u::m,
                      6);
      }

      // ---- 5. Trailhead Noticeboard & Map Shelter ----
      void build_trailhead (render::DrawList& dl) {
        constexpr DisplayColor post_wood { 0.30f, 0.22f, 0.15f };
        constexpr DisplayColor frame_wood { 0.45f, 0.34f, 0.23f };
        constexpr DisplayColor map_paper { 0.90f, 0.87f, 0.78f };
        constexpr DisplayColor map_route { 0.76f, 0.22f, 0.16f };
        constexpr DisplayColor roof_col { 0.20f, 0.18f, 0.16f };
        // Two sturdy main posts + two flanking bollards.
        for (const meters_t px : { -0.95f * u::m, 0.95f * u::m })
          emit_aligned_box (dl,
                            post_wood,
                            px,
                            0.95f * u::m,
                            0.0f * u::m,
                            0.16f * u::m,
                            2.90f * u::m,
                            0.16f * u::m);
        for (const meters_t bx : { -2.05f * u::m, 2.05f * u::m })
          emit_aligned_box (dl,
                            post_wood,
                            bx,
                            0.28f * u::m,
                            0.12f * u::m,
                            0.18f * u::m,
                            1.25f * u::m,
                            0.18f * u::m);
        // Framed noticeboard housing + parchment map panel on both faces.
        emit_aligned_box (dl,
                          frame_wood,
                          0.0f * u::m,
                          1.58f * u::m,
                          0.0f * u::m,
                          1.86f * u::m,
                          1.14f * u::m,
                          0.12f * u::m);
        emit_aligned_box (dl,
                          map_paper,
                          0.0f * u::m,
                          1.58f * u::m,
                          0.0f * u::m,
                          1.64f * u::m,
                          0.94f * u::m,
                          0.14f * u::m);
        constexpr DisplayColor map_header { 0.22f, 0.28f, 0.24f };
        constexpr DisplayColor map_forest { 0.62f, 0.72f, 0.54f };
        constexpr DisplayColor map_water { 0.30f, 0.56f, 0.76f };
        constexpr DisplayColor map_road { 0.86f, 0.72f, 0.36f };
        // Stylized Nordic ledkarta trail map graphic on both faces.
        emit_aligned_box (dl,
                          map_header,
                          0.0f * u::m,
                          1.96f * u::m,
                          0.0f * u::m,
                          1.52f * u::m,
                          0.11f * u::m,
                          0.146f * u::m);
        emit_aligned_box (dl,
                          map_forest,
                          -0.34f * u::m,
                          1.54f * u::m,
                          0.0f * u::m,
                          0.72f * u::m,
                          0.58f * u::m,
                          0.144f * u::m);
        emit_aligned_box (dl,
                          map_water,
                          0.42f * u::m,
                          1.46f * u::m,
                          0.0f * u::m,
                          0.52f * u::m,
                          0.42f * u::m,
                          0.145f * u::m);
        emit_aligned_box (dl,
                          map_road,
                          0.0f * u::m,
                          1.48f * u::m,
                          0.0f * u::m,
                          1.38f * u::m,
                          0.05f * u::m,
                          0.149f * u::m);
        emit_aligned_box (dl,
                          map_route,
                          -0.22f * u::m,
                          1.66f * u::m,
                          0.0f * u::m,
                          0.78f * u::m,
                          0.045f * u::m,
                          0.152f * u::m);
        emit_aligned_box (dl,
                          map_route,
                          0.18f * u::m,
                          1.56f * u::m,
                          0.0f * u::m,
                          0.045f * u::m,
                          0.26f * u::m,
                          0.152f * u::m);
        emit_aligned_box (dl,
                          map_route,
                          -0.10f * u::m,
                          1.48f * u::m,
                          0.0f * u::m,
                          0.10f * u::m,
                          0.10f * u::m,
                          0.156f * u::m);
        // Pitched double-slope gable shingle roof.
        const direction_t f_up =
          unit_direction (normalized (Vec3 (0.0f, 0.85f, 0.52f)));
        const direction_t f_fwd =
          unit_direction (normalized (Vec3 (0.0f, -0.52f, 0.85f)));
        emit_box (dl,
                  roof_col,
                  position (Vec3 (0.0f, 2.48f, 0.28f)),
                  unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
                  f_up,
                  f_fwd,
                  spatial_extent_in_metres (Vec3 (2.48f, 0.12f, 0.78f)));
        const direction_t b_up =
          unit_direction (normalized (Vec3 (0.0f, 0.85f, -0.52f)));
        const direction_t b_fwd =
          unit_direction (normalized (Vec3 (0.0f, 0.52f, 0.85f)));
        emit_box (dl,
                  roof_col,
                  position (Vec3 (0.0f, 2.48f, -0.28f)),
                  unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
                  b_up,
                  b_fwd,
                  spatial_extent_in_metres (Vec3 (2.48f, 0.12f, 0.78f)));
      }

      // ---- 6. Stacked Granite Waypoint / Pass / Summit Cairn ----
      void build_cairn_prop (render::DrawList& dl) {
        constexpr std::array<DisplayColor, 5> stones { {
          { 0.52f, 0.51f, 0.47f },
          { 0.58f, 0.57f, 0.51f },
          { 0.49f, 0.51f, 0.45f },
          { 0.62f, 0.60f, 0.55f },
          { 0.76f, 0.74f, 0.68f },
        } };
        // Broad dry-stone base sunk into terrain + tapered stacked courses.
        emit_prism (dl,
                    stones[0],
                    0.0f * u::m,
                    -0.35f * u::m,
                    0.34f * u::m,
                    0.0f * u::m,
                    0.68f * u::m,
                    0.56f * u::m,
                    7);
        emit_prism (dl,
                    stones[1],
                    0.03f * u::m,
                    0.30f * u::m,
                    0.62f * u::m,
                    -0.02f * u::m,
                    0.50f * u::m,
                    0.42f * u::m,
                    7);
        emit_prism (dl,
                    stones[2],
                    -0.02f * u::m,
                    0.58f * u::m,
                    0.88f * u::m,
                    0.03f * u::m,
                    0.38f * u::m,
                    0.30f * u::m,
                    6);
        emit_prism (dl,
                    stones[3],
                    0.01f * u::m,
                    0.84f * u::m,
                    1.10f * u::m,
                    -0.01f * u::m,
                    0.26f * u::m,
                    0.20f * u::m,
                    6);
        // Pale quartz-flecked summit capstone.
        emit_prism (dl,
                    stones[4],
                    0.0f * u::m,
                    1.06f * u::m,
                    1.28f * u::m,
                    0.0f * u::m,
                    0.18f * u::m,
                    0.10f * u::m,
                    5);
      }

      render::MeshPtr bake_archetype (render::Renderer& renderer,
                                      ConvivialPropKind kind) {
        render::DrawList dl;
        render::DrawState solid;
        solid.cull = false;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);
        switch (kind) {
        case ConvivialPropKind::ViewBench:
          build_view_bench (dl);
          break;
        case ConvivialPropKind::Campsite:
          build_campsite (dl);
          break;
        case ConvivialPropKind::Fountain:
          build_fountain (dl);
          break;
        case ConvivialPropKind::Garden:
          build_garden (dl);
          break;
        case ConvivialPropKind::Trailhead:
          build_trailhead (dl);
          break;
        case ConvivialPropKind::Cairn:
          build_cairn_prop (dl);
          break;
        case ConvivialPropKind::Count:
          break;
        }
        dl.state (render::DrawState ());
        return dl.empty () ? render::MeshPtr {} : renderer.create_mesh (dl);
      }

      void add_prop_colliders (const ConvivialProp& prop,
                               const Mat4& frame,
                               std::vector<mov::Trunk>& out) {
        const auto add_post = [&] (meters_t lx,
                                   meters_t lz,
                                   meters_t radius,
                                   meters_t height) {
          mov::Trunk t;
          t.root = position (frame.transform_point (
            Vec3 (meters_value (lx), -0.35f, meters_value (lz))));
          t.axis = k_up;
          t.height = height;
          t.radius = radius;
          out.push_back (t);
        };
        switch (prop.kind) {
        case ConvivialPropKind::ViewBench:
          add_post (-0.65f * u::m, 0.0f * u::m, 0.42f * u::m, 1.0f * u::m);
          add_post (0.65f * u::m, 0.0f * u::m, 0.42f * u::m, 1.0f * u::m);
          break;
        case ConvivialPropKind::Campsite:
          add_post (-1.45f * u::m, -1.6f * u::m, 0.25f * u::m, 2.3f * u::m);
          add_post (1.45f * u::m, -1.6f * u::m, 0.25f * u::m, 2.3f * u::m);
          add_post (-1.45f * u::m, -3.5f * u::m, 0.25f * u::m, 1.9f * u::m);
          add_post (0.0f * u::m, -3.5f * u::m, 0.45f * u::m, 1.9f * u::m);
          add_post (1.45f * u::m, -3.5f * u::m, 0.25f * u::m, 1.9f * u::m);
          add_post (0.0f * u::m, 1.75f * u::m, 0.35f * u::m, 0.65f * u::m);
          break;
        case ConvivialPropKind::Fountain:
          add_post (0.0f * u::m, 0.0f * u::m, 1.62f * u::m, 1.4f * u::m);
          break;
        case ConvivialPropKind::Garden:
          for (const meters_t gx : { -3.6f * u::m, 3.6f * u::m })
            for (const meters_t gz : { -3.6f * u::m, 3.6f * u::m })
              add_post (gx, gz, 0.25f * u::m, 1.2f * u::m);
          break;
        case ConvivialPropKind::Trailhead:
          add_post (-0.95f * u::m, 0.0f * u::m, 0.22f * u::m, 2.4f * u::m);
          add_post (0.95f * u::m, 0.0f * u::m, 0.22f * u::m, 2.4f * u::m);
          break;
        case ConvivialPropKind::Cairn:
          add_post (0.0f * u::m, 0.0f * u::m, 0.60f * u::m, 1.3f * u::m);
          break;
        case ConvivialPropKind::Count:
          break;
        }
      }

      square_meters_t dist2 (const position_t& a, const position_t& b) {
        const displacement_t d = a - b;
        return dot (d, d);
      }

      bool site_dry_and_clear (const PlaceGround& ground,
                               plan_position_t at,
                               meters_t pad_radius,
                               meters_t max_relief,
                               bool allow_near_road) {
        if (!ground.ground || !ground.water)
          return false;
        const terrain::SurfaceElevation h0 = ground.ground (at);
        if (ground.water (at) >= h0 - 0.15f * u::m)
          return false;
        if (ground.roads && !allow_near_road) {
          const terrain::RoadSample rs = ground.roads->nearest (at);
          if (rs.found && rs.kind == terrain::Road::Kind::Road &&
              abs (rs.across) <
                rs.half_width + rs.shoulder + pad_radius * 0.65f)
            return false;
        }
        terrain::SurfaceElevation lo = h0;
        terrain::SurfaceElevation hi = h0;
        for (int k = 0; k < 4; ++k) {
          const radians_t ang =
            (0.5f * std::numbers::pi_v<float> * static_cast<float> (k)) *
            u::rad;
          const plan_position_t p =
            at + plan_displacement (
                   cr::cos (radians_value (ang)) * pad_radius,
                   cr::sin (radians_value (ang)) * pad_radius);
          const terrain::SurfaceElevation hp = ground.ground (p);
          if (ground.water (p) >= hp - 0.05f * u::m)
            return false;
          lo = std::min (lo, hp);
          hi = std::max (hi, hp);
        }
        return quantity_cast<isq::height> (hi - lo) <= max_relief;
      }
    } // namespace cp
  } // namespace

  ConvivialPlacesPlan plan_convivial_places (const terrain::RouteGraph& graph,
                                             const PlaceGround& ground,
                                             std::uint32_t seed) {
    using namespace cp;
    ConvivialPlacesPlan plan;
    plan.period = ground.period;
    if (graph.places.empty () || !ground.ground || !ground.water)
      return plan;

    std::array<std::size_t, convivial_prop_kind_count> counts {};
    bool skipped_starter_trailhead = false;
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const terrain::RoutePlace& p = graph.places[i];
      ConvivialProp prop;
      meters_t pad = 1.5f * u::m;
      meters_t max_rel = 1.2f * u::m;
      bool want = false;
      bool allow_near_road = false;

      switch (p.kind) {
      case terrain::PlaceKind::ViewBench:
        prop.kind = ConvivialPropKind::ViewBench;
        prop.clearing_radius = 3.6f * u::m;
        prop.reach = 280.0f * u::m;
        pad = 1.2f * u::m;
        max_rel = 0.85f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Campsite:
        prop.kind = ConvivialPropKind::Campsite;
        prop.clearing_radius = 6.8f * u::m;
        prop.reach = 450.0f * u::m;
        pad = 3.2f * u::m;
        max_rel = 1.15f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Fountain:
        prop.kind = ConvivialPropKind::Fountain;
        prop.clearing_radius = 4.6f * u::m;
        prop.reach = 360.0f * u::m;
        pad = 2.1f * u::m;
        max_rel = 0.75f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Garden:
        prop.kind = ConvivialPropKind::Garden;
        prop.clearing_radius = 6.5f * u::m;
        prop.reach = 400.0f * u::m;
        pad = 3.6f * u::m;
        max_rel = 1.10f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Trailhead:
        // The first Trailhead is the main depot/base station; place kiosks at
        // emergent modal-seam trailheads along roads.
        if (!skipped_starter_trailhead && !p.emergent) {
          skipped_starter_trailhead = true;
          break;
        }
        prop.kind = ConvivialPropKind::Trailhead;
        prop.clearing_radius = 4.6f * u::m;
        prop.reach = 380.0f * u::m;
        pad = 1.6f * u::m;
        max_rel = 0.95f * u::m;
        allow_near_road = true;
        want = true;
        break;
      case terrain::PlaceKind::Pass:
      case terrain::PlaceKind::Summit:
      case terrain::PlaceKind::Waypoint:
        prop.kind = ConvivialPropKind::Cairn;
        prop.scale = (p.kind == terrain::PlaceKind::Waypoint ? 0.78f : 1.15f) *
                     scale_factor[one];
        prop.clearing_radius = 2.8f * u::m;
        prop.reach = 420.0f * u::m;
        pad = 0.9f * u::m;
        max_rel = 1.10f * u::m;
        want = true;
        break;
      default:
        break;
      }
      if (!want)
        continue;

      plan_position_t at = p.at;
      // Nudge modal-seam Trailhead kiosks off the road carriageway onto the
      // right verge facing the road.
      direction_t fwd = p.has_facing ? from_plan (p.facing) : k_north;
      if (!p.has_facing) {
        const radians_t yaw =
          (2.0f * std::numbers::pi_v<float> *
           static_cast<float> (((seed ^ static_cast<std::uint32_t> (i * 2654435761u)) >> 8) & 1023u) /
           1024.0f) *
          u::rad;
        fwd = unit_direction (
          Vec3 (cr::cos (radians_value (yaw)), 0.0f, cr::sin (radians_value (yaw))));
      }
      if (ground.roads) {
        const terrain::RoadSample rs = ground.roads->nearest (at);
        if (rs.found && rs.kind == terrain::Road::Kind::Road) {
          const meters_t safe = rs.half_width + rs.shoulder + 2.4f * u::m;
          if (abs (rs.across) < safe) {
            const direction_t road_dir = from_plan (rs.direction);
            const direction_t side = left_of (road_dir);
            const auto sign = rs.across >= 0.0f * u::m ? 1.0f : -1.0f;
            const meters_t shift = safe - abs (rs.across) + 0.5f * u::m;
            at = at + plan_displacement (
                        direction_value (side)[0] * sign * shift,
                        direction_value (side)[2] * sign * shift);
            if (prop.kind == ConvivialPropKind::Trailhead)
              fwd = unit_direction (-direction_value (side) * sign);
          }
        }
      }

      if (!site_dry_and_clear (ground, at, pad, max_rel, allow_near_road))
        continue;

      const terrain::SurfaceElevation elev = ground.ground (at);
      prop.at = at_height (at, terrain::surface_elevation_value (elev) * u::m);
      prop.forward = level_dir (fwd);
      if (prop.kind == ConvivialPropKind::Campsite)
        plan.campsite_hearths.push_back (prop.at);
      ++counts[static_cast<std::size_t> (prop.kind)];
      plan.props.push_back (prop);
    }

    if (!plan.props.empty ()) {
      std::cerr << "moppe: convivial places: "
                << counts[static_cast<std::size_t> (ConvivialPropKind::ViewBench)]
                << " view benches, "
                << counts[static_cast<std::size_t> (ConvivialPropKind::Campsite)]
                << " sheltered campsites, "
                << counts[static_cast<std::size_t> (ConvivialPropKind::Fountain)]
                << " fountains, "
                << counts[static_cast<std::size_t> (ConvivialPropKind::Garden)]
                << " gardens, "
                << counts[static_cast<std::size_t> (ConvivialPropKind::Trailhead)]
                << " trailhead kiosks, "
                << counts[static_cast<std::size_t> (ConvivialPropKind::Cairn)]
                << " cairns" << std::endl;
      std::array<bool, convivial_prop_kind_count> logged {};
      for (const ConvivialProp& p : plan.props) {
        const std::size_t ki = static_cast<std::size_t> (p.kind);
        if (ki >= convivial_prop_kind_count || logged[ki])
          continue;
        logged[ki] = true;
        const char* label = "cairn";
        switch (p.kind) {
          case ConvivialPropKind::ViewBench: label = "view bench"; break;
          case ConvivialPropKind::Campsite: label = "campsite"; break;
          case ConvivialPropKind::Fountain: label = "fountain"; break;
          case ConvivialPropKind::Garden: label = "garden"; break;
          case ConvivialPropKind::Trailhead: label = "trailhead kiosk"; break;
          case ConvivialPropKind::Cairn: label = "cairn"; break;
          case ConvivialPropKind::Count: break;
        }
        std::cerr << "moppe: convivial: a " << label << " at "
                  << position_value (p.at)[0] << " "
                  << position_value (p.at)[1] << " "
                  << position_value (p.at)[2] << " facing "
                  << direction_value (p.forward)[0] << " "
                  << direction_value (p.forward)[2] << std::endl;
      }
    }
    return plan;
  }

  void append_convivial_clearings (const ConvivialPlacesPlan& convivial,
                                   PlacesPlan& places) {
    for (const ConvivialProp& prop : convivial.props)
      places.clearings.push_back ({ prop.at, prop.clearing_radius });
  }

  void append_convivial_hearths (const ConvivialPlacesPlan& convivial,
                                 PlacesPlan& places) {
    for (const position_t& hearth : convivial.campsite_hearths)
      places.hearths.push_back (hearth);
  }

  void ConvivialPlacesLandscape::rebuild (render::Renderer& renderer,
                                          const ConvivialPlacesPlan& plan) {
    using namespace cp;
    m_meshes.fill ({});
    m_instances.clear ();
    m_colliders.clear ();
    m_period = plan.period;
    if (plan.props.empty ())
      return;

    m_instances.reserve (plan.props.size ());
    for (const ConvivialProp& prop : plan.props) {
      const std::size_t ki = static_cast<std::size_t> (prop.kind);
      if (ki >= convivial_prop_kind_count)
        continue;
      if (!m_meshes[ki])
        m_meshes[ki] = bake_archetype (renderer, prop.kind);
      if (!m_meshes[ki])
        continue;
      const Mat4 frame = prop_frame (prop.at, prop.forward, prop.scale);
      m_instances.push_back ({ prop.kind, prop.at, prop.reach, frame });
      add_prop_colliders (prop, frame, m_colliders);
    }
  }

  position_t ConvivialPlacesLandscape::near_copy (const position_t& at,
                                                  const position_t& camera) const {
    position_t out = at;
    const plan_displacement_t gap = plan (camera) - plan (at);
    position_value (out)[0] += terrain::whole_periods (
      plan_value (gap).x (), plan_value (m_period).x ());
    position_value (out)[2] += terrain::whole_periods (
      plan_value (gap).z (), plan_value (m_period).z ());
    return out;
  }

  void ConvivialPlacesLandscape::draw (render::Renderer& renderer,
                                       const position_t& camera,
                                       std::uint64_t motion_base) const {
    using namespace cp;
    std::uint64_t id = motion_base;
    for (const Instance& inst : m_instances) {
      ++id;
      const render::MeshPtr& mesh =
        m_meshes[static_cast<std::size_t> (inst.kind)];
      if (!mesh)
        continue;
      const position_t at = near_copy (inst.origin, camera);
      if (dist2 (at, camera) > inst.reach * inst.reach)
        continue;
      const Mat4 model =
        Mat4::translation (displacement_value (at - inst.origin)) * inst.frame;
      renderer.draw_mesh (*mesh, model, id);
    }
  }

  void ConvivialPlacesLandscape::cast_shadows (render::Renderer& renderer,
                                               const position_t& camera) const {
    using namespace cp;
    constexpr meters_t shadow_reach = 140.0f * u::m;
    for (const Instance& inst : m_instances) {
      const render::MeshPtr& mesh =
        m_meshes[static_cast<std::size_t> (inst.kind)];
      if (!mesh)
        continue;
      const position_t at = near_copy (inst.origin, camera);
      if (dist2 (at, camera) > shadow_reach * shadow_reach)
        continue;
      const Mat4 model =
        Mat4::translation (displacement_value (at - inst.origin)) * inst.frame;
      renderer.draw_mesh (*mesh, model);
    }
  }
}
