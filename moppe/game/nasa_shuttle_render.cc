// Procedural PBR renderer for the realistic NASA Space Shuttle Orbiter
// (OV-103 Discovery proportions scaled 0.45x: 16.8 m length, 11.2 m span,
// 7.4 m tail height), complete with smooth multi-station lofted fuselage,
// black HRSI heat-shield tiles, RCC nose & wing leading edges, double-delta
// cranked wings with NASA/USA markings, articulated clam-shell payload bay
// doors with silver Freon radiators, gold-Kapton orbital telescope payload,
// deploying Canadarm (SRMS), split rudder speedbrake, live elevons,
// retractable tricycle landing gear, triple RS-25 Mach-diamond plumes,
// OMS flames, cold-gas RCS vernier puffs, and launchpad deluge steam.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace moppe::game {
  namespace {
    namespace nasa_parts {
      using namespace mesh_primitives;

      // Authentic NASA Space Shuttle Thermal Protection System (TPS) palette.
      const DisplayColor tps_white (0.91f, 0.90f, 0.87f);
      const DisplayColor tps_cream (0.85f, 0.84f, 0.80f);
      const DisplayColor hrsi_black (0.11f, 0.12f, 0.14f);
      const DisplayColor rcc_charcoal (0.20f, 0.21f, 0.23f);
      const DisplayColor alloy_steel (0.56f, 0.59f, 0.63f);
      const DisplayColor inconel_dark (0.28f, 0.30f, 0.34f);
      const DisplayColor chrome_strut (0.82f, 0.85f, 0.89f);
      const DisplayColor radiator_silver (0.76f, 0.80f, 0.85f);
      const DisplayColor bay_charcoal (0.17f, 0.18f, 0.21f);
      const DisplayColor kapton_gold (0.94f, 0.72f, 0.16f);
      const DisplayColor solar_navy (0.09f, 0.19f, 0.42f);
      const DisplayColor glass_gold (0.08f, 0.11f, 0.15f);
      const DisplayColor tire_rubber (0.10f, 0.10f, 0.11f);
      const DisplayColor nasa_blue (0.07f, 0.23f, 0.58f);
      const DisplayColor nasa_red (0.84f, 0.14f, 0.12f);
      const DisplayColor decal_white (0.95f, 0.95f, 0.94f);

      struct RingPoint {
        displacement_t point;
        direction_t normal;
      };

      direction_t safe_unit (const displacement_t& v,
                             const direction_t& fallback) {
        const Vec3 raw = displacement_value (v);
        return length2 (raw) > 1e-6f ? unit_direction (normalized (raw))
                                     : fallback;
      }

      direction_t quad_normal (const displacement_t& a,
                               const displacement_t& b,
                               const displacement_t& c) {
        const Vec3 n =
          cross (displacement_value (b - a), displacement_value (c - a));
        return length2 (n) > 1e-6f ? unit_direction (normalized (n)) : world_up;
      }

      // Builds an authentic Space Shuttle fuselage cross-section at station Z:
      // flat HRSI belly at y_bot, rounded lower chine shoulder, vertical side
      // wall, and domed upper crown peaking at y_top.
      std::vector<RingPoint> fuselage_ring (meters_t z,
                                            meters_t half_w,
                                            meters_t y_bot,
                                            meters_t y_chine,
                                            meters_t y_shoulder,
                                            meters_t y_top,
                                            meters_t top_w) {
        const std::array<meters_t, 16> raw_x {
          m0,
          0.52f * half_w,
          0.88f * half_w,
          1.00f * half_w,
          1.00f * half_w,
          0.92f * half_w,
          0.66f * top_w,
          0.32f * top_w,
          m0,
          -0.32f * top_w,
          -0.66f * top_w,
          -0.92f * half_w,
          -1.00f * half_w,
          -1.00f * half_w,
          -0.88f * half_w,
          -0.52f * half_w,
        };
        const meters_t h_mid = 0.5f * (y_chine + y_shoulder);
        const std::array<meters_t, 16> raw_y {
          y_bot,
          y_bot,
          y_bot + 0.18f * (y_chine - y_bot),
          y_chine,
          h_mid,
          y_shoulder,
          y_shoulder + 0.62f * (y_top - y_shoulder),
          y_shoulder + 0.92f * (y_top - y_shoulder),
          y_top,
          y_shoulder + 0.92f * (y_top - y_shoulder),
          y_shoulder + 0.62f * (y_top - y_shoulder),
          y_shoulder,
          h_mid,
          y_chine,
          y_bot + 0.18f * (y_chine - y_bot),
          y_bot,
        };
        std::vector<RingPoint> ring (16);
        for (int i = 0; i < 16; ++i) {
          const std::size_t prev = static_cast<std::size_t> ((i + 15) % 16);
          const std::size_t next = static_cast<std::size_t> ((i + 1) % 16);
          const meters_t tx = raw_x[next] - raw_x[prev];
          const meters_t ty = raw_y[next] - raw_y[prev];
          const direction_t n = safe_unit (panel_point (ty, -tx, m0), world_up);
          const std::size_t idx = static_cast<std::size_t> (i);
          ring[idx] = { panel_point (raw_x[idx], raw_y[idx], z), n };
        }
        return ring;
      }

      void emit_fuselage_span (render::DrawList& dl,
                               const std::vector<RingPoint>& a,
                               const std::vector<RingPoint>& b,
                               meters_t tile_split_y,
                               DisplayColor upper_col,
                               DisplayColor lower_col,
                               bool all_lower = false) {
        const std::size_t n = a.size ();
        dl.begin (render::Prim::Quads);
        for (std::size_t i = 0; i < n; ++i) {
          const std::size_t j = (i + 1) % n;
          const meters_t y_avg =
            0.25f * (y_of (a[i].point) + y_of (a[j].point) + y_of (b[i].point) +
                     y_of (b[j].point));
          const bool lower = all_lower || y_avg < tile_split_y;
          dl.color (lower ? lower_col : upper_col);
          const direction_t face_n =
            quad_normal (a[i].point, a[j].point, b[i].point);
          const auto blended = [&] (const RingPoint& rp) {
            return safe_unit (along (rp.normal, 0.55f * u::m) +
                                along (face_n, 0.45f * u::m),
                              face_n);
          };
          emit_normal (dl, blended (a[i]));
          dl.vertex (a[i].point);
          emit_normal (dl, blended (a[j]));
          dl.vertex (a[j].point);
          emit_normal (dl, blended (b[j]));
          dl.vertex (b[j].point);
          emit_normal (dl, blended (b[i]));
          dl.vertex (b[i].point);
        }
        dl.end ();
      }

      void emit_ring_cap (render::DrawList& dl,
                          const std::vector<RingPoint>& ring,
                          int nz_sign,
                          DisplayColor col) {
        displacement_t sum = displacement (Vec3 ());
        for (const RingPoint& p : ring)
          sum = sum + p.point;
        const displacement_t centre = sum / static_cast<float> (ring.size ());
        dl.color (col);
        emit_normal (dl, nz_sign > 0 ? axis_z : -axis_z);
        dl.begin (render::Prim::Triangles);
        const std::size_t n = ring.size ();
        for (std::size_t i = 0; i < n; ++i) {
          const std::size_t j = (i + 1) % n;
          dl.vertex (centre);
          if (nz_sign > 0) {
            dl.vertex (ring[i].point);
            dl.vertex (ring[j].point);
          } else {
            dl.vertex (ring[j].point);
            dl.vertex (ring[i].point);
          }
        }
        dl.end ();
      }

      // Emits one parabolic Rao-contour RS-25 Space Shuttle Main Engine bell
      // nozzle aimed along -Z with cooling-channel structural rings and a dark
      // recessed combustion chamber interior.
      void emit_rs25_bell (render::DrawList& dl,
                           meters_t cx,
                           meters_t cy,
                           meters_t z_attach,
                           meters_t length_m,
                           meters_t r_throat,
                           meters_t r_exit,
                           radians_t pitch_up,
                           radians_t yaw_out) {
        constexpr int rings = 6;
        constexpr int sides = 18;
        const Mat4 orient = Mat4::translation (displacement_value (
                              panel_point (cx, cy, z_attach))) *
                            Mat4::rotation (yaw_out, Vec3 (0.0f, 1.0f, 0.0f)) *
                            Mat4::rotation (pitch_up, Vec3 (1.0f, 0.0f, 0.0f));
        const auto to_local = [&] (meters_t lx, meters_t ly, meters_t lz) {
          return displacement (orient.transform_point (
            displacement_value (panel_point (lx, ly, lz))));
        };
        const auto bell_radius = [&] (proportion_t t) {
          const proportion_t rem = p1 - t;
          const proportion_t shape = p1 - quantity_cast<proportion> (rem * rem);
          return r_throat +
                 (r_exit - r_throat) * shape.numerical_value_in (one);
        };

        dl.material (0.86f, 0.28f, 0.20f);
        dl.begin (render::Prim::Quads);
        for (int k = 0; k < rings; ++k) {
          const proportion_t t0 =
            (static_cast<float> (k) / static_cast<float> (rings)) *
            proportion[one];
          const proportion_t t1 =
            (static_cast<float> (k + 1) / static_cast<float> (rings)) *
            proportion[one];
          const meters_t r0 = bell_radius (t0);
          const meters_t r1 = bell_radius (t1);
          const meters_t z0 = -length_m * t0.numerical_value_in (one);
          const meters_t z1 = -length_m * t1.numerical_value_in (one);
          dl.color ((k == 1 || k == 3 || k == 5) ? alloy_steel : inconel_dark);
          for (int i = 0; i < sides; ++i) {
            const radians_t a0 =
              tau * (static_cast<float> (i) / static_cast<float> (sides));
            const radians_t a1 =
              tau * (static_cast<float> (i + 1) / static_cast<float> (sides));
            const displacement_t p00 =
              to_local (r0 * libm::cos (a0), r0 * libm::sin (a0), z0);
            const displacement_t p10 =
              to_local (r0 * libm::cos (a1), r0 * libm::sin (a1), z0);
            const displacement_t p11 =
              to_local (r1 * libm::cos (a1), r1 * libm::sin (a1), z1);
            const displacement_t p01 =
              to_local (r1 * libm::cos (a0), r1 * libm::sin (a0), z1);
            emit_normal (dl, quad_normal (p00, p10, p01));
            dl.vertex (p00);
            dl.vertex (p10);
            dl.vertex (p11);
            dl.vertex (p01);
          }
        }
        dl.end ();

        dl.material (0.45f, 0.65f, 0.05f);
        dl.color (DisplayColor (0.08f, 0.09f, 0.12f));
        dl.begin (render::Prim::Triangles);
        const displacement_t throat_center =
          to_local (m0, m0, -0.25f * length_m);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            tau * (static_cast<float> (i) / static_cast<float> (sides));
          const radians_t a1 =
            tau * (static_cast<float> (i + 1) / static_cast<float> (sides));
          const displacement_t rim0 = to_local (0.94f * r_exit * libm::cos (a0),
                                                0.94f * r_exit * libm::sin (a0),
                                                -length_m);
          const displacement_t rim1 = to_local (0.94f * r_exit * libm::cos (a1),
                                                0.94f * r_exit * libm::sin (a1),
                                                -length_m);
          emit_normal (dl, quad_normal (throat_center, rim0, rim1));
          dl.vertex (throat_center);
          dl.vertex (rim0);
          dl.vertex (rim1);
        }
        dl.end ();
      }

      // Emits one swept airfoil span segment between station X0 and X1 with
      // black RCC leading edge, white AFRSI upper skin, and matte black HRSI
      // lower heat-shield belly.
      void emit_wing_panel (render::DrawList& dl,
                            int side,
                            meters_t x0,
                            meters_t zle0,
                            meters_t zte0,
                            meters_t ybot0,
                            meters_t thick0,
                            meters_t x1,
                            meters_t zle1,
                            meters_t zte1,
                            meters_t ybot1,
                            meters_t thick1) {
        constexpr std::array<proportion_t, 5> u_pos {
          0.00f * proportion[one], 0.14f * proportion[one],
          0.36f * proportion[one], 0.72f * proportion[one],
          1.00f * proportion[one],
        };
        constexpr std::array<proportion_t, 5> top_h {
          0.38f * proportion[one], 0.88f * proportion[one],
          1.00f * proportion[one], 0.62f * proportion[one],
          0.16f * proportion[one],
        };
        constexpr std::array<proportion_t, 5> bot_h {
          0.18f * proportion[one], 0.02f * proportion[one],
          0.00f * proportion[one], 0.00f * proportion[one],
          0.02f * proportion[one],
        };

        const auto pt = [&] (meters_t x,
                             meters_t zle,
                             meters_t zte,
                             meters_t ybot,
                             meters_t thick,
                             std::size_t k,
                             bool upper) {
          const meters_t z =
            zle + (zte - zle) * u_pos[k].numerical_value_in (one);
          const meters_t y =
            ybot +
            thick * (upper ? top_h[k] : bot_h[k]).numerical_value_in (one);
          return panel_point (static_cast<float> (side) * x, y, z);
        };

        const auto quad = [&] (const displacement_t& a,
                               const displacement_t& b,
                               const displacement_t& c,
                               const displacement_t& d,
                               DisplayColor col) {
          dl.color (col);
          const direction_t n = quad_normal (a, b, c);
          emit_normal (dl, side > 0 ? n : -n);
          if (side > 0) {
            dl.vertex (a);
            dl.vertex (b);
            dl.vertex (c);
            dl.vertex (d);
          } else {
            dl.vertex (a);
            dl.vertex (d);
            dl.vertex (c);
            dl.vertex (b);
          }
        };

        dl.begin (render::Prim::Quads);
        for (std::size_t k = 0; k < 4; ++k) {
          quad (pt (x0, zle0, zte0, ybot0, thick0, k, true),
                pt (x1, zle1, zte1, ybot1, thick1, k, true),
                pt (x1, zle1, zte1, ybot1, thick1, k + 1, true),
                pt (x0, zle0, zte0, ybot0, thick0, k + 1, true),
                k == 0 ? rcc_charcoal : tps_white);
          quad (pt (x0, zle0, zte0, ybot0, thick0, k + 1, false),
                pt (x1, zle1, zte1, ybot1, thick1, k + 1, false),
                pt (x1, zle1, zte1, ybot1, thick1, k, false),
                pt (x0, zle0, zte0, ybot0, thick0, k, false),
                k == 0 ? rcc_charcoal : hrsi_black);
        }
        quad (pt (x0, zle0, zte0, ybot0, thick0, 0, false),
              pt (x1, zle1, zte1, ybot1, thick1, 0, false),
              pt (x1, zle1, zte1, ybot1, thick1, 0, true),
              pt (x0, zle0, zte0, ybot0, thick0, 0, true),
              rcc_charcoal);
        quad (pt (x0, zle0, zte0, ybot0, thick0, 4, true),
              pt (x1, zle1, zte1, ybot1, thick1, 4, true),
              pt (x1, zle1, zte1, ybot1, thick1, 4, false),
              pt (x0, zle0, zte0, ybot0, thick0, 4, false),
              hrsi_black);
        dl.end ();
      }

      void emit_wing_decal (render::DrawList& dl,
                            meters_t x0,
                            meters_t x1,
                            meters_t z0,
                            meters_t z1,
                            meters_t y,
                            DisplayColor col) {
        dl.color (col);
        emit_normal (dl, world_up);
        dl.begin (render::Prim::Quads);
        emit_vertex (dl, x0, y, z1);
        emit_vertex (dl, x1, y, z1);
        emit_vertex (dl, x1, y, z0);
        emit_vertex (dl, x0, y, z0);
        dl.end ();
      }

      void emit_nasa_meatball_wing (render::DrawList& dl,
                                    meters_t cx,
                                    meters_t cz,
                                    meters_t y,
                                    meters_t r) {
        constexpr int sides = 16;
        dl.color (nasa_blue);
        emit_normal (dl, world_up);
        dl.begin (render::Prim::Triangles);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            tau * (static_cast<float> (i) / static_cast<float> (sides));
          const radians_t a1 =
            tau * (static_cast<float> (i + 1) / static_cast<float> (sides));
          emit_vertex (dl, cx, y, cz);
          emit_vertex (dl, cx + r * libm::cos (a0), y, cz + r * libm::sin (a0));
          emit_vertex (dl, cx + r * libm::cos (a1), y, cz + r * libm::sin (a1));
        }
        dl.end ();
        const meters_t y2 = y + 0.008f * u::m;
        dl.color (nasa_red);
        dl.begin (render::Prim::Triangles);
        emit_vertex (dl, cx - 1.12f * r, y2, cz - 0.55f * r);
        emit_vertex (dl, cx + 0.85f * r, y2, cz + 0.65f * r);
        emit_vertex (dl, cx - 0.15f * r, y2, cz - 0.05f * r);
        emit_vertex (dl, cx + 0.85f * r, y2, cz + 0.65f * r);
        emit_vertex (dl, cx + 0.18f * r, y2, cz - 0.72f * r);
        emit_vertex (dl, cx - 0.15f * r, y2, cz - 0.05f * r);
        dl.end ();
        emit_wing_decal (dl,
                         cx - 0.68f * r,
                         cx + 0.68f * r,
                         cz - 0.14f * r,
                         cz + 0.14f * r,
                         y + 0.012f * u::m,
                         decal_white);
      }

      void emit_us_flag_wing (render::DrawList& dl,
                              meters_t x0,
                              meters_t x1,
                              meters_t z0,
                              meters_t z1,
                              meters_t y) {
        const meters_t wz = z1 - z0;
        const meters_t wx = x1 - x0;
        for (int s = 0; s < 7; ++s) {
          const meters_t za = z0 + wz * (static_cast<float> (s) / 7.0f);
          const meters_t zb = z0 + wz * (static_cast<float> (s + 1) / 7.0f);
          emit_wing_decal (
            dl, x0, x1, za, zb, y, (s % 2 == 0) ? nasa_red : decal_white);
        }
        emit_wing_decal (dl,
                         x0,
                         x0 + 0.42f * wx,
                         z0 + 0.43f * wz,
                         z1,
                         y + 0.006f * u::m,
                         nasa_blue);
        for (int row = 0; row < 2; ++row)
          for (int col = 0; col < 3; ++col) {
            const meters_t sx =
              x0 + wx * (0.08f + 0.12f * static_cast<float> (col));
            const meters_t sz =
              z0 + wz * (0.54f + 0.24f * static_cast<float> (row));
            emit_wing_decal (dl,
                             sx - 0.03f * u::m,
                             sx + 0.03f * u::m,
                             sz - 0.03f * u::m,
                             sz + 0.03f * u::m,
                             y + 0.010f * u::m,
                             decal_white);
          }
      }

      render::MeshPtr bake_gear_leg (render::Renderer& r,
                                     meters_t strut_len,
                                     meters_t wheel_r,
                                     meters_t wheel_w,
                                     meters_t track_half,
                                     bool nose) {
        render::DrawState solid;
        solid.cull = false;
        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        const meters_t axle_y = -(strut_len - wheel_r);
        dl.material (0.18f, 0.32f, 0.45f);
        emit_cyl_y (dl,
                    m0,
                    m0,
                    axle_y + 0.34f * u::m,
                    0.04f * u::m,
                    (nose ? 0.11f : 0.15f) * u::m,
                    (nose ? 0.13f : 0.17f) * u::m,
                    10,
                    tps_white);
        dl.material (0.90f, 0.16f, 0.45f);
        emit_cyl_y (dl,
                    m0,
                    m0,
                    axle_y,
                    axle_y + 0.38f * u::m,
                    (nose ? 0.075f : 0.105f) * u::m,
                    (nose ? 0.075f : 0.105f) * u::m,
                    10,
                    chrome_strut);
        emit_box (dl,
                  -0.05f * u::m,
                  axle_y + 0.14f * u::m,
                  -0.22f * u::m,
                  0.05f * u::m,
                  axle_y + 0.40f * u::m,
                  -0.06f * u::m,
                  alloy_steel);
        emit_box (dl,
                  -0.045f * u::m,
                  axle_y + 0.30f * u::m,
                  (nose ? -0.34f : 0.12f) * u::m,
                  0.045f * u::m,
                  -0.04f * u::m,
                  (nose ? -0.10f : 0.36f) * u::m,
                  tps_cream);

        dl.material (0.75f, 0.25f, 0.30f);
        emit_box (dl,
                  -(track_half + 0.5f * wheel_w),
                  axle_y - 0.06f * u::m,
                  -0.06f * u::m,
                  track_half + 0.5f * wheel_w,
                  axle_y + 0.06f * u::m,
                  0.06f * u::m,
                  alloy_steel);

        constexpr int sides = 16;
        for (const int side : { -1, 1 }) {
          const meters_t w_mid = static_cast<float> (side) * track_half;
          const meters_t wx0 = w_mid - 0.5f * wheel_w;
          const meters_t wx1 = w_mid + 0.5f * wheel_w;
          dl.material (0.04f, 0.85f, 0.04f);
          dl.color (tire_rubber);
          dl.begin (render::Prim::Quads);
          for (int i = 0; i < sides; ++i) {
            const radians_t a0 =
              tau * (static_cast<float> (i) / static_cast<float> (sides));
            const radians_t a1 =
              tau * (static_cast<float> (i + 1) / static_cast<float> (sides));
            const direction_t n0 =
              unit_direction (Vec3 (0.0f, libm::sin (a0), libm::cos (a0)));
            const direction_t n1 =
              unit_direction (Vec3 (0.0f, libm::sin (a1), libm::cos (a1)));
            emit_normal (dl, n0);
            emit_vertex (dl,
                         wx0,
                         axle_y + wheel_r * libm::sin (a0),
                         wheel_r * libm::cos (a0));
            emit_vertex (dl,
                         wx1,
                         axle_y + wheel_r * libm::sin (a0),
                         wheel_r * libm::cos (a0));
            emit_normal (dl, n1);
            emit_vertex (dl,
                         wx1,
                         axle_y + wheel_r * libm::sin (a1),
                         wheel_r * libm::cos (a1));
            emit_vertex (dl,
                         wx0,
                         axle_y + wheel_r * libm::sin (a1),
                         wheel_r * libm::cos (a1));
          }
          dl.end ();
          for (const meters_t fx : { wx0, wx1 }) {
            const direction_t nx = fx > w_mid ? axis_x : -axis_x;
            dl.material (0.04f, 0.82f, 0.04f);
            dl.color (tire_rubber);
            emit_normal (dl, nx);
            dl.begin (render::Prim::Triangles);
            for (int i = 0; i < sides; ++i) {
              const radians_t a0 =
                tau * (static_cast<float> (i) / static_cast<float> (sides));
              const radians_t a1 =
                tau * (static_cast<float> (i + 1) / static_cast<float> (sides));
              emit_vertex (dl, fx, axle_y, m0);
              emit_vertex (dl,
                           fx,
                           axle_y + wheel_r * libm::sin (a0),
                           wheel_r * libm::cos (a0));
              emit_vertex (dl,
                           fx,
                           axle_y + wheel_r * libm::sin (a1),
                           wheel_r * libm::cos (a1));
            }
            dl.end ();
            const meters_t hr = 0.50f * wheel_r;
            const meters_t hx = fx + (fx > w_mid ? 0.01f : -0.01f) * u::m;
            dl.material (0.82f, 0.24f, 0.35f);
            dl.color (chrome_strut);
            dl.begin (render::Prim::Triangles);
            for (int i = 0; i < 12; ++i) {
              const radians_t a0 = tau * (static_cast<float> (i) / 12.0f);
              const radians_t a1 = tau * (static_cast<float> (i + 1) / 12.0f);
              emit_vertex (dl, hx, axle_y, m0);
              emit_vertex (
                dl, hx, axle_y + hr * libm::sin (a0), hr * libm::cos (a0));
              emit_vertex (
                dl, hx, axle_y + hr * libm::sin (a1), hr * libm::cos (a1));
            }
            dl.end ();
          }
        }
        dl.state (render::DrawState ());
        return r.create_mesh (dl);
      }

      render::MeshPtr bake_bay_door (render::Renderer& r, int side) {
        render::DrawState solid;
        solid.cull = false;
        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        constexpr meters_t z0 = -4.92f * u::m;
        constexpr meters_t z1 = 2.62f * u::m;
        constexpr std::size_t arc = 6;
        const std::array<meters_t, arc + 1> px {
          0.00f * u::m,  -0.06f * u::m, -0.22f * u::m, -0.46f * u::m,
          -0.78f * u::m, -1.14f * u::m, -1.48f * u::m,
        };
        const std::array<meters_t, arc + 1> py {
          0.00f * u::m, 0.34f * u::m, 0.64f * u::m, 0.87f * u::m,
          1.02f * u::m, 1.11f * u::m, 1.14f * u::m,
        };
        constexpr meters_t thick = 0.08f * u::m;

        dl.material (0.06f, 0.42f, 0.24f);
        dl.color (tps_white);
        dl.begin (render::Prim::Quads);
        for (std::size_t i = 0; i < arc; ++i) {
          const displacement_t a0 =
            panel_point (static_cast<float> (side) * px[i], py[i], z0);
          const displacement_t a1 =
            panel_point (static_cast<float> (side) * px[i + 1], py[i + 1], z0);
          const displacement_t b1 =
            panel_point (static_cast<float> (side) * px[i + 1], py[i + 1], z1);
          const displacement_t b0 =
            panel_point (static_cast<float> (side) * px[i], py[i], z1);
          const direction_t n = quad_normal (a0, a1, b0);
          emit_normal (dl, direction_value (n)[1] < -0.2f ? -n : n);
          dl.vertex (a0);
          dl.vertex (a1);
          dl.vertex (b1);
          dl.vertex (b0);
        }
        dl.end ();

        // Interior metallic silver Freon radiator panels + stiffening ribs.
        dl.material (0.86f, 0.22f, 0.45f);
        dl.begin (render::Prim::Quads);
        for (std::size_t i = 0; i < arc; ++i) {
          const displacement_t seg =
            panel_point (px[i + 1] - px[i], py[i + 1] - py[i], m0);
          const direction_t in_dir =
            safe_unit (panel_point (-y_of (seg), x_of (seg), m0), -world_up);
          const displacement_t off = along (in_dir, thick);
          const displacement_t a0 =
            panel_point (static_cast<float> (side) * (px[i] - x_of (off)),
                         py[i] - y_of (off),
                         z0);
          const displacement_t a1 =
            panel_point (static_cast<float> (side) * (px[i + 1] - x_of (off)),
                         py[i + 1] - y_of (off),
                         z0);
          const displacement_t b1 =
            panel_point (static_cast<float> (side) * (px[i + 1] - x_of (off)),
                         py[i + 1] - y_of (off),
                         z1);
          const displacement_t b0 =
            panel_point (static_cast<float> (side) * (px[i] - x_of (off)),
                         py[i] - y_of (off),
                         z1);
          dl.color ((i % 2 == 0) ? radiator_silver : alloy_steel);
          emit_normal (dl, quad_normal (a0, b0, b1));
          dl.vertex (a0);
          dl.vertex (b0);
          dl.vertex (b1);
          dl.vertex (a1);
        }
        dl.end ();

        dl.material (0.20f, 0.48f, 0.15f);
        dl.color (tps_cream);
        for (const meters_t zend : { z0, z1 }) {
          emit_normal (dl, zend > m0 ? axis_z : -axis_z);
          dl.begin (render::Prim::Quads);
          for (std::size_t i = 0; i < arc; ++i) {
            emit_vertex (dl, static_cast<float> (side) * px[i], py[i], zend);
            emit_vertex (
              dl, static_cast<float> (side) * px[i + 1], py[i + 1], zend);
            emit_vertex (dl,
                         static_cast<float> (side) * px[i + 1],
                         py[i + 1] - thick,
                         zend);
            emit_vertex (
              dl, static_cast<float> (side) * px[i], py[i] - thick, zend);
          }
          dl.end ();
        }
        dl.state (render::DrawState ());
        return r.create_mesh (dl);
      }

      struct NasaShuttleMeshes {
        render::MeshPtr hull;
        render::MeshPtr door_port;
        render::MeshPtr door_starboard;
        render::MeshPtr canadarm_upper;
        render::MeshPtr canadarm_lower;
        render::MeshPtr rudder_port;
        render::MeshPtr rudder_starboard;
        render::MeshPtr elevon_port;
        render::MeshPtr elevon_starboard;
        render::MeshPtr gear_nose;
        render::MeshPtr gear_main;
      };

      NasaShuttleMeshes bake_nasa_shuttle (render::Renderer& r) {
        render::DrawState solid;
        solid.cull = false;
        render::DrawList hull;
        hull.state (solid);
        hull.lit (true);
        hull.fogged (true);

        struct Station {
          meters_t z;
          meters_t hw;
          meters_t y_bot;
          meters_t y_chine;
          meters_t y_shoulder;
          meters_t y_top;
          meters_t top_w;
          meters_t tile_y;
          bool all_rcc;
        };
        const std::array<Station, 11> fwd_stations { {
          { 2.62f * u::m,
            1.48f * u::m,
            1.05f * u::m,
            1.48f * u::m,
            2.72f * u::m,
            3.85f * u::m,
            1.46f * u::m,
            1.50f * u::m,
            false },
          { 3.85f * u::m,
            1.46f * u::m,
            1.05f * u::m,
            1.48f * u::m,
            2.70f * u::m,
            3.83f * u::m,
            1.42f * u::m,
            1.52f * u::m,
            false },
          { 4.65f * u::m,
            1.40f * u::m,
            1.06f * u::m,
            1.48f * u::m,
            2.66f * u::m,
            3.74f * u::m,
            1.32f * u::m,
            1.54f * u::m,
            false },
          { 5.30f * u::m,
            1.28f * u::m,
            1.08f * u::m,
            1.48f * u::m,
            2.52f * u::m,
            3.32f * u::m,
            1.14f * u::m,
            1.56f * u::m,
            false },
          { 5.95f * u::m,
            1.14f * u::m,
            1.10f * u::m,
            1.48f * u::m,
            2.28f * u::m,
            2.74f * u::m,
            0.96f * u::m,
            1.58f * u::m,
            false },
          { 6.65f * u::m,
            0.95f * u::m,
            1.14f * u::m,
            1.48f * u::m,
            2.12f * u::m,
            2.46f * u::m,
            0.78f * u::m,
            1.60f * u::m,
            false },
          { 7.35f * u::m,
            0.72f * u::m,
            1.22f * u::m,
            1.50f * u::m,
            1.98f * u::m,
            2.24f * u::m,
            0.58f * u::m,
            1.64f * u::m,
            false },
          { 7.82f * u::m,
            0.54f * u::m,
            1.32f * u::m,
            1.52f * u::m,
            1.88f * u::m,
            2.08f * u::m,
            0.42f * u::m,
            1.72f * u::m,
            false },
          { 8.18f * u::m,
            0.36f * u::m,
            1.44f * u::m,
            1.56f * u::m,
            1.78f * u::m,
            1.92f * u::m,
            0.28f * u::m,
            2.20f * u::m,
            true },
          { 8.44f * u::m,
            0.19f * u::m,
            1.55f * u::m,
            1.62f * u::m,
            1.72f * u::m,
            1.80f * u::m,
            0.14f * u::m,
            2.20f * u::m,
            true },
          { 8.60f * u::m,
            0.04f * u::m,
            1.64f * u::m,
            1.66f * u::m,
            1.70f * u::m,
            1.72f * u::m,
            0.03f * u::m,
            2.20f * u::m,
            true },
        } };
        std::vector<std::vector<RingPoint>> fwd_rings;
        fwd_rings.reserve (fwd_stations.size ());
        for (const Station& s : fwd_stations)
          fwd_rings.push_back (fuselage_ring (
            s.z, s.hw, s.y_bot, s.y_chine, s.y_shoulder, s.y_top, s.top_w));

        hull.material (0.06f, 0.44f, 0.22f);
        for (std::size_t i = 0; i + 1 < fwd_rings.size (); ++i) {
          const bool rcc = fwd_stations[i + 1].all_rcc;
          emit_fuselage_span (
            hull,
            fwd_rings[i],
            fwd_rings[i + 1],
            0.5f * (fwd_stations[i].tile_y + fwd_stations[i + 1].tile_y),
            tps_white,
            rcc ? rcc_charcoal : hrsi_black,
            rcc);
        }
        emit_ring_cap (hull, fwd_rings.back (), 1, rcc_charcoal);

        // Smoothly contoured flush black HRSI thermal tile brow + 6-pane
        // reflective gold-tinted quartz flight-deck windshield + overhead
        // glass.
        const auto emit_brow_quad = [&] (const displacement_t& p0,
                                         const displacement_t& p1,
                                         const displacement_t& p2,
                                         const displacement_t& p3,
                                         DisplayColor col) {
          hull.color (col);
          emit_normal (hull, quad_normal (p0, p1, p2));
          hull.begin (render::Prim::Quads);
          hull.vertex (p0);
          hull.vertex (p1);
          hull.vertex (p2);
          hull.vertex (p3);
          hull.end ();
        };
        hull.material (0.06f, 0.72f, 0.08f);
        for (const int side : { -1, 1 }) {
          const auto s = static_cast<float> (side);
          emit_brow_quad (
            panel_point (m0, 2.75f * u::m, 5.84f * u::m),
            panel_point (s * 0.62f * u::m, 2.74f * u::m, 5.66f * u::m),
            panel_point (s * 0.56f * u::m, 3.30f * u::m, 5.14f * u::m),
            panel_point (m0, 3.34f * u::m, 5.24f * u::m),
            hrsi_black);
          emit_brow_quad (
            panel_point (s * 0.62f * u::m, 2.74f * u::m, 5.66f * u::m),
            panel_point (s * 1.06f * u::m, 2.74f * u::m, 5.26f * u::m),
            panel_point (s * 0.96f * u::m, 3.24f * u::m, 4.86f * u::m),
            panel_point (s * 0.56f * u::m, 3.30f * u::m, 5.14f * u::m),
            hrsi_black);
          emit_brow_quad (
            panel_point (s * 1.06f * u::m, 2.74f * u::m, 5.26f * u::m),
            panel_point (s * 1.32f * u::m, 2.76f * u::m, 4.64f * u::m),
            panel_point (s * 1.18f * u::m, 3.20f * u::m, 4.48f * u::m),
            panel_point (s * 0.96f * u::m, 3.24f * u::m, 4.86f * u::m),
            hrsi_black);
        }
        hull.material (0.42f, 0.06f, 0.95f);
        for (const int side : { -1, 1 }) {
          const auto s = static_cast<float> (side);
          emit_brow_quad (
            panel_point (s * 0.06f * u::m, 2.82f * u::m, 5.80f * u::m),
            panel_point (s * 0.54f * u::m, 2.81f * u::m, 5.65f * u::m),
            panel_point (s * 0.49f * u::m, 3.23f * u::m, 5.24f * u::m),
            panel_point (s * 0.06f * u::m, 3.26f * u::m, 5.32f * u::m),
            glass_gold);
          emit_brow_quad (
            panel_point (s * 0.64f * u::m, 2.81f * u::m, 5.60f * u::m),
            panel_point (s * 1.00f * u::m, 2.81f * u::m, 5.28f * u::m),
            panel_point (s * 0.91f * u::m, 3.20f * u::m, 4.94f * u::m),
            panel_point (s * 0.58f * u::m, 3.23f * u::m, 5.19f * u::m),
            glass_gold);
          emit_brow_quad (
            panel_point (s * 1.07f * u::m, 2.82f * u::m, 5.21f * u::m),
            panel_point (s * 1.27f * u::m, 2.84f * u::m, 4.72f * u::m),
            panel_point (s * 1.16f * u::m, 3.17f * u::m, 4.58f * u::m),
            panel_point (s * 0.98f * u::m, 3.20f * u::m, 4.90f * u::m),
            glass_gold);
          emit_wing_decal (hull,
                           (side > 0 ? 0.14f : -0.58f) * u::m,
                           (side > 0 ? 0.58f : -0.14f) * u::m,
                           4.18f * u::m,
                           4.62f * u::m,
                           3.80f * u::m,
                           glass_gold);
        }

        // Forward RCS nose thruster ports, port crew hatch, fuselage livery.
        hull.material (0.15f, 0.65f, 0.10f);
        for (const int side : { -1, 1 }) {
          for (int p = 0; p < 3; ++p) {
            const meters_t pz = (6.95f + 0.24f * static_cast<float> (p)) * u::m;
            const meters_t px = static_cast<float> (side) *
                                (0.86f - 0.08f * static_cast<float> (p)) * u::m;
            emit_box (hull,
                      px - 0.06f * u::m,
                      1.84f * u::m,
                      pz - 0.055f * u::m,
                      px + 0.06f * u::m,
                      1.96f * u::m,
                      pz + 0.055f * u::m,
                      hrsi_black);
          }
          emit_wing_decal (hull,
                           (side > 0 ? 0.16f : -0.36f) * u::m,
                           (side > 0 ? 0.36f : -0.16f) * u::m,
                           6.85f * u::m,
                           7.25f * u::m,
                           2.34f * u::m,
                           hrsi_black);
        }
        hull.material (0.08f, 0.55f, 0.20f);
        emit_box (hull,
                  1.42f * u::m,
                  1.95f * u::m,
                  3.52f * u::m,
                  1.48f * u::m,
                  2.68f * u::m,
                  4.18f * u::m,
                  tps_cream);
        emit_box (hull,
                  1.44f * u::m,
                  2.30f * u::m,
                  3.74f * u::m,
                  1.49f * u::m,
                  2.50f * u::m,
                  3.96f * u::m,
                  glass_gold);
        hull.material (0.08f, 0.38f, 0.35f);
        for (const int side : { -1, 1 }) {
          const meters_t sx0 = (side > 0 ? 1.44f : -1.49f) * u::m;
          const meters_t sx1 = (side > 0 ? 1.49f : -1.44f) * u::m;
          emit_box (hull,
                    sx0,
                    1.62f * u::m,
                    4.45f * u::m,
                    sx1,
                    1.76f * u::m,
                    5.85f * u::m,
                    hrsi_black);
          emit_box (hull,
                    sx0,
                    2.12f * u::m,
                    -4.45f * u::m,
                    sx1,
                    2.32f * u::m,
                    -2.80f * u::m,
                    nasa_blue);
          emit_box (hull,
                    sx0,
                    2.34f * u::m,
                    -4.35f * u::m,
                    sx1,
                    2.44f * u::m,
                    -2.90f * u::m,
                    nasa_red);
        }

        // Mid-fuselage payload bay cradle, ODS airlock & Hubble orbital
        // payload.
        hull.material (0.06f, 0.44f, 0.20f);
        emit_box (hull,
                  -1.36f * u::m,
                  1.05f * u::m,
                  -4.95f * u::m,
                  1.36f * u::m,
                  1.46f * u::m,
                  2.62f * u::m,
                  hrsi_black);
        for (const int side : { -1, 1 }) {
          const meters_t wx0 = (side > 0 ? 1.32f : -1.48f) * u::m;
          const meters_t wx1 = (side > 0 ? 1.48f : -1.32f) * u::m;
          emit_box (hull,
                    wx0,
                    1.12f * u::m,
                    -4.95f * u::m,
                    wx1,
                    1.52f * u::m,
                    2.62f * u::m,
                    hrsi_black);
          emit_box (hull,
                    wx0,
                    1.52f * u::m,
                    -4.95f * u::m,
                    wx1,
                    2.72f * u::m,
                    2.62f * u::m,
                    tps_white);
        }
        hull.material (0.28f, 0.52f, 0.15f);
        emit_box (hull,
                  -1.32f * u::m,
                  1.45f * u::m,
                  -4.92f * u::m,
                  1.32f * u::m,
                  1.52f * u::m,
                  2.60f * u::m,
                  bay_charcoal);
        emit_box (hull,
                  -1.34f * u::m,
                  1.50f * u::m,
                  2.50f * u::m,
                  1.34f * u::m,
                  3.74f * u::m,
                  2.65f * u::m,
                  tps_cream);
        emit_box (hull,
                  -1.34f * u::m,
                  1.50f * u::m,
                  -5.00f * u::m,
                  1.34f * u::m,
                  3.74f * u::m,
                  -4.88f * u::m,
                  bay_charcoal);
        for (int f = 0; f < 6; ++f) {
          const meters_t fz = (-4.20f + 1.20f * static_cast<float> (f)) * u::m;
          emit_box (hull,
                    -1.32f * u::m,
                    1.50f * u::m,
                    fz - 0.05f * u::m,
                    1.32f * u::m,
                    1.64f * u::m,
                    fz + 0.05f * u::m,
                    alloy_steel);
        }
        hull.material (0.72f, 0.30f, 0.35f);
        emit_cyl_z (hull,
                    m0,
                    2.25f * u::m,
                    1.45f * u::m,
                    2.52f * u::m,
                    0.66f * u::m,
                    0.70f * u::m,
                    14,
                    radiator_silver,
                    alloy_steel);
        emit_cyl_y (hull,
                    m0,
                    1.96f * u::m,
                    2.68f * u::m,
                    3.28f * u::m,
                    0.54f * u::m,
                    0.50f * u::m,
                    14,
                    tps_cream);
        hull.material (0.90f, 0.24f, 0.60f);
        emit_cyl_z (hull,
                    m0,
                    2.35f * u::m,
                    -3.55f * u::m,
                    -1.55f * u::m,
                    0.74f * u::m,
                    0.74f * u::m,
                    16,
                    kapton_gold,
                    alloy_steel);
        hull.material (0.85f, 0.22f, 0.45f);
        emit_cyl_z (hull,
                    m0,
                    2.35f * u::m,
                    -1.55f * u::m,
                    0.85f * u::m,
                    0.60f * u::m,
                    0.58f * u::m,
                    16,
                    radiator_silver,
                    hrsi_black);
        hull.material (0.32f, 0.14f, 0.85f);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.88f * u::m;
          emit_box (hull,
                    sx - 0.10f * u::m,
                    2.15f * u::m,
                    -3.25f * u::m,
                    sx + 0.10f * u::m,
                    2.56f * u::m,
                    0.35f * u::m,
                    solar_navy);
        }

        // Aft fuselage, twin OMS pods, 3x RS-25 SSME bells & ceramic body flap.
        const std::array<Station, 4> aft_stations { {
          { -6.85f * u::m,
            1.24f * u::m,
            1.12f * u::m,
            1.48f * u::m,
            2.66f * u::m,
            3.60f * u::m,
            1.02f * u::m,
            1.60f * u::m,
            false },
          { -6.20f * u::m,
            1.38f * u::m,
            1.08f * u::m,
            1.48f * u::m,
            2.70f * u::m,
            3.74f * u::m,
            1.24f * u::m,
            1.56f * u::m,
            false },
          { -5.50f * u::m,
            1.46f * u::m,
            1.06f * u::m,
            1.48f * u::m,
            2.72f * u::m,
            3.82f * u::m,
            1.38f * u::m,
            1.52f * u::m,
            false },
          { -4.95f * u::m,
            1.48f * u::m,
            1.05f * u::m,
            1.48f * u::m,
            2.72f * u::m,
            3.85f * u::m,
            1.46f * u::m,
            1.50f * u::m,
            false },
        } };
        std::vector<std::vector<RingPoint>> aft_rings;
        for (const Station& s : aft_stations)
          aft_rings.push_back (fuselage_ring (
            s.z, s.hw, s.y_bot, s.y_chine, s.y_shoulder, s.y_top, s.top_w));
        hull.material (0.06f, 0.44f, 0.22f);
        for (std::size_t i = 0; i + 1 < aft_rings.size (); ++i) {
          emit_fuselage_span (
            hull,
            aft_rings[i],
            aft_rings[i + 1],
            0.5f * (aft_stations[i].tile_y + aft_stations[i + 1].tile_y),
            tps_white,
            hrsi_black,
            false);
        }
        hull.material (0.06f, 0.78f, 0.06f);
        emit_ring_cap (hull, aft_rings.front (), -1, hrsi_black);

        for (const int side : { -1, 1 }) {
          const meters_t x_in = static_cast<float> (side) * 0.76f * u::m;
          const meters_t x_out = static_cast<float> (side) * 1.72f * u::m;
          const std::array<displacement_t, 5> oms_in {
            panel_point (x_in, 2.74f * u::m, -6.92f * u::m),
            panel_point (x_in, 3.68f * u::m, -6.82f * u::m),
            panel_point (x_in, 3.82f * u::m, -5.25f * u::m),
            panel_point (x_in, 3.22f * u::m, -4.15f * u::m),
            panel_point (x_in, 2.66f * u::m, -4.35f * u::m),
          };
          const std::array<displacement_t, 5> oms_out {
            panel_point (x_out, 2.70f * u::m, -6.86f * u::m),
            panel_point (x_out, 3.38f * u::m, -6.72f * u::m),
            panel_point (x_out, 3.46f * u::m, -5.35f * u::m),
            panel_point (x_out, 3.06f * u::m, -4.55f * u::m),
            panel_point (x_out, 2.66f * u::m, -4.65f * u::m),
          };
          hull.material (0.06f, 0.46f, 0.20f);
          if (side > 0)
            section_mesh (hull, oms_in, oms_out, tps_white);
          else
            section_mesh (hull, oms_out, oms_in, tps_white);
          hull.material (0.08f, 0.72f, 0.08f);
          emit_box (hull,
                    std::min (x_in, x_out),
                    3.00f * u::m,
                    -4.72f * u::m,
                    std::max (x_in, x_out),
                    3.32f * u::m,
                    -4.32f * u::m,
                    hrsi_black);
          emit_rs25_bell (hull,
                          static_cast<float> (side) * 1.24f * u::m,
                          3.14f * u::m,
                          -6.86f * u::m,
                          0.62f * u::m,
                          0.12f * u::m,
                          0.26f * u::m,
                          0.10f * u::rad,
                          static_cast<float> (side) * 0.08f * u::rad);
        }

        emit_rs25_bell (hull,
                        m0,
                        2.86f * u::m,
                        -6.82f * u::m,
                        1.32f * u::m,
                        0.24f * u::m,
                        0.56f * u::m,
                        0.17f * u::rad,
                        0.0f * u::rad);
        emit_rs25_bell (hull,
                        0.76f * u::m,
                        1.76f * u::m,
                        -6.84f * u::m,
                        1.26f * u::m,
                        0.24f * u::m,
                        0.54f * u::m,
                        0.09f * u::rad,
                        0.06f * u::rad);
        emit_rs25_bell (hull,
                        -0.76f * u::m,
                        1.76f * u::m,
                        -6.84f * u::m,
                        1.26f * u::m,
                        0.24f * u::m,
                        0.54f * u::m,
                        0.09f * u::rad,
                        -0.06f * u::rad);

        hull.material (0.06f, 0.78f, 0.06f);
        emit_box (hull,
                  -1.28f * u::m,
                  1.06f * u::m,
                  -7.95f * u::m,
                  1.28f * u::m,
                  1.20f * u::m,
                  -6.65f * u::m,
                  hrsi_black);

        // Cranked double-delta wings + US flag & NASA meatball upper markings.
        hull.material (0.06f, 0.45f, 0.20f);
        for (const int side : { -1, 1 }) {
          emit_wing_panel (hull,
                           side,
                           1.42f * u::m,
                           3.65f * u::m,
                           -5.65f * u::m,
                           1.06f * u::m,
                           0.62f * u::m,
                           2.05f * u::m,
                           1.45f * u::m,
                           -5.65f * u::m,
                           1.07f * u::m,
                           0.52f * u::m);
          emit_wing_panel (hull,
                           side,
                           2.05f * u::m,
                           1.45f * u::m,
                           -5.65f * u::m,
                           1.07f * u::m,
                           0.52f * u::m,
                           2.68f * u::m,
                           -0.58f * u::m,
                           -5.65f * u::m,
                           1.09f * u::m,
                           0.42f * u::m);
          emit_wing_panel (hull,
                           side,
                           2.68f * u::m,
                           -0.58f * u::m,
                           -5.65f * u::m,
                           1.09f * u::m,
                           0.42f * u::m,
                           4.20f * u::m,
                           -2.35f * u::m,
                           -5.62f * u::m,
                           1.13f * u::m,
                           0.28f * u::m);
          emit_wing_panel (hull,
                           side,
                           4.20f * u::m,
                           -2.35f * u::m,
                           -5.62f * u::m,
                           1.13f * u::m,
                           0.28f * u::m,
                           5.36f * u::m,
                           -3.72f * u::m,
                           -5.58f * u::m,
                           1.18f * u::m,
                           0.17f * u::m);
          emit_wing_panel (hull,
                           side,
                           5.36f * u::m,
                           -3.72f * u::m,
                           -5.58f * u::m,
                           1.18f * u::m,
                           0.17f * u::m,
                           5.62f * u::m,
                           -4.32f * u::m,
                           -5.45f * u::m,
                           1.20f * u::m,
                           0.10f * u::m);
          emit_wing_decal (hull,
                           (side > 0 ? 4.95f : -5.45f) * u::m,
                           (side > 0 ? 5.45f : -4.95f) * u::m,
                           -5.48f * u::m,
                           -4.10f * u::m,
                           1.36f * u::m,
                           hrsi_black);
        }
        hull.material (0.06f, 0.36f, 0.32f);
        emit_us_flag_wing (hull,
                           2.78f * u::m,
                           4.02f * u::m,
                           -4.78f * u::m,
                           -3.96f * u::m,
                           1.54f * u::m);
        emit_wing_decal (hull,
                         2.95f * u::m,
                         3.85f * u::m,
                         -5.24f * u::m,
                         -4.98f * u::m,
                         1.51f * u::m,
                         hrsi_black);
        emit_nasa_meatball_wing (
          hull, -3.42f * u::m, -4.35f * u::m, 1.54f * u::m, 0.56f * u::m);
        emit_wing_decal (hull,
                         -3.92f * u::m,
                         -2.92f * u::m,
                         -5.24f * u::m,
                         -5.00f * u::m,
                         1.51f * u::m,
                         hrsi_black);

        // Tall swept vertical stabilizer (tail fin) + NASA stripes.
        hull.material (0.06f, 0.44f, 0.22f);
        const auto emit_fin_strip = [&] (meters_t y0,
                                         meters_t zle0,
                                         meters_t zte0,
                                         meters_t w0,
                                         meters_t y1,
                                         meters_t zle1,
                                         meters_t zte1,
                                         meters_t w1) {
          const meters_t zm0 = zle0 + 0.18f * (zte0 - zle0);
          const meters_t zm1 = zle1 + 0.18f * (zte1 - zle1);
          for (const int side : { -1, 1 }) {
            const auto s = static_cast<float> (side);
            hull.begin (render::Prim::Quads);
            hull.color (hrsi_black);
            emit_normal (
              hull,
              unit_direction (normalized (Vec3 (s * 0.85f, 0.15f, 0.50f))));
            emit_vertex (hull, s * 0.04f * u::m, y0, zle0);
            emit_vertex (hull, s * w0, y0, zm0);
            emit_vertex (hull, s * w1, y1, zm1);
            emit_vertex (hull, s * 0.04f * u::m, y1, zle1);
            hull.color (tps_white);
            emit_normal (hull, side > 0 ? axis_x : -axis_x);
            emit_vertex (hull, s * w0, y0, zm0);
            emit_vertex (hull, s * (0.72f * w0), y0, zte0);
            emit_vertex (hull, s * (0.72f * w1), y1, zte1);
            emit_vertex (hull, s * w1, y1, zm1);
            hull.end ();
          }
          hull.begin (render::Prim::Quads);
          hull.color (hrsi_black);
          emit_normal (hull,
                       unit_direction (normalized (Vec3 (0.0f, 0.58f, 0.81f))));
          emit_vertex (hull, -0.04f * u::m, y0, zle0);
          emit_vertex (hull, 0.04f * u::m, y0, zle0);
          emit_vertex (hull, 0.04f * u::m, y1, zle1);
          emit_vertex (hull, -0.04f * u::m, y1, zle1);
          emit_normal (hull, -axis_z);
          emit_vertex (hull, 0.72f * w0, y0, zte0);
          emit_vertex (hull, -0.72f * w0, y0, zte0);
          emit_vertex (hull, -0.72f * w1, y1, zte1);
          emit_vertex (hull, 0.72f * w1, y1, zte1);
          hull.end ();
        };
        emit_fin_strip (3.62f * u::m,
                        -3.95f * u::m,
                        -6.05f * u::m,
                        0.34f * u::m,
                        5.55f * u::m,
                        -5.25f * u::m,
                        -6.58f * u::m,
                        0.24f * u::m);
        emit_fin_strip (5.55f * u::m,
                        -5.25f * u::m,
                        -6.58f * u::m,
                        0.24f * u::m,
                        7.35f * u::m,
                        -6.48f * u::m,
                        -7.08f * u::m,
                        0.14f * u::m);
        emit_box (hull,
                  -0.12f * u::m,
                  7.30f * u::m,
                  -7.12f * u::m,
                  0.12f * u::m,
                  7.42f * u::m,
                  -6.45f * u::m,
                  hrsi_black);
        hull.material (0.06f, 0.36f, 0.35f);
        for (const int side : { -1, 1 }) {
          const auto s = static_cast<float> (side);
          emit_normal (hull, side > 0 ? axis_x : -axis_x);
          hull.color (nasa_blue);
          hull.begin (render::Prim::Quads);
          emit_vertex (hull, s * 0.25f * u::m, 4.75f * u::m, -5.05f * u::m);
          emit_vertex (hull, s * 0.25f * u::m, 4.75f * u::m, -6.18f * u::m);
          emit_vertex (hull, s * 0.22f * u::m, 5.18f * u::m, -6.34f * u::m);
          emit_vertex (hull, s * 0.22f * u::m, 5.18f * u::m, -5.32f * u::m);
          hull.end ();
          hull.color (nasa_red);
          hull.begin (render::Prim::Quads);
          emit_vertex (hull, s * 0.22f * u::m, 5.22f * u::m, -5.35f * u::m);
          emit_vertex (hull, s * 0.22f * u::m, 5.22f * u::m, -6.36f * u::m);
          emit_vertex (hull, s * 0.20f * u::m, 5.44f * u::m, -6.44f * u::m);
          emit_vertex (hull, s * 0.20f * u::m, 5.44f * u::m, -5.50f * u::m);
          hull.end ();
        }
        hull.state (render::DrawState ());

        const auto bake_rudder = [&] (int side) {
          render::DrawList dl;
          dl.state (solid);
          dl.lit (true);
          dl.fogged (true);
          dl.material (0.06f, 0.44f, 0.22f);
          constexpr meters_t h_top = 3.55f * u::m;
          constexpr meters_t sweep = -0.98f * u::m;
          constexpr meters_t chord_bot = -0.96f * u::m;
          constexpr meters_t chord_top = -0.58f * u::m;
          const meters_t x_out = static_cast<float> (side) * 0.12f * u::m;
          const meters_t x_in = static_cast<float> (side) * 0.015f * u::m;
          dl.color (tps_white);
          dl.begin (render::Prim::Quads);
          emit_normal (dl, side > 0 ? axis_x : -axis_x);
          emit_vertex (dl, x_out, m0, m0);
          emit_vertex (dl, 0.45f * x_out, m0, chord_bot);
          emit_vertex (dl, 0.45f * x_out, h_top, sweep + chord_top);
          emit_vertex (dl, 0.72f * x_out, h_top, sweep);
          dl.color (inconel_dark);
          emit_normal (dl, side > 0 ? -axis_x : axis_x);
          emit_vertex (dl, x_in, m0, m0);
          emit_vertex (dl, x_in, h_top, sweep);
          emit_vertex (dl, x_in, h_top, sweep + chord_top);
          emit_vertex (dl, x_in, m0, chord_bot);
          dl.end ();
          dl.state (render::DrawState ());
          return r.create_mesh (dl);
        };

        const auto bake_elevon = [&] (int side) {
          render::DrawList dl;
          dl.state (solid);
          dl.lit (true);
          dl.fogged (true);
          dl.material (0.06f, 0.48f, 0.18f);
          const meters_t x0 = (side > 0 ? 0.0f : -3.42f) * u::m;
          const meters_t x1 = (side > 0 ? 3.42f : 0.0f) * u::m;
          emit_box (dl,
                    x0,
                    -0.02f * u::m,
                    -0.78f * u::m,
                    x1,
                    0.06f * u::m,
                    m0,
                    tps_white);
          emit_box (dl,
                    x0,
                    -0.09f * u::m,
                    -0.78f * u::m,
                    x1,
                    -0.02f * u::m,
                    m0,
                    hrsi_black);
          dl.state (render::DrawState ());
          return r.create_mesh (dl);
        };

        const auto bake_arm = [&] (meters_t len, bool end_effector) {
          render::DrawList dl;
          dl.state (solid);
          dl.lit (true);
          dl.fogged (true);
          dl.material (0.14f, 0.38f, 0.35f);
          emit_cyl_z (dl,
                      m0,
                      m0,
                      m0,
                      -len,
                      0.075f * u::m,
                      0.068f * u::m,
                      10,
                      tps_white,
                      kapton_gold);
          dl.material (0.88f, 0.25f, 0.55f);
          emit_cyl_z (dl,
                      m0,
                      m0,
                      0.06f * u::m,
                      -0.24f * u::m,
                      0.098f * u::m,
                      0.098f * u::m,
                      10,
                      kapton_gold,
                      kapton_gold);
          if (end_effector) {
            dl.material (0.75f, 0.30f, 0.35f);
            emit_cyl_z (dl,
                        m0,
                        m0,
                        -len,
                        -(len + 0.30f * u::m),
                        0.095f * u::m,
                        0.105f * u::m,
                        10,
                        inconel_dark,
                        hrsi_black);
          }
          dl.state (render::DrawState ());
          return r.create_mesh (dl);
        };

        return {
          .hull = r.create_mesh (hull),
          .door_port = bake_bay_door (r, 1),
          .door_starboard = bake_bay_door (r, -1),
          .canadarm_upper = bake_arm (2.65f * u::m, false),
          .canadarm_lower = bake_arm (2.35f * u::m, true),
          .rudder_port = bake_rudder (1),
          .rudder_starboard = bake_rudder (-1),
          .elevon_port = bake_elevon (1),
          .elevon_starboard = bake_elevon (-1),
          .gear_nose = bake_gear_leg (
            r, 1.15f * u::m, 0.23f * u::m, 0.14f * u::m, 0.16f * u::m, true),
          .gear_main = bake_gear_leg (
            r, 1.24f * u::m, 0.34f * u::m, 0.21f * u::m, 0.26f * u::m, false),
        };
      }
    }
  }

  void render_nasa_shuttle (const FleetScene& scene,
                            const HelicopterPose& pose,
                            const Riders&,
                            const NasaShuttleEquip& equip,
                            std::uint64_t base) {
    using namespace nasa_parts;
    static const render::Renderer* cached_r = nullptr;
    static NasaShuttleMeshes meshes;
    if (cached_r != &scene.r || !meshes.hull) {
      meshes = bake_nasa_shuttle (scene.r);
      cached_r = &scene.r;
    }

    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.hull, frame, base + 1);

    const proportion_t bay = std::clamp (equip.bay_doors, p0, p1);
    const radians_t door_open = (2.28f * bay.numerical_value_in (one)) * u::rad;
    scene.r.draw_mesh (*meshes.door_port,
                       frame * Mat4::translation (Vec3 (1.46f, 2.72f, 0.0f)) *
                         Mat4::rotation (-door_open, Vec3 (0.0f, 0.0f, 1.0f)),
                       base + 2);
    scene.r.draw_mesh (*meshes.door_starboard,
                       frame * Mat4::translation (Vec3 (-1.46f, 2.72f, 0.0f)) *
                         Mat4::rotation (door_open, Vec3 (0.0f, 0.0f, 1.0f)),
                       base + 3);

    const proportion_t arm_deploy = std::clamp (
      ((bay.numerical_value_in (one) - 0.25f) / 0.75f) * proportion[one],
      p0,
      p1);
    const Mat4 shoulder =
      frame * Mat4::translation (Vec3 (1.24f, 2.58f, 1.90f)) *
      Mat4::rotation ((0.18f * arm_deploy.numerical_value_in (one)) * u::rad,
                      Vec3 (0.0f, 1.0f, 0.0f)) *
      Mat4::rotation ((0.72f * arm_deploy.numerical_value_in (one)) * u::rad,
                      Vec3 (1.0f, 0.0f, 0.0f));
    scene.r.draw_mesh (*meshes.canadarm_upper, shoulder, base + 4);
    const Mat4 elbow =
      shoulder * Mat4::translation (Vec3 (0.0f, 0.0f, -2.65f)) *
      Mat4::rotation ((-0.52f * arm_deploy.numerical_value_in (one)) * u::rad,
                      Vec3 (1.0f, 0.0f, 0.0f)) *
      Mat4::rotation ((-0.45f * arm_deploy.numerical_value_in (one)) * u::rad,
                      Vec3 (0.0f, 1.0f, 0.0f));
    scene.r.draw_mesh (*meshes.canadarm_lower, elbow, base + 5);

    const proportion_t brake = std::clamp (equip.speedbrake, p0, p1);
    const radians_t split = (0.62f * brake.numerical_value_in (one)) * u::rad;
    const radians_t rudder_yaw =
      (-0.18f * equip.rcs_yaw.numerical_value_in (one)) * u::rad;
    const Mat4 rudder_pivot =
      frame * Mat4::translation (Vec3 (0.0f, 3.68f, -6.08f));
    scene.r.draw_mesh (*meshes.rudder_port,
                       rudder_pivot * Mat4::rotation (rudder_yaw - split,
                                                      Vec3 (0.0f, 1.0f, 0.0f)),
                       base + 6);
    scene.r.draw_mesh (*meshes.rudder_starboard,
                       rudder_pivot * Mat4::rotation (rudder_yaw + split,
                                                      Vec3 (0.0f, 1.0f, 0.0f)),
                       base + 7);

    const radians_t ep_port = equip.elevon_pitch + equip.elevon_roll;
    const radians_t ep_star = equip.elevon_pitch - equip.elevon_roll;
    scene.r.draw_mesh (*meshes.elevon_port,
                       frame * Mat4::translation (Vec3 (1.68f, 1.18f, -5.62f)) *
                         Mat4::rotation (ep_port, Vec3 (1.0f, 0.0f, 0.0f)),
                       base + 8);
    scene.r.draw_mesh (*meshes.elevon_starboard,
                       frame *
                         Mat4::translation (Vec3 (-1.68f, 1.18f, -5.62f)) *
                         Mat4::rotation (ep_star, Vec3 (1.0f, 0.0f, 0.0f)),
                       base + 9);

    const proportion_t gear = std::clamp (equip.gear_down, p0, p1);
    if (gear > 0.04f * proportion[one]) {
      const radians_t stow =
        (1.48f * (p1 - gear).numerical_value_in (one)) * u::rad;
      scene.r.draw_mesh (*meshes.gear_nose,
                         frame * Mat4::translation (Vec3 (0.0f, 1.15f, 5.15f)) *
                           Mat4::rotation (stow, Vec3 (1.0f, 0.0f, 0.0f)),
                         base + 10);
      scene.r.draw_mesh (*meshes.gear_main,
                         frame *
                           Mat4::translation (Vec3 (2.45f, 1.24f, -2.20f)) *
                           Mat4::rotation (-stow, Vec3 (1.0f, 0.0f, 0.0f)),
                         base + 11);
      scene.r.draw_mesh (*meshes.gear_main,
                         frame *
                           Mat4::translation (Vec3 (-2.45f, 1.24f, -2.20f)) *
                           Mat4::rotation (-stow, Vec3 (1.0f, 0.0f, 0.0f)),
                         base + 12);
    }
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

    if (th >= 0.03f * proportion[one]) {
      const proportion_t burn_boost =
        (equip.main_burn ? 1.0f : 0.0f) * proportion[one];
      const scale_factor_t flicker =
        (0.92f + 0.08f * std::sin (seconds_value (time) * 47.0f) *
                   std::cos (seconds_value (time) * 29.0f)) *
        scale_factor[one];
      struct BellPos {
        displacement_t exit;
        direction_t dir;
      };
      const std::array<BellPos, 3> bells { {
        { panel_point (m0, 3.08f * u::m, -8.12f * u::m),
          unit_direction (normalized (Vec3 (0.0f, 0.17f, -1.0f))) },
        { panel_point (0.83f * u::m, 1.87f * u::m, -8.08f * u::m),
          unit_direction (normalized (Vec3 (0.06f, 0.09f, -1.0f))) },
        { panel_point (-0.83f * u::m, 1.87f * u::m, -8.08f * u::m),
          unit_direction (normalized (Vec3 (-0.06f, 0.09f, -1.0f))) },
      } };
      const int diamonds = equip.main_burn ? 5 : 3;
      const meters_t plume_len = (2.8f + 4.8f * th.numerical_value_in (one) +
                                  3.2f * burn_boost.numerical_value_in (one)) *
                                 flicker.numerical_value_in (one) * u::m;
      for (int b = 0; b < 3; ++b) {
        const BellPos& bp = bells[static_cast<std::size_t> (b)];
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
        for (const int side : { -1, 1 }) {
          const displacement_t oms_exit =
            panel_point (static_cast<float> (side) * 1.28f * u::m,
                         3.20f * u::m,
                         -7.50f * u::m);
          const direction_t oms_dir = unit_direction (normalized (
            Vec3 (static_cast<float> (side) * 0.08f, 0.10f, -1.0f)));
          for (int k = 0; k < 3; ++k) {
            const meters_t d = (0.25f + 0.85f * static_cast<float> (k)) * u::m;
            emit_halo (dl,
                       camera,
                       world_at (oms_exit + along (oms_dir, d)),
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
      emit_rcs_jet (panel_point (0.82f * u::m, 1.92f * u::m, 7.15f * u::m),
                    axis_x,
                    yaw_mag);
      emit_rcs_jet (panel_point (-1.70f * u::m, 3.15f * u::m, -6.20f * u::m),
                    -axis_x,
                    yaw_mag);
    } else if (equip.rcs_yaw < -0.12f * control_signal[one]) {
      emit_rcs_jet (panel_point (-0.82f * u::m, 1.92f * u::m, 7.15f * u::m),
                    -axis_x,
                    yaw_mag);
      emit_rcs_jet (panel_point (1.70f * u::m, 3.15f * u::m, -6.20f * u::m),
                    axis_x,
                    yaw_mag);
    }
    if (equip.rcs_pitch < -0.12f * control_signal[one]) {
      const proportion_t pmag =
        abs (equip.rcs_pitch).numerical_value_in (one) * proportion[one];
      emit_rcs_jet (
        panel_point (0.25f * u::m, 2.38f * u::m, 7.05f * u::m), world_up, pmag);
      emit_rcs_jet (panel_point (-0.25f * u::m, 2.38f * u::m, 7.05f * u::m),
                    world_up,
                    pmag);
    }

    if (equip.lights_on) {
      const proportion_t strobe =
        std::pow (0.5f + 0.5f * std::sin (seconds_value (time) * 6.8f), 6.0f) *
        proportion[one];
      emit_halo (
        dl,
        camera,
        world_at (panel_point (5.64f * u::m, 1.28f * u::m, -4.85f * u::m)),
        (0.44f + 0.34f * strobe.numerical_value_in (one)) * u::m,
        DisplayColor (1.0f, 0.16f, 0.12f),
        (0.40f + 0.45f * strobe.numerical_value_in (one)) * proportion[one]);
      emit_halo (
        dl,
        camera,
        world_at (panel_point (-5.64f * u::m, 1.28f * u::m, -4.85f * u::m)),
        (0.44f + 0.34f * strobe.numerical_value_in (one)) * u::m,
        DisplayColor (0.16f, 1.0f, 0.40f),
        (0.40f + 0.45f * strobe.numerical_value_in (one)) * proportion[one]);
      emit_halo (dl,
                 camera,
                 world_at (panel_point (m0, 7.48f * u::m, -6.78f * u::m)),
                 (0.42f + 0.52f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.96f, 0.90f),
                 (0.28f + 0.62f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      if (gear > 0.65f * proportion[one]) {
        emit_halo (dl,
                   camera,
                   world_at (panel_point (m0, 0.84f * u::m, 5.42f * u::m)),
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
      for (const meters_t bz : { -2.4f * u::m, 0.8f * u::m })
        emit_halo (dl,
                   camera,
                   world_at (panel_point (m0, 2.75f * u::m, bz)),
                   1.55f * u::m,
                   DisplayColor (1.0f, 0.92f, 0.76f),
                   (0.26f * glow_b.numerical_value_in (one)) * proportion[one]);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }
}
