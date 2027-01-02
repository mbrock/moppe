// Procedural structure meshes, collision walls, and TrailheadBaseLandscape
// rendering for the trailhead garage, cottage, helipad, runway, and depot.
#include <moppe/game/trailhead_base.hh>

#include <moppe/game/garage_slab.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/platform/platform.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace moppe::game {
  namespace {
    namespace trailhead_render_parts {
      using namespace mesh_primitives;

      using spatial::level_dir;

      using spatial::left_of;

      using spatial::moved;

      meters_t flat_dist (const position_t& a, const position_t& b) {
        const plan_displacement_t d = plan (a) - plan (b);
        return hypot (x_of (d), z_of (d));
      }

      // Appends a vertical N-sided prism centered at `(cx, cz)` from `y0` to
      // `y1` with radius `r`.
      void emit_prism (render::DrawList& dl,
                       meters_t cx,
                       meters_t cz,
                       meters_t y0,
                       meters_t y1,
                       meters_t r,
                       int sides,
                       radians_t angle_offset,
                       DisplayColor side_color,
                       DisplayColor top_color) {
        std::vector<plan_position_t> ring (static_cast<std::size_t> (sides));
        for (int i = 0; i < sides; ++i) {
          const radians_t a =
            angle_offset + tau * (static_cast<float> (i) / sides);
          ring[static_cast<std::size_t> (i)] =
            plan_position (cx + r * libm::cos (a), cz + r * libm::sin (a));
        }
        dl.color (side_color);
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          const plan_position_t& q0 = ring[static_cast<std::size_t> (i)];
          const plan_position_t& q1 = ring[static_cast<std::size_t> (j)];
          const meters_t mx = 0.5f * (x_of (q0) + x_of (q1)) - cx;
          const meters_t mz = 0.5f * (z_of (q0) + z_of (q1)) - cz;
          const meters_t mlen = std::max (1e-4f * u::m, hypot (mx, mz));
          const auto normal =
            unit_direction (Vec3 ((mx / mlen).numerical_value_in (one),
                                  0.0f,
                                  (mz / mlen).numerical_value_in (one)));
          emit_normal (dl, normal);
          for (const auto& point :
               { displacement (x_of (q0), y0, z_of (q0)),
                 displacement (x_of (q0), y1, z_of (q0)),
                 displacement (x_of (q1), y1, z_of (q1)),
                 displacement (x_of (q1), y0, z_of (q1)) }) {
            model_mesh::project_uv (dl, point, normal);
            dl.vertex (point);
          }
        }
        dl.end ();

        dl.color (top_color);
        dl.begin (render::Prim::Triangles);
        emit_normal (dl, world_up);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          const plan_position_t& q0 = ring[static_cast<std::size_t> (i)];
          const plan_position_t& q1 = ring[static_cast<std::size_t> (j)];
          for (const auto& point :
               { displacement (cx, y1, cz),
                 displacement (x_of (q1), y1, z_of (q1)),
                 displacement (x_of (q0), y1, z_of (q0)) }) {
            model_mesh::project_uv (dl, point, world_up);
            dl.vertex (point);
          }
        }
        dl.end ();
      }

      // Appends a flat painted annular ring at height `y` (inner radius `r0`,
      // outer radius `r1`).
      void emit_ring (render::DrawList& dl,
                      meters_t y,
                      meters_t r0,
                      meters_t r1,
                      int segments,
                      DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Quads);
        emit_normal (dl, world_up);
        for (int i = 0; i < segments; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / segments);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / segments);
          emit_vertex (dl, r0 * libm::cos (a0), y, r0 * libm::sin (a0));
          emit_vertex (dl, r1 * libm::cos (a0), y, r1 * libm::sin (a0));
          emit_vertex (dl, r1 * libm::cos (a1), y, r1 * libm::sin (a1));
          emit_vertex (dl, r0 * libm::cos (a1), y, r0 * libm::sin (a1));
        }
        dl.end ();
      }

      void window_glass (render::DrawList& dl,
                         std::array<displacement_t, 4> corners,
                         const direction_t& normal) {
        const auto opaque = dl.state ();
        auto glass = opaque;
        glass.glass = glass.blend = true;
        glass.depth_write = false;
        dl.state (glass);
        dl.material (0.0f, 0.16f, 0.38f);
        dl.color (DisplayColor (0.29f, 0.40f, 0.43f), 0.20f);
        building_face (dl, corners, normal);
        dl.state (opaque);
      }

      void paving_face (render::DrawList& dl,
                        const std::array<displacement_t, 4>& points) {
        dl.begin (render::Prim::Triangles);
        for (auto tri : { std::array { 0, 1, 2 }, std::array { 0, 2, 3 } }) {
          auto n = cross (displacement_value (points[tri[1]] - points[tri[0]]),
                          displacement_value (points[tri[2]] - points[tri[0]]));
          if (n[1] < 0) {
            n = -n;
            std::swap (tri[1], tri[2]);
          }
          dl.normal (normalized (n));
          for (int i : tri) {
            const auto uv = displacement_value (points[i]) /
                            meters_value (model_mesh::material_repeat);
            dl.uv (uv[0], uv[2]);
            dl.vertex (points[i]);
          }
        }
        dl.end ();
      }

      // Compacted fill under a paved edge. The outer toe enters the actual
      // terrain. Shared corners close the fill even on a cross slope.
      template <class Deck, class Land>
      void gravel_edge (render::DrawList& dl,
                        meters_t hw,
                        meters_t z0,
                        meters_t z1,
                        const Deck& deck,
                        const Land& land,
                        const render::Texture* gravel,
                        meters_t centre_x = m0) {
        dl.material (0.0f, 0.94f, 0.0f);
        dl.set_texture (gravel, true);
        constexpr meters_t spread = 1.15f * u::m;
        const auto corner = [&] (int i, meters_t out) {
          return plan_position (centre_x + (i < 2 ? -1 : 1) * (hw + out),
                                (i == 1 || i == 2) ? z1 + out : z0 - out);
        };
        for (int side = 0; side < 4; ++side) {
          const int next = (side + 1) % 4;
          const auto a = corner (side, m0), b = corner (next, m0);
          const int steps = std::max (
            1,
            static_cast<int> (std::ceil (
              meters_value (hypot (x_of (b - a), z_of (b - a))) / 1.35f)));
          const auto at = [&] (int i, int band) {
            const auto t = static_cast<float> (i) / steps;
            const auto inner = a + (b - a) * t;
            const meters_t out =
              band == 0 ? m0
                        : (band == 1 ? spread * 0.42f : spread) *
                            (1.0f + 0.13f * libm::sin (tau * (3 * t + side)));
            const auto c = corner (side, out);
            const auto p = c + (corner (next, out) - c) * t;
            const meters_t top = deck (x_of (inner), z_of (inner));
            const meters_t soil = land (x_of (p), z_of (p));
            const auto y =
              band == 0 ? top
              : band == 1
                ? soil + 0.44f * std::max (m0, top - soil) + 0.014f * u::m
                : soil - 0.075f * u::m;
            return displacement (x_of (p), y, z_of (p));
          };
          for (int i = 0; i < steps; ++i)
            for (int band = 0; band < 2; ++band) {
              dl.color (band == 0 ? DisplayColor (0.46f, 0.42f, 0.35f)
                                  : DisplayColor (0.43f, 0.39f, 0.31f));
              paving_face (dl,
                           { at (i, band),
                             at (i + 1, band),
                             at (i + 1, band + 1),
                             at (i, band + 1) });
            }
        }
        dl.set_texture (nullptr);
      }

      // Concrete pier, steel base plate and four exposed anchor nuts.
      void column_foot (render::DrawList& dl,
                        meters_t x,
                        meters_t z,
                        meters_t base,
                        const render::Texture* aggregate) {
        dl.material (0.0f, 0.90f, 0.0f);
        building_box (dl,
                      x - .44f * u::m,
                      base - .20f * u::m,
                      z - .44f * u::m,
                      x + .44f * u::m,
                      base + .38f * u::m,
                      z + .44f * u::m,
                      DisplayColor (.62f, .59f, .53f),
                      aggregate,
                      .045f * u::m);
        dl.material (0.55f, 0.54f, 0.05f);
        building_box (dl,
                      x - .25f * u::m,
                      base + .38f * u::m,
                      z - .25f * u::m,
                      x + .25f * u::m,
                      base + .43f * u::m,
                      z + .25f * u::m,
                      DisplayColor (.36f, .39f, .43f),
                      nullptr,
                      .009f * u::m);
        for (int sx : { -1, 1 })
          for (int sz : { -1, 1 })
            emit_cyl_y (dl,
                        x + sx * .18f * u::m,
                        z + sz * .18f * u::m,
                        base + .42f * u::m,
                        base + .47f * u::m,
                        .035f * u::m,
                        .035f * u::m,
                        6,
                        DisplayColor (.47f, .51f, .51f));
      }

      // Emits one axis-aligned solid box in `frame`'s local space into `out`.
      void add_local_box (const Mat4& frame,
                          meters_t x0,
                          meters_t y0,
                          meters_t z0,
                          meters_t x1,
                          meters_t y1,
                          meters_t z1,
                          bool walkable_floor,
                          std::vector<mov::SolidBox>& out) {
        const meters_t hx = 0.5f * abs (x1 - x0);
        const meters_t hy = 0.5f * abs (y1 - y0);
        const meters_t hz = 0.5f * abs (z1 - z0);
        if (hx <= 1e-3f * u::m || hy <= 1e-3f * u::m || hz <= 1e-3f * u::m)
          return;
        const displacement_t mid =
          displacement (0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1));
        const direction_t ax =
          unit_direction (normalized (frame.transform_vector (Vec3 (1, 0, 0))));
        const direction_t ay =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
        const direction_t az =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
        out.push_back ({
          .center = position (frame.transform_point (displacement_value (mid))),
          .x_axis = ax,
          .y_axis = ay,
          .z_axis = az,
          .half_extents = spatial_extent_in_metres (
            Vec3 (meters_value (hx), meters_value (hy), meters_value (hz))),
          .walkable_floor = walkable_floor,
        });
      }

      // Emits two pitched solid roof slabs meeting at the ridge so vehicles,
      // helicopters, planes, and jumped bikes collide solidly with every roof.
      void add_pitched_roof_boxes (const Mat4& frame,
                                   meters_t x_lo,
                                   meters_t x_hi,
                                   meters_t z_lo,
                                   meters_t z_hi,
                                   meters_t eave_y,
                                   meters_t ridge_y,
                                   bool ridge_along_z,
                                   meters_t thickness,
                                   std::vector<mov::SolidBox>& out) {
        const meters_t rise = ridge_y - eave_y;
        const meters_t half_th = 0.5f * thickness;
        const meters_t cx = 0.5f * (x_lo + x_hi);
        const meters_t cz = 0.5f * (z_lo + z_hi);
        const meters_t cy = 0.5f * (eave_y + ridge_y);
        if (ridge_along_z) {
          const meters_t run = 0.5f * (x_hi - x_lo);
          const meters_t slope_len = hypot (run, rise);
          const meters_t len_z = z_hi - z_lo;
          for (const int side : { -1, 1 }) {
            const radians_t angle =
              -static_cast<float> (side) *
              std::atan2 (meters_value (rise), meters_value (run)) * u::rad;
            const direction_t lx = unit_direction (
              Vec3 (libm::cos (angle), libm::sin (angle), 0.0f));
            const direction_t ly = unit_direction (
              Vec3 (-libm::sin (angle), libm::cos (angle), 0.0f));
            const direction_t lz = axis_z;
            const displacement_t mid =
              displacement (
                cx + 0.5f * static_cast<float> (side) * run, cy, cz) +
              along (ly, half_th);
            out.push_back ({
              .center =
                position (frame.transform_point (displacement_value (mid))),
              .x_axis = unit_direction (
                normalized (frame.transform_vector (direction_value (lx)))),
              .y_axis = unit_direction (
                normalized (frame.transform_vector (direction_value (ly)))),
              .z_axis = unit_direction (
                normalized (frame.transform_vector (direction_value (lz)))),
              .half_extents = spatial_extent_in_metres (
                Vec3 (0.5f * meters_value (slope_len) + 0.08f,
                      meters_value (half_th),
                      0.5f * meters_value (len_z))),
              .walkable_floor = false,
            });
          }
        } else {
          const meters_t run = 0.5f * (z_hi - z_lo);
          const meters_t slope_len = hypot (run, rise);
          const meters_t len_x = x_hi - x_lo;
          for (const int side : { -1, 1 }) {
            const radians_t angle =
              static_cast<float> (side) *
              std::atan2 (meters_value (rise), meters_value (run)) * u::rad;
            const direction_t lx = axis_x;
            const direction_t ly = unit_direction (
              Vec3 (0.0f, libm::cos (angle), libm::sin (angle)));
            const direction_t lz = unit_direction (
              Vec3 (0.0f, -libm::sin (angle), libm::cos (angle)));
            const displacement_t mid =
              displacement (
                cx, cy, cz + 0.5f * static_cast<float> (side) * run) +
              along (ly, half_th);
            out.push_back ({
              .center =
                position (frame.transform_point (displacement_value (mid))),
              .x_axis = unit_direction (
                normalized (frame.transform_vector (direction_value (lx)))),
              .y_axis = unit_direction (
                normalized (frame.transform_vector (direction_value (ly)))),
              .z_axis = unit_direction (
                normalized (frame.transform_vector (direction_value (lz)))),
              .half_extents = spatial_extent_in_metres (
                Vec3 (0.5f * meters_value (len_x),
                      meters_value (half_th),
                      0.5f * meters_value (slope_len) + 0.08f)),
              .walkable_floor = false,
            });
          }
        }
      }

      // Rectangular 3D structural strut between two local-space points `a` and
      // `b` with square cross-section half-width `half_w`.
      void emit_beam (render::DrawList& dl,
                      const displacement_t& a,
                      const displacement_t& b,
                      meters_t half_w,
                      DisplayColor color) {
        const displacement_t delta = b - a;
        const meters_t len = length (displacement_value (delta)) * u::m;
        if (len < 1e-4f * u::m)
          return;
        const direction_t axis =
          unit_direction (displacement_value (delta) / meters_value (len));
        const direction_t ref =
          std::abs (direction_value (axis)[1]) < 0.92f ? world_up : axis_x;
        const direction_t u_dir = unit_direction (
          normalized (cross (direction_value (axis), direction_value (ref))));
        const direction_t v_dir = unit_direction (
          normalized (cross (direction_value (axis), direction_value (u_dir))));
        const displacement_t du = along (u_dir, half_w);
        const displacement_t dv = along (v_dir, half_w);
        const std::array<displacement_t, 4> offs {
          -du - dv,
          du - dv,
          du + dv,
          -du + dv,
        };
        const std::array<direction_t, 4> normals {
          -v_dir,
          u_dir,
          v_dir,
          -u_dir,
        };
        dl.color (color);
        dl.begin (render::Prim::Quads);
        for (std::size_t i = 0; i < 4; ++i) {
          const std::size_t j = (i + 1) % 4;
          emit_normal (dl, normals[i]);
          dl.vertex (a + offs[i]);
          dl.vertex (a + offs[j]);
          dl.vertex (b + offs[j]);
          dl.vertex (b + offs[i]);
        }
        dl.end ();
      }

      // Pixel rectangles in tools/figure/station.py. Keep the samples inside
      // the artwork so the neighbouring panel doesn't bleed into its edge.
      void station_panel (render::DrawList& dl,
                          const render::Texture* atlas,
                          meters_t x0,
                          meters_t y0,
                          meters_t x1,
                          meters_t y1,
                          meters_t z,
                          int x,
                          int y,
                          int w,
                          int h) {
        dl.set_texture (atlas);
        dl.color (DisplayColor (1, 1, 1));
        dl.begin (render::Prim::Quads);
        emit_normal (dl, axis_z);
        dl.uv ((x + 2) / 1024.f, (y + h - 2) / 1024.f);
        emit_vertex (dl, x0, y0, z);
        dl.uv ((x + w - 2) / 1024.f, (y + h - 2) / 1024.f);
        emit_vertex (dl, x1, y0, z);
        dl.uv ((x + w - 2) / 1024.f, (y + 2) / 1024.f);
        emit_vertex (dl, x1, y1, z);
        dl.uv ((x + 2) / 1024.f, (y + 2) / 1024.f);
        emit_vertex (dl, x0, y1, z);
        dl.end ();
        dl.set_texture (nullptr);
      }

      void emit_monitor_panel (render::DrawList& dl,
                               StationInstruments& instruments,
                               meters_t w,
                               meters_t h,
                               int theme,
                               bool include_stand,
                               meters_t stand_drop) {
        const DisplayColor bezel (0.09f, 0.10f, 0.12f);
        const DisplayColor stand_col (0.17f, 0.19f, 0.22f);
        const meters_t hw = 0.5f * w;
        const meters_t hh = 0.5f * h;
        const meters_t depth = 0.036f * u::m;

        dl.material (0.45f, 0.35f, 0.14f);
        emit_box (dl, -hw, -hh, -depth, hw, hh, m0, bezel);
        if (include_stand && stand_drop > m0) {
          emit_box (dl,
                    -0.028f * u::m,
                    -stand_drop,
                    -depth - 0.026f * u::m,
                    0.028f * u::m,
                    0.02f * u::m,
                    -depth + 0.004f * u::m,
                    stand_col);
          emit_box (dl,
                    -0.11f * u::m,
                    -stand_drop,
                    -0.11f * u::m,
                    0.11f * u::m,
                    -stand_drop + 0.016f * u::m,
                    0.07f * u::m,
                    stand_col);
        }

        const meters_t rim = h * 0.035f;
        if (w > 0.4f * u::m) {
          emit_box (dl,
                    -hw * .46f,
                    -hh * .55f,
                    -depth - .034f * u::m,
                    hw * .46f,
                    hh * .55f,
                    -depth,
                    stand_col);
          for (int i = 0; i < 4; ++i) {
            const meters_t y = hh * (.63f + .08f * i);
            emit_box (dl,
                      -hw * .7f,
                      y,
                      -depth - .004f * u::m,
                      hw * .7f,
                      y + .005f * u::m,
                      -depth,
                      stand_col);
          }
        }
        dl.lit (false);
        station_panel (dl,
                       instruments.atlas.get (),
                       -hw + rim,
                       -hh + rim * 1.8f,
                       hw - rim,
                       hh - rim,
                       .001f * u::m,
                       theme % 4 == 1 ? 512 : 0,
                       0,
                       512,
                       288);
        dl.lit (true);
        if (theme % 4 != 1)
          instruments.panels.push_back (
            { dl.matrix () *
                Mat4::translation (Vec3 (0, meters_value (.4f * rim), .003f)),
              w - 2 * rim,
              h - 2.8f * rim,
              theme % 4 });
      }

      void keycaps (render::DrawList& dl,
                    StationInstruments& instruments,
                    meters_t y,
                    meters_t z,
                    meters_t hw) {
        dl.push ();
        dl.translate (Vec3 (0, meters_value (y), meters_value (z)));
        const auto size = (hw / (.185f * u::m)).numerical_value_in (one);
        instruments.keyboards.push_back (
          dl.matrix () *
          Mat4::scaling (Vec3 (size, hw < .17f * u::m ? .42f : 1.f, size)));
        dl.rotate (-90.f * u::deg, Vec3 (1, 0, 0));
        station_panel (dl,
                       instruments.atlas.get (),
                       -hw,
                       -hw * .32f,
                       hw,
                       hw * .32f,
                       m0,
                       0,
                       320,
                       936,
                       312);
        dl.pop ();
      }

      // Local +Z faces the seated operator.
      void emit_computer_workstation (render::DrawList& dl,
                                      StationInstruments& instruments,
                                      const render::Texture* boards,
                                      meters_t x,
                                      meters_t floor_y,
                                      meters_t z,
                                      degrees_t yaw,
                                      int monitor_count,
                                      bool double_stack,
                                      bool with_laptop,
                                      int seed) {
        const DisplayColor oak_top (.91f, .73f, .49f);
        const DisplayColor frame_steel (0.16f, 0.18f, 0.21f);
        const DisplayColor pc_case (0.10f, 0.11f, 0.13f);
        const DisplayColor key_dark (0.13f, 0.14f, 0.16f);
        const DisplayColor silver (0.72f, 0.75f, 0.79f);
        const DisplayColor chair_mesh = double_stack
                                          ? DisplayColor (.74f, .35f, .15f)
                                          : DisplayColor (.23f, .47f, .49f);
        const DisplayColor mug_col =
          (seed % 3 == 0)   ? DisplayColor (0.90f, 0.87f, 0.78f)
          : (seed % 3 == 1) ? DisplayColor (0.22f, 0.48f, 0.78f)
                            : DisplayColor (0.86f, 0.36f, 0.14f);
        const DisplayColor led_col =
          (seed % 3 == 0)   ? DisplayColor (0.22f, 0.94f, 1.00f)
          : (seed % 3 == 1) ? DisplayColor (0.28f, 1.00f, 0.56f)
                            : DisplayColor (0.84f, 0.44f, 1.00f);

        const meters_t desk_hw = 0.92f * u::m;
        const meters_t desk_hd = 0.41f * u::m;
        const meters_t desk_y = 0.74f * u::m;

        dl.push ();
        dl.translate (
          Vec3 (meters_value (x), meters_value (floor_y), meters_value (z)));
        dl.rotate (yaw, Vec3 (0.0f, 1.0f, 0.0f));

        // 1. Nordic oak desk slab + dark-steel legs & modesty rail.
        dl.material (0.0f, 0.62f, 0.08f);
        building_box (dl,
                      -desk_hw,
                      desk_y - 0.04f * u::m,
                      -desk_hd,
                      desk_hw,
                      desk_y,
                      desk_hd,
                      oak_top,
                      boards,
                      .009f * u::m,
                      .060f * u::m);
        emit_box (dl,
                  -.81f * u::m,
                  .53f * u::m,
                  -.36f * u::m,
                  .81f * u::m,
                  .69f * u::m,
                  -.33f * u::m,
                  frame_steel);
        dl.material (0.58f, 0.38f, 0.10f);
        for (const meters_t lx :
             { -desk_hw + 0.06f * u::m, desk_hw - 0.11f * u::m }) {
          emit_box (dl,
                    lx,
                    m0,
                    -desk_hd + 0.05f * u::m,
                    lx + 0.05f * u::m,
                    desk_y - 0.04f * u::m,
                    -desk_hd + 0.10f * u::m,
                    frame_steel);
          emit_box (dl,
                    lx,
                    m0,
                    desk_hd - 0.10f * u::m,
                    lx + 0.05f * u::m,
                    desk_y - 0.04f * u::m,
                    desk_hd - 0.05f * u::m,
                    frame_steel);
          emit_box (dl,
                    lx,
                    0.06f * u::m,
                    -desk_hd + 0.06f * u::m,
                    lx + 0.05f * u::m,
                    0.10f * u::m,
                    desk_hd - 0.06f * u::m,
                    frame_steel);
        }

        // 2. Lower multi-monitor array (2 or 3 glowing widescreen displays).
        const meters_t mon_w = 0.56f * u::m;
        const meters_t mon_h = 0.34f * u::m;
        const meters_t mon_cy = desk_y + 0.31f * u::m;
        const meters_t mon_z = -0.17f * u::m;
        if (monitor_count >= 3) {
          dl.push ();
          dl.translate (
            Vec3 (0.0f, meters_value (mon_cy), meters_value (mon_z)));
          emit_monitor_panel (
            dl, instruments, mon_w, mon_h, seed, true, 0.31f * u::m);
          dl.pop ();
          for (const int side : { -1, 1 }) {
            dl.push ();
            dl.translate (Vec3 (static_cast<float> (side) * 0.57f,
                                meters_value (mon_cy),
                                meters_value (mon_z + 0.08f * u::m)));
            dl.rotate (static_cast<float> (-side) * 19.0f * u::deg,
                       Vec3 (0.0f, 1.0f, 0.0f));
            emit_monitor_panel (dl,
                                instruments,
                                mon_w * 0.94f,
                                mon_h,
                                seed + (side < 0 ? 1 : 2),
                                true,
                                0.31f * u::m);
            dl.pop ();
          }
        } else {
          for (const int side : { -1, 1 }) {
            dl.push ();
            dl.translate (Vec3 (static_cast<float> (side) * 0.30f,
                                meters_value (mon_cy),
                                meters_value (mon_z + 0.03f * u::m)));
            dl.rotate (static_cast<float> (-side) * 11.0f * u::deg,
                       Vec3 (0.0f, 1.0f, 0.0f));
            emit_monitor_panel (dl,
                                instruments,
                                mon_w,
                                mon_h,
                                seed + (side < 0 ? 0 : 1),
                                true,
                                0.31f * u::m);
            dl.pop ();
          }
        }

        // Optional upper telemetry monitor tier mounted on twin VESA poles!
        if (double_stack) {
          dl.material (0.55f, 0.38f, 0.10f);
          for (const meters_t px : { -0.34f * u::m, 0.34f * u::m })
            emit_cyl_y (dl,
                        px,
                        mon_z - 0.09f * u::m,
                        desk_y,
                        desk_y + 0.84f * u::m,
                        0.018f * u::m,
                        0.018f * u::m,
                        6,
                        frame_steel);
          const meters_t up_cy = desk_y + 0.72f * u::m;
          for (const int side : { -1, 1 }) {
            dl.push ();
            dl.translate (Vec3 (static_cast<float> (side) * 0.34f,
                                meters_value (up_cy),
                                meters_value (mon_z - 0.02f * u::m)));
            dl.rotate (static_cast<float> (-side) * 10.0f * u::deg,
                       Vec3 (0.0f, 1.0f, 0.0f));
            dl.rotate (9.0f * u::deg, Vec3 (1.0f, 0.0f, 0.0f));
            emit_monitor_panel (dl,
                                instruments,
                                0.62f * u::m,
                                0.36f * u::m,
                                seed + (side < 0 ? 2 : 3),
                                false,
                                m0);
            dl.pop ();
          }
        }

        // Keyboard and mouse.
        dl.material (0.18f, 0.48f, 0.08f);
        building_box (dl,
                      -0.20f * u::m,
                      desk_y,
                      0.10f * u::m,
                      0.20f * u::m,
                      desk_y + 0.024f * u::m,
                      0.25f * u::m,
                      key_dark,
                      nullptr,
                      .005f * u::m);
        keycaps (
          dl, instruments, desk_y + .025f * u::m, .175f * u::m, .185f * u::m);
        // Route both leads through the grommet behind the display stand.
        emit_cyl_y (dl,
                    .19f * u::m,
                    -.32f * u::m,
                    desk_y,
                    desk_y + .004f * u::m,
                    .033f * u::m,
                    .031f * u::m,
                    16,
                    key_dark);
        const auto port =
          displacement (.19f * u::m, desk_y + .003f * u::m, -.32f * u::m);
        for (const auto& lead :
             { std::array {
                 displacement (.11f * u::m, desk_y + .012f * u::m, .10f * u::m),
                 displacement (.18f * u::m, desk_y + .006f * u::m, .02f * u::m),
                 displacement (
                   .14f * u::m, desk_y + .004f * u::m, -.12f * u::m),
                 port },
               std::array {
                 displacement (
                   .345f * u::m, desk_y + .017f * u::m, .145f * u::m),
                 displacement (.37f * u::m, desk_y + .009f * u::m, .03f * u::m),
                 displacement (.12f * u::m, desk_y + .004f * u::m, .04f * u::m),
                 port } }) {
          auto last = lead.front ();
          for (int i = 1; i <= 12; ++i) {
            const magnitude_t t = i / 12.f * one, s = 1.f * one - t;
            const displacement_t p =
              lead[0] * (s * s * s) + lead[1] * (3 * s * s * t) +
              lead[2] * (3 * s * t * t) + lead[3] * (t * t * t);
            emit_beam (dl, last, p, .002f * u::m, key_dark);
            last = p;
          }
        }
        // Mouse + pad.
        emit_box (dl,
                  0.24f * u::m,
                  desk_y,
                  0.09f * u::m,
                  0.45f * u::m,
                  desk_y + 0.005f * u::m,
                  0.29f * u::m,
                  pc_case);
        dl.push ();
        dl.translate (Vec3 (.345f, meters_value (desk_y) + .015f, .195f));
        dl.color (silver);
        dl.scale (.034f, .024f, .055f);
        dl.sphere (1.f * u::m, 20, 12);
        dl.pop ();
        for (int side : { -1, 1 }) {
          dl.push ();
          dl.translate (
            Vec3 (.345f + side * .014f, meters_value (desk_y) + .027f, .17f));
          dl.rotate (-16.f * u::deg, Vec3 (1, 0, 0));
          dl.scale (.013f, .009f, .025f);
          dl.sphere (1.f * u::m, 12, 8);
          dl.pop ();
        }
        emit_box (dl,
                  .341f * u::m,
                  desk_y + .033f * u::m,
                  .165f * u::m,
                  .349f * u::m,
                  desk_y + .041f * u::m,
                  .185f * u::m,
                  key_dark);
        // Coffee mug.
        dl.material (0.0f, 0.34f, 0.25f);
        emit_cyl_y (dl,
                    -0.38f * u::m,
                    0.20f * u::m,
                    desk_y,
                    desk_y + 0.105f * u::m,
                    0.042f * u::m,
                    0.044f * u::m,
                    24,
                    mug_col);
        emit_cyl_y (dl,
                    -.38f * u::m,
                    .20f * u::m,
                    desk_y + .105f * u::m,
                    desk_y + .106f * u::m,
                    .038f * u::m,
                    .038f * u::m,
                    24,
                    DisplayColor (.22f, .10f, .04f));
        dl.push ();
        dl.translate (Vec3 (-.335f, meters_value (desk_y) + .055f, .20f));
        dl.color (mug_col);
        dl.torus (.007f * u::m, .027f * u::m, 8, 20);
        dl.pop ();
        // Shift log, loose paper and pencil.
        if (seed % 3 != 1) {
          dl.push ();
          dl.translate (Vec3 (.66f, meters_value (desk_y), .23f));
          dl.rotate ((seed % 2 ? -9.f : 12.f) * u::deg, Vec3 (0, 1, 0));
          emit_box (dl,
                    -.10f * u::m,
                    m0,
                    -.13f * u::m,
                    .10f * u::m,
                    .02f * u::m,
                    .13f * u::m,
                    DisplayColor (.16f, .44f, .45f));
          emit_box (dl,
                    -.08f * u::m,
                    .02f * u::m,
                    -.12f * u::m,
                    .095f * u::m,
                    .023f * u::m,
                    .12f * u::m,
                    DisplayColor (.98f, .94f, .80f));
          dl.push ();
          dl.translate (Vec3 (0, .024f, 0));
          dl.rotate (-90.f * u::deg, Vec3 (1, 0, 0));
          station_panel (dl,
                         instruments.atlas.get (),
                         -.08f * u::m,
                         -.12f * u::m,
                         .095f * u::m,
                         .12f * u::m,
                         m0,
                         0,
                         640,
                         350,
                         120);
          dl.pop ();
          emit_beam (dl,
                     displacement (-.045f * u::m, .029f * u::m, -.07f * u::m),
                     displacement (.055f * u::m, .029f * u::m, .06f * u::m),
                     .005f * u::m,
                     DisplayColor (.99f, .49f, .08f));
          dl.pop ();
        }
        // Optional open silver laptop on the left corner of the desk.
        if (with_laptop) {
          dl.push ();
          dl.translate (Vec3 (-0.64f, meters_value (desk_y), 0.14f));
          dl.rotate (24.0f * u::deg, Vec3 (0.0f, 1.0f, 0.0f));
          dl.material (0.65f, 0.30f, 0.16f);
          emit_box (dl,
                    -0.17f * u::m,
                    m0,
                    -0.12f * u::m,
                    0.17f * u::m,
                    0.014f * u::m,
                    0.12f * u::m,
                    silver);
          keycaps (dl, instruments, .015f * u::m, -.035f * u::m, .153f * u::m);
          building_box (dl,
                        -.059f * u::m,
                        .014f * u::m,
                        .032f * u::m,
                        .059f * u::m,
                        .015f * u::m,
                        .102f * u::m,
                        DisplayColor (.58f, .61f, .64f),
                        nullptr,
                        .0004f * u::m);
          dl.translate (Vec3 (0.0f, 0.115f, -0.115f));
          dl.rotate (-14.0f * u::deg, Vec3 (1.0f, 0.0f, 0.0f));
          emit_monitor_panel (
            dl, instruments, 0.33f * u::m, 0.21f * u::m, seed + 1, false, m0);
          dl.pop ();
        }

        // Vented case under the desk.
        dl.material (0.38f, 0.42f, 0.12f);
        emit_box (dl,
                  desk_hw - 0.33f * u::m,
                  m0,
                  -0.25f * u::m,
                  desk_hw - 0.11f * u::m,
                  0.48f * u::m,
                  0.22f * u::m,
                  pc_case);

        for (int i = 0; i < 7; ++i) {
          const meters_t y = (.10f + i * .034f) * u::m;
          emit_box (dl,
                    .61f * u::m,
                    y,
                    .22f * u::m,
                    .79f * u::m,
                    y + .014f * u::m,
                    .228f * u::m,
                    frame_steel);
        }
        dl.lit (false);
        emit_box (dl,
                  .62f * u::m,
                  .421f * u::m,
                  .22f * u::m,
                  .68f * u::m,
                  .43f * u::m,
                  .225f * u::m,
                  led_col);
        dl.lit (true);
        // 5. Ergonomic swivel chair neatly tucked at +Z.
        const meters_t ch_z = 0.66f * u::m;
        dl.push ();
        dl.translate (Vec3 (0, 0, meters_value (ch_z)));
        dl.rotate (((seed * 17) % 43 - 21) * u::deg, Vec3 (0, 1, 0));
        dl.translate (Vec3 (0, 0, -meters_value (ch_z)));
        dl.material (0.45f, 0.45f, 0.08f);
        emit_cyl_y (dl,
                    m0,
                    ch_z,
                    0.06f * u::m,
                    0.44f * u::m,
                    0.028f * u::m,
                    0.028f * u::m,
                    6,
                    frame_steel);
        for (int i = 0; i < 5; ++i) {
          const radians_t a = tau * (i / 5.f);
          const meters_t cx = .29f * u::m * libm::sin (a);
          const meters_t cz = ch_z + .29f * u::m * libm::cos (a);
          emit_beam (dl,
                     displacement (m0, .115f * u::m, ch_z),
                     displacement (cx, .062f * u::m, cz),
                     .019f * u::m,
                     frame_steel);
          emit_cyl_y (dl,
                      cx,
                      cz,
                      m0,
                      .065f * u::m,
                      .035f * u::m,
                      .03f * u::m,
                      6,
                      pc_case);
        }
        for (int side : { -1, 1 }) {
          const meters_t ax = side * .25f * u::m;
          emit_box (dl,
                    ax - .02f * u::m,
                    .45f * u::m,
                    ch_z,
                    ax + .02f * u::m,
                    .67f * u::m,
                    ch_z + .045f * u::m,
                    frame_steel);
          emit_box (dl,
                    ax - .032f * u::m,
                    .65f * u::m,
                    ch_z - .13f * u::m,
                    ax + .032f * u::m,
                    .69f * u::m,
                    ch_z + .14f * u::m,
                    pc_case);
        }
        dl.material (0.f, .82f, 0.f, .22f);
        building_box (dl,
                      -.24f * u::m,
                      .44f * u::m,
                      ch_z - .22f * u::m,
                      .24f * u::m,
                      .52f * u::m,
                      ch_z + .22f * u::m,
                      chair_mesh,
                      nullptr,
                      .03f * u::m);
        dl.translate (Vec3 (0, .5f, meters_value (ch_z + .20f * u::m)));
        dl.rotate (10.f * u::deg, Vec3 (1, 0, 0));
        emit_box (dl,
                  -.058f * u::m,
                  -.04f * u::m,
                  m0,
                  .058f * u::m,
                  .51f * u::m,
                  .047f * u::m,
                  frame_steel);
        building_box (dl,
                      -.225f * u::m,
                      .065f * u::m,
                      -.066f * u::m,
                      .225f * u::m,
                      .57f * u::m,
                      .006f * u::m,
                      chair_mesh,
                      nullptr,
                      .032f * u::m);
        dl.pop ();
        dl.pop ();
      }

      // Tall 42U matte-black server rack cabinet with blinking/emissive cyan,
      // emerald, and amber LED rows facing +Z.
      void emit_server_rack (render::DrawList& dl,
                             meters_t cx,
                             meters_t floor_y,
                             meters_t cz,
                             int seed) {
        const DisplayColor cabinet (0.09f, 0.10f, 0.12f);
        const DisplayColor blade (0.15f, 0.17f, 0.20f);
        const meters_t hw = 0.42f * u::m;
        const meters_t hd = 0.44f * u::m;
        const meters_t top_y = floor_y + 2.28f * u::m;

        dl.material (0.45f, 0.40f, 0.12f);
        emit_box (
          dl, cx - hw, floor_y, cz - hd, cx + hw, top_y, cz + hd, cabinet);

        // Front 2U/4U server blades + unlit glowing LED activity rows!
        for (int row = 0; row < 10; ++row) {
          const meters_t ry0 =
            floor_y + 0.18f * u::m + static_cast<float> (row) * 0.20f * u::m;
          const meters_t ry1 = ry0 + 0.15f * u::m;
          dl.material (0.40f, 0.42f, 0.08f);
          emit_box (dl,
                    cx - hw + 0.05f * u::m,
                    ry0,
                    cz + hd,
                    cx + hw - 0.05f * u::m,
                    ry1,
                    cz + hd + 0.025f * u::m,
                    blade);
          for (const int side : { -1, 1 }) {
            const meters_t x = cx + side * .342f * u::m;
            emit_box (dl,
                      x - .013f * u::m,
                      ry0 + .018f * u::m,
                      cz + hd + .025f * u::m,
                      x + .013f * u::m,
                      ry1 - .018f * u::m,
                      cz + hd + .068f * u::m,
                      DisplayColor (.56f, .61f, .63f));
          }
          for (int slot = 0; slot < 5; ++slot) {
            const meters_t x = cx + (-.30f + slot * .13f) * u::m;
            emit_box (dl,
                      x,
                      ry0 + .078f * u::m,
                      cz + hd + .025f * u::m,
                      x + .095f * u::m,
                      ry1 - .016f * u::m,
                      cz + hd + .034f * u::m,
                      cabinet);
          }
          dl.lit (false);
          for (int k = 0; k < 5; ++k) {
            const meters_t lx =
              cx - hw + 0.11f * u::m + static_cast<float> (k) * 0.135f * u::m;
            const int state = (row * 7 + k * 3 + seed) % 6;
            const DisplayColor col =
              state == 0   ? DisplayColor (0.20f, 0.96f, 1.00f)
              : state == 1 ? DisplayColor (0.26f, 1.00f, 0.50f)
              : state == 2 ? DisplayColor (1.00f, 0.72f, 0.18f)
              : state == 3 ? DisplayColor (0.34f, 0.82f, 1.00f)
                           : DisplayColor (0.18f, 0.92f, 0.44f);
            emit_box (dl,
                      lx,
                      ry0 + 0.055f * u::m,
                      cz + hd + 0.025f * u::m,
                      lx + 0.019f * u::m,
                      ry0 + 0.069f * u::m,
                      cz + hd + 0.036f * u::m,
                      col);
          }
          dl.lit (true);
        }
      }

      // Giant wall-mounted Mission Control & Code Dashboard screen mounted on
      // the back wall of the Programming House facing +Z.
      void emit_wall_dashboard (render::DrawList& dl,
                                StationInstruments& instruments,
                                meters_t floor_y,
                                meters_t back_z) {
        const DisplayColor bezel (0.08f, 0.09f, 0.11f);
        const meters_t hw = 4.15f * u::m;
        const meters_t y0 = floor_y + 1.18f * u::m;
        const meters_t y1 = floor_y + 2.82f * u::m;
        const meters_t bz = back_z + 0.06f * u::m;

        dl.material (0.45f, 0.35f, 0.14f);
        emit_box (dl, -hw, y0, back_z, hw, y1, bz, bezel);

        dl.lit (false);
        station_panel (dl,
                       instruments.atlas.get (),
                       -hw + .06f * u::m,
                       y0 + .06f * u::m,
                       hw - .06f * u::m,
                       y1 - .06f * u::m,
                       bz + .005f * u::m,
                       0,
                       0,
                       512,
                       288);
        dl.lit (true);
        instruments.panels.push_back (
          { dl.matrix () *
              Mat4::translation (Vec3 (0,
                                       meters_value ((y0 + y1) * .5f),
                                       meters_value (bz + .009f * u::m))),
            2 * hw - .12f * u::m,
            y1 - y0 - .12f * u::m,
            4 });
      }

      // Galvanized-steel 4-leg lattice tower pedestal mounted on the
      // Programming House roof deck to hold each of the 3 rotating radars.
      void emit_radar_tower_pedestal (render::DrawList& dl,
                                      meters_t cx,
                                      meters_t roof_y,
                                      meters_t cz,
                                      meters_t tower_h,
                                      meters_t base_half,
                                      meters_t top_half) {
        const DisplayColor plinth (0.28f, 0.30f, 0.33f);
        const DisplayColor galv (0.64f, 0.68f, 0.72f);
        const DisplayColor hub_dark (0.20f, 0.23f, 0.27f);
        const DisplayColor stripe_orange (0.90f, 0.36f, 0.10f);

        // Bolted base plinth on the roof deck.
        dl.material (0.48f, 0.46f, 0.10f);
        emit_box (dl,
                  cx - base_half - 0.18f * u::m,
                  roof_y,
                  cz - base_half - 0.18f * u::m,
                  cx + base_half + 0.18f * u::m,
                  roof_y + 0.20f * u::m,
                  cz + base_half + 0.18f * u::m,
                  plinth);

        const meters_t y0 = roof_y + 0.20f * u::m;
        const meters_t y1 = roof_y + tower_h;
        const auto corner = [&] (meters_t y, meters_t half, int sx, int sz) {
          return displacement (cx + static_cast<float> (sx) * half,
                               y,
                               cz + static_cast<float> (sz) * half);
        };
        const std::array<std::pair<int, int>, 4> signs { {
          { -1, -1 },
          { 1, -1 },
          { 1, 1 },
          { -1, 1 },
        } };
        dl.material (0.68f, 0.36f, 0.14f);
        for (const auto& [sx, sz] : signs) {
          const meters_t x = cx + sx * base_half;
          const meters_t z = cz + sz * base_half;
          emit_box (dl,
                    x - .14f * u::m,
                    y0,
                    z - .14f * u::m,
                    x + .14f * u::m,
                    y0 + .07f * u::m,
                    z + .14f * u::m,
                    hub_dark);
          emit_beam (dl,
                     corner (y0, base_half, sx, sz),
                     corner (y1, top_half, sx, sz),
                     0.075f * u::m,
                     galv);
        }

        // Horizontal collars + X-bracing on 2 stacked lattice bays.
        constexpr int bays = 2;
        for (int b = 0; b < bays; ++b) {
          const proportion_t f0 =
            (static_cast<float> (b) / static_cast<float> (bays)) *
            proportion[one];
          const proportion_t f1 =
            (static_cast<float> (b + 1) / static_cast<float> (bays)) *
            proportion[one];
          const meters_t by0 = y0 + (y1 - y0) * f0.numerical_value_in (one);
          const meters_t by1 = y0 + (y1 - y0) * f1.numerical_value_in (one);
          const meters_t h0 =
            base_half + (top_half - base_half) * f0.numerical_value_in (one);
          const meters_t h1 =
            base_half + (top_half - base_half) * f1.numerical_value_in (one);
          for (std::size_t s = 0; s < 4; ++s) {
            const auto [sx0, sz0] = signs[s];
            const auto [sx1, sz1] = signs[(s + 1) % 4];
            emit_beam (dl,
                       corner (by1, h1, sx0, sz0),
                       corner (by1, h1, sx1, sz1),
                       0.055f * u::m,
                       b == 0 ? stripe_orange : galv);
            emit_beam (dl,
                       corner (by0, h0, sx0, sz0),
                       corner (by1, h1, sx1, sz1),
                       0.038f * u::m,
                       galv);
            emit_beam (dl,
                       corner (by0, h0, sx1, sz1),
                       corner (by1, h1, sx0, sz0),
                       0.038f * u::m,
                       galv);
          }
        }

        // Top equipment platform + rotary azimuth drive drum.
        emit_box (dl,
                  cx - top_half - 0.16f * u::m,
                  y1,
                  cz - top_half - 0.16f * u::m,
                  cx + top_half + 0.16f * u::m,
                  y1 + 0.14f * u::m,
                  cz + top_half + 0.16f * u::m,
                  hub_dark);
        emit_cyl_y (dl,
                    cx,
                    cz,
                    y1 + 0.14f * u::m,
                    y1 + 0.34f * u::m,
                    top_half * 0.92f,
                    top_half * 0.78f,
                    12,
                    galv);
        emit_cyl_y (dl,
                    cx,
                    cz,
                    y1 + 0.34f * u::m,
                    y1 + 0.44f * u::m,
                    top_half * 0.88f,
                    top_half * 0.88f,
                    12,
                    stripe_orange);
      }

      // Compact 5-bay Nordic trailhead garage built on a dead-level concrete
      // foundation & front apron over its graded earthwork terrace, topped with
      // the walkable 2nd-story Programming House (16 multi-monitor coding &
      // mission-control workstations, 4 tall server racks, giant wall display),
      // an exterior timber-and-steel staircase & panoramic balcony, and 3
      // rooftop radar pedestals (with animated radars drawn in draw_dynamic).
      void record_vehicle_garage (render::DrawList& dl,
                                  const VehicleGaragePlan& vg,
                                  const BuildingMaterials& materials,
                                  StationInstruments& instruments,
                                  const render::Texture* concrete,
                                  const PlaceGround& ground,
                                  std::vector<mov::SolidBox>& box_colliders) {
        const meters_t hw = vehicle_garage_half_width;
        const meters_t hd = vehicle_garage_half_depth;
        const meters_t wh = vehicle_garage_wall_height;
        const meters_t apron = vehicle_garage_apron_depth;
        const meters_t fl = vg.floor_height;
        const meters_t wt = 0.26f * u::m;
        const meters_t clear_h = 3.12f * u::m;

        // 2nd-story Programming House dimensions.
        const meters_t p_fl = programming_house_floor_y;
        const meters_t p_roof = programming_house_roof_y;
        const meters_t p_deck = programming_house_roof_deck_y;
        const meters_t p_hw = programming_house_half_width;
        const meters_t p_hd = programming_house_half_depth;
        const meters_t bal_z = programming_house_balcony_front_z;
        const meters_t stair_x0 = hw + 0.10f * u::m;
        const meters_t stair_x1 = hw + 1.65f * u::m;
        const meters_t apron_lx = garage_slab::left;
        const meters_t apron_rx = garage_slab::right;

        const DisplayColor plinth_stone (0.36f, 0.36f, 0.35f);
        const DisplayColor slab_col (0.52f, 0.52f, 0.50f);
        const DisplayColor apron_col (0.45f, 0.45f, 0.44f);
        const DisplayColor stripe_cream (0.90f, 0.86f, 0.72f);
        const DisplayColor falu_red (0.49f, 0.13f, 0.10f);
        const DisplayColor trim_white (0.91f, 0.90f, 0.85f);
        const DisplayColor inner_wall (0.83f, 0.81f, 0.76f);
        const DisplayColor roof_slate (0.20f, 0.23f, 0.26f);
        const DisplayColor dark_steel (0.19f, 0.21f, 0.23f);
        const DisplayColor wood_dark (0.29f, 0.21f, 0.14f);
        const DisplayColor loft_cladding (0.22f, 0.27f, 0.33f);
        const DisplayColor loft_floor (.79f, .65f, .48f);
        const DisplayColor loft_wall_in (.61f, .69f, .67f);
        const DisplayColor loft_ceiling (0.72f, 0.62f, 0.48f);
        const DisplayColor balcony_deck (0.46f, 0.35f, 0.24f);
        const DisplayColor stair_tread (0.56f, 0.44f, 0.30f);

        const Mat4 frame = structure_frame (vg.at, vg.forward);
        const auto land = [&] (meters_t x, meters_t z) {
          const position_t p = position (frame.transform_point (
            Vec3 (meters_value (x), 0.0f, meters_value (z))));
          return quantity_cast<isq::height> (
            ground.ground (plan (p)) - terrain::surface_elevation_point (
                                         position_value (vg.at)[1] * u::m));
        };
        // The staircase widens only one side. Meet the actual perimeter
        // and share the lip's height so turf cannot split the two.
        const auto lip = garage_slab::lip;
        const auto edge = [&] (meters_t, meters_t z) {
          return garage_slab::height (fl, z);
        };
        const auto lip_y = edge (m0, lip);

        // 1. Deep concrete foundation plinth + gravel perimeter fill skirt.
        gravel_edge (dl,
                     garage_slab::half_x,
                     -hd,
                     lip,
                     edge,
                     land,
                     materials.aggregate.get (),
                     garage_slab::centre_x);
        dl.material (0.0f, 0.88f, 0.0f);
        building_box (dl,
                      -hw - 0.45f * u::m,
                      -1.5f * u::m,
                      -hd - 0.30f * u::m,
                      apron_rx,
                      fl - 0.03f * u::m,
                      hd + apron,
                      plinth_stone,
                      materials.aggregate.get (),
                      0.035f * u::m);

        // 2. Dead-level concrete floor slab + front apron with flush bay lines
        // (extended on +X to support the exterior staircase landing).
        std::vector<meters_t> cuts { apron_lx };
        for (std::size_t col = 1; col < VehicleGaragePlan::bay_count; ++col) {
          const meters_t bx =
            -hw + static_cast<float> (col) * vehicle_garage_bay_width;
          cuts.push_back (bx - 0.06f * u::m);
          cuts.push_back (bx + 0.06f * u::m);
        }
        cuts.push_back (apron_rx);
        const render::Texture* slab_tex =
          concrete ? concrete : materials.aggregate.get ();
        dl.material (0.0f, 0.85f, 0.0f);
        dl.set_texture (slab_tex, true);
        emit_normal (dl, world_up);
        for (std::size_t i = 1; i < cuts.size (); ++i) {
          const meters_t x0 = cuts[i - 1];
          const meters_t x1 = cuts[i];
          const bool is_stripe = (x1 - x0) < 0.18f * u::m;
          // Interior floor (-hd .. +hd).
          dl.color (is_stripe ? stripe_cream : slab_col);
          paving_face (dl,
                       { displacement (x0, fl, -hd),
                         displacement (x0, fl, hd),
                         displacement (x1, fl, hd),
                         displacement (x1, fl, -hd) });
          // Exterior concrete apron (+hd .. +hd + apron).
          dl.color (is_stripe ? stripe_cream : apron_col);
          paving_face (dl,
                       { displacement (x0, fl, hd),
                         displacement (x0, fl, hd + apron),
                         displacement (x1, fl, hd + apron),
                         displacement (x1, fl, hd) });
        }
        // Smooth chamfered concrete transition lip meeting the graded terrace.
        dl.color (apron_col);
        paving_face (dl,
                     { displacement (apron_lx, fl, hd + apron),
                       displacement (apron_lx, lip_y, lip),
                       displacement (apron_rx, lip_y, lip),
                       displacement (apron_rx, fl, hd + apron) });
        dl.set_texture (nullptr);

        // 3. Split both skins around the clerestory. Only the exposed
        // faces need the fine grid for the ambient visibility bake; the
        // frames close the reveals between them.
        dl.material (0.0f, 0.78f, 0.0f);
        const meters_t rear = -hd + wt + .04f * u::m;
        const meters_t dado = fl + 1.12f * u::m;
        const meters_t sill = fl + 1.85f * u::m;
        const meters_t head = fl + 2.68f * u::m;
        const auto rear_wall =
          [&] (meters_t a, meters_t b, meters_t y0, meters_t y1) {
            dl.set_texture (materials.boards.get (), true);
            dl.color (falu_red);
            building_face<4> (dl,
                              { displacement (a, y0, -hd),
                                displacement (b, y0, -hd),
                                displacement (b, y1, -hd),
                                displacement (a, y1, -hd) },
                              -axis_z,
                              .45f * u::m);
            dl.set_texture (nullptr);
            dl.color (inner_wall);
            building_face<4> (dl,
                              { displacement (a, y0, rear),
                                displacement (b, y0, rear),
                                displacement (b, y1, rear),
                                displacement (a, y1, rear) },
                              axis_z,
                              .5f * u::m);
          };
        const meters_t end = hw - wt;
        rear_wall (-end, end, fl, sill);
        rear_wall (-end, end, head, wh);
        // Washable lower wall and a continuous painted safety stripe.
        emit_box (dl,
                  -hw + wt,
                  fl,
                  rear,
                  hw - wt,
                  dado,
                  rear + .035f * u::m,
                  loft_cladding);
        emit_box (dl,
                  -hw + wt,
                  dado,
                  rear,
                  hw - wt,
                  dado + .105f * u::m,
                  rear + .035f * u::m,
                  falu_red);
        meters_t last = -end;
        for (std::size_t col = 0; col < VehicleGaragePlan::bay_count; ++col) {
          const meters_t bx = vehicle_garage_bay_x (col);
          const auto a = bx - .72f * u::m, b = bx + .72f * u::m;
          rear_wall (last, a, sill, head);
          last = b;
          const auto rail = .08f * u::m;
          for (auto x : { a - rail, b })
            emit_box (dl,
                      x,
                      sill,
                      -hd - .045f * u::m,
                      x + rail,
                      head,
                      rear + .02f * u::m,
                      trim_white);
          for (auto y : { sill - rail, head })
            emit_box (dl,
                      a - rail,
                      y,
                      -hd - .10f * u::m,
                      b + rail,
                      y + rail,
                      rear + .06f * u::m,
                      trim_white);
          const auto pane = -hd + wt / 2;
          emit_box (dl,
                    bx - .035f * u::m,
                    sill,
                    pane - .04f * u::m,
                    bx + .035f * u::m,
                    head,
                    pane + .04f * u::m,
                    dark_steel);
          window_glass (dl,
                        { displacement (b, sill, pane),
                          displacement (a, sill, pane),
                          displacement (a, head, pane),
                          displacement (b, head, pane) },
                        -axis_z);
          dl.material (0.0f, 0.78f, 0.0f);
        }
        rear_wall (last, end, sill, head);

        // 4. Both Falu-red ground-floor side walls (-hw, +hw).
        for (const int side : { -1, 1 }) {
          const meters_t x0 = side < 0 ? -hw : hw - wt;
          const meters_t x1 = side < 0 ? -hw + wt : hw;
          building_box (dl,
                        x0,
                        fl,
                        -hd,
                        x1,
                        wh,
                        hd,
                        falu_red,
                        materials.boards.get (),
                        m0,
                        0.45f * u::m);
          const meters_t ix0 = side < 0 ? -hw + wt : hw - wt - 0.04f * u::m;
          const meters_t ix1 = side < 0 ? -hw + wt + 0.04f * u::m : hw - wt;
          building_box (dl,
                        ix0,
                        fl,
                        -hd + wt,
                        ix1,
                        wh - 0.12f * u::m,
                        hd - wt,
                        inner_wall,
                        nullptr,
                        m0,
                        0.6f * u::m);
        }

        // 5. White vertical corner trim boards on all 4 ground-floor corners.
        for (const meters_t cx : { -hw - 0.04f * u::m, hw - 0.16f * u::m })
          for (const meters_t cz : { -hd - 0.04f * u::m, hd - 0.16f * u::m })
            building_box (dl,
                          cx,
                          fl,
                          cz,
                          cx + 0.20f * u::m,
                          wh + 0.04f * u::m,
                          cz + 0.20f * u::m,
                          trim_white,
                          nullptr,
                          0.016f * u::m);

        // 6. Front bay piers (6 piers dividing the 5 bays) + concrete shoes +
        // solid front header fascia beam + interior timber tie beams.
        for (std::size_t col = 0; col <= VehicleGaragePlan::bay_count; ++col) {
          const meters_t px =
            -hw + static_cast<float> (col) * vehicle_garage_bay_width;
          if (col > 0 && col < VehicleGaragePlan::bay_count) {
            dl.material (0.0f, 0.90f, 0.0f);
            building_box (dl,
                          px - 0.20f * u::m,
                          fl,
                          hd - 0.22f * u::m,
                          px + 0.20f * u::m,
                          fl + 0.36f * u::m,
                          hd + 0.16f * u::m,
                          plinth_stone,
                          materials.aggregate.get (),
                          0.025f * u::m);
            dl.material (0.0f, 0.78f, 0.0f);
            building_box (dl,
                          px - 0.13f * u::m,
                          fl + 0.36f * u::m,
                          hd - 0.15f * u::m,
                          px + 0.13f * u::m,
                          clear_h + 0.05f * u::m,
                          hd + 0.11f * u::m,
                          trim_white,
                          materials.boards.get (),
                          0.015f * u::m,
                          .45f * u::m);
            // Steel post protectors sit on the concrete shoes. Carry the
            // stripe on the washable wall all the way to the apron.
            dl.material (.38f, .48f, .10f);
            const auto sleeve =
              [&] (meters_t low, meters_t high, DisplayColor colour) {
                emit_box (dl,
                          px - .16f * u::m,
                          low,
                          hd - .18f * u::m,
                          px + .16f * u::m,
                          high,
                          hd + .14f * u::m,
                          colour);
              };
            sleeve (fl + .36f * u::m, dado, loft_cladding);
            sleeve (dado, dado + .105f * u::m, DisplayColor (.84f, .23f, .10f));
            sleeve (clear_h - .20f * u::m, clear_h, dark_steel);
            for (int side : { -1, 1 })
              emit_beam (
                dl,
                displacement (px, clear_h - .65f * u::m, hd - .09f * u::m),
                displacement (
                  px + side * .72f * u::m, clear_h, hd - .09f * u::m),
                .062f * u::m,
                dark_steel);
          }
          // Interior overhead tie beam spanning front-to-back at each pier.
          dl.material (0.0f, 0.82f, 0.0f);
          building_box (dl,
                        px - 0.09f * u::m,
                        wh - 0.22f * u::m,
                        -hd + wt,
                        px + 0.09f * u::m,
                        wh,
                        hd - 0.10f * u::m,
                        wood_dark,
                        nullptr,
                        0.012f * u::m);
        }
        // Solid front header fascia beam above all 5 bays (clear_h .. wh).
        dl.material (0.0f, 0.78f, 0.0f);
        building_box (dl,
                      -hw,
                      clear_h,
                      hd - wt,
                      hw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -hw - 0.04f * u::m,
                      clear_h - 0.04f * u::m,
                      hd - 0.28f * u::m,
                      hw + 0.04f * u::m,
                      clear_h + 0.10f * u::m,
                      hd + 0.06f * u::m,
                      trim_white,
                      nullptr,
                      0.016f * u::m);

        // =====================================================================
        // 7. SECOND-STORY PROGRAMMING HOUSE ABOVE THE GARAGE!
        // =====================================================================
        // 7a. Solid structural floor deck (wh .. p_fl) + overhanging panoramic
        // front balcony (hd .. bal_z) + top stair landing on +X.
        dl.material (0.50f, 0.44f, 0.10f);
        building_box (dl,
                      -hw - 0.12f * u::m,
                      wh,
                      -hd - 0.15f * u::m,
                      hw + 0.12f * u::m,
                      p_fl - 0.06f * u::m,
                      bal_z + 0.06f * u::m,
                      dark_steel,
                      nullptr,
                      0.02f * u::m);
        // Interior warm oak loft floor (-p_hw .. +p_hw, -p_hd .. +p_hd).
        dl.material (0.0f, 0.64f, 0.06f);
        building_box (dl,
                      -p_hw,
                      p_fl - 0.06f * u::m,
                      -p_hd,
                      p_hw,
                      p_fl,
                      p_hd,
                      loft_floor,
                      materials.boards.get (),
                      m0,
                      0.55f * u::m);
        // Exterior timber balcony decking + top stair landing.
        dl.material (0.0f, 0.76f, 0.0f);
        building_box (dl,
                      -hw - 0.06f * u::m,
                      p_fl - 0.06f * u::m,
                      p_hd,
                      stair_x1 + 0.04f * u::m,
                      p_fl,
                      bal_z,
                      balcony_deck,
                      materials.boards.get (),
                      0.014f * u::m);
        // Steel knee-braces supporting the overhanging front balcony at each
        // bay pier.
        dl.material (0.56f, 0.40f, 0.10f);
        for (std::size_t col = 0; col <= VehicleGaragePlan::bay_count; ++col) {
          const meters_t px =
            -hw + static_cast<float> (col) * vehicle_garage_bay_width;
          emit_beam (
            dl,
            displacement (px, clear_h + 0.10f * u::m, hd + 0.04f * u::m),
            displacement (px, wh + 0.04f * u::m, bal_z - 0.14f * u::m),
            0.055f * u::m,
            dark_steel);
        }
        // Steel support posts beneath the top stair landing.
        for (const meters_t post_z :
             { p_hd + 0.12f * u::m, bal_z - 0.08f * u::m })
          emit_box (dl,
                    stair_x1 - 0.12f * u::m,
                    fl,
                    post_z - 0.06f * u::m,
                    stair_x1,
                    wh + 0.06f * u::m,
                    post_z + 0.06f * u::m,
                    dark_steel);
        emit_box (dl,
                  hw,
                  wh,
                  p_hd,
                  stair_x1 + 0.06f * u::m,
                  p_fl - 0.06f * u::m,
                  bal_z + 0.06f * u::m,
                  dark_steel);

        // 7b. Balcony safety railings (front edge -hw..hw, left edge, and back
        // of top stair landing), leaving the top of stairs open!
        const meters_t rail_top = p_fl + 1.04f * u::m;
        const meters_t rail_mid = p_fl + 0.56f * u::m;
        dl.material (0.56f, 0.38f, 0.12f);
        // Front handrail + mid rail across -hw .. +hw.
        emit_box (dl,
                  -hw - 0.04f * u::m,
                  rail_top - 0.05f * u::m,
                  bal_z - 0.06f * u::m,
                  hw + 0.02f * u::m,
                  rail_top,
                  bal_z,
                  dark_steel);
        emit_box (dl,
                  -hw - 0.04f * u::m,
                  rail_mid - 0.025f * u::m,
                  bal_z - 0.05f * u::m,
                  hw + 0.02f * u::m,
                  rail_mid + 0.025f * u::m,
                  bal_z - 0.01f * u::m,
                  dark_steel);
        for (int i = 0; i <= 12; ++i) {
          const meters_t rx =
            -hw + static_cast<float> (i) * (2.0f * hw / 12.0f);
          emit_box (dl,
                    rx - 0.028f * u::m,
                    p_fl,
                    bal_z - 0.055f * u::m,
                    rx + 0.028f * u::m,
                    rail_top,
                    bal_z - 0.005f * u::m,
                    dark_steel);
        }
        // A hardwood cap and slender steel balusters between the posts.
        emit_box (dl,
                  -hw,
                  rail_top,
                  bal_z - .09f * u::m,
                  hw,
                  rail_top + .045f * u::m,
                  bal_z + .03f * u::m,
                  loft_ceiling);
        emit_box (dl,
                  -hw,
                  p_fl + .08f * u::m,
                  bal_z - .05f * u::m,
                  hw,
                  p_fl + .12f * u::m,
                  bal_z - .01f * u::m,
                  dark_steel);
        for (int i = 1; i < 168; ++i) {
          if (i % 14 == 0)
            continue;
          const meters_t x = -hw + i * (hw / 84.f);
          emit_box (dl,
                    x - .011f * u::m,
                    p_fl + .12f * u::m,
                    bal_z - .042f * u::m,
                    x + .011f * u::m,
                    rail_top,
                    bal_z - .018f * u::m,
                    dark_steel);
        }
        // Left balcony end rail (-hw, p_hd .. bal_z).
        emit_box (dl,
                  -hw - 0.04f * u::m,
                  rail_top - 0.05f * u::m,
                  p_hd,
                  -hw + 0.02f * u::m,
                  rail_top,
                  bal_z,
                  dark_steel);
        emit_box (dl,
                  -hw - 0.04f * u::m,
                  rail_mid - 0.025f * u::m,
                  p_hd,
                  -hw + 0.02f * u::m,
                  rail_mid + 0.025f * u::m,
                  bal_z,
                  dark_steel);
        // Back & outer rail of the top stair landing.
        emit_box (dl,
                  hw,
                  rail_top - 0.05f * u::m,
                  p_hd,
                  stair_x1 + 0.04f * u::m,
                  rail_top,
                  p_hd + 0.06f * u::m,
                  dark_steel);
        emit_box (dl,
                  stair_x1 - 0.02f * u::m,
                  rail_top - 0.05f * u::m,
                  p_hd,
                  stair_x1 + 0.04f * u::m,
                  rail_top,
                  bal_z,
                  dark_steel);
        emit_box (dl,
                  stair_x1 - 0.02f * u::m,
                  p_fl,
                  p_hd,
                  stair_x1 + 0.04f * u::m,
                  rail_top,
                  p_hd + 0.06f * u::m,
                  dark_steel);

        // 7c. Walkable exterior timber-and-steel staircase along the right side
        // (climbing from front apron z = +10.15 m up to balcony z = +5.95 m!).
        constexpr int stair_steps = 15;
        const meters_t stair_z_start = bal_z + 4.20f * u::m; // +10.15 m
        const meters_t stair_run = 0.28f * u::m;
        const meters_t stair_rise =
          (p_fl - fl) / static_cast<float> (stair_steps);
        // Twin angled steel stringers + outer handrail!
        dl.material (0.58f, 0.38f, 0.10f);
        for (const meters_t sx :
             { stair_x0 + 0.05f * u::m, stair_x1 - 0.05f * u::m }) {
          emit_beam (dl,
                     displacement (sx, fl + 0.06f * u::m, stair_z_start),
                     displacement (sx, p_fl - 0.10f * u::m, bal_z),
                     0.075f * u::m,
                     dark_steel);
          emit_beam (dl,
                     displacement (sx, fl + 1.04f * u::m, stair_z_start),
                     displacement (sx, rail_top, bal_z),
                     0.032f * u::m,
                     dark_steel);
        }
        // Vertical stair railing posts.
        for (int p = 0; p <= 5; ++p) {
          const proportion_t frac =
            (static_cast<float> (p) / 5.0f) * proportion[one];
          const meters_t pz =
            stair_z_start - 4.20f * u::m * frac.numerical_value_in (one);
          const meters_t py = fl + (p_fl - fl) * frac.numerical_value_in (one);
          for (const meters_t sx :
               { stair_x0 + 0.05f * u::m, stair_x1 - 0.05f * u::m })
            emit_box (dl,
                      sx - 0.025f * u::m,
                      py,
                      pz - 0.025f * u::m,
                      sx + 0.025f * u::m,
                      py + 1.04f * u::m,
                      pz + 0.025f * u::m,
                      dark_steel);
        }
        for (const meters_t sx :
             { stair_x0 + .05f * u::m, stair_x1 - .05f * u::m })
          emit_beam (dl,
                     displacement (sx, fl + .57f * u::m, stair_z_start),
                     displacement (sx, rail_mid, bal_z),
                     .02f * u::m,
                     dark_steel);
        // Individual oak stair treads + walkable Box3D step colliders!
        dl.material (0.0f, 0.72f, 0.0f);
        for (int s = 0; s < stair_steps; ++s) {
          const meters_t ty = fl + static_cast<float> (s + 1) * stair_rise;
          const meters_t tz1 =
            stair_z_start - static_cast<float> (s) * stair_run;
          const meters_t tz0 = tz1 - stair_run - 0.04f * u::m;
          building_box (dl,
                        stair_x0,
                        ty - 0.065f * u::m,
                        tz0,
                        stair_x1,
                        ty,
                        tz1,
                        stair_tread,
                        materials.boards.get (),
                        0.008f * u::m);
          add_local_box (frame,
                         stair_x0 - 0.02f * u::m,
                         std::max (fl, ty - stair_rise - 0.04f * u::m),
                         tz0,
                         stair_x1 + 0.02f * u::m,
                         ty,
                         tz1,
                         true,
                         box_colliders);
        }

        // 7d. The same timber-lined steel sash turns both corners. Work
        // from the outside face of the siding, looking out along local +Z.
        const DisplayColor birch (.92f, .70f, .44f);
        const meters_t win_sill = p_fl + 0.44f * u::m;
        const meters_t win_head = p_roof - 0.24f * u::m;
        const meters_t door_x0 = 7.00f * u::m;
        const meters_t door_x1 = 9.20f * u::m;
        const meters_t door_head = p_fl + 2.34f * u::m;
        const meters_t pane = -.10f * u::m;
        const auto sash = [&] (meters_t bay, int count) {
          const meters_t half = bay * count / 2;
          const auto rail = [&] (meters_t y, meters_t depth) {
            emit_box (dl,
                      -half,
                      y - .04f * u::m,
                      -wt - .012f * u::m,
                      half,
                      y + .04f * u::m,
                      depth,
                      dark_steel);
          };
          dl.material (.46f, .41f, .12f);
          rail (win_sill, .06f * u::m);
          rail (win_head, .06f * u::m);
          rail (win_head - .46f * u::m, pane + .04f * u::m);
          for (int i = 0; i <= count; ++i) {
            const meters_t x = i * bay - half;
            emit_box (dl,
                      x - .045f * u::m,
                      win_sill,
                      -wt,
                      x + .045f * u::m,
                      win_head,
                      .015f * u::m,
                      dark_steel);
            // Wider pressure strip against the recessed pane.
            emit_box (dl,
                      x - .068f * u::m,
                      win_sill,
                      pane - .024f * u::m,
                      x + .068f * u::m,
                      win_head,
                      pane + .024f * u::m,
                      DisplayColor (.10f, .13f, .14f));
          }
          dl.material (0.f, .62f, .06f);
          building_box (dl,
                        -half,
                        win_sill,
                        -wt - .16f * u::m,
                        half,
                        win_sill + .065f * u::m,
                        pane + .015f * u::m,
                        birch,
                        materials.boards.get (),
                        .009f * u::m);
          for (int i = 0; i <= count; ++i) {
            const meters_t x = i * bay - half;
            building_box (dl,
                          x - .056f * u::m,
                          win_sill + .065f * u::m,
                          -wt - .045f * u::m,
                          x + .056f * u::m,
                          win_head,
                          -wt,
                          birch,
                          materials.boards.get ());
          }
        };

        // Back wall (-p_hw .. +p_hw at z = -p_hd).
        dl.material (0.0f, 0.72f, 0.04f);
        building_box (dl,
                      -p_hw,
                      p_fl,
                      -p_hd,
                      p_hw,
                      p_roof,
                      -p_hd + wt,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -p_hw + wt,
                      p_fl,
                      -p_hd + wt,
                      p_hw - wt,
                      p_roof - 0.06f * u::m,
                      -p_hd + wt + 0.04f * u::m,
                      loft_wall_in,
                      materials.boards.get (),
                      m0,
                      0.6f * u::m);

        // Cover the broad siding joints, leaving individual board seams
        // to the mipmapped grain. Return the battens down the end piers.
        const DisplayColor batten (.32f, .39f, .44f);
        const meters_t pitch = model_mesh::material_repeat / 4;
        for (int i = -17; i <= 17; ++i) {
          const meters_t x = i * pitch;
          emit_box (dl,
                    x - .042f * u::m,
                    p_fl,
                    -p_hd - .045f * u::m,
                    x + .042f * u::m,
                    p_roof,
                    -p_hd,
                    batten);
        }

        // Skirting, service trunking and the operators' logbook shelves.
        const meters_t lining = -p_hd + wt + .04f * u::m;
        emit_box (dl,
                  -p_hw + wt,
                  p_fl,
                  lining,
                  p_hw - wt,
                  p_fl + .14f * u::m,
                  lining + .035f * u::m,
                  wood_dark);
        emit_box (dl,
                  -p_hw + wt,
                  p_fl + .60f * u::m,
                  lining,
                  p_hw - wt,
                  p_fl + .72f * u::m,
                  lining + .08f * u::m,
                  dark_steel);
        for (const int side : { -1, 1 }) {
          const meters_t cx = side * 6.93f * u::m;
          const meters_t left = cx - .81f * u::m;
          const meters_t right = cx + .81f * u::m;
          const meters_t front = lining + .36f * u::m;
          const meters_t bottom = p_fl + .91f * u::m;
          const meters_t top = bottom + 1.26f * u::m;
          for (const meters_t x : { left, right })
            emit_box (dl,
                      x - .023f * u::m,
                      bottom,
                      lining,
                      x + .023f * u::m,
                      top,
                      front,
                      loft_ceiling);
          for (int row = 0; row <= 3; ++row) {
            const meters_t shelf = bottom + .42f * u::m * row;
            emit_box (dl,
                      left,
                      shelf,
                      lining,
                      right,
                      shelf + .035f * u::m,
                      front,
                      loft_ceiling);
            if (row == 3)
              break;
            for (int j = 0; j < 15 - row * 3; ++j) {
              const meters_t x = left + (.05f + j * .096f) * u::m;
              const meters_t y = shelf + .035f * u::m;
              const meters_t spine = front - (.02f + .008f * (j % 3)) * u::m;
              const DisplayColor cover = j % 5 == 1 ? falu_red : loft_cladding;
              emit_box (dl,
                        x,
                        y,
                        lining + .01f * u::m,
                        x + .089f * u::m,
                        y + .32f * u::m,
                        spine,
                        cover);
              emit_box (dl,
                        x + .012f * u::m,
                        y + .135f * u::m,
                        spine,
                        x + .077f * u::m,
                        y + .29f * u::m,
                        spine + .003f * u::m,
                        trim_white);
            }
          }
        }
        // Left & right side walls with wide side panoramic window openings!
        for (const int side : { -1, 1 }) {
          const meters_t x0 = side < 0 ? -p_hw : p_hw - wt;
          const meters_t x1 = side < 0 ? -p_hw + wt : p_hw;
          for (int i : { -7, -6, -5, -4, 5, 6, 7 }) {
            const meters_t z = i * pitch;
            emit_box (dl,
                      x0 - .045f * u::m,
                      p_fl,
                      z - .042f * u::m,
                      x1 + .045f * u::m,
                      p_roof,
                      z + .042f * u::m,
                      batten);
          }
          // Knee wall + header + front/rear piers around z = -2.2 .. +2.8 m.
          building_box (dl,
                        x0,
                        p_fl,
                        -p_hd + wt,
                        x1,
                        p_roof,
                        -2.20f * u::m,
                        loft_cladding,
                        materials.boards.get (),
                        m0,
                        0.45f * u::m);
          building_box (dl,
                        x0,
                        p_fl,
                        2.80f * u::m,
                        x1,
                        p_roof,
                        p_hd - wt,
                        loft_cladding,
                        materials.boards.get (),
                        m0,
                        0.45f * u::m);
          building_box (dl,
                        x0,
                        p_fl,
                        -2.20f * u::m,
                        x1,
                        win_sill,
                        2.80f * u::m,
                        loft_cladding,
                        materials.boards.get (),
                        m0,
                        0.45f * u::m);
          building_box (dl,
                        x0,
                        win_head,
                        -2.20f * u::m,
                        x1,
                        p_roof,
                        2.80f * u::m,
                        loft_cladding,
                        materials.boards.get (),
                        m0,
                        0.45f * u::m);
          // Dropped timber blinds leave a clear seated view of the forest.
          const meters_t inside = side * (p_hw - wt - .05f * u::m);
          const meters_t blind_front = inside - .055f * u::m;
          const meters_t blind_back = inside + .055f * u::m;
          for (int slat = 0; slat < 10; ++slat) {
            const meters_t y = win_head - (.04f + slat * .082f) * u::m;
            emit_box (dl,
                      blind_front,
                      y,
                      -2.21f * u::m,
                      blind_back,
                      y + .028f * u::m,
                      2.81f * u::m,
                      loft_ceiling);
          }
          for (const meters_t z : { -1.95f * u::m, .3f * u::m, 2.55f * u::m })
            emit_box (dl,
                      inside - .014f * u::m,
                      win_head - .78f * u::m,
                      z,
                      inside + .014f * u::m,
                      win_head,
                      z + .024f * u::m,
                      dark_steel);
          dl.push ();
          dl.translate (displacement (side * p_hw, m0, .30f * u::m));
          dl.rotate (side * 90.f * u::deg, Vec3 (0, 1, 0));
          sash (2.50f * u::m, 2);
          dl.pop ();
          dl.material (0.0f, 0.72f, 0.04f);
        }

        // Front wall (z = p_hd - wt .. p_hd):
        // Huge panoramic window band x = -10.10 .. +6.40 m, door frame at
        // x = +7.00 .. +9.20 m, solid corner piers & low knee wall!
        building_box (dl,
                      -p_hw,
                      p_fl,
                      p_hd - wt,
                      -10.10f * u::m,
                      p_roof,
                      p_hd,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -10.10f * u::m,
                      p_fl,
                      p_hd - wt,
                      6.40f * u::m,
                      win_sill,
                      p_hd,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -10.10f * u::m,
                      win_head,
                      p_hd - wt,
                      6.40f * u::m,
                      p_roof,
                      p_hd,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      6.40f * u::m,
                      p_fl,
                      p_hd - wt,
                      door_x0,
                      p_roof,
                      p_hd,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      door_x1,
                      p_fl,
                      p_hd - wt,
                      p_hw,
                      p_roof,
                      p_hd,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        // Header above open balcony doorway.
        building_box (dl,
                      door_x0,
                      door_head,
                      p_hd - wt,
                      door_x1,
                      p_roof,
                      p_hd,
                      loft_cladding,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        // White architectural corner trims & doorway surround.
        dl.material (0.0f, 0.72f, 0.04f);
        for (const meters_t cx : { -p_hw - 0.04f * u::m, p_hw - 0.14f * u::m })
          for (const meters_t cz :
               { -p_hd - 0.04f * u::m, p_hd - 0.14f * u::m })
            building_box (dl,
                          cx,
                          p_fl,
                          cz,
                          cx + 0.18f * u::m,
                          p_roof + 0.02f * u::m,
                          cz + 0.18f * u::m,
                          trim_white,
                          nullptr,
                          0.012f * u::m);
        // Crisp doorway frame + thin dark-steel panoramic window mullions.
        dl.material (0.55f, 0.36f, 0.14f);
        emit_box (dl,
                  door_x0 - 0.06f * u::m,
                  p_fl,
                  p_hd - wt - 0.03f * u::m,
                  door_x0 + 0.05f * u::m,
                  door_head + 0.06f * u::m,
                  p_hd + 0.03f * u::m,
                  trim_white);
        emit_box (dl,
                  door_x1 - 0.05f * u::m,
                  p_fl,
                  p_hd - wt - 0.03f * u::m,
                  door_x1 + 0.06f * u::m,
                  door_head + 0.06f * u::m,
                  p_hd + 0.03f * u::m,
                  trim_white);
        emit_box (dl,
                  door_x0 - 0.06f * u::m,
                  door_head - 0.04f * u::m,
                  p_hd - wt - 0.03f * u::m,
                  door_x1 + 0.06f * u::m,
                  door_head + 0.06f * u::m,
                  p_hd + 0.03f * u::m,
                  trim_white);
        dl.push ();
        dl.translate (displacement (-1.85f * u::m, m0, p_hd));
        sash (3.30f * u::m, 5);
        dl.pop ();

        // 7e. Warm timber interior ceiling + overhanging flat slate roof deck +
        // dark-steel parapet rim + rooftop cable trays connecting all 3 radars!
        dl.material (0.0f, 0.72f, 0.0f);
        building_box (dl,
                      -p_hw + wt,
                      p_roof - 0.06f * u::m,
                      -p_hd + wt,
                      p_hw - wt,
                      p_roof,
                      p_hd - wt,
                      loft_ceiling,
                      materials.boards.get (),
                      m0,
                      0.7f * u::m);
        // Exposed glulam ribs carry the roof across the window bays. The
        // same rafters continue outside over the gallery.
        for (int i = 0; i <= 6; ++i) {
          const meters_t x = (-10.10f + 3.30f * i) * u::m;
          building_box (dl,
                        x - .09f * u::m,
                        p_roof - .25f * u::m,
                        -p_hd + wt,
                        x + .09f * u::m,
                        p_roof,
                        bal_z,
                        birch,
                        materials.boards.get (),
                        .009f * u::m);
          building_box (dl,
                        x - .08f * u::m,
                        p_fl + .18f * u::m,
                        p_hd + .02f * u::m,
                        x + .08f * u::m,
                        p_roof - .25f * u::m,
                        p_hd + .17f * u::m,
                        birch,
                        materials.boards.get (),
                        .009f * u::m);
          // Keep the end grain off the wet balcony in a steel shoe.
          emit_box (dl,
                    x - .095f * u::m,
                    p_fl,
                    p_hd + .01f * u::m,
                    x + .095f * u::m,
                    p_fl + .18f * u::m,
                    p_hd + .18f * u::m,
                    dark_steel);
          emit_beam (dl,
                     displacement (x, p_roof - .92f * u::m, p_hd + .1f * u::m),
                     displacement (x, p_roof - .2f * u::m, bal_z - .18f * u::m),
                     .062f * u::m,
                     birch);
          for (int j = 1; j < 8 && i < 6; ++j) {
            const meters_t sx = x + j * .4125f * u::m;
            emit_box (dl,
                      sx - .022f * u::m,
                      p_roof - .12f * u::m,
                      -p_hd + wt,
                      sx + .022f * u::m,
                      p_roof - .06f * u::m,
                      p_hd - wt,
                      birch);
          }
        }
        // Slatted rain screen by the door.
        for (int i = 0; i < 10; ++i) {
          if (i == 2 || i == 3)
            continue; // The last gallery post occupies these two slots.
          const meters_t x = door_x1 + (.11f + i * .14f) * u::m;
          building_box (dl,
                        x,
                        p_fl,
                        p_hd,
                        x + .065f * u::m,
                        p_roof - .25f * u::m,
                        p_hd + .105f * u::m,
                        birch,
                        materials.boards.get ());
        }
        const DisplayColor diffuser (1.f, .89f, .68f);
        for (int i = 0; i < 6; ++i) {
          const meters_t x = (-8.45f + 3.30f * i) * u::m;
          for (const meters_t z : { -2.1f * u::m, .6f * u::m, 2.68f * u::m }) {
            for (const int side : { -1, 1 }) {
              const meters_t sx = x + side * .86f * u::m;
              emit_cyl_y (dl,
                          sx,
                          z,
                          p_roof - .34f * u::m,
                          p_roof - .06f * u::m,
                          .009f * u::m,
                          .009f * u::m,
                          5,
                          dark_steel);
            }
            emit_box (dl,
                      x - 1.18f * u::m,
                      p_roof - .385f * u::m,
                      z - .09f * u::m,
                      x + 1.18f * u::m,
                      p_roof - .31f * u::m,
                      z + .09f * u::m,
                      dark_steel);
            dl.lit (false);
            emit_box (dl,
                      x - 1.14f * u::m,
                      p_roof - .41f * u::m,
                      z - .075f * u::m,
                      x + 1.14f * u::m,
                      p_roof - .385f * u::m,
                      z + .075f * u::m,
                      diffuser);
            dl.lit (true);
          }
        }
        // Framed lightbox on the fascia and matching bay plates below.
        emit_box (dl,
                  -3.16f * u::m,
                  p_roof - .30f * u::m,
                  bal_z + .08f * u::m,
                  3.16f * u::m,
                  p_deck + .16f * u::m,
                  bal_z + .23f * u::m,
                  dark_steel);
        dl.lit (false);
        station_panel (dl,
                       instruments.atlas.get (),
                       -3.1f * u::m,
                       p_roof - .25f * u::m,
                       3.1f * u::m,
                       p_deck + .11f * u::m,
                       bal_z + .235f * u::m,
                       0,
                       768,
                       1024,
                       152);
        dl.lit (true);
        for (int i = 0; i < VehicleGaragePlan::bay_count; ++i) {
          const meters_t x = vehicle_garage_bay_x (i);
          emit_box (dl,
                    x - .26f * u::m,
                    wh - .12f * u::m,
                    bal_z + .055f * u::m,
                    x + .26f * u::m,
                    p_fl + .12f * u::m,
                    bal_z + .115f * u::m,
                    dark_steel);
          dl.lit (false);
          station_panel (dl,
                         instruments.atlas.get (),
                         x - .22f * u::m,
                         wh - .08f * u::m,
                         x + .22f * u::m,
                         p_fl + .08f * u::m,
                         bal_z + .12f * u::m,
                         512 + 100 * i,
                         924,
                         100,
                         100);
          dl.lit (true);
          emit_box (dl,
                    x - .91f * u::m,
                    wh - .08f * u::m,
                    hd + .09f * u::m,
                    x + .91f * u::m,
                    wh,
                    hd + .31f * u::m,
                    dark_steel);
          dl.lit (false);
          emit_box (dl,
                    x - .86f * u::m,
                    wh - .14f * u::m,
                    hd + .12f * u::m,
                    x + .86f * u::m,
                    wh - .08f * u::m,
                    hd + .28f * u::m,
                    diffuser);
          dl.lit (true);
        }
        // Overhanging flat roof deck covering loft + front balcony.
        dl.material (0.34f, 0.44f, 0.12f);
        building_box (dl,
                      -hw - 0.05f * u::m,
                      p_roof,
                      -hd - 0.25f * u::m,
                      hw + 0.05f * u::m,
                      p_deck,
                      bal_z + 0.05f * u::m,
                      roof_slate,
                      materials.folded_sheet.get (),
                      0.02f * u::m,
                      .75f * u::m);
        // A board soffit behind the fascia, with a recessed shadow line
        // above the exposed rafter ends and a projecting zinc drip.
        dl.material (0.f, .70f, .04f);
        building_box (dl,
                      -hw,
                      p_roof - .07f * u::m,
                      p_hd,
                      hw,
                      p_roof,
                      bal_z,
                      loft_ceiling,
                      materials.boards.get (),
                      m0,
                      .60f * u::m);
        emit_box (dl,
                  -hw,
                  p_roof - .16f * u::m,
                  bal_z - .12f * u::m,
                  hw,
                  p_roof,
                  bal_z + .02f * u::m,
                  dark_steel);
        dl.material (0.0f, 0.74f, 0.04f);
        building_box (dl,
                      -hw - 0.08f * u::m,
                      p_roof - 0.02f * u::m,
                      bal_z + 0.03f * u::m,
                      hw + 0.08f * u::m,
                      p_deck + 0.04f * u::m,
                      bal_z + 0.09f * u::m,
                      trim_white,
                      nullptr,
                      0.01f * u::m);
        // Rooftop steel parapet curbs + power/data cable trays between radars!
        dl.material (0.52f, 0.42f, 0.10f);
        const meters_t par_top = p_deck + 0.34f * u::m;
        const DisplayColor zinc (.57f, .64f, .67f);
        emit_box (dl,
                  -hw - .11f * u::m,
                  p_deck + .04f * u::m,
                  bal_z - .08f * u::m,
                  hw + .11f * u::m,
                  p_deck + .10f * u::m,
                  bal_z + .14f * u::m,
                  zinc);
        for (int side : { -1, 1 }) {
          const meters_t x = side * (hw - .08f * u::m);
          emit_box (dl,
                    x - .135f * u::m,
                    par_top,
                    -hd - .24f * u::m,
                    x + .135f * u::m,
                    par_top + .06f * u::m,
                    bal_z,
                    zinc);
          const meters_t edge = side * (hw + .055f * u::m);
          emit_box (dl,
                    edge - .035f * u::m,
                    p_roof - .02f * u::m,
                    -hd - .25f * u::m,
                    edge + .035f * u::m,
                    p_deck,
                    bal_z + .03f * u::m,
                    trim_white);
        }
        emit_box (dl,
                  -hw + .215f * u::m,
                  par_top,
                  -hd - .24f * u::m,
                  hw - .215f * u::m,
                  par_top + .06f * u::m,
                  -hd,
                  zinc);
        emit_box (dl,
                  -hw,
                  p_deck,
                  -hd - 0.20f * u::m,
                  hw,
                  par_top,
                  -hd - 0.04f * u::m,
                  dark_steel);
        emit_box (dl,
                  -hw,
                  p_deck,
                  -hd - 0.20f * u::m,
                  -hw + 0.16f * u::m,
                  par_top,
                  bal_z,
                  dark_steel);
        emit_box (dl,
                  hw - 0.16f * u::m,
                  p_deck,
                  -hd - 0.20f * u::m,
                  hw,
                  par_top,
                  bal_z,
                  dark_steel);
        // Rooftop armored cable conduit linking all 3 radar towers.
        emit_box (dl,
                  programming_house_radar_x[0],
                  p_deck,
                  programming_house_radar_z - 0.18f * u::m,
                  programming_house_radar_x[2],
                  p_deck + 0.12f * u::m,
                  programming_house_radar_z + 0.18f * u::m,
                  DisplayColor (0.34f, 0.37f, 0.40f));

        // 7f. THREE ROOFTOP RADAR LATTICE PEDESTALS (left, center, right)!
        emit_radar_tower_pedestal (dl,
                                   programming_house_radar_x[0],
                                   p_deck,
                                   programming_house_radar_z,
                                   1.75f * u::m,
                                   0.66f * u::m,
                                   0.42f * u::m);
        emit_radar_tower_pedestal (dl,
                                   programming_house_radar_x[1],
                                   p_deck,
                                   programming_house_radar_z,
                                   2.35f * u::m,
                                   0.92f * u::m,
                                   0.58f * u::m);
        emit_radar_tower_pedestal (dl,
                                   programming_house_radar_x[2],
                                   p_deck,
                                   programming_house_radar_z,
                                   1.85f * u::m,
                                   0.70f * u::m,
                                   0.45f * u::m);

        // =====================================================================
        // 8. MUCH COMPUTERS INSIDE THE PROGRAMMING HOUSE!
        // 16 multi-monitor workstations (52 screens) + 4 tall 42U server racks
        // + giant 8.3 m Mission Control & Code Wall Dashboard + 3 ceiling-hung
        // telemetry monitors!
        // =====================================================================
        // 8a. Zone A — Front Panoramic Window Coding Row (6 workstations):
        // Left & right angled corner triple-monitor pods + 4 front-window
        // dual-monitor + laptop desks.
        emit_computer_workstation (dl,
                                   instruments,
                                   materials.boards.get (),
                                   -8.95f * u::m,
                                   p_fl,
                                   2.80f * u::m,
                                   68.0f * u::deg,
                                   3,
                                   false,
                                   true,
                                   0);
        const std::array<meters_t, 4> front_xs {
          -5.55f * u::m,
          -2.85f * u::m,
          -0.15f * u::m,
          2.55f * u::m,
        };
        for (std::size_t i = 0; i < front_xs.size (); ++i)
          emit_computer_workstation (dl,
                                     instruments,
                                     materials.boards.get (),
                                     front_xs[i],
                                     p_fl,
                                     3.48f * u::m,
                                     180.0f * u::deg,
                                     2,
                                     false,
                                     true,
                                     static_cast<int> (i + 1));
        emit_computer_workstation (dl,
                                   instruments,
                                   materials.boards.get (),
                                   5.25f * u::m,
                                   p_fl,
                                   3.05f * u::m,
                                   -58.0f * u::deg,
                                   3,
                                   false,
                                   true,
                                   5);

        // 8b. Zone B — Center Back-to-Back Coding Island (6 triple-monitor
        // workstations: 3 facing +Z right out the panoramic windows, 3 facing
        // -Z toward the Mission Control console!).
        const std::array<meters_t, 3> island_xs {
          -5.40f * u::m,
          -1.60f * u::m,
          2.20f * u::m,
        };
        for (std::size_t i = 0; i < island_xs.size (); ++i) {
          emit_computer_workstation (dl,
                                     instruments,
                                     materials.boards.get (),
                                     island_xs[i],
                                     p_fl,
                                     0.95f * u::m,
                                     0.0f * u::deg,
                                     3,
                                     false,
                                     (i % 2 == 0),
                                     static_cast<int> (6 + i));
          emit_computer_workstation (dl,
                                     instruments,
                                     materials.boards.get (),
                                     island_xs[i],
                                     p_fl,
                                     0.05f * u::m,
                                     180.0f * u::deg,
                                     3,
                                     false,
                                     (i % 2 == 1),
                                     static_cast<int> (9 + i));
        }

        // 8c. Zone C — Back Mission Control & Radar Telemetry Row (4 double-
        // stacked 5-monitor workstations facing +Z straight out the glass!).
        const std::array<meters_t, 4> back_xs {
          -5.25f * u::m,
          -1.85f * u::m,
          1.55f * u::m,
          4.95f * u::m,
        };
        for (std::size_t i = 0; i < back_xs.size (); ++i)
          emit_computer_workstation (dl,
                                     instruments,
                                     materials.boards.get (),
                                     back_xs[i],
                                     p_fl,
                                     -3.05f * u::m,
                                     0.0f * u::deg,
                                     3,
                                     true,
                                     true,
                                     static_cast<int> (12 + i));

        // 8d. Zone D — 4 Tall 42U Server Rack Cabinets flanking the back wall.
        for (std::size_t i = 0; i < 4; ++i) {
          const std::array<meters_t, 4> rack_xs {
            -9.65f * u::m,
            -8.60f * u::m,
            8.55f * u::m,
            9.60f * u::m,
          };
          emit_server_rack (
            dl, rack_xs[i], p_fl, -3.65f * u::m, static_cast<int> (i * 5 + 1));
        }

        // 8e. Zone E — Giant 8.3 m Mission Control & Code Wall Dashboard +
        // 3 ceiling-hung overhead radar/code monitors facing out the front!
        emit_wall_dashboard (dl, instruments, p_fl, -p_hd + wt + 0.04f * u::m);
        for (std::size_t i = 0; i < 3; ++i) {
          const std::array<meters_t, 3> hang_xs {
            -6.20f * u::m,
            -1.40f * u::m,
            3.40f * u::m,
          };
          dl.material (0.52f, 0.38f, 0.10f);
          emit_cyl_y (dl,
                      hang_xs[i],
                      3.40f * u::m,
                      p_roof - 0.62f * u::m,
                      p_roof - 0.04f * u::m,
                      0.022f * u::m,
                      0.022f * u::m,
                      6,
                      dark_steel);
          dl.push ();
          dl.translate (Vec3 (meters_value (hang_xs[i]),
                              meters_value (p_roof - 0.56f * u::m),
                              3.40f));
          dl.rotate (14.0f * u::deg, Vec3 (1.0f, 0.0f, 0.0f));
          emit_monitor_panel (dl,
                              instruments,
                              1.45f * u::m,
                              0.58f * u::m,
                              static_cast<int> (i + 2),
                              false,
                              m0);
          dl.pop ();
        }

        // 8f. Panoramic glass panes (front + both sides), drawn after interior
        // desks and batched to the glass pass so glowing computers show crisply
        // from outside!
        window_glass (dl,
                      { displacement (-10.10f * u::m, win_sill, p_hd + pane),
                        displacement (6.40f * u::m, win_sill, p_hd + pane),
                        displacement (6.40f * u::m, win_head, p_hd + pane),
                        displacement (-10.10f * u::m, win_head, p_hd + pane) },
                      axis_z);
        for (const int side : { -1, 1 }) {
          const meters_t gx = side * (p_hw + pane);
          window_glass (dl,
                        { displacement (gx, win_sill, -2.20f * u::m),
                          displacement (gx, win_sill, 2.80f * u::m),
                          displacement (gx, win_head, 2.80f * u::m),
                          displacement (gx, win_head, -2.20f * u::m) },
                        static_cast<float> (side) * axis_x);
        }

        // =====================================================================
        // 9. Solid Box3D colliders: ground slab + widened apron, ground walls &
        // piers, 2nd-floor Programming House deck + balcony + railings, loft
        // walls (leaving the +7.0..+9.2 m doorway open), and flat roof deck!
        // =====================================================================
        add_local_box (frame,
                       -hw - 0.45f * u::m,
                       fl - 0.40f * u::m,
                       -hd - 0.30f * u::m,
                       apron_rx,
                       fl,
                       hd + apron,
                       true,
                       box_colliders);
        // Ground-floor back wall.
        add_local_box (frame,
                       -hw,
                       fl,
                       -hd - 0.05f * u::m,
                       hw,
                       wh + 0.04f * u::m,
                       -hd + wt + 0.04f * u::m,
                       false,
                       box_colliders);
        // Ground-floor left & right side walls.
        add_local_box (frame,
                       -hw - 0.05f * u::m,
                       fl,
                       -hd,
                       -hw + wt + 0.04f * u::m,
                       wh + 0.04f * u::m,
                       hd,
                       false,
                       box_colliders);
        add_local_box (frame,
                       hw - wt - 0.04f * u::m,
                       fl,
                       -hd,
                       hw + 0.05f * u::m,
                       wh + 0.04f * u::m,
                       hd,
                       false,
                       box_colliders);
        // Ground-floor interior bay piers along the front face.
        for (std::size_t col = 1; col < VehicleGaragePlan::bay_count; ++col) {
          const meters_t px =
            -hw + static_cast<float> (col) * vehicle_garage_bay_width;
          add_local_box (frame,
                         px - 0.18f * u::m,
                         fl,
                         hd - 0.22f * u::m,
                         px + 0.18f * u::m,
                         clear_h,
                         hd + 0.18f * u::m,
                         false,
                         box_colliders);
        }
        // Ground-floor front header lintel above all 5 bays.
        add_local_box (frame,
                       -hw,
                       clear_h,
                       hd - wt - 0.04f * u::m,
                       hw,
                       wh + 0.04f * u::m,
                       hd + 0.08f * u::m,
                       false,
                       box_colliders);
        // Solid 2nd-floor slab + overhanging front balcony (seals all 5 garage
        // bays from above and provides a walkable floor at y = p_fl!).
        add_local_box (frame,
                       -hw - 0.12f * u::m,
                       wh,
                       -hd - 0.15f * u::m,
                       hw + 0.12f * u::m,
                       p_fl,
                       bal_z + 0.06f * u::m,
                       true,
                       box_colliders);
        // Flush top stair landing beside the balcony.
        add_local_box (frame,
                       hw,
                       wh,
                       p_hd,
                       stair_x1 + 0.04f * u::m,
                       p_fl,
                       bal_z + 0.06f * u::m,
                       true,
                       box_colliders);
        // Balcony & landing safety rail colliders (front, left, back landing).
        add_local_box (frame,
                       -hw - 0.06f * u::m,
                       p_fl,
                       bal_z - 0.08f * u::m,
                       hw + 0.04f * u::m,
                       rail_top,
                       bal_z + 0.06f * u::m,
                       false,
                       box_colliders);
        add_local_box (frame,
                       -hw - 0.08f * u::m,
                       p_fl,
                       p_hd,
                       -hw + 0.04f * u::m,
                       rail_top,
                       bal_z + 0.06f * u::m,
                       false,
                       box_colliders);
        add_local_box (frame,
                       hw,
                       p_fl,
                       p_hd - 0.04f * u::m,
                       stair_x1 + 0.06f * u::m,
                       rail_top,
                       p_hd + 0.08f * u::m,
                       false,
                       box_colliders);
        add_local_box (frame,
                       stair_x1 - 0.04f * u::m,
                       p_fl,
                       p_hd,
                       stair_x1 + 0.08f * u::m,
                       rail_top,
                       bal_z + 0.06f * u::m,
                       false,
                       box_colliders);
        // Programming House walls (back, left, right, and front split around
        // the open 2.2 m balcony doorway at x = +7.0 .. +9.2 m).
        add_local_box (frame,
                       -p_hw,
                       p_fl,
                       -p_hd - 0.04f * u::m,
                       p_hw,
                       p_roof,
                       -p_hd + wt + 0.04f * u::m,
                       false,
                       box_colliders);
        add_local_box (frame,
                       -p_hw - 0.04f * u::m,
                       p_fl,
                       -p_hd,
                       -p_hw + wt + 0.04f * u::m,
                       p_roof,
                       p_hd,
                       false,
                       box_colliders);
        add_local_box (frame,
                       p_hw - wt - 0.04f * u::m,
                       p_fl,
                       -p_hd,
                       p_hw + 0.04f * u::m,
                       p_roof,
                       p_hd,
                       false,
                       box_colliders);
        add_local_box (frame,
                       -p_hw,
                       p_fl,
                       p_hd - wt - 0.04f * u::m,
                       door_x0,
                       p_roof,
                       p_hd + 0.04f * u::m,
                       false,
                       box_colliders);
        add_local_box (frame,
                       door_x1,
                       p_fl,
                       p_hd - wt - 0.04f * u::m,
                       p_hw,
                       p_roof,
                       p_hd + 0.04f * u::m,
                       false,
                       box_colliders);
        add_local_box (frame,
                       door_x0,
                       door_head,
                       p_hd - wt - 0.04f * u::m,
                       door_x1,
                       p_roof,
                       p_hd + 0.04f * u::m,
                       false,
                       box_colliders);
        // Walkable flat Programming House roof deck.
        add_local_box (frame,
                       -hw - 0.08f * u::m,
                       p_roof,
                       -hd - 0.25f * u::m,
                       hw + 0.08f * u::m,
                       p_deck,
                       bal_z + 0.08f * u::m,
                       true,
                       box_colliders);
      }

      // Level concrete blast pad with chamfered curb & gravel fill skirt for
      // either the Survey Shuttle pad or NASA LC-39A.
      void emit_level_launch_apron (render::DrawList& dl,
                                    int half,
                                    meters_t deck_y,
                                    const Mat4& frame,
                                    const PlaceGround& ground,
                                    const position_t& origin,
                                    bool orbiter,
                                    const render::Texture* concrete,
                                    const render::Texture* gravel,
                                    std::vector<mov::SolidBox>& box_colliders) {
        const meters_t h = static_cast<float> (half) * u::m;
        const auto land = [&] (meters_t x, meters_t z) {
          const position_t p = position (frame.transform_point (
            Vec3 (meters_value (x), 0.0f, meters_value (z))));
          return quantity_cast<isq::height> (
            ground.ground (plan (p)) - terrain::surface_elevation_point (
                                         position_value (origin)[1] * u::m));
        };
        const auto flat_deck = [&] (meters_t, meters_t) { return deck_y; };
        gravel_edge (dl, h, -h, h, flat_deck, land, gravel);

        // Deep concrete plinth so sloped edges never reveal a gap.
        dl.material (0.0f, 0.88f, 0.0f);
        building_box (dl,
                      -h,
                      -1.5f * u::m,
                      -h,
                      h,
                      deck_y - 0.02f * u::m,
                      h,
                      DisplayColor (0.37f, 0.37f, 0.36f),
                      gravel,
                      0.035f * u::m);

        std::vector<meters_t> cuts;
        for (int i = -half; i <= half; ++i)
          cuts.push_back (static_cast<float> (i) * u::m);
        for (int sign : { -1, 1 }) {
          cuts.push_back (static_cast<float> (sign) * (h - 1.16f * u::m));
          cuts.push_back (static_cast<float> (sign) * 0.095f * u::m);
        }
        std::sort (cuts.begin (), cuts.end ());
        dl.material (0.0f, 0.85f, 0.0f);
        dl.set_texture (concrete ? concrete : gravel, true);
        for (std::size_t i = 1; i < cuts.size (); ++i)
          for (std::size_t j = 1; j < cuts.size (); ++j) {
            const meters_t x0 = cuts[i - 1], x1 = cuts[i];
            const meters_t z0 = cuts[j - 1], z1 = cuts[j];
            const meters_t x = 0.5f * (x0 + x1), z = 0.5f * (z0 + z1);
            const meters_t edge = std::max (abs (x), abs (z));
            const bool line = edge > h - 1.16f * u::m && edge < h - 1.0f * u::m;
            const bool trench = orbiter && abs (x) < 2.0f * u::m &&
                                z < -3.0f * u::m && z > -10.0f * u::m;
            const bool centre = abs (x) < 0.095f * u::m && z > -3.0f * u::m &&
                                z < h - 2.0f * u::m;
            dl.color (trench    ? DisplayColor (0.25f, 0.23f, 0.21f)
                      : line    ? DisplayColor (0.80f, 0.60f, 0.19f)
                      : centre  ? DisplayColor (0.83f, 0.82f, 0.74f)
                      : orbiter ? DisplayColor (0.57f, 0.55f, 0.52f)
                                : DisplayColor (0.43f, 0.45f, 0.44f));
            const meters_t y = deck_y - (trench ? 0.045f * u::m : m0);
            paving_face (dl,
                         { displacement (x0, y, z0),
                           displacement (x0, y, z1),
                           displacement (x1, y, z1),
                           displacement (x1, y, z0) });
          }
        dl.set_texture (nullptr);
        if (orbiter) {
          dl.material (0.7f, 0.59f, 0.0f);
          for (meters_t z = -9.93f * u::m; z < -3.0f * u::m;
               z += 0.26f * u::m) {
            dl.color (DisplayColor (0.34f, 0.32f, 0.29f));
            paving_face (
              dl,
              { displacement (-2.0f * u::m, deck_y - 0.005f * u::m, z),
                displacement (
                  -2.0f * u::m, deck_y - 0.005f * u::m, z + 0.085f * u::m),
                displacement (
                  2.0f * u::m, deck_y - 0.005f * u::m, z + 0.085f * u::m),
                displacement (2.0f * u::m, deck_y - 0.005f * u::m, z) });
          }
        }
        // Solid level floor slab collider for the launch apron.
        add_local_box (frame,
                       -h,
                       deck_y - 0.40f * u::m,
                       -h,
                       h,
                       deck_y,
                       h,
                       true,
                       box_colliders);
      }

      void record_launch_site (render::DrawList& dl,
                               const LaunchSitePlan& site,
                               const BuildingMaterials& materials,
                               const render::Texture* concrete,
                               std::vector<mov::Trunk>& colliders,
                               std::vector<mov::SolidBox>& box_colliders,
                               const PlaceGround& ground) {
        const DisplayColor red (0.56f, 0.18f, 0.12f);
        const DisplayColor steel (0.47f, 0.51f, 0.51f);
        const DisplayColor cream (0.90f, 0.86f, 0.72f);
        const Mat4 pad = structure_frame (site.at, site.forward);
        const meters_t deck_y = site.deck_height;

        dl.push ();
        dl.mult (pad);
        emit_level_launch_apron (dl,
                                 8,
                                 deck_y,
                                 pad,
                                 ground,
                                 site.at,
                                 false,
                                 concrete,
                                 materials.aggregate.get (),
                                 box_colliders);
        dl.material (0.52f, 0.57f, 0.06f);
        for (meters_t x : { 6.2f * u::m, 7.8f * u::m })
          for (meters_t z : { -3.2f * u::m, -1.3f * u::m }) {
            column_foot (dl, x, z, deck_y, materials.aggregate.get ());
            emit_box (dl,
                      x - 0.10f * u::m,
                      deck_y - 0.2f * u::m,
                      z - 0.10f * u::m,
                      x + 0.10f * u::m,
                      10.4f * u::m,
                      z + 0.10f * u::m,
                      steel);
            mov::Trunk leg;
            leg.root = position (pad.transform_point (Vec3 (
              meters_value (x), meters_value (deck_y), meters_value (z))));
            leg.axis = world_up;
            leg.radius = 0.15f * u::m;
            leg.height = 10.4f * u::m - deck_y;
            colliders.push_back (leg);
          }
        for (int level = 0; level < 5; ++level) {
          for (int sign : { -1, 1 }) {
            dl.push ();
            dl.translate (7.0f, 0.9f + 1.95f * level, -3.2f);
            dl.rotate (sign * 0.68f * u::rad, axis_z);
            dl.scale (0.075f, 2.48f, 0.075f);
            dl.color (steel);
            dl.cube (1.0f);
            dl.pop ();
          }
        }
        for (int rung = 1; rung < 31; ++rung) {
          const meters_t y = 0.32f * rung * u::m;
          emit_box (dl,
                    6.17f * u::m,
                    y,
                    -2.72f * u::m,
                    6.23f * u::m,
                    y + 0.04f * u::m,
                    -2.18f * u::m,
                    steel);
        }
        for (const meters_t z : { -2.72f * u::m, -2.18f * u::m })
          emit_box (dl,
                    6.17f * u::m,
                    deck_y,
                    z,
                    6.23f * u::m,
                    10.1f * u::m,
                    z + 0.04f * u::m,
                    steel);
        for (const meters_t y : { 3.0f * u::m, 6.4f * u::m, 9.8f * u::m }) {
          emit_box (dl,
                    5.1f * u::m,
                    y,
                    -3.6f * u::m,
                    8.2f * u::m,
                    y + 0.3f * u::m,
                    -0.9f * u::m,
                    red);
          add_local_box (pad,
                         5.1f * u::m,
                         y,
                         -3.6f * u::m,
                         8.2f * u::m,
                         y + 0.3f * u::m,
                         -0.9f * u::m,
                         false,
                         box_colliders);
          for (const auto z : { -3.53f * u::m, -.97f * u::m }) {
            for (const auto x : { 5.18f * u::m, 6.70f * u::m, 8.12f * u::m })
              emit_box (dl,
                        x - .025f * u::m,
                        y + .30f * u::m,
                        z - .025f * u::m,
                        x + .025f * u::m,
                        y + 1.15f * u::m,
                        z + .025f * u::m,
                        steel);
            emit_box (dl,
                      5.15f * u::m,
                      y + 1.15f * u::m,
                      z - .025f * u::m,
                      8.15f * u::m,
                      y + 1.20f * u::m,
                      z + .025f * u::m,
                      cream);
          }
        }
        dl.pop ();
      }

      void record_nasa_site (render::DrawList& dl,
                             const LaunchSitePlan& site,
                             const BuildingMaterials& materials,
                             const render::Texture* concrete,
                             std::vector<mov::Trunk>& colliders,
                             std::vector<mov::SolidBox>& box_colliders,
                             const PlaceGround& ground) {
        const DisplayColor steel (0.47f, 0.51f, 0.51f);
        const DisplayColor nasa_orange (0.86f, 0.28f, 0.10f);
        const DisplayColor white_room (0.93f, 0.93f, 0.91f);
        const DisplayColor tower_grey (0.36f, 0.39f, 0.43f);
        const Mat4 npad = structure_frame (site.at, site.forward);
        const meters_t deck_y = site.deck_height;

        dl.push ();
        dl.mult (npad);
        emit_level_launch_apron (dl,
                                 11,
                                 deck_y,
                                 npad,
                                 ground,
                                 site.at,
                                 true,
                                 concrete,
                                 materials.aggregate.get (),
                                 box_colliders);
        // Fixed Service Structure (FSS) gantry tower clear of port wing (+X).
        for (const meters_t x : { 7.6f * u::m, 10.2f * u::m })
          for (const meters_t z : { -1.2f * u::m, 1.8f * u::m }) {
            column_foot (dl, x, z, deck_y, materials.aggregate.get ());
            emit_box (dl,
                      x - 0.14f * u::m,
                      deck_y - 0.3f * u::m,
                      z - 0.14f * u::m,
                      x + 0.14f * u::m,
                      16.6f * u::m,
                      z + 0.14f * u::m,
                      tower_grey);
            mov::Trunk leg;
            leg.root = position (npad.transform_point (Vec3 (
              meters_value (x), meters_value (deck_y), meters_value (z))));
            leg.axis = world_up;
            leg.radius = 0.22f * u::m;
            leg.height = 16.6f * u::m - deck_y;
            colliders.push_back (leg);
          }
        // Central enclosed elevator core painted iconic NASA orange-red.
        building_box (dl,
                      8.45f * u::m,
                      deck_y - 0.2f * u::m,
                      -0.25f * u::m,
                      9.35f * u::m,
                      16.2f * u::m,
                      0.85f * u::m,
                      nasa_orange,
                      materials.folded_sheet.get (),
                      0.045f * u::m);
        add_local_box (npad,
                       8.45f * u::m,
                       deck_y,
                       -0.25f * u::m,
                       9.35f * u::m,
                       16.2f * u::m,
                       0.85f * u::m,
                       false,
                       box_colliders);
        // Six structural catwalk decks + cross-bracing on the FSS tower.
        for (int lvl = 0; lvl < 6; ++lvl) {
          const meters_t ly = (2.7f + 2.65f * static_cast<float> (lvl)) * u::m;
          emit_box (dl,
                    7.35f * u::m,
                    ly,
                    -1.45f * u::m,
                    10.45f * u::m,
                    ly + 0.24f * u::m,
                    2.05f * u::m,
                    lvl % 2 == 0 ? tower_grey : nasa_orange);
          add_local_box (npad,
                         7.35f * u::m,
                         ly,
                         -1.45f * u::m,
                         10.45f * u::m,
                         ly + 0.24f * u::m,
                         2.05f * u::m,
                         false,
                         box_colliders);
          for (const meters_t z : { -1.35f * u::m, 1.96f * u::m }) {
            for (meters_t x : { 7.46f * u::m, 8.90f * u::m, 10.36f * u::m })
              emit_box (dl,
                        x - .027f * u::m,
                        ly + .2f * u::m,
                        z - .027f * u::m,
                        x + .027f * u::m,
                        ly + 1.07f * u::m,
                        z + .027f * u::m,
                        steel);
            for (const meters_t rise : { .66f * u::m, 1.07f * u::m })
              emit_box (dl,
                        7.44f * u::m,
                        ly + rise,
                        z - .025f * u::m,
                        10.38f * u::m,
                        ly + rise + .045f * u::m,
                        z + .025f * u::m,
                        DisplayColor (0.78f, 0.59f, 0.22f));
          }
          for (const meters_t x : { 7.46f * u::m, 10.36f * u::m })
            for (const meters_t rise : { .66f * u::m, 1.07f * u::m })
              emit_box (dl,
                        x - .025f * u::m,
                        ly + rise,
                        -1.35f * u::m,
                        x + .025f * u::m,
                        ly + rise + .045f * u::m,
                        1.96f * u::m,
                        steel);
          for (int face = 0; face < 4; ++face)
            for (const int sign : { -1, 1 }) {
              const bool end = face < 2;
              dl.push ();
              dl.translate (end ? 8.9f : (face == 2 ? 7.6f : 10.2f),
                            meters_value (ly) - 1.27f,
                            end ? (face == 0 ? -1.2f : 1.8f) : 0.3f);
              dl.rotate (sign * (end ? 0.79f : 0.86f) * u::rad,
                         end ? axis_z : axis_x);
              dl.scale (0.085f, end ? 3.64f : 3.94f, 0.085f);
              dl.color (steel);
              dl.cube (1.0f);
              dl.pop ();
            }
        }
        // Retracted Orbiter Crew Access Arm + NASA White Room.
        emit_box (dl,
                  5.35f * u::m,
                  2.65f * u::m,
                  1.88f * u::m,
                  7.85f * u::m,
                  3.15f * u::m,
                  3.20f * u::m,
                  nasa_orange);
        building_box (dl,
                      4.55f * u::m,
                      2.50f * u::m,
                      2.28f * u::m,
                      5.40f * u::m,
                      3.42f * u::m,
                      3.38f * u::m,
                      white_room,
                      nullptr,
                      .065f * u::m);
        dl.material (0.32f, 0.24f, 0.44f);
        building_box (dl,
                      4.67f * u::m,
                      2.95f * u::m,
                      3.376f * u::m,
                      5.27f * u::m,
                      3.25f * u::m,
                      3.389f * u::m,
                      DisplayColor (.22f, .33f, .36f),
                      nullptr,
                      .009f * u::m);
        dl.material (0.40f, 0.55f, 0.10f);
        // High Gaseous Oxygen (GOX) vent arm truss.
        emit_box (dl,
                  5.90f * u::m,
                  10.45f * u::m,
                  0.10f * u::m,
                  7.90f * u::m,
                  10.85f * u::m,
                  0.60f * u::m,
                  white_room);
        // Tall lightning-arrester mast atop the FSS gantry tower.
        emit_cyl_y (dl,
                    8.90f * u::m,
                    0.30f * u::m,
                    16.50f * u::m,
                    21.60f * u::m,
                    0.16f * u::m,
                    0.05f * u::m,
                    8,
                    white_room);
        // Four perimeter lightning-arrester masts framing the launch pad.
        for (const meters_t mx : { -10.3f * u::m, 10.3f * u::m })
          for (const meters_t mz : { -10.3f * u::m, 10.3f * u::m }) {
            emit_cyl_y (dl,
                        mx,
                        mz,
                        deck_y - 0.2f * u::m,
                        12.4f * u::m,
                        0.15f * u::m,
                        0.06f * u::m,
                        8,
                        white_room);
            emit_cyl_y (dl,
                        mx,
                        mz,
                        10.2f * u::m,
                        11.6f * u::m,
                        0.10f * u::m,
                        0.08f * u::m,
                        8,
                        nasa_orange);
            mov::Trunk mast;
            mast.root = position (npad.transform_point (Vec3 (
              meters_value (mx), meters_value (deck_y), meters_value (mz))));
            mast.axis = world_up;
            mast.radius = 0.20f * u::m;
            mast.height = 12.4f * u::m - deck_y;
            colliders.push_back (mast);
          }
        dl.pop ();
      }

      void record_garage (render::DrawList& dl,
                          const GaragePlan& g,
                          const BuildingMaterials& materials) {
        const meters_t hw = garage_half_width;
        const meters_t hd = garage_half_depth;
        const meters_t wh = garage_wall_height;
        const meters_t bhw = garage_bay_half_width;
        const meters_t bh = garage_bay_height;
        const meters_t fl = g.floor_height;
        const meters_t wt = 0.28f * u::m;

        const DisplayColor concrete (0.52f, 0.53f, 0.52f);
        const DisplayColor concrete_dark (0.39f, 0.40f, 0.41f);
        const DisplayColor plinth_stone (0.36f, 0.36f, 0.35f);
        const DisplayColor falu_red (0.49f, 0.13f, 0.10f);
        const DisplayColor bright_red (0.76f, 0.14f, 0.11f);
        const DisplayColor trim_white (0.91f, 0.90f, 0.85f);
        const DisplayColor inner_wall (0.82f, 0.80f, 0.75f);
        const DisplayColor roof_slate (0.19f, 0.21f, 0.24f);
        const DisplayColor wood_dark (0.28f, 0.20f, 0.14f);
        const DisplayColor hazard_yellow (0.92f, 0.72f, 0.12f);
        const DisplayColor dark_steel (0.16f, 0.17f, 0.19f);

        // Deep stone/concrete foundation plinth reaching down so sloped terrain
        // never reveals a gap beneath the slab.
        dl.material (0.0f, 0.88f, 0.0f);
        building_box (dl,
                      -hw - 0.25f * u::m,
                      -2.4f * u::m,
                      -hd - 0.25f * u::m,
                      hw + 0.25f * u::m,
                      fl - 0.045f * u::m,
                      hd + 0.35f * u::m,
                      plinth_stone,
                      materials.aggregate.get (),
                      0.035f * u::m);
        // Stripes are part of the slab's top face. The same sections
        // continue over the threshold and stop before the ramp breaks over.
        const auto paving = [&] (meters_t width,
                                 meters_t z0,
                                 meters_t z1,
                                 meters_t y0,
                                 meters_t y1,
                                 DisplayColor color,
                                 bool striped) {
          const std::array<meters_t, 6> xs { -width,        -1.73f * u::m,
                                             -1.57f * u::m, 1.57f * u::m,
                                             1.73f * u::m,  width };
          const direction_t normal =
            direction_of (displacement (m0, z1 - z0, y0 - y1));
          dl.set_texture (materials.aggregate.get (), true);
          for (int i = 0; i < 5; ++i) {
            dl.color (striped && (i == 1 || i == 3) ? hazard_yellow : color);
            building_face<4> (dl,
                              { displacement (xs[i], y0, z0),
                                displacement (xs[i], y1, z1),
                                displacement (xs[i + 1], y1, z1),
                                displacement (xs[i + 1], y0, z0) },
                              normal,
                              0.6f * u::m);
          }
          dl.color (color);
          for (int side : { -1, 1 }) {
            const auto x = side * width, bottom = -1.6f * u::m;
            building_face<4> (dl,
                              { displacement (x, y0, z0),
                                displacement (x, y1, z1),
                                displacement (x, bottom, z1),
                                displacement (x, bottom, z0) },
                              side * axis_x);
          }
          dl.set_texture (nullptr);
        };
        const auto floor = fl + 0.02f * u::m;
        paving (hw, -hd, -hd + 1.0f * u::m, floor, floor, concrete, false);
        paving (hw, -hd + 1.0f * u::m, hd, floor, floor, concrete, true);
        paving (
          3.1f * u::m, hd, hd + 2.8f * u::m, floor, floor, concrete_dark, true);
        paving (3.1f * u::m,
                hd + 2.8f * u::m,
                hd + 3.6f * u::m,
                floor,
                floor,
                concrete_dark,
                false);
        paving (3.1f * u::m,
                hd + 3.6f * u::m,
                hd + 6.2f * u::m,
                floor,
                -0.35f * u::m,
                concrete_dark,
                false);

        // Exterior Falu-red walls + light interior lining.
        dl.material (0.0f, 0.78f, 0.0f);
        building_box (dl,
                      -hw,
                      fl,
                      -hd,
                      hw,
                      wh,
                      -hd + wt,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -hw + wt,
                      fl,
                      -hd + wt,
                      hw - wt,
                      wh - 0.1f * u::m,
                      -hd + wt + 0.04f * u::m,
                      inner_wall,
                      nullptr,
                      m0,
                      0.6f * u::m);
        // A window bay has a through opening in both skins, a recessed
        // pane, a projecting head and drip sill, and divided lights.
        for (int side : { -1, 1 }) {
          dl.push ();
          dl.translate (side * meters_value (hw), 0, 0);
          dl.rotate (side * 90.0f * u::deg, Vec3 (0, 1, 0));
          const auto wall =
            [&] (meters_t a, meters_t b, meters_t low, meters_t high) {
              building_box (dl,
                            a,
                            low,
                            -wt,
                            b,
                            high,
                            m0,
                            falu_red,
                            materials.boards.get (),
                            m0,
                            0.45f * u::m);
              building_box (dl,
                            a,
                            low,
                            -wt - 0.04f * u::m,
                            b,
                            high,
                            -wt,
                            inner_wall,
                            nullptr,
                            m0,
                            0.6f * u::m);
            };
          const auto sill = fl + 1.55f * u::m, head = fl + 2.75f * u::m;
          const meters_t end = hd - wt;
          wall (-end, end, fl, sill);
          wall (-end, end, head, wh);
          meters_t last = -end;
          for (int bay = 0; bay < 2; ++bay) {
            const meters_t center = (-2.0f + 4.0f * bay + side * 0.2f) * u::m;
            const auto a = center - 0.78f * u::m, b = center + 0.78f * u::m;
            wall (last, a, sill, head);
            last = b;
            const auto frame = [&] (meters_t x0,
                                    meters_t x1,
                                    meters_t y0,
                                    meters_t y1,
                                    meters_t nose) {
              building_box (dl,
                            x0,
                            y0,
                            -0.19f * u::m,
                            x1,
                            y1,
                            nose,
                            trim_white,
                            nullptr,
                            0.012f * u::m);
            };
            const meters_t rail = 0.085f * u::m;
            frame (a - 0.06f * u::m,
                   b + 0.06f * u::m,
                   sill,
                   sill + rail,
                   0.13f * u::m);
            frame (a - 0.03f * u::m,
                   b + 0.03f * u::m,
                   head - rail,
                   head,
                   0.07f * u::m);
            frame (a, a + rail, sill + rail, head - rail, 0.045f * u::m);
            frame (b - rail, b, sill + rail, head - rail, 0.045f * u::m);
            const auto mid = (sill + head) * 0.5f, bar = 0.027f * u::m;
            frame (center - bar,
                   center + bar,
                   sill + rail,
                   head - rail,
                   -0.038f * u::m);
            frame (
              a + rail, center - bar, mid - bar, mid + bar, -0.038f * u::m);
            frame (
              center + bar, b - rail, mid - bar, mid + bar, -0.038f * u::m);
            const meters_t left = a + rail, right = b - rail;
            const meters_t low = sill + rail, high = head - rail;
            const meters_t recess = -0.13f * u::m;
            window_glass (dl,
                          { displacement (left, low, recess),
                            displacement (right, low, recess),
                            displacement (right, high, recess),
                            displacement (left, high, recess) },
                          axis_z);
            dl.material (0.0f, 0.78f, 0.0f);
          }
          wall (last, end, sill, head);
          dl.pop ();
        }

        // Front wall (+Z) piers flanking the wide roll-up bay door, plus header
        // lintel above the bay opening.
        building_box (dl,
                      -hw,
                      fl,
                      hd - wt,
                      -bhw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      bhw,
                      fl,
                      hd - wt,
                      hw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -bhw,
                      bh,
                      hd - wt,
                      bhw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);

        // White vertical corner boards & crisp bay doorway surround trim.
        for (const meters_t cx : { -hw - 0.04f * u::m, hw - 0.18f * u::m })
          for (const meters_t cz : { -hd - 0.04f * u::m, hd - 0.18f * u::m })
            building_box (dl,
                          cx,
                          fl,
                          cz,
                          cx + 0.22f * u::m,
                          wh + 0.05f * u::m,
                          cz + 0.22f * u::m,
                          trim_white,
                          nullptr,
                          0.018f * u::m);
        building_box (dl,
                      -bhw - 0.14f * u::m,
                      fl,
                      hd - 0.30f * u::m,
                      -bhw + 0.014f * u::m,
                      bh - 0.014f * u::m,
                      hd + 0.06f * u::m,
                      trim_white,
                      nullptr,
                      0.018f * u::m);
        building_box (dl,
                      bhw - 0.014f * u::m,
                      fl,
                      hd - 0.30f * u::m,
                      bhw + 0.14f * u::m,
                      bh - 0.014f * u::m,
                      hd + 0.06f * u::m,
                      trim_white,
                      nullptr,
                      0.018f * u::m);
        building_box (dl,
                      -bhw - 0.14f * u::m,
                      bh - 0.014f * u::m,
                      hd - 0.30f * u::m,
                      bhw + 0.14f * u::m,
                      bh + 0.14f * u::m,
                      hd + 0.08f * u::m,
                      trim_white,
                      nullptr,
                      0.018f * u::m);

        // Folded weather hood, carried on the two jambs. The lamp stays
        // below its lip. Keep the dark seals behind the white architrave.
        dl.material (.45f, .45f, .12f);
        const meters_t hood = bh + .29f * u::m;
        const meters_t reach = bhw + .37f * u::m;
        building_box (dl,
                      -reach,
                      hood,
                      hd,
                      reach,
                      hood + .085f * u::m,
                      hd + .68f * u::m,
                      roof_slate,
                      materials.folded_sheet.get (),
                      .016f * u::m);
        emit_box (dl,
                  -reach,
                  hood - .045f * u::m,
                  hd + .63f * u::m,
                  reach,
                  hood + .015f * u::m,
                  hd + .70f * u::m,
                  dark_steel);
        for (const int side : { -1, 1 }) {
          const auto post = side * (bhw + .07f * u::m);
          emit_beam (dl,
                     displacement (post, bh - .16f * u::m, hd + .04f * u::m),
                     displacement (post, hood, hd + .54f * u::m),
                     .045f * u::m,
                     dark_steel);
          const auto seal = side * (bhw - .028f * u::m);
          emit_box (dl,
                    seal - .028f * u::m,
                    floor,
                    hd - .088f * u::m,
                    seal + .028f * u::m,
                    bh,
                    hd - .035f * u::m,
                    dark_steel);
          // Pilaster battens follow every other seam in the siding.
          dl.material (0.f, .76f, .03f);
          for (int i : { 9, 11 }) {
            const auto x = side * i * model_mesh::material_repeat / 8;
            building_box (dl,
                          x - .045f * u::m,
                          floor,
                          hd,
                          x + .045f * u::m,
                          wh,
                          hd + .046f * u::m,
                          DisplayColor (.59f, .18f, .12f),
                          materials.boards.get ());
          }
          // Socket and stop outside the doorway.
          const meters_t bx = static_cast<float> (side) * (bhw + 0.55f * u::m);
          dl.material (.58f, .52f, .08f);
          building_box (dl,
                        bx - .18f * u::m,
                        floor,
                        hd + .67f * u::m,
                        bx + .18f * u::m,
                        floor + .075f * u::m,
                        hd + 1.03f * u::m,
                        dark_steel,
                        nullptr,
                        .016f * u::m);
          dl.material (0.45f, 0.32f, 0.2f);
          emit_prism (dl,
                      bx,
                      hd + 0.85f * u::m,
                      fl,
                      fl + 0.92f * u::m,
                      0.11f * u::m,
                      8,
                      0.0f * u::rad,
                      hazard_yellow,
                      hazard_yellow);
          emit_prism (dl,
                      bx,
                      hd + 0.85f * u::m,
                      fl + 0.58f * u::m,
                      fl + 0.74f * u::m,
                      0.118f * u::m,
                      8,
                      0.0f * u::rad,
                      dark_steel,
                      dark_steel);
        }

        // Front & rear triangular gable walls up to ridge.
        dl.material (0.0f, 0.78f, 0.0f);
        const meters_t ridge_y = wh + 1.85f * u::m;
        emit_gable_end (
          dl, hw, wh, ridge_y, hd - wt, hd, falu_red, materials.boards.get ());
        emit_gable_end (dl,
                        hw,
                        wh,
                        ridge_y,
                        -hd,
                        -hd + wt,
                        falu_red,
                        materials.boards.get ());

        // Fire-station emblem plaque & overhead bay lamp above the bay door.
        dl.material (0.15f, 0.35f, 0.35f);
        emit_box (dl,
                  -1.55f * u::m,
                  wh + 0.25f * u::m,
                  hd + 0.02f * u::m,
                  1.55f * u::m,
                  wh + 0.95f * u::m,
                  hd + 0.10f * u::m,
                  trim_white);
        emit_box (dl,
                  -1.45f * u::m,
                  wh + 0.33f * u::m,
                  hd + 0.06f * u::m,
                  1.45f * u::m,
                  wh + 0.87f * u::m,
                  hd + 0.12f * u::m,
                  bright_red);
        emit_box (dl,
                  -0.11f * u::m,
                  wh + 0.40f * u::m,
                  hd + 0.11f * u::m,
                  0.11f * u::m,
                  wh + 0.80f * u::m,
                  hd + 0.14f * u::m,
                  trim_white);
        for (int side : { -1, 1 }) {
          const auto a = side < 0 ? -0.36f * u::m : 0.11f * u::m;
          const auto b = side < 0 ? -0.11f * u::m : 0.36f * u::m;
          emit_box (dl,
                    a,
                    wh + 0.52f * u::m,
                    hd + 0.11f * u::m,
                    b,
                    wh + 0.68f * u::m,
                    hd + 0.14f * u::m,
                    trim_white);
        }
        emit_prism (dl,
                    m0,
                    hd + 0.16f * u::m,
                    wh + 0.96f * u::m,
                    wh + 1.18f * u::m,
                    0.12f * u::m,
                    8,
                    0.0f * u::rad,
                    bright_red,
                    bright_red);
        emit_box (dl,
                  -0.08f * u::m,
                  bh + 0.18f * u::m,
                  hd + 0.02f * u::m,
                  0.08f * u::m,
                  bh + 0.26f * u::m,
                  hd + 0.46f * u::m,
                  dark_steel);
        emit_prism (dl,
                    m0,
                    hd + 0.44f * u::m,
                    bh + 0.06f * u::m,
                    bh + 0.18f * u::m,
                    0.18f * u::m,
                    8,
                    0.0f * u::rad,
                    dark_steel,
                    dark_steel);

        // Seat the call box on a charcoal mounting plate and carry
        // its conduit up behind the eaves.
        const auto alarm = bhw + .635f * u::m;
        emit_cyl_y (dl,
                    alarm,
                    hd + .05f * u::m,
                    fl + 1.56f * u::m,
                    wh,
                    .024f * u::m,
                    .024f * u::m,
                    6,
                    dark_steel);
        emit_box (dl,
                  alarm - .22f * u::m,
                  fl + 1.06f * u::m,
                  hd,
                  alarm + .22f * u::m,
                  fl + 1.60f * u::m,
                  hd + .065f * u::m,
                  dark_steel);
        building_box (dl,
                      bhw + 0.45f * u::m,
                      fl + 1.10f * u::m,
                      hd + 0.02f * u::m,
                      bhw + 0.82f * u::m,
                      fl + 1.56f * u::m,
                      hd + 0.18f * u::m,
                      bright_red,
                      nullptr,
                      .024f * u::m);
        emit_box (dl,
                  bhw + 0.54f * u::m,
                  fl + 1.24f * u::m,
                  hd + 0.16f * u::m,
                  bhw + 0.73f * u::m,
                  fl + 1.42f * u::m,
                  hd + 0.21f * u::m,
                  trim_white);

        // Standing-seam dark slate metal gable roof with generous overhangs.
        dl.material (0.32f, 0.44f, 0.12f);
        emit_gable_roof (dl,
                         hw + 0.55f * u::m,
                         -hd - 0.55f * u::m,
                         hd + 0.55f * u::m,
                         wh - 0.22f * u::m,
                         ridge_y,
                         0.16f * u::m,
                         roof_slate,
                         trim_white,
                         materials.folded_sheet.get ());

        // A folded eaves gutter with a downpipe against each rear corner.
        // Leave the outlet below the shoe open against the foundation.
        const auto gutter_y = wh - 0.17f * u::m;
        dl.material (0.52f, 0.50f, 0.08f);
        for (int side : { -1, 1 }) {
          const auto outside = side * (hw + 0.55f * u::m);
          const auto pipe = side * (hw + 0.12f * u::m), z = -hd + 0.45f * u::m;
          building_box (dl,
                        outside - 0.09f * u::m,
                        gutter_y - 0.12f * u::m,
                        -hd - 0.54f * u::m,
                        outside + 0.09f * u::m,
                        gutter_y,
                        hd + 0.54f * u::m,
                        dark_steel,
                        nullptr,
                        0.046f * u::m);
          emit_cyl_y (dl,
                      pipe,
                      z,
                      fl + 0.22f * u::m,
                      gutter_y - 0.16f * u::m,
                      0.064f * u::m,
                      0.064f * u::m,
                      10,
                      dark_steel);
          const auto a = std::min (pipe, outside), b = std::max (pipe, outside);
          building_box (dl,
                        a - 0.065f * u::m,
                        gutter_y - 0.21f * u::m,
                        z - 0.065f * u::m,
                        b + 0.065f * u::m,
                        gutter_y - 0.10f * u::m,
                        z + 0.065f * u::m,
                        dark_steel,
                        nullptr,
                        0.027f * u::m);
        }

        // Interior rafters / tie beams.
        dl.material (0.0f, 0.82f, 0.0f);
        for (const meters_t tz :
             { -3.2f * u::m, -1.0f * u::m, 1.2f * u::m, 3.4f * u::m })
          emit_box (dl,
                    -hw + wt,
                    wh - 0.18f * u::m,
                    tz - 0.09f * u::m,
                    hw - wt,
                    wh,
                    tz + 0.09f * u::m,
                    wood_dark);

        // Interior workshop fittings: timber workbench & red rolling chest.
        emit_box (dl,
                  -2.6f * u::m,
                  fl + 0.82f * u::m,
                  -hd + wt + 0.06f * u::m,
                  0.8f * u::m,
                  fl + 0.92f * u::m,
                  -hd + wt + 0.82f * u::m,
                  wood_dark);
        for (const meters_t lx : { -2.5f * u::m, 0.7f * u::m })
          for (const meters_t lz :
               { -hd + wt + 0.14f * u::m, -hd + wt + 0.74f * u::m })
            emit_box (dl,
                      lx - 0.05f * u::m,
                      fl,
                      lz - 0.05f * u::m,
                      lx + 0.05f * u::m,
                      fl + 0.82f * u::m,
                      lz + 0.05f * u::m,
                      dark_steel);
        dl.material (0.30f, 0.32f, 0.35f);
        emit_box (dl,
                  1.2f * u::m,
                  fl,
                  -hd + wt + 0.08f * u::m,
                  2.45f * u::m,
                  fl + 1.18f * u::m,
                  -hd + wt + 0.72f * u::m,
                  bright_red);
        for (int d = 0; d < 4; ++d) {
          const meters_t dy =
            fl + 0.22f * u::m + static_cast<float> (d) * 0.24f * u::m;
          emit_box (dl,
                    1.42f * u::m,
                    dy,
                    -hd + wt + 0.71f * u::m,
                    2.23f * u::m,
                    dy + 0.04f * u::m,
                    -hd + wt + 0.76f * u::m,
                    trim_white);
        }
        // Overhead horizontal steel door tracks running back inside the ceiling
        for (const meters_t tx : { -bhw - 0.06f * u::m, bhw + 0.02f * u::m })
          emit_box (dl,
                    tx,
                    bh - 0.04f * u::m,
                    hd - 4.2f * u::m,
                    tx + 0.05f * u::m,
                    bh + 0.04f * u::m,
                    hd - wt,
                    dark_steel);
      }

      // Builds the baked concrete helipad with deep foundation skirt, yellow
      // aiming circle, bold painted "H", gentle ramp, 4 aviation light posts,
      // and white windsock mast in the helipad's local frame.
      void record_helipad (render::DrawList& dl,
                           const HelipadPlan& pad,
                           const PlaceGround& ground,
                           const render::Texture* tar,
                           const render::Texture* gravel) {
        const meters_t r = pad.radius;
        const meters_t dy = pad.deck_height;

        const DisplayColor skirt_concrete (0.38f, 0.39f, 0.40f);
        const DisplayColor asphalt (0.24f, 0.25f, 0.27f);
        const DisplayColor curb_light (0.64f, 0.65f, 0.63f);
        const DisplayColor safety_yellow (0.94f, 0.76f, 0.14f);
        const DisplayColor crisp_white (0.94f, 0.94f, 0.91f);
        const DisplayColor dark_steel (0.17f, 0.19f, 0.22f);
        const DisplayColor lamp_green (0.24f, 0.88f, 0.44f);

        const auto frame = structure_frame (pad.at, pad.forward);
        const auto land = [&] (meters_t x, meters_t z) -> meters_t {
          const auto p = position (frame.transform_point (
            displacement_value (displacement (x, m0, z))));
          return quantity_cast<isq::height> (
                   ground.ground (plan (p)).delta_from_zero ()) -
                 y_of (pad.at);
        };
        dl.material (0, 0.92f, 0);
        dl.set_texture (gravel, true);
        dl.color (DisplayColor (.45f, .42f, .35f));
        const auto fill = [&] (int i, bool toe) {
          const auto a = tau * (i % 16) / 16;
          const auto radius = toe
                                ? r + (1.25f + .17f * libm::sin (a * 5)) * u::m
                                : r + .35f * u::m;
          const auto x = radius * libm::cos (a), z = radius * libm::sin (a);
          return displacement (
            x, toe ? land (x, z) - .06f * u::m : dy - .08f * u::m, z);
        };
        for (int i = 0; i < 16; ++i)
          paving_face (dl,
                       { fill (i, false),
                         fill (i + 1, false),
                         fill (i + 1, true),
                         fill (i, true) });
        dl.material (0.0f, 0.86f, 0.0f);
        dl.set_texture (gravel, true);
        emit_prism (dl,
                    m0,
                    m0,
                    -2.5f * u::m,
                    dy - 0.02f * u::m,
                    r + 0.35f * u::m,
                    16,
                    0.0f * u::rad,
                    skirt_concrete,
                    curb_light);
        dl.set_texture (tar, true);
        emit_prism (dl,
                    m0,
                    m0,
                    dy - 0.04f * u::m,
                    dy,
                    r - 0.18f * u::m,
                    16,
                    0.0f * u::rad,
                    curb_light,
                    asphalt);

        dl.set_texture (nullptr);
        // Rest the ramp toe on both sides of the actual meadow slope.
        dl.color (curb_light);
        dl.set_texture (gravel, true);
        const auto toe_x = -r - 1.65f * u::m;
        paving_face (dl,
                     { displacement (-r + .05f * u::m, dy, -1.2f * u::m),
                       displacement (-r + .05f * u::m, dy, 1.2f * u::m),
                       displacement (toe_x,
                                     land (toe_x, 1.2f * u::m) + .025f * u::m,
                                     1.2f * u::m),
                       displacement (toe_x,
                                     land (toe_x, -1.2f * u::m) + .025f * u::m,
                                     -1.2f * u::m) });
        dl.set_texture (nullptr);

        // Crisp yellow aiming circle + white outer accent ring.
        const meters_t py = dy + 0.014f * u::m;
        emit_ring (
          dl, py, r - 1.45f * u::m, r - 1.05f * u::m, 32, safety_yellow);
        emit_ring (dl,
                   py - 0.002f * u::m,
                   r - 0.55f * u::m,
                   r - 0.38f * u::m,
                   32,
                   crisp_white);

        // Bold painted "H" right in the center (two legs + crossbar).
        const meters_t h_half_w = 1.25f * u::m;
        const meters_t h_half_l = 1.85f * u::m;
        const meters_t bar_w = 0.46f * u::m;
        emit_box (dl,
                  -h_half_w - 0.07f * u::m,
                  py - 0.004f * u::m,
                  -h_half_l - 0.07f * u::m,
                  -h_half_w + bar_w + 0.07f * u::m,
                  py + 0.004f * u::m,
                  h_half_l + 0.07f * u::m,
                  safety_yellow);
        emit_box (dl,
                  h_half_w - bar_w - 0.07f * u::m,
                  py - 0.004f * u::m,
                  -h_half_l - 0.07f * u::m,
                  h_half_w + 0.07f * u::m,
                  py + 0.004f * u::m,
                  h_half_l + 0.07f * u::m,
                  safety_yellow);
        emit_box (dl,
                  -h_half_w,
                  py - 0.004f * u::m,
                  -0.28f * u::m,
                  h_half_w,
                  py + 0.004f * u::m,
                  0.28f * u::m,
                  safety_yellow);

        emit_box (dl,
                  -h_half_w,
                  py + 0.004f * u::m,
                  -h_half_l,
                  -h_half_w + bar_w,
                  py + 0.012f * u::m,
                  h_half_l,
                  crisp_white);
        emit_box (dl,
                  h_half_w - bar_w,
                  py + 0.004f * u::m,
                  -h_half_l,
                  h_half_w,
                  py + 0.012f * u::m,
                  h_half_l,
                  crisp_white);
        emit_box (dl,
                  -h_half_w + bar_w - 0.02f * u::m,
                  py + 0.004f * u::m,
                  -0.21f * u::m,
                  h_half_w - bar_w + 0.02f * u::m,
                  py + 0.012f * u::m,
                  0.21f * u::m,
                  crisp_white);

        // Four corner aviation perimeter light bollards around the pad edge.
        dl.material (0.40f, 0.30f, 0.25f);
        for (int i = 0; i < 4; ++i) {
          const radians_t a =
            (0.785398f + 1.5707963f * static_cast<float> (i)) * u::rad;
          const meters_t lx = (r - 0.22f * u::m) * libm::cos (a);
          const meters_t lz = (r - 0.22f * u::m) * libm::sin (a);
          emit_prism (dl,
                      lx,
                      lz,
                      dy,
                      dy + 0.26f * u::m,
                      0.11f * u::m,
                      8,
                      0.0f * u::rad,
                      dark_steel,
                      dark_steel);
          emit_prism (dl,
                      lx,
                      lz,
                      dy + 0.26f * u::m,
                      dy + 0.42f * u::m,
                      0.09f * u::m,
                      8,
                      0.0f * u::rad,
                      lamp_green,
                      lamp_green);
        }

        // Tall white windsock mast at the edge of the helipad (+X, +Z corner).
        const meters_t mx = r + 0.45f * u::m;
        const meters_t mz = 0.8f * u::m;
        emit_prism (dl,
                    mx,
                    mz,
                    -1.2f * u::m,
                    dy + 0.25f * u::m,
                    0.24f * u::m,
                    8,
                    0.0f * u::rad,
                    skirt_concrete,
                    curb_light);
        emit_prism (dl,
                    mx,
                    mz,
                    dy,
                    dy + 4.25f * u::m,
                    0.055f * u::m,
                    8,
                    0.0f * u::rad,
                    crisp_white,
                    crisp_white);
      }

      // Builds the little house's cozy yard fittings (low white garden rail
      // fence and stacked birch firewood rack).
      void record_house_yard (render::DrawList& dl) {
        const DisplayColor bark_birch (0.78f, 0.76f, 0.71f);
        const DisplayColor cut_wood (0.89f, 0.78f, 0.56f);
        const DisplayColor dark_steel (0.16f, 0.17f, 0.19f);

        dl.material (0.0f, 0.75f, 0.0f);
        emit_fence (dl, -4.8f * u::m, -2.2f * u::m, 4.6f * u::m);
        emit_fence (dl, 0.6f * u::m, 4.8f * u::m, 4.6f * u::m);

        // Low granite shoulder across the driveway from the gate.
        dl.push ();
        dl.translate (LittleHousePlan::gate_stone);
        dl.translate (0, -.35f, 0);
        dl.scale (.57f, .35f, .41f);
        dl.color (.44f, .425f, .39f);
        dl.sphere (1.f, 9, 6);
        dl.pop ();

        // Stacked birch firewood pile beside the right side wall (+X).
        for (int row = 0; row < 4; ++row) {
          const meters_t y =
            0.08f * u::m + static_cast<float> (row) * 0.16f * u::m;
          for (int col = 0; col < 5; ++col) {
            const meters_t z =
              -1.3f * u::m + static_cast<float> (col) * 0.24f * u::m;
            emit_box (dl,
                      3.65f * u::m,
                      y,
                      z,
                      4.18f * u::m,
                      y + 0.14f * u::m,
                      z + 0.19f * u::m,
                      (row + col) % 2 == 0 ? bark_birch : cut_wood);
          }
        }
        emit_box (dl,
                  3.58f * u::m,
                  0.84f * u::m,
                  -1.42f * u::m,
                  4.28f * u::m,
                  0.91f * u::m,
                  -0.05f * u::m,
                  dark_steel);
      }

      void add_garage_colliders (const GaragePlan& g,
                                 std::vector<mov::Trunk>& out,
                                 std::vector<mov::SolidBox>& boxes) {
        const Mat4 frame = structure_frame (g.at, g.forward);
        const meters_t hw = garage_half_width;
        const meters_t hd = garage_half_depth;
        const meters_t wh = garage_wall_height;
        const meters_t bhw = garage_bay_half_width;
        const meters_t bh = garage_bay_height;
        const meters_t fl = g.floor_height;
        const meters_t wt = 0.28f * u::m;

        // Dead-level concrete floor + apron slab.
        add_local_box (frame,
                       -hw - 0.25f * u::m,
                       fl - 0.40f * u::m,
                       -hd - 0.25f * u::m,
                       hw + 0.25f * u::m,
                       fl,
                       hd + 3.6f * u::m,
                       true,
                       boxes);
        // Solid back wall & side walls.
        add_local_box (frame,
                       -hw,
                       fl,
                       -hd - 0.04f * u::m,
                       hw,
                       wh + 0.10f * u::m,
                       -hd + wt + 0.04f * u::m,
                       false,
                       boxes);
        add_local_box (frame,
                       -hw - 0.04f * u::m,
                       fl,
                       -hd,
                       -hw + wt + 0.04f * u::m,
                       wh + 0.10f * u::m,
                       hd,
                       false,
                       boxes);
        add_local_box (frame,
                       hw - wt - 0.04f * u::m,
                       fl,
                       -hd,
                       hw + 0.04f * u::m,
                       wh + 0.10f * u::m,
                       hd,
                       false,
                       boxes);
        // Front jamb walls flanking the roll-up bay door + header lintel.
        add_local_box (frame,
                       -hw,
                       fl,
                       hd - wt - 0.04f * u::m,
                       -bhw,
                       wh,
                       hd + 0.04f * u::m,
                       false,
                       boxes);
        add_local_box (frame,
                       bhw,
                       fl,
                       hd - wt - 0.04f * u::m,
                       hw,
                       wh,
                       hd + 0.04f * u::m,
                       false,
                       boxes);
        add_local_box (frame,
                       -bhw,
                       bh,
                       hd - wt - 0.04f * u::m,
                       bhw,
                       wh + 0.12f * u::m,
                       hd + 0.06f * u::m,
                       false,
                       boxes);
        // Both pitched roof slopes (ridge along Z).
        add_pitched_roof_boxes (frame,
                                -hw - 0.55f * u::m,
                                hw + 0.55f * u::m,
                                -hd - 0.55f * u::m,
                                hd + 0.55f * u::m,
                                wh - 0.22f * u::m,
                                wh + 1.85f * u::m,
                                true,
                                0.24f * u::m,
                                boxes);
        // Safety bollards outside the doorway.
        for (const int side : { -1, 1 }) {
          mov::Trunk bollard;
          bollard.root = position (frame.transform_point (
            Vec3 (static_cast<float> (side) * meters_value (bhw + 0.55f * u::m),
                  meters_value (fl) - 0.2f,
                  meters_value (hd + 0.85f * u::m))));
          bollard.axis = world_up;
          bollard.height = 1.15f * u::m;
          bollard.radius = 0.16f * u::m;
          out.push_back (bollard);
        }
      }

      // Exact walkable house colliders matching places.cc's Building::house,
      // plus solid pitched roof slabs so aircraft cannot pass through the roof.
      void add_house_colliders (const Building& b,
                                std::vector<mov::Trunk>& out,
                                std::vector<mov::SolidBox>& boxes) {
        const Mat4 frame = building_frame (b);
        add_pitched_roof_boxes (frame,
                                -3.98f * u::m,
                                3.98f * u::m,
                                -3.17f * u::m,
                                3.17f * u::m,
                                2.92f * u::m,
                                5.26f * u::m,
                                false,
                                0.22f * u::m,
                                boxes);
        add_pitched_roof_boxes (frame,
                                -2.43f * u::m,
                                .63f * u::m,
                                .11f * u::m,
                                3.96f * u::m,
                                2.98f * u::m,
                                5.12f * u::m,
                                true,
                                0.22f * u::m,
                                boxes);
        const auto lying = [&] (const displacement_t& a,
                                const displacement_t& c,
                                meters_t radius) {
          const position_t wa =
            position (frame.transform_point (displacement_value (a)));
          const position_t wc =
            position (frame.transform_point (displacement_value (c)));
          const displacement_t span =
            quantity_cast<isq::displacement> (wc - wa);
          const meters_t len = span.magnitude ();
          if (len < 1e-4f * u::m)
            return;
          mov::Trunk seg;
          seg.root = wa;
          seg.axis = direction_of (span);
          seg.height = len;
          seg.radius = radius;
          out.push_back (seg);
        };
        const auto local_pt = [] (meters_t x, meters_t y, meters_t z) {
          return displacement (
            Vec3 (meters_value (x), meters_value (y), meters_value (z)));
        };
        constexpr meters_t wall = 0.16f * u::m;
        for (const meters_t y : { 0.85f * u::m, 1.75f * u::m, 2.65f * u::m }) {
          lying (local_pt (-3.44f * u::m, y, -2.44f * u::m),
                 local_pt (3.44f * u::m, y, -2.44f * u::m),
                 wall);
          for (const meters_t x : { -3.44f * u::m, 3.44f * u::m })
            lying (local_pt (x, y, -2.44f * u::m),
                   local_pt (x, y, 2.44f * u::m),
                   wall);
          lying (local_pt (-3.44f * u::m, y, 2.44f * u::m),
                 local_pt (-1.35f * u::m - wall, y, 2.44f * u::m),
                 wall);
          lying (local_pt (-0.45f * u::m + wall, y, 2.44f * u::m),
                 local_pt (3.44f * u::m, y, 2.44f * u::m),
                 wall);
        }
        lying (local_pt (-3.05f * u::m, .14f * u::m, 3.14f * u::m),
               local_pt (-3.05f * u::m, 1.65f * u::m, 3.14f * u::m),
               .34f * u::m);
        lying (local_pt (.56f * u::m, .46f * u::m, 2.82f * u::m),
               local_pt (2.75f * u::m, .46f * u::m, 2.82f * u::m),
               .34f * u::m);
        lying (local_pt (-3.f * u::m, .95f * u::m, -1.5f * u::m),
               local_pt (-1.6f * u::m, .95f * u::m, -1.5f * u::m),
               .39f * u::m);
        for (auto x : { -1.84f * u::m, .04f * u::m })
          lying (local_pt (x, .38f * u::m, 3.205f * u::m),
                 local_pt (x, 2.71f * u::m, 3.205f * u::m),
                 .12f * u::m);
        constexpr meters_t deck = 0.3f * u::m;
        for (meters_t z = -2.1f * u::m; z <= 2.15f * u::m; z += 0.4f * u::m)
          lying (local_pt (-3.1f * u::m, 0.64f * u::m - deck, z),
                 local_pt (3.1f * u::m, 0.64f * u::m - deck, z),
                 deck);
        lying (local_pt (-1.3f * u::m, 0.64f * u::m - deck, 2.6f * u::m),
               local_pt (-0.5f * u::m, 0.64f * u::m - deck, 2.6f * u::m),
               deck);
        lying (local_pt (-1.4f * u::m, 0.42f * u::m - deck, 3.0f * u::m),
               local_pt (-0.4f * u::m, 0.42f * u::m - deck, 3.0f * u::m),
               deck);
        lying (local_pt (-1.45f * u::m, 0.2f * u::m - deck, 3.45f * u::m),
               local_pt (-0.35f * u::m, 0.2f * u::m - deck, 3.45f * u::m),
               deck);
        lying (local_pt (0.6f * u::m, 0.6f * u::m, -0.3f * u::m),
               local_pt (0.6f * u::m, 3.0f * u::m, -0.3f * u::m),
               0.45f * u::m);
      }

      void add_helipad_colliders (const HelipadPlan& pad,
                                  std::vector<mov::Trunk>& out,
                                  std::vector<mov::SolidBox>& boxes) {
        const Mat4 frame = structure_frame (pad.at, pad.forward);
        const meters_t r_in = pad.radius * 0.86f;
        add_local_box (frame,
                       -r_in,
                       pad.deck_height - 0.35f * u::m,
                       -r_in,
                       r_in,
                       pad.deck_height,
                       r_in,
                       true,
                       boxes);
        mov::Trunk mast;
        mast.root = position (frame.transform_point (
          Vec3 (meters_value (pad.radius + 0.45f * u::m), -0.3f, 0.8f)));
        mast.axis = world_up;
        mast.height = 4.6f * u::m;
        mast.radius = 0.16f * u::m;
        out.push_back (mast);
      }

      void emit_runway_strip (render::DrawList& dl,
                              meters_t x0,
                              meters_t x1,
                              meters_t z0,
                              meters_t z1,
                              meters_t y0,
                              meters_t y1,
                              DisplayColor color) {
        dl.color (color);
        paving_face (dl,
                     { displacement (x0, y0, z0),
                       displacement (x0, y1, z1),
                       displacement (x1, y1, z1),
                       displacement (x1, y0, z0) });
      }

      // Flush markings follow the runway profile from threshold to threshold.
      // Graded aggregate shoulders carry it down onto the surrounding land.
      void record_runway (render::DrawList& dl,
                          const RunwayPlan& rw,
                          const PlaceGround& ground,
                          const render::Texture* tar,
                          const render::Texture* gravel) {
        const meters_t base_y = position_value (rw.start)[1] * u::m;
        const meters_t hw = rw.half_width;
        const meters_t curb_w = 0.45f * u::m;
        constexpr std::size_t segs = RunwayPlan::stations - 1;
        const meters_t step = rw.length / static_cast<float> (segs);

        const DisplayColor asphalt (0.21f, 0.22f, 0.24f);
        const DisplayColor shoulder (0.56f, 0.57f, 0.55f);
        const DisplayColor paint_white (0.95f, 0.95f, 0.92f);
        const DisplayColor taxi_yellow (0.95f, 0.77f, 0.12f);
        const DisplayColor dark_steel (0.16f, 0.17f, 0.20f);
        const DisplayColor lamp_green (0.22f, 0.92f, 0.42f);
        const DisplayColor lamp_white (0.98f, 0.96f, 0.84f);
        const DisplayColor lamp_red (0.92f, 0.18f, 0.14f);

        const auto local_y = [&] (meters_t z) -> meters_t {
          return runway_elevation_at (rw, z) - base_y;
        };

        const auto frame = structure_frame (rw.start, rw.forward);
        const auto land = [&] (meters_t x, meters_t z) -> meters_t {
          const auto p = position (frame.transform_point (
            displacement_value (displacement (x, m0, z))));
          return quantity_cast<isq::height> (
                   ground.ground (plan (p)).delta_from_zero ()) -
                 base_y;
        };
        const auto shoulder_y = [&] (meters_t x, meters_t z) -> meters_t {
          const auto fall =
            std::clamp ((abs (x) - hw) / curb_w, 0.0f * one, 1.0f * one);
          return local_y (z) - .02f * u::m * fall.numerical_value_in (one);
        };
        gravel_edge (dl, hw + curb_w, m0, rw.length, shoulder_y, land, gravel);

        // Paint sits in the asphalt surface. Cutting the lines at profile
        // stations keeps even the short threshold keys flush with the crown.
        std::vector<meters_t> xs { -hw, hw, -0.18f * u::m, 0.18f * u::m };
        for (int sign : { -1, 1 }) {
          xs.push_back (sign * (hw - .56f * u::m));
          xs.push_back (sign * (hw - .34f * u::m));
        }
        std::array<meters_t, 6> keys;
        for (int k = 0; k < 6; ++k) {
          keys[k] = ((k - 3) * 1.25f + 0.25f) * u::m;
          xs.push_back (keys[k]);
          xs.push_back (keys[k] + .72f * u::m);
        }
        std::vector<meters_t> zs { 1.6f * u::m,
                                   5.4f * u::m,
                                   rw.length - 5.4f * u::m,
                                   rw.length - 1.6f * u::m };
        for (std::size_t i = 0; i <= segs; ++i)
          zs.push_back (step * static_cast<float> (i));
        std::vector<meters_t> dashes;
        for (meters_t z = 9 * u::m; z + 3.8f * u::m <= rw.length - 8.5f * u::m;
             z += 7 * u::m) {
          dashes.push_back (z);
          zs.push_back (z);
          zs.push_back (z + 3.8f * u::m);
        }
        std::sort (xs.begin (), xs.end ());
        std::sort (zs.begin (), zs.end ());
        zs.erase (std::unique (zs.begin (), zs.end ()), zs.end ());
        dl.material (0.0f, 0.83f, 0.0f);
        dl.set_texture (tar, true);
        for (std::size_t j = 1; j < zs.size (); ++j) {
          const auto z0 = zs[j - 1], z1 = zs[j], z = (z0 + z1) / 2;
          const auto end = std::min (z, rw.length - z);
          const bool threshold = end >= 1.6f * u::m && end <= 5.4f * u::m;
          const bool dash =
            std::any_of (dashes.begin (), dashes.end (), [&] (meters_t start) {
              return z >= start && z < start + 3.8f * u::m;
            });
          for (std::size_t i = 1; i < xs.size (); ++i) {
            const auto x0 = xs[i - 1], x1 = xs[i], x = (x0 + x1) / 2;
            const auto d = abs (x);
            const bool key =
              threshold &&
              std::any_of (keys.begin (), keys.end (), [&] (meters_t start) {
                return x > start && x < start + .72f * u::m;
              });
            const bool paint = key || (dash && d < .18f * u::m) ||
                               (d > hw - .56f * u::m && d < hw - .34f * u::m);
            // Rubber transfer fades toward the far end of each touchdown zone.
            const auto wear =
              (1 -
               std::min (1.0f, meters_value (abs (d - 1.6f * u::m)) / 0.7f)) *
              (1 -
               std::min (1.0f, meters_value (abs (end - 12 * u::m)) / 10.0f));
            const DisplayColor tone = paint
                                        ? paint_white
                                        : DisplayColor (.30f - .075f * wear,
                                                        .30f - .076f * wear,
                                                        .295f - .074f * wear);
            emit_runway_strip (
              dl, x0, x1, z0, z1, local_y (z0), local_y (z1), tone);
          }
          dl.color (shoulder);
          for (int sign : { -1, 1 }) {
            const auto inner = sign * hw, outer = sign * (hw + curb_w);
            paving_face (dl,
                         { displacement (inner, local_y (z0), z0),
                           displacement (inner, local_y (z1), z1),
                           displacement (outer, shoulder_y (outer, z1), z1),
                           displacement (outer, shoulder_y (outer, z0), z0) });
          }
        }

        // Extend the taxiway over its fill and taper into the grass. Follow
        // the runway grade through the junction instead of capping it level.
        for (const auto& range : { std::pair { 5.5f * u::m, 9.35f * u::m },
                                   std::pair { 9.35f * u::m, 9.65f * u::m },
                                   std::pair { 9.65f * u::m, 13.5f * u::m } }) {
          const auto inner = rw.taxiway_side * hw;
          const auto outer = rw.taxiway_side * (hw + 4.2f * u::m);
          const auto taxi = [&] (meters_t x, meters_t z) {
            const auto y =
              x == inner ? local_y (z) : land (x, z) + 0.055f * u::m;
            return displacement (x, y, z);
          };
          dl.color (range.first == 9.35f * u::m ? taxi_yellow : asphalt);
          paving_face (dl,
                       { taxi (inner, range.first),
                         taxi (inner, range.second),
                         taxi (outer, range.second),
                         taxi (outer, range.first) });
        }
        dl.set_texture (nullptr);
        // Runway edge light bollards along both sides: green threshold lights
        // at start, crisp white edge lights down the strip, red at the far end!
        dl.material (0.35f, 0.30f, 0.25f);
        constexpr int posts = 7;
        for (int i = 0; i < posts; ++i) {
          const meters_t z = 0.8f * u::m + (rw.length - 1.6f * u::m) *
                                             (static_cast<float> (i) /
                                              static_cast<float> (posts - 1));
          const meters_t y = local_y (z);
          const DisplayColor bulb = i == 0           ? lamp_green
                                    : i == posts - 1 ? lamp_red
                                                     : lamp_white;
          for (const int side : { -1, 1 }) {
            // Leave the garage taxiway opening clear of bollards.
            if (i == 1 && side == rw.taxiway_side)
              continue;
            const meters_t lx = static_cast<float> (side) * (hw + 0.65f * u::m);
            emit_prism (dl,
                        lx,
                        z,
                        y - 0.25f * u::m,
                        y + 0.28f * u::m,
                        0.10f * u::m,
                        8,
                        0.0f * u::rad,
                        dark_steel,
                        dark_steel);
            emit_prism (dl,
                        lx,
                        z,
                        y + 0.28f * u::m,
                        y + 0.44f * u::m,
                        0.085f * u::m,
                        8,
                        0.0f * u::rad,
                        bulb,
                        bulb);
          }
        }
      }
    }
  }

  position_t
  TrailheadBaseLandscape::near_copy (const position_t& at,
                                     const position_t& camera) const {
    return terrain::nearest_image (at, camera, m_plan.period);
  }

  void TrailheadBaseLandscape::rebuild (render::Renderer& renderer,
                                        const TrailheadBasePlan& plan,
                                        const PlaceGround& ground,
                                        StructureShading* shading) {
    using namespace trailhead_render_parts;
    clear ();
    m_plan = plan;
    if (plan.garage.valid || plan.vehicle_garage.valid || plan.house.valid ||
        plan.launch_site.valid || plan.nasa_site.valid)
      m_materials.load (renderer,
                        plan.garage.valid || plan.vehicle_garage.valid ||
                          plan.launch_site.valid || plan.nasa_site.valid);

    if (plan.vehicle_garage.valid || plan.launch_site.valid ||
        plan.nasa_site.valid)
      m_concrete = load_tiled_tga (renderer, "textures/apron-concrete.tga");
    if (plan.runway.valid || plan.helipad.valid)
      m_airstrip = load_tiled_tga (renderer, "textures/airstrip.tga");

    const auto record_lit = [] (render::DrawList& dl) {
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
    };

    const auto shade = [&] (render::MeshPtr& target,
                            render::DrawList& dl,
                            meters_t reach,
                            const char* cache) {
      StructureShading::record (
        renderer,
        shading,
        std::move (dl),
        reach,
        platform::cache_path (cache),
        [&target] (render::MeshPtr mesh) { target = std::move (mesh); });
    };

    if (m_plan.garage.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.garage.at, m_plan.garage.forward));
      record_garage (dl, m_plan.garage, m_materials);
      dl.pop ();
      dl.state (render::DrawState ());
      shade (m_garage_mesh, dl, 12.0f * u::m, "ao-garage.bin");
      add_garage_colliders (m_plan.garage, m_colliders, m_box_colliders);
    }

    if (m_plan.vehicle_garage.valid) {
      instruments.load (renderer);
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.vehicle_garage.at,
                                m_plan.vehicle_garage.forward));
      record_vehicle_garage (dl,
                             m_plan.vehicle_garage,
                             m_materials,
                             instruments,
                             m_concrete.get (),
                             ground,
                             m_box_colliders);
      dl.pop ();
      dl.state (render::DrawState ());
      shade (m_vehicle_garage_mesh, dl, 14.0f * u::m, "ao-depot.bin");
    }

    if (m_plan.launch_site.valid) {
      render::DrawList dl;
      record_lit (dl);
      record_launch_site (dl,
                          m_plan.launch_site,
                          m_materials,
                          m_concrete.get (),
                          m_colliders,
                          m_box_colliders,
                          ground);
      dl.state (render::DrawState ());
      shade (m_launch_site_mesh, dl, 12.0f * u::m, "ao-launch.bin");
    }

    if (m_plan.nasa_site.valid) {
      render::DrawList dl;
      record_lit (dl);
      record_nasa_site (dl,
                        m_plan.nasa_site,
                        m_materials,
                        m_concrete.get (),
                        m_colliders,
                        m_box_colliders,
                        ground);
      dl.state (render::DrawState ());
      shade (m_nasa_site_mesh, dl, 16.0f * u::m, "ao-nasa.bin");
    }

    if (m_plan.house.valid) {
      const Mat4 frame = building_frame (m_plan.house.building);
      for (int t = 0; t < 3; ++t) {
        render::DrawList dl;
        record_lit (dl);
        dl.push ();
        dl.mult (frame);
        const model_mesh::Mesh& base_m =
          t == 0 ? farm_model::house_base : farm_model::house_base_far;
        const model_mesh::Mesh& house_m = t == 0   ? farm_model::house
                                          : t == 1 ? farm_model::house_mid
                                                   : farm_model::house_far;
        m_materials.record_farm (dl, base_m);
        m_materials.record_farm (dl, house_m);
        dl.pop ();
        dl.state (render::DrawState ());
        dl.batch_static_materials ();
        m_house_tiers[static_cast<std::size_t> (t)] = renderer.create_mesh (dl);
      }
      render::DrawList yard;
      record_lit (yard);
      yard.push ();
      yard.mult (frame);
      record_house_yard (yard);
      yard.pop ();
      yard.state (render::DrawState ());
      m_house_yard_mesh = renderer.create_mesh (yard);
      add_house_colliders (m_plan.house.building, m_colliders, m_box_colliders);
    }

    if (m_plan.helipad.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.helipad.at, m_plan.helipad.forward));
      record_helipad (dl,
                      m_plan.helipad,
                      ground,
                      m_airstrip.get (),
                      m_materials.aggregate.get ());
      dl.pop ();
      dl.state (render::DrawState ());
      shade (m_helipad_mesh, dl, 1.0f * u::m, "ao-helipad.bin");
      add_helipad_colliders (m_plan.helipad, m_colliders, m_box_colliders);
    }

    if (m_plan.runway.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.runway.start, m_plan.runway.forward));
      record_runway (dl,
                     m_plan.runway,
                     ground,
                     m_airstrip.get (),
                     m_materials.aggregate.get ());
      dl.pop ();
      dl.state (render::DrawState ());
      shade (m_runway_mesh, dl, 1.4f * u::m, "ao-runway.bin");
    }
  }

  void TrailheadBaseLandscape::draw (render::Renderer& renderer,
                                     const position_t& camera,
                                     std::uint64_t motion_base) const {
    using namespace trailhead_render_parts;
    constexpr meters_t reach = 2800.0f * u::m;

    if (m_garage_mesh && m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_garage_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.garage.at))),
          motion_base + 1);
      }
    }

    if (m_vehicle_garage_mesh && m_plan.vehicle_garage.valid) {
      const position_t at = near_copy (m_plan.vehicle_garage.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_vehicle_garage_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.vehicle_garage.at))),
          motion_base + 6);
      }
    }

    if (m_launch_site_mesh && m_plan.launch_site.valid) {
      const position_t at = near_copy (m_plan.launch_site.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_launch_site_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.launch_site.at))),
          motion_base + 7);
      }
    }

    if (m_nasa_site_mesh && m_plan.nasa_site.valid) {
      const position_t at = near_copy (m_plan.nasa_site.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_nasa_site_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.nasa_site.at))),
          motion_base + 8);
      }
    }

    if (m_house_tiers[0] && m_plan.house.valid) {
      const position_t at = near_copy (m_plan.house.building.at, camera);
      const meters_t dist = flat_dist (at, camera);
      if (dist <= reach) {
        const scale_factor_t px = (renderer.scene_focal_pixels () > 0.0f
                                     ? (0.05f * renderer.scene_focal_pixels () /
                                        std::max (meters_value (dist), 0.5f))
                                     : 2.0f) *
                                  scale_factor[one];
        const std::size_t tier =
          px >= 1.0f * scale_factor[one]
            ? 0u
            : (2.0f * px >= 1.0f * scale_factor[one] ? 1u : 2u);
        const Mat4 shift_m = Mat4::translation (displacement_value (
          quantity_cast<isq::displacement> (at - m_plan.house.building.at)));
        renderer.draw_mesh (*m_house_tiers[tier], shift_m, motion_base + 2);
        if (m_house_yard_mesh && dist < 500.0f * u::m)
          renderer.draw_mesh (*m_house_yard_mesh, shift_m, motion_base + 3);
      }
    }

    if (m_helipad_mesh && m_plan.helipad.valid) {
      const position_t at = near_copy (m_plan.helipad.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_helipad_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.helipad.at))),
          motion_base + 4);
      }
    }

    if (m_runway_mesh && m_plan.runway.valid) {
      const position_t at = near_copy (m_plan.runway.start, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_runway_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.runway.start))),
          motion_base + 5);
      }
    }
  }

  void
  TrailheadBaseLandscape::draw_dynamic (render::DrawList& dl,
                                        const position_t& camera,
                                        proportion_t door_open,
                                        const direction_t& wind,
                                        seconds_t time,
                                        const RadarVisualState& radar) const {
    using namespace trailhead_render_parts;
    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);

    // 1. Animated sectional roll-up garage door (6 horizontal panels).
    if (m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) < 420.0f * u::m) {
        const proportion_t open = std::clamp (door_open, p0, p1);
        const meters_t fl = m_plan.garage.floor_height;
        const meters_t bhw = garage_bay_half_width;
        const meters_t bh = garage_bay_height;
        const meters_t hd = garage_half_depth;
        const meters_t total_h = bh - fl;
        constexpr int panels = 6;
        const meters_t panel_h = total_h / static_cast<float> (panels);
        const meters_t lift = total_h * open.numerical_value_in (one);

        const DisplayColor panel_white (0.90f, 0.89f, 0.85f);
        const DisplayColor panel_red (0.70f, 0.15f, 0.12f);
        const DisplayColor rubber_seal (0.14f, 0.14f, 0.15f);
        const bool close = flat_dist (at, camera) < 55.f * u::m;

        dl.push ();
        dl.mult (structure_frame (at, m_plan.garage.forward));
        dl.material (0.25f, 0.36f, 0.22f);
        for (int i = 0; i < panels; ++i) {
          const meters_t base_y = fl + static_cast<float> (i) * panel_h + lift;
          // Turn the same leaf onto the ceiling tracks so the lights
          // remain glazed from below when the truck is parked inside.
          const auto travel = base_y - (bh - .04f * u::m);
          const bool overhead = travel >= m0;
          const auto edge = bhw - (overhead ? .04f : .02f) * u::m;
          const auto back = overhead ? -.08f * u::m : -.11f * u::m;
          const auto clipped_top =
            overhead ? panel_h - .03f * u::m
                     : std::min (panel_h - .025f * u::m, bh - base_y);
          dl.push ();
          if (overhead) {
            dl.translate (
              displacement (m0, bh + .02f * u::m, hd - .32f * u::m - travel));
            dl.rotate (-90.f * u::deg, Vec3 (1, 0, 0));
          } else {
            dl.translate (displacement (m0, base_y, hd - .09f * u::m));
          }
          const DisplayColor col = i == 0 ? panel_red : panel_white;
          // The header hides the section progressively as it rises.
          // Keep the glass and its rails on the same travel as the leaf.
          const auto section = [&] (meters_t low, meters_t high) {
            if (low < clipped_top)
              emit_box (dl,
                        -edge,
                        low,
                        back,
                        edge,
                        std::min (high, clipped_top),
                        m0,
                        col);
          };
          const auto low = .105f * u::m;
          const auto high = .46f * u::m;
          if (i == 4 && clipped_top > low) {
            section (m0, low);
            section (high, clipped_top);
            const auto top = std::min (high, clipped_top);
            const auto pitch = 1.03f * u::m;
            for (int j = -2; j <= 2; ++j) {
              const auto x = j * pitch;
              emit_box (dl,
                        std::max (-edge, x - .17f * u::m),
                        low,
                        back,
                        std::min (edge, x + .17f * u::m),
                        top,
                        m0,
                        col);
            }
            const auto z = back / 2;
            const auto span = 2 * pitch - .17f * u::m;
            window_glass (dl,
                          { displacement (-span, low, z),
                            displacement (span, low, z),
                            displacement (span, top, z),
                            displacement (-span, top, z) },
                          axis_z);
            dl.material (.25f, .36f, .22f);
          } else {
            section (m0, clipped_top);
            // Raised pressed-steel field with a shaded return. At a
            // distance the panel joints alone describe the sections.
            if (!overhead && close && clipped_top > low + .06f * u::m)
              building_box (dl,
                            -edge + .12f * u::m,
                            low,
                            m0,
                            edge - .12f * u::m,
                            std::min (high, clipped_top),
                            .036f * u::m,
                            col,
                            nullptr,
                            .016f * u::m);
          }
          if (i == 0 && !overhead)
            emit_box (dl,
                      -edge,
                      -.04f * u::m,
                      back - .01f * u::m,
                      edge,
                      m0,
                      .01f * u::m,
                      rubber_seal);
          dl.pop ();
        }
        dl.pop ();
      }
    }

    // 2. Fluttering orange-and-white striped windsock on the helipad mast!
    if (m_plan.helipad.valid) {
      const position_t mast = near_copy (m_plan.helipad.windsock_top, camera);
      if (flat_dist (mast, camera) < 300.0f * u::m) {
        const direction_t downwind = level_dir (wind);
        const direction_t across = left_of (downwind);
        const DisplayColor sock_orange (0.94f, 0.34f, 0.08f);
        const DisplayColor sock_white (0.95f, 0.94f, 0.90f);
        constexpr int bands = 5;
        constexpr int sides = 8;
        constexpr meters_t sock_len = 2.05f * u::m;
        dl.plain ();
        for (int b = 0; b < bands; ++b) {
          const proportion_t u0 =
            (static_cast<float> (b) / bands) * proportion[one];
          const proportion_t u1 =
            (static_cast<float> (b + 1) / bands) * proportion[one];
          const meters_t r0 =
            0.27f * u::m * (1.0f - 0.56f * u0.numerical_value_in (one));
          const meters_t r1 =
            0.27f * u::m * (1.0f - 0.56f * u1.numerical_value_in (one));
          const auto centre_at = [&] (proportion_t u) -> position_t {
            const scale_factor_t uf =
              u.numerical_value_in (one) * scale_factor[one];
            const meters_t sway = 0.16f * u::m * uf.numerical_value_in (one) *
                                  uf.numerical_value_in (one) *
                                  std::sin (seconds_value (time) * 4.4f -
                                            uf.numerical_value_in (one) * 4.2f);
            const meters_t droop =
              -0.30f * u::m * uf.numerical_value_in (one) *
                uf.numerical_value_in (one) +
              0.05f * u::m * uf.numerical_value_in (one) *
                std::cos (seconds_value (time) * 5.7f -
                          uf.numerical_value_in (one) * 3.1f);
            return moved (
              mast,
              along (downwind,
                     0.15f * u::m + sock_len * uf.numerical_value_in (one)) +
                along (across, sway) + along (world_up, droop));
          };
          const position_t c0 = centre_at (u0);
          const position_t c1 = centre_at (u1);
          dl.color (b % 2 == 0 ? sock_orange : sock_white);
          dl.begin (render::Prim::Quads);
          for (int s = 0; s < sides; ++s) {
            const radians_t a0 = tau * (static_cast<float> (s) / sides);
            const radians_t a1 = tau * (static_cast<float> (s + 1) / sides);
            const direction_t n0 =
              unit_direction (direction_value (across) * libm::cos (a0) +
                              Vec3 (0.0f, libm::sin (a0), 0.0f));
            const direction_t n1 =
              unit_direction (direction_value (across) * libm::cos (a1) +
                              Vec3 (0.0f, libm::sin (a1), 0.0f));
            emit_normal (dl, n0);
            dl.vertex (position_value (moved (c0, along (n0, r0))));
            emit_normal (dl, n1);
            dl.vertex (position_value (moved (c0, along (n1, r0))));
            dl.vertex (position_value (moved (c1, along (n1, r1))));
            emit_normal (dl, n0);
            dl.vertex (position_value (moved (c1, along (n0, r1))));
          }
          dl.end ();
        }
      }
    }

    // 3. Three animated rooftop radars perched atop the Programming House
    // above the 5-bay trailhead garage!
    if (m_plan.vehicle_garage.valid) {
      const position_t at = near_copy (m_plan.vehicle_garage.at, camera);
      if (flat_dist (at, camera) < 650.0f * u::m) {
        const DisplayColor aero_white (0.94f, 0.94f, 0.92f);
        const DisplayColor nasa_orange (0.94f, 0.34f, 0.08f);
        const DisplayColor dark_steel (0.20f, 0.23f, 0.27f);
        const DisplayColor galv_steel (0.62f, 0.66f, 0.70f);
        const DisplayColor slot_dark (0.11f, 0.13f, 0.16f);

        const meters_t deck_y = programming_house_roof_deck_y;
        const meters_t rz = programming_house_radar_z;
        const scale_factor_t spin_mult = std::clamp (radar.spin_multiplier,
                                                     0.2f * scale_factor[one],
                                                     4.0f * scale_factor[one]);

        dl.push ();
        dl.mult (structure_frame (at, m_plan.vehicle_garage.forward));

        // 3a. Left Radar (x = -7.1 m): rapid 5.2 m slotted-waveguide bar
        // radar spinning continuously at +135 deg/s!
        {
          const meters_t hub_y = deck_y + 1.75f * u::m + 0.44f * u::m;
          const degrees_t spin = (seconds_value (time) * 135.0f *
                                    spin_mult.numerical_value_in (one) +
                                  22.0f) *
                                 u::deg;
          dl.push ();
          dl.translate (Vec3 (meters_value (programming_house_radar_x[0]),
                              meters_value (hub_y),
                              meters_value (rz)));
          dl.rotate (spin, Vec3 (0.0f, 1.0f, 0.0f));
          dl.material (0.42f, 0.36f, 0.16f);
          emit_box (dl,
                    -0.34f * u::m,
                    m0,
                    -0.28f * u::m,
                    0.34f * u::m,
                    0.36f * u::m,
                    0.28f * u::m,
                    dark_steel);
          // Main white slotted-waveguide scanner bar (5.2 m span!).
          dl.material (0.18f, 0.32f, 0.24f);
          emit_box (dl,
                    -2.15f * u::m,
                    0.34f * u::m,
                    -0.22f * u::m,
                    2.15f * u::m,
                    0.76f * u::m,
                    0.22f * u::m,
                    aero_white);
          // Bold NASA-orange wingtips.
          emit_box (dl,
                    -2.62f * u::m,
                    0.38f * u::m,
                    -0.18f * u::m,
                    -2.15f * u::m,
                    0.72f * u::m,
                    0.18f * u::m,
                    nasa_orange);
          emit_box (dl,
                    2.15f * u::m,
                    0.38f * u::m,
                    -0.18f * u::m,
                    2.62f * u::m,
                    0.72f * u::m,
                    0.18f * u::m,
                    nasa_orange);
          // Dark waveguide slot stripe along front & rear faces.
          dl.material (0.45f, 0.45f, 0.08f);
          emit_box (dl,
                    -2.10f * u::m,
                    0.48f * u::m,
                    0.22f * u::m,
                    2.10f * u::m,
                    0.62f * u::m,
                    0.25f * u::m,
                    slot_dark);
          // Central dorsal mast + cyan beacon lens.
          emit_cyl_y (dl,
                      m0,
                      m0,
                      0.76f * u::m,
                      1.12f * u::m,
                      0.055f * u::m,
                      0.040f * u::m,
                      8,
                      dark_steel);
          dl.lit (false);
          emit_cyl_y (dl,
                      m0,
                      m0,
                      1.12f * u::m,
                      1.26f * u::m,
                      0.075f * u::m,
                      0.065f * u::m,
                      8,
                      DisplayColor (0.24f, 0.96f, 1.00f));
          dl.lit (true);
          dl.pop ();
        }

        // 3b. Center Radar (x = 0.0 m): Giant 4.6 m Deep-Space Parabolic Dish
        // sweeping in azimuth (+32 deg/s) or aiming straight at a locked radar
        // target's world bearing!
        {
          const meters_t hub_y = deck_y + 2.35f * u::m + 0.44f * u::m;
          degrees_t az =
            (seconds_value (time) * 32.0f * spin_mult.numerical_value_in (one) -
             28.0f) *
            u::deg;
          degrees_t elev =
            (24.0f + 7.0f * std::sin (seconds_value (time) * 0.45f)) * u::deg;
          if (radar.locked_world_bearing) {
            const radians_t brg = radar.locked_world_bearing->in (u::rad);
            const Vec3 world_dir (libm::sin (brg), 0.0f, -libm::cos (brg));
            const direction_t fwd = level_dir (m_plan.vehicle_garage.forward);
            const direction_t left = left_of (fwd);
            const scale_factor_t lx =
              dot (world_dir, direction_value (left)) * scale_factor[one];
            const scale_factor_t lz =
              dot (world_dir, direction_value (fwd)) * scale_factor[one];
            az = (std::atan2 (lx.numerical_value_in (one),
                              lz.numerical_value_in (one)) *
                  (180.0f / 3.14159265f)) *
                 u::deg;
            elev =
              (13.0f + 2.5f * std::sin (seconds_value (time) * 1.8f)) * u::deg;
          }
          dl.push ();
          dl.translate (Vec3 (meters_value (programming_house_radar_x[1]),
                              meters_value (hub_y),
                              meters_value (rz)));
          dl.rotate (az, Vec3 (0.0f, 1.0f, 0.0f));

          // Rotating azimuth turret & twin angled elevation fork yoke arms.
          dl.material (0.52f, 0.40f, 0.12f);
          emit_box (dl,
                    -0.55f * u::m,
                    m0,
                    -0.52f * u::m,
                    0.55f * u::m,
                    0.42f * u::m,
                    0.52f * u::m,
                    dark_steel);
          for (const int side : { -1, 1 }) {
            const meters_t sx = static_cast<float> (side) * 0.48f * u::m;
            const meters_t tx = static_cast<float> (side) * 0.78f * u::m;
            emit_beam (dl,
                       displacement (sx, 0.34f * u::m, m0),
                       displacement (tx, 1.48f * u::m, m0),
                       0.11f * u::m,
                       dark_steel);
          }
          // Trunnion cross-axle.
          emit_box (dl,
                    -0.90f * u::m,
                    1.38f * u::m,
                    -0.12f * u::m,
                    0.90f * u::m,
                    1.58f * u::m,
                    0.12f * u::m,
                    galv_steel);

          // Elevating parabolic dish assembly!
          dl.push ();
          dl.translate (Vec3 (0.0f, 1.48f, 0.0f));
          dl.rotate (-elev, Vec3 (1.0f, 0.0f, 0.0f));

          // Rear electronics housing & counterweight drum.
          dl.material (0.48f, 0.40f, 0.12f);
          emit_cyl_z (dl,
                      m0,
                      m0,
                      -0.88f * u::m,
                      0.06f * u::m,
                      0.46f * u::m,
                      0.56f * u::m,
                      12,
                      dark_steel,
                      galv_steel);

          // Smooth the formed panels across their radial seams using the
          // slope of the parabola at each vertex.
          constexpr int segs = 32;
          constexpr int rings = 5;
          constexpr meters_t dish_r = 2.30f * u::m;
          constexpr meters_t dish_depth = 0.74f * u::m;
          const auto dish_pt = [&] (meters_t rad,
                                    radians_t a) -> displacement_t {
            const scale_factor_t u_s =
              (rad / dish_r).numerical_value_in (one) * scale_factor[one];
            const meters_t z_off = dish_depth * u_s.numerical_value_in (one) *
                                   u_s.numerical_value_in (one);
            return displacement (
              rad * libm::cos (a), rad * libm::sin (a), z_off);
          };
          dl.material (0.16f, 0.34f, 0.20f);
          dl.begin (render::Prim::Quads);
          for (int rg = 0; rg < rings; ++rg) {
            const meters_t r0 =
              dish_r * (static_cast<float> (rg) / static_cast<float> (rings));
            const meters_t r1 = dish_r * (static_cast<float> (rg + 1) /
                                          static_cast<float> (rings));
            for (int s = 0; s < segs; ++s) {
              // Broad pressed sectors read without subpixel seam geometry.
              dl.color (rg == rings - 1 ? nasa_orange
                        : (s / 4) % 2   ? DisplayColor (.84f, .87f, .88f)
                                        : aero_white);
              const radians_t a0 = tau * (static_cast<float> (s) / segs);
              const radians_t a1 = tau * (static_cast<float> (s + 1) / segs);
              const auto panel_vertex = [&] (meters_t r, radians_t a) {
                const grade_t slope = quantity_cast<grade> (
                  (2.f * dish_depth / dish_r) * (r / dish_r));
                const auto n = unit_direction (normalized (
                  Vec3 (-libm::cos (a) * slope.numerical_value_in (one),
                        -libm::sin (a) * slope.numerical_value_in (one),
                        1.f)));
                emit_normal (dl, n);
                dl.vertex (dish_pt (r, a));
              };
              panel_vertex (r0, a0);
              panel_vertex (r1, a0);
              panel_vertex (r1, a1);
              panel_vertex (r0, a1);
            }
          }
          // Bold NASA-orange rim collar around the outer edge of the dish!
          dl.color (nasa_orange);
          for (int s = 0; s < segs; ++s) {
            const radians_t a0 = tau * (static_cast<float> (s) / segs);
            const radians_t a1 = tau * (static_cast<float> (s + 1) / segs);
            const displacement_t p0 = dish_pt (dish_r, a0);
            const displacement_t p1 = dish_pt (dish_r, a1);
            const displacement_t q0 = p0 - displacement (m0, m0, 0.14f * u::m);
            const displacement_t q1 = p1 - displacement (m0, m0, 0.14f * u::m);
            const radians_t am = 0.5f * (a0 + a1);
            emit_normal (
              dl, unit_direction (Vec3 (libm::cos (am), libm::sin (am), 0.0f)));
            dl.vertex (displacement_value (q0));
            dl.vertex (displacement_value (p0));
            dl.vertex (displacement_value (p1));
            dl.vertex (displacement_value (q1));
          }
          dl.end ();

          // 8 radial reinforcing ribs on the rear face of the dish.
          dl.material (0.58f, 0.38f, 0.10f);
          for (int r = 0; r < 8; ++r) {
            const radians_t a = tau * (static_cast<float> (r) / 8.0f);
            emit_beam (dl,
                       displacement (m0, m0, -0.34f * u::m),
                       dish_pt (dish_r * 0.96f, a) -
                         displacement (m0, m0, 0.08f * u::m),
                       0.042f * u::m,
                       dark_steel);
          }

          // 3-strut focal tripod + receiver feedhorn + glowing crimson tip!
          const displacement_t focus = displacement (m0, m0, 1.92f * u::m);
          for (int k = 0; k < 3; ++k) {
            const radians_t a =
              (0.523599f + 2.094395f * static_cast<float> (k)) * u::rad;
            emit_beam (dl,
                       dish_pt (dish_r * 0.72f, a),
                       focus,
                       0.044f * u::m,
                       galv_steel);
          }
          emit_cyl_z (dl,
                      m0,
                      m0,
                      1.56f * u::m,
                      2.08f * u::m,
                      0.14f * u::m,
                      0.22f * u::m,
                      10,
                      dark_steel,
                      nasa_orange);
          dl.lit (false);
          const DisplayColor tip_col_a = radar.locked_world_bearing
                                           ? DisplayColor (0.18f, 0.98f, 0.78f)
                                           : DisplayColor (1.00f, 0.24f, 0.16f);
          const DisplayColor tip_col_b = radar.locked_world_bearing
                                           ? DisplayColor (0.42f, 1.00f, 0.92f)
                                           : DisplayColor (1.00f, 0.42f, 0.24f);
          emit_cyl_z (dl,
                      m0,
                      m0,
                      2.08f * u::m,
                      2.22f * u::m,
                      0.11f * u::m,
                      0.07f * u::m,
                      8,
                      tip_col_a,
                      tip_col_b);
          dl.lit (true);
          dl.pop ();
          dl.pop ();
        }

        // 3c. Right Radar (x = +7.1 m): Wide 4.8 m x 1.95 m Curved Open-
        // Lattice Air-Surveillance Mesh Radar counter-rotating at -78 deg/s!
        {
          const meters_t hub_y = deck_y + 1.85f * u::m + 0.44f * u::m;
          const degrees_t spin = (-seconds_value (time) * 78.0f *
                                    spin_mult.numerical_value_in (one) +
                                  40.0f) *
                                 u::deg;
          dl.push ();
          dl.translate (Vec3 (meters_value (programming_house_radar_x[2]),
                              meters_value (hub_y),
                              meters_value (rz)));
          dl.rotate (spin, Vec3 (0.0f, 1.0f, 0.0f));

          dl.material (0.50f, 0.40f, 0.12f);
          emit_box (dl,
                    -0.38f * u::m,
                    m0,
                    -0.38f * u::m,
                    0.38f * u::m,
                    0.40f * u::m,
                    0.38f * u::m,
                    dark_steel);
          // Support yoke neck up to curved reflector center (y = 1.38 m).
          for (const int side : { -1, 1 }) {
            const meters_t sx = static_cast<float> (side) * 0.45f * u::m;
            emit_beam (dl,
                       displacement (sx * 0.55f, 0.34f * u::m, m0),
                       displacement (sx, 1.38f * u::m, -0.10f * u::m),
                       0.075f * u::m,
                       dark_steel);
          }

          // Curved open-lattice reflector: 4.8 m wide (-2.4..+2.4 m),
          // 1.90 m tall (y = 0.46..2.36 m), curved forward toward +Z!
          constexpr meters_t lat_hw = 2.40f * u::m;
          constexpr meters_t lat_y0 = 0.46f * u::m;
          constexpr meters_t lat_y1 = 2.36f * u::m;
          const meters_t lat_yc = 0.5f * (lat_y0 + lat_y1);
          const meters_t lat_hh = 0.5f * (lat_y1 - lat_y0);
          const auto lat_pt = [&] (meters_t lx, meters_t ly) -> displacement_t {
            const scale_factor_t ux =
              (lx / lat_hw).numerical_value_in (one) * scale_factor[one];
            const scale_factor_t uy =
              ((ly - lat_yc) / lat_hh).numerical_value_in (one) *
              scale_factor[one];
            const meters_t lz = (0.52f * ux.numerical_value_in (one) *
                                   ux.numerical_value_in (one) +
                                 0.26f * uy.numerical_value_in (one) *
                                   uy.numerical_value_in (one)) *
                                u::m;
            return displacement (lx, ly, lz);
          };

          // 9 curved vertical lattice ribs (NASA-orange ends, white ribs).
          constexpr int v_ribs = 9;
          constexpr int h_bars = 5;
          dl.material (0.28f, 0.36f, 0.18f);
          for (int i = 0; i < v_ribs; ++i) {
            const scale_factor_t u_s =
              (-1.0f + 2.0f * (static_cast<float> (i) / (v_ribs - 1))) *
              scale_factor[one];
            const meters_t lx = lat_hw * u_s.numerical_value_in (one);
            const bool is_end = (i == 0 || i == v_ribs - 1);
            const DisplayColor col = is_end ? nasa_orange : aero_white;
            const meters_t thick = is_end ? 0.065f * u::m : 0.036f * u::m;
            for (int j = 0; j < h_bars - 1; ++j) {
              const meters_t y_a =
                lat_y0 +
                (lat_y1 - lat_y0) * (static_cast<float> (j) / (h_bars - 1));
              const meters_t y_b =
                lat_y0 +
                (lat_y1 - lat_y0) * (static_cast<float> (j + 1) / (h_bars - 1));
              emit_beam (dl, lat_pt (lx, y_a), lat_pt (lx, y_b), thick, col);
            }
          }
          // 5 curved horizontal lattice crossbars.
          for (int j = 0; j < h_bars; ++j) {
            const meters_t ly =
              lat_y0 +
              (lat_y1 - lat_y0) * (static_cast<float> (j) / (h_bars - 1));
            const bool is_edge = (j == 0 || j == h_bars - 1);
            const meters_t thick = is_edge ? 0.055f * u::m : 0.030f * u::m;
            for (int i = 0; i < v_ribs - 1; ++i) {
              const meters_t x_a =
                lat_hw *
                (-1.0f + 2.0f * (static_cast<float> (i) / (v_ribs - 1)));
              const meters_t x_b =
                lat_hw *
                (-1.0f + 2.0f * (static_cast<float> (i + 1) / (v_ribs - 1)));
              emit_beam (dl,
                         lat_pt (x_a, ly),
                         lat_pt (x_b, ly),
                         thick,
                         is_edge ? aero_white : galv_steel);
            }
          }
          // Forward feedhorn boom & primary orange/white horn + rear
          // counterweight stabilizer!
          dl.material (0.55f, 0.38f, 0.12f);
          emit_beam (dl,
                     displacement (m0, 0.38f * u::m, 0.08f * u::m),
                     displacement (m0, lat_yc, 1.72f * u::m),
                     0.055f * u::m,
                     dark_steel);
          emit_beam (dl,
                     displacement (m0, 0.44f * u::m, -0.10f * u::m),
                     displacement (m0, 0.92f * u::m, -1.20f * u::m),
                     0.050f * u::m,
                     dark_steel);
          emit_box (dl,
                    -0.18f * u::m,
                    0.78f * u::m,
                    -1.42f * u::m,
                    0.18f * u::m,
                    1.08f * u::m,
                    -1.12f * u::m,
                    nasa_orange);
          emit_cyl_z (dl,
                      m0,
                      lat_yc,
                      1.48f * u::m,
                      1.84f * u::m,
                      0.18f * u::m,
                      0.11f * u::m,
                      8,
                      aero_white,
                      nasa_orange);
          // Crown amber warning beacon atop the reflector center.
          dl.lit (false);
          emit_cyl_y (dl,
                      m0,
                      0.26f * u::m,
                      lat_y1,
                      lat_y1 + 0.18f * u::m,
                      0.075f * u::m,
                      0.065f * u::m,
                      8,
                      DisplayColor (1.00f, 0.72f, 0.16f));
          dl.lit (true);
          dl.pop ();
        }

        dl.pop ();
      }
    }
    dl.plain ();
    dl.state (render::DrawState ());
  }

  void
  TrailheadBaseLandscape::draw_glows (render::Renderer& renderer,
                                      const position_t& camera,
                                      proportion_t daylight,
                                      seconds_t time,
                                      bool alarm_active,
                                      const RadarVisualState& radar) const {
    using namespace trailhead_render_parts;
    SpriteBatch batch (renderer);
    auto& dl = batch.list ();

    const proportion_t dusk =
      (1.0f - smoothstep (0.15f, 0.72f, daylight.numerical_value_in (one))) *
      proportion[one];

    // 1. Helipad's 4 green aviation perimeter lights.
    if (m_plan.helipad.valid) {
      const position_t at = near_copy (m_plan.helipad.at, camera);
      if (flat_dist (at, camera) < 600.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.helipad.forward);
        const meters_t r = m_plan.helipad.radius - 0.22f * u::m;
        const meters_t ly = m_plan.helipad.deck_height + 0.36f * u::m;
        const scale_factor_t pulse =
          (0.75f + 0.25f * std::sin (seconds_value (time) * 3.0f)) *
          scale_factor[one];
        const proportion_t alpha =
          (0.34f + 0.42f * dusk.numerical_value_in (one)) *
          pulse.numerical_value_in (one) * proportion[one];
        for (int i = 0; i < 4; ++i) {
          const radians_t a =
            (0.785398f + 1.5707963f * static_cast<float> (i)) * u::rad;
          const position_t p = position (
            frame.transform_point (Vec3 (meters_value (r * libm::cos (a)),
                                         meters_value (ly),
                                         meters_value (r * libm::sin (a)))));
          emit_halo (dl,
                     camera,
                     p,
                     (0.55f + 0.35f * dusk.numerical_value_in (one)) * u::m,
                     DisplayColor (0.28f, 1.0f, 0.50f),
                     alpha);
        }
      }
    }

    // 2. Garage bay overhead lamp + flashing red alarm beacon.
    if (m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) < 500.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.garage.forward);
        const position_t bay_lamp = position (frame.transform_point (
          Vec3 (0.0f,
                meters_value (garage_bay_height + 0.04f * u::m),
                meters_value (garage_half_depth + 0.44f * u::m))));
        emit_halo (dl,
                   camera,
                   bay_lamp,
                   (0.75f + 0.55f * dusk.numerical_value_in (one)) * u::m,
                   DisplayColor (1.0f, 0.88f, 0.62f),
                   (0.28f + 0.50f * dusk.numerical_value_in (one)) *
                     proportion[one]);
        if (alarm_active) {
          const proportion_t strobe =
            std::pow (0.5f + 0.5f * std::sin (seconds_value (time) * 14.0f),
                      2.0f) *
            proportion[one];
          const position_t beacon = position (frame.transform_point (
            Vec3 (0.0f,
                  meters_value (garage_wall_height + 1.12f * u::m),
                  meters_value (garage_half_depth + 0.18f * u::m))));
          emit_halo (dl,
                     camera,
                     beacon,
                     (0.95f + 0.75f * strobe.numerical_value_in (one)) * u::m,
                     DisplayColor (1.0f, 0.16f, 0.08f),
                     (0.35f + 0.62f * strobe.numerical_value_in (one)) *
                       proportion[one]);
        }
      }
    }

    // 3. Little house warm amber porch lantern glow.
    if (m_plan.house.valid) {
      const position_t at = near_copy (m_plan.house.building.at, camera);
      if (flat_dist (at, camera) < 400.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.house.building.forward);
        const position_t porch =
          position (frame.transform_point (farm_model::house_lamp));
        const auto d_n = dusk.numerical_value_in (one);
        if (d_n > 0.02f) {
          emit_halo (dl,
                     camera,
                     porch,
                     (0.13f + 0.04f * d_n) * u::m,
                     DisplayColor (1.0f, 0.94f, 0.72f),
                     std::clamp (0.84f * d_n, 0.0f, 1.0f) * proportion[one]);
          emit_halo (dl,
                     camera,
                     porch,
                     (0.30f + 0.14f * d_n) * u::m,
                     DisplayColor (1.0f, 0.74f, 0.34f),
                     std::clamp (0.18f * d_n, 0.0f, 1.0f) * proportion[one]);
          emit_halo (dl,
                     camera,
                     porch,
                     (0.56f + 0.22f * d_n) * u::m,
                     DisplayColor (1.0f, 0.62f, 0.22f),
                     std::clamp (0.07f * d_n, 0.0f, 1.0f) * proportion[one]);
        }
      }
    }

    // 4. Runway aviation edge lights (green threshold, warm white edges, red
    // far end).
    if (m_plan.runway.valid) {
      const position_t at = near_copy (m_plan.runway.start, camera);
      if (flat_dist (at, camera) < 700.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.runway.forward);
        const meters_t base_y = position_value (m_plan.runway.start)[1] * u::m;
        const meters_t hw = m_plan.runway.half_width + 0.65f * u::m;
        constexpr int posts = 7;
        for (int i = 0; i < posts; ++i) {
          const meters_t z =
            0.8f * u::m +
            (m_plan.runway.length - 1.6f * u::m) *
              (static_cast<float> (i) / static_cast<float> (posts - 1));
          const meters_t ly =
            runway_elevation_at (m_plan.runway, z) - base_y + 0.38f * u::m;
          const DisplayColor col = i == 0 ? DisplayColor (0.24f, 1.0f, 0.46f)
                                   : i == posts - 1
                                     ? DisplayColor (1.0f, 0.22f, 0.14f)
                                     : DisplayColor (1.0f, 0.94f, 0.72f);
          for (const int side : { -1, 1 }) {
            if (i == 1 && side == m_plan.runway.taxiway_side)
              continue;
            const meters_t lx = static_cast<float> (side) * hw;
            const position_t p = position (frame.transform_point (
              Vec3 (meters_value (lx), meters_value (ly), meters_value (z))));
            emit_halo (dl,
                       camera,
                       p,
                       (0.42f + 0.34f * dusk.numerical_value_in (one)) * u::m,
                       col,
                       (0.24f + 0.44f * dusk.numerical_value_in (one)) *
                         proportion[one]);
          }
        }
      }
    }

    // 5. NASA LC-39A gantry lightning mast & perimeter red warning beacons.
    if (m_plan.nasa_site.valid) {
      const position_t at = near_copy (m_plan.nasa_site.at, camera);
      if (flat_dist (at, camera) < 1200.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.nasa_site.forward);
        const float pulse =
          0.55f + 0.45f * std::sin (seconds_value (time) * 3.8f);
        const float dusk_f = dusk.numerical_value_in (one);
        emit_halo (
          dl,
          camera,
          position (frame.transform_point (Vec3 (8.90f, 21.75f, 0.30f))),
          (0.75f + 0.55f * dusk_f) * u::m,
          DisplayColor (1.0f, 0.18f, 0.10f),
          (0.38f + 0.54f * dusk_f) * pulse * proportion[one]);
        for (const float mx : { -10.3f, 10.3f })
          for (const float mz : { -10.3f, 10.3f })
            emit_halo (dl,
                       camera,
                       position (frame.transform_point (Vec3 (mx, 12.55f, mz))),
                       (0.50f + 0.38f * dusk_f) * u::m,
                       DisplayColor (1.0f, 0.20f, 0.12f),
                       (0.30f + 0.48f * dusk_f) * pulse * proportion[one]);
      }
    }

    // 6. Programming House rooftop radar beacons & glowing studio windows!
    if (m_plan.vehicle_garage.valid) {
      const position_t at = near_copy (m_plan.vehicle_garage.at, camera);
      if (flat_dist (at, camera) < 750.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.vehicle_garage.forward);
        const meters_t deck_y = programming_house_roof_deck_y;
        const meters_t rz = programming_house_radar_z;

        // Three distinct pulsing beacons atop the 3 rooftop radars!
        const bool locked = radar.locked_world_bearing.has_value ();
        const std::
          array<std::tuple<meters_t, meters_t, DisplayColor, radians_t>, 3>
            beacons {
              std::make_tuple (programming_house_radar_x[0],
                               deck_y + 3.40f * u::m,
                               DisplayColor (0.24f, 0.96f, 1.00f),
                               0.0f * u::rad),
              std::make_tuple (programming_house_radar_x[1],
                               deck_y + 6.45f * u::m,
                               locked ? DisplayColor (0.20f, 1.00f, 0.80f)
                                      : DisplayColor (1.00f, 0.22f, 0.14f),
                               2.1f * u::rad),
              std::make_tuple (programming_house_radar_x[2],
                               deck_y + 4.82f * u::m,
                               DisplayColor (1.00f, 0.72f, 0.18f),
                               4.2f * u::rad),
            };
        for (const auto& [bx, by, col, phase] : beacons) {
          const scale_factor_t pulse =
            (0.55f + 0.45f * std::sin (seconds_value (time) * 4.2f +
                                       radians_value (phase))) *
            scale_factor[one];
          const position_t p = position (frame.transform_point (
            Vec3 (meters_value (bx), meters_value (by), meters_value (rz))));
          emit_halo (dl,
                     camera,
                     p,
                     (0.68f + 0.52f * dusk.numerical_value_in (one)) * u::m,
                     col,
                     (0.36f + 0.56f * dusk.numerical_value_in (one)) *
                       pulse.numerical_value_in (one) * proportion[one]);
        }

        // Expanding 3D luminous cyan radar pulse ring when PING RADAR fires!
        if (radar.pulse_age >= 0.0f * u::s && radar.pulse_age < 3.2f * u::s) {
          const proportion_t pf =
            (seconds_value (radar.pulse_age) / 3.2f) * proportion[one];
          const meters_t ring_r =
            5.0f * u::m + 145.0f * u::m * pf.numerical_value_in (one);
          const proportion_t ring_alpha =
            (1.0f - pf.numerical_value_in (one)) * 0.72f * proportion[one];
          const meters_t ring_y = deck_y + 5.2f * u::m;
          constexpr int wave_pts = 32;
          for (int i = 0; i < wave_pts; ++i) {
            const radians_t a = tau * (static_cast<float> (i) / wave_pts);
            const position_t wp = position (frame.transform_point (
              Vec3 (meters_value (ring_r * libm::cos (a)),
                    meters_value (ring_y),
                    meters_value (rz + ring_r * libm::sin (a)))));
            emit_halo (dl,
                       camera,
                       wp,
                       (1.8f + 2.6f * pf.numerical_value_in (one)) * u::m,
                       DisplayColor (0.24f, 0.96f, 0.88f),
                       ring_alpha);
          }
        }
      }
    }

    batch.draw ();
  }

  void TrailheadBaseLandscape::cast_shadows (render::Renderer& renderer,
                                             const position_t& camera) const {
    using namespace trailhead_render_parts;
    constexpr meters_t shadow_reach = 180.0f * u::m;

    if (m_garage_mesh && m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          *m_garage_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.garage.at))));
    }
    if (m_vehicle_garage_mesh && m_plan.vehicle_garage.valid) {
      const position_t at = near_copy (m_plan.vehicle_garage.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          *m_vehicle_garage_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.vehicle_garage.at))));
    }
    if (m_launch_site_mesh && m_plan.launch_site.valid) {
      const position_t at = near_copy (m_plan.launch_site.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          *m_launch_site_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.launch_site.at))));
    }
    if (m_nasa_site_mesh && m_plan.nasa_site.valid) {
      const position_t at = near_copy (m_plan.nasa_site.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          *m_nasa_site_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.nasa_site.at))));
    }
    if (m_house_tiers[0] && m_plan.house.valid) {
      const position_t at = near_copy (m_plan.house.building.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          m_house_tiers[2] ? *m_house_tiers[2] : *m_house_tiers[0],
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.house.building.at))));
    }
    if (m_runway_mesh && m_plan.runway.valid) {
      const auto at = near_copy (m_plan.runway.start, camera);
      if (flat_dist (at, camera) <= shadow_reach + m_plan.runway.length)
        renderer.draw_mesh (
          *m_runway_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.runway.start))));
    }
    if (m_helipad_mesh && m_plan.helipad.valid) {
      const position_t at = near_copy (m_plan.helipad.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          *m_helipad_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.helipad.at))));
    }
  }
}
