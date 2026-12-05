#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace special_vehicle_parts {
      constexpr radians_t tau = 6.2831853f * u::rad;
      constexpr meters_t m0 = 0.0f * u::m;
      constexpr proportion_t p0 = 0.0f * proportion[one];
      constexpr proportion_t p1 = 1.0f * proportion[one];
      const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t axis_x = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      const direction_t axis_z = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

      Mat4 body_frame_for (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
      }

      Mat4 body_frame_for (const HelicopterPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up);
      }

      void emit_vertex (render::DrawList& dl,
                        meters_t x,
                        meters_t y,
                        meters_t z) {
        dl.vertex (meters_value (x), meters_value (y), meters_value (z));
      }

      void emit_normal (render::DrawList& dl, const direction_t& n) {
        dl.normal (direction_value (n));
      }

      void emit_box (render::DrawList& dl,
                     meters_t x0,
                     meters_t y0,
                     meters_t z0,
                     meters_t x1,
                     meters_t y1,
                     meters_t z1,
                     DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Quads);
        emit_normal (dl, world_up);
        emit_vertex (dl, x0, y1, z1);
        emit_vertex (dl, x1, y1, z1);
        emit_vertex (dl, x1, y1, z0);
        emit_vertex (dl, x0, y1, z0);
        emit_normal (dl, -world_up);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x1, y0, z1);
        emit_vertex (dl, x0, y0, z1);
        emit_normal (dl, axis_z);
        emit_vertex (dl, x0, y0, z1);
        emit_vertex (dl, x1, y0, z1);
        emit_vertex (dl, x1, y1, z1);
        emit_vertex (dl, x0, y1, z1);
        emit_normal (dl, -axis_z);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x0, y1, z0);
        emit_vertex (dl, x1, y1, z0);
        emit_normal (dl, axis_x);
        emit_vertex (dl, x1, y0, z1);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x1, y1, z0);
        emit_vertex (dl, x1, y1, z1);
        emit_normal (dl, -axis_x);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x0, y0, z1);
        emit_vertex (dl, x0, y1, z1);
        emit_vertex (dl, x0, y1, z0);
        dl.end ();
      }

      displacement_t panel_point (meters_t x, meters_t y, meters_t z) {
        return along (axis_x, x) + along (world_up, y) + along (axis_z, z);
      }

      // Loft between two convex cross sections, ordered counterclockwise
      // when viewed from the positive X end. Coordinates are mesh-local.
      template <std::size_t N>
      void section_mesh (render::DrawList& dl,
                         const std::array<displacement_t, N>& left,
                         const std::array<displacement_t, N>& right,
                         DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Quads);
        for (std::size_t i = 0; i < N; ++i) {
          const auto j = (i + 1) % N;
          dl.normal (
            normalized (cross (displacement_value (left[j] - left[i]),
                               displacement_value (right[i] - left[i]))));
          dl.vertex (left[i]);
          dl.vertex (left[j]);
          dl.vertex (right[j]);
          dl.vertex (right[i]);
        }
        dl.end ();
        dl.begin (render::Prim::Triangles);
        for (std::size_t i = 1; i + 1 < N; ++i) {
          emit_normal (dl, -axis_x);
          dl.vertex (left[0]);
          dl.vertex (left[i + 1]);
          dl.vertex (left[i]);
          emit_normal (dl, axis_x);
          dl.vertex (right[0]);
          dl.vertex (right[i]);
          dl.vertex (right[i + 1]);
        }
        dl.end ();
      }

      // Cylinder along the Y axis centered at `(cx, cz)` from `y0` to `y1`.
      void emit_cyl_y (render::DrawList& dl,
                       meters_t cx,
                       meters_t cz,
                       meters_t y0,
                       meters_t y1,
                       meters_t r0,
                       meters_t r1,
                       int sides,
                       DisplayColor color) {
        const grade_t slope = quantity_cast<grade> ((r0 - r1) / (y1 - y0));
        dl.color (color);
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / sides);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
          const direction_t n0 = unit_direction (normalized (Vec3 (
            libm::cos (a0), slope.numerical_value_in (one), libm::sin (a0))));
          const direction_t n1 = unit_direction (normalized (Vec3 (
            libm::cos (a1), slope.numerical_value_in (one), libm::sin (a1))));
          emit_normal (dl, n0);
          emit_vertex (dl, cx + r0 * libm::cos (a0), y0, cz + r0 * libm::sin (a0));
          emit_vertex (
            dl, cx + r1 * libm::cos (a0), y1, cz + r1 * libm::sin (a0));
          emit_normal (dl, n1);
          emit_vertex (dl, cx + r1 * libm::cos (a1), y1, cz + r1 * libm::sin (a1));
          emit_vertex (
            dl, cx + r0 * libm::cos (a1), y0, cz + r0 * libm::sin (a1));
        }
        dl.end ();
        dl.begin (render::Prim::Triangles);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / sides);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
          emit_normal (dl, world_up);
          emit_vertex (dl, cx, y1, cz);
          emit_vertex (dl, cx + r1 * libm::cos (a1), y1, cz + r1 * libm::sin (a1));
          emit_vertex (dl, cx + r1 * libm::cos (a0), y1, cz + r1 * libm::sin (a0));
          emit_normal (dl, -world_up);
          emit_vertex (dl, cx, y0, cz);
          emit_vertex (
            dl, cx + r0 * libm::cos (a0), y0, cz + r0 * libm::sin (a0));
          emit_vertex (
            dl, cx + r0 * libm::cos (a1), y0, cz + r0 * libm::sin (a1));
        }
        dl.end ();
      }

      // Cylinder along the Z axis centered at `(cx, cy)` from `z0` to `z1`.
      void emit_cyl_z (render::DrawList& dl,
                       meters_t cx,
                       meters_t cy,
                       meters_t z0,
                       meters_t z1,
                       meters_t r0,
                       meters_t r1,
                       int sides,
                       DisplayColor side_color,
                       DisplayColor cap_color) {
        dl.color (side_color);
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / sides);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
          const direction_t n0 =
            unit_direction (Vec3 (libm::cos (a0), libm::sin (a0), 0.0f));
          const direction_t n1 =
            unit_direction (Vec3 (libm::cos (a1), libm::sin (a1), 0.0f));
          emit_normal (dl, n0);
          emit_vertex (dl, cx + r0 * libm::cos (a0), cy + r0 * libm::sin (a0), z0);
          emit_normal (dl, n1);
          emit_vertex (dl, cx + r0 * libm::cos (a1), cy + r0 * libm::sin (a1), z0);
          emit_vertex (dl, cx + r1 * libm::cos (a1), cy + r1 * libm::sin (a1), z1);
          emit_normal (dl, n0);
          emit_vertex (dl, cx + r1 * libm::cos (a0), cy + r1 * libm::sin (a0), z1);
        }
        dl.end ();
        dl.color (cap_color);
        dl.begin (render::Prim::Triangles);
        emit_normal (dl, axis_z);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / sides);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
          emit_vertex (dl, cx, cy, z1);
          emit_vertex (dl, cx + r1 * libm::cos (a0), cy + r1 * libm::sin (a0), z1);
          emit_vertex (dl, cx + r1 * libm::cos (a1), cy + r1 * libm::sin (a1), z1);
        }
        emit_normal (dl, -axis_z);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / sides);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
          emit_vertex (dl, cx, cy, z0);
          emit_vertex (dl, cx + r0 * libm::cos (a1), cy + r0 * libm::sin (a1), z0);
          emit_vertex (dl, cx + r0 * libm::cos (a0), cy + r0 * libm::sin (a0), z0);
        }
        dl.end ();
      }

      // Emits a glossy LEGO brick box plus a regular grid of raised circular
      // LEGO studs on its top face!
      void emit_lego_brick (render::DrawList& dl,
                            meters_t x0,
                            meters_t y0,
                            meters_t z0,
                            meters_t x1,
                            meters_t y1,
                            meters_t z1,
                            DisplayColor color,
                            meters_t stud_pitch = 0.24f * u::m,
                            bool studs = true) {
        emit_box (dl, x0, y0, z0, x1, y1, z1, color);
        if (!studs)
          return;
        const meters_t stud_r = stud_pitch * 0.30f;
        const meters_t stud_h = stud_pitch * 0.22f;
        const meters_t wx = x1 - x0;
        const meters_t wz = z1 - z0;
        const int nx = std::max (
          1, static_cast<int> (std::floor (meters_value (wx) / meters_value (stud_pitch))));
        const int nz = std::max (
          1, static_cast<int> (std::floor (meters_value (wz) / meters_value (stud_pitch))));
        const meters_t sx0 = 0.5f * (x0 + x1) - 0.5f * (nx - 1) * stud_pitch;
        const meters_t sz0 = 0.5f * (z0 + z1) - 0.5f * (nz - 1) * stud_pitch;
        for (int ix = 0; ix < nx; ++ix)
          for (int iz = 0; iz < nz; ++iz)
            emit_cyl_y (dl,
                        sx0 + static_cast<float> (ix) * stud_pitch,
                        sz0 + static_cast<float> (iz) * stud_pitch,
                        y1,
                        y1 + stud_h,
                        stud_r,
                        stud_r,
                        6,
                        color);
      }

      const render::Texture* glow_disc (render::Renderer& renderer) {
        static const render::Renderer* cached = nullptr;
        static render::TexturePtr disc;
        if (cached != &renderer || !disc) {
          disc = make_soft_disc_texture (renderer);
          cached = &renderer;
        }
        return disc.get ();
      }

      void emit_halo (render::DrawList& dl,
                      const position_t& camera,
                      const position_t& center,
                      meters_t radius,
                      DisplayColor color,
                      proportion_t alpha) {
        const displacement_t to_cam =
          quantity_cast<isq::displacement> (camera - center);
        const meters_t dist = to_cam.magnitude ();
        if (dist < 0.01f * u::m || alpha <= 0.004f * proportion[one])
          return;
        const direction_t view = direction_of (to_cam);
        const direction_t right = [&] {
          const auto raw =
            cross (direction_value (world_up), direction_value (view));
          return length2 (raw) < 1e-5f ? axis_x
                                       : unit_direction (normalized (raw));
        }();
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (right)));
        const displacement_t r_vec = along (right, radius);
        const displacement_t u_vec = along (up, radius);
        const auto shift = [] (const position_t& p, const displacement_t& d) {
          return position_value (p + quantity_cast<isq::position_vector> (d));
        };
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (shift (center, -r_vec - u_vec));
        dl.uv (1.0f, 0.0f);
        dl.vertex (shift (center, r_vec - u_vec));
        dl.uv (1.0f, 1.0f);
        dl.vertex (shift (center, r_vec + u_vec));
        dl.uv (0.0f, 1.0f);
        dl.vertex (shift (center, -r_vec + u_vec));
      }

      // Draws the 4 rolling/steering heavy truck wheels.
      void draw_heavy_wheels (render::Renderer& r,
                              const Mat4& frame,
                              const CarPose& pose,
                              const render::Mesh& wheel_mesh,
                              std::uint64_t base) {
        static const std::array<displacement_t, 4> pivots {
          displacement (fire_truck_model::wheel_fl),
          displacement (fire_truck_model::wheel_fr),
          displacement (fire_truck_model::wheel_rl),
          displacement (fire_truck_model::wheel_rr),
        };
        const radians_t flip = 3.14159265f * u::rad;
        for (int i = 0; i < 4; ++i) {
          const bool left = (i % 2) == 0;
          const displacement_t p =
            pivots[static_cast<std::size_t> (i)] -
            along (world_up, pose.wheel_drop[static_cast<std::size_t> (i)]);
          const radians_t steer = i < 2 ? -pose.steer : 0.0f * u::rad;
          const radians_t spin = left ? -pose.wheel_spin : pose.wheel_spin;
          const Mat4 mirror =
            left ? Mat4::rotation (flip, Vec3 (0.0f, 1.0f, 0.0f))
                 : Mat4::identity ();
          const Mat4 xf = frame * Mat4::translation (displacement_value (p)) *
                          Mat4::rotation (steer, Vec3 (0.0f, 1.0f, 0.0f)) *
                          mirror *
                          Mat4::rotation (spin, Vec3 (1.0f, 0.0f, 0.0f));
          r.draw_mesh (
            wheel_mesh, xf, base + 10 + static_cast<std::uint64_t> (i));
        }
      }

      // ------------------------------------------------------------------
      // 1. GARBAGE TRUCK (Sopbil)
      // ------------------------------------------------------------------
      struct GarbageTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr lifter;
        render::MeshPtr wheel;
      };

      GarbageTruckMeshes bake_garbage_truck (render::Renderer& r) {
        const DisplayColor cab_white (0.92f, 0.93f, 0.90f);
        const DisplayColor body_green (0.14f, 0.56f, 0.24f);
        const DisplayColor body_green_dark (0.09f, 0.40f, 0.17f);
        const DisplayColor safety_yellow (0.95f, 0.78f, 0.10f);
        const DisplayColor safety_orange (0.94f, 0.44f, 0.08f);
        const DisplayColor chassis_dark (0.15f, 0.16f, 0.18f);
        const DisplayColor glass_dark (0.14f, 0.22f, 0.28f);
        const DisplayColor chrome (0.82f, 0.85f, 0.88f);
        const DisplayColor lamp_white (0.98f, 0.96f, 0.85f);
        const DisplayColor lamp_red (0.84f, 0.12f, 0.10f);

        render::DrawList dl;
        render::DrawState solid;
        solid.cull = false;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        // Steel ladder chassis + heavy bumpers + mudguards
        dl.material (0.35f, 0.50f, 0.08f);
        emit_box (dl,
                  -1.04f * u::m,
                  0.22f * u::m,
                  -3.15f * u::m,
                  1.04f * u::m,
                  0.62f * u::m,
                  2.95f * u::m,
                  chassis_dark);
        emit_box (dl,
                  -1.16f * u::m,
                  0.20f * u::m,
                  2.86f * u::m,
                  1.16f * u::m,
                  0.56f * u::m,
                  3.12f * u::m,
                  chassis_dark);
        for (const int side : { -1, 1 }) {
          emit_box (dl,
                    side > 0 ? 0.92f * u::m : -1.18f * u::m,
                    0.56f * u::m,
                    -2.55f * u::m,
                    side > 0 ? 1.18f * u::m : -0.92f * u::m,
                    0.74f * u::m,
                    -1.10f * u::m,
                    chassis_dark);
        }

        // Forward-control white cab with green stripe & panoramic windshield
        dl.material (0.12f, 0.30f, 0.45f);
        emit_box (dl,
                  -1.10f * u::m,
                  0.62f * u::m,
                  0.98f * u::m,
                  1.10f * u::m,
                  2.48f * u::m,
                  2.98f * u::m,
                  cab_white);
        emit_box (dl,
                  -1.12f * u::m,
                  1.12f * u::m,
                  1.02f * u::m,
                  1.12f * u::m,
                  1.32f * u::m,
                  3.00f * u::m,
                  body_green);
        dl.material (0.40f, 0.35f, 0.15f);
        emit_box (dl,
                  -0.78f * u::m,
                  0.68f * u::m,
                  2.97f * u::m,
                  0.78f * u::m,
                  1.24f * u::m,
                  3.04f * u::m,
                  chassis_dark);
        for (int g = 0; g < 3; ++g) {
          const meters_t gy =
            0.78f * u::m + static_cast<float> (g) * 0.15f * u::m;
          emit_box (dl,
                    -0.72f * u::m,
                    gy,
                    3.02f * u::m,
                    0.72f * u::m,
                    gy + 0.05f * u::m,
                    3.06f * u::m,
                    chrome);
        }
        emit_box (dl,
                  0.78f * u::m,
                  0.66f * u::m,
                  2.98f * u::m,
                  1.04f * u::m,
                  0.86f * u::m,
                  3.05f * u::m,
                  lamp_white);
        emit_box (dl,
                  -1.04f * u::m,
                  0.66f * u::m,
                  2.98f * u::m,
                  -0.78f * u::m,
                  0.86f * u::m,
                  3.05f * u::m,
                  lamp_white);
        dl.material (0.10f, 0.12f, 0.70f);
        emit_box (dl,
                  -0.98f * u::m,
                  1.48f * u::m,
                  2.96f * u::m,
                  0.98f * u::m,
                  2.26f * u::m,
                  3.02f * u::m,
                  glass_dark);
        emit_box (dl,
                  1.07f * u::m,
                  1.48f * u::m,
                  1.40f * u::m,
                  1.13f * u::m,
                  2.22f * u::m,
                  2.66f * u::m,
                  glass_dark);
        emit_box (dl,
                  -1.13f * u::m,
                  1.48f * u::m,
                  1.40f * u::m,
                  -1.07f * u::m,
                  2.22f * u::m,
                  2.66f * u::m,
                  glass_dark);
        dl.material (0.20f, 0.30f, 0.35f);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 1.16f * u::m;
          emit_box (dl,
                    sx - 0.06f * u::m,
                    1.65f * u::m,
                    2.62f * u::m,
                    sx + 0.06f * u::m,
                    2.08f * u::m,
                    2.74f * u::m,
                    chassis_dark);
          emit_cyl_y (dl,
                      static_cast<float> (side) * 0.72f * u::m,
                      2.18f * u::m,
                      2.48f * u::m,
                      2.70f * u::m,
                      0.11f * u::m,
                      0.09f * u::m,
                      8,
                      safety_orange);
        }

        // Big emerald-green ribbed compactor body behind the cab!
        dl.material (0.14f, 0.34f, 0.38f);
        emit_box (dl,
                  -1.14f * u::m,
                  0.64f * u::m,
                  -2.25f * u::m,
                  1.14f * u::m,
                  2.66f * u::m,
                  0.88f * u::m,
                  body_green);
        for (meters_t rz = -1.95f * u::m; rz <= 0.65f * u::m;
             rz += 0.65f * u::m) {
          emit_box (dl,
                    -1.18f * u::m,
                    0.72f * u::m,
                    rz - 0.06f * u::m,
                    1.18f * u::m,
                    2.62f * u::m,
                    rz + 0.06f * u::m,
                    body_green_dark);
        }
        emit_box (dl,
                  -1.17f * u::m,
                  0.72f * u::m,
                  -2.22f * u::m,
                  1.17f * u::m,
                  0.90f * u::m,
                  0.86f * u::m,
                  safety_yellow);
        emit_box (dl,
                  -1.17f * u::m,
                  1.56f * u::m,
                  -1.65f * u::m,
                  1.17f * u::m,
                  1.98f * u::m,
                  0.45f * u::m,
                  cab_white);

        // A deep loading throat between two pressed-steel cheek plates.
        const auto cheek = [] (meters_t x) {
          return std::array { panel_point (x, 0.86f * u::m, -3.32f * u::m),
                              panel_point (x, 1.14f * u::m, -3.36f * u::m),
                              panel_point (x, 2.46f * u::m, -2.72f * u::m),
                              panel_point (x, 2.56f * u::m, -2.18f * u::m),
                              panel_point (x, 0.86f * u::m, -2.18f * u::m) };
        };
        section_mesh (
          dl, cheek (-1.12f * u::m), cheek (-0.97f * u::m), body_green_dark);
        section_mesh (
          dl, cheek (0.97f * u::m), cheek (1.12f * u::m), body_green_dark);
        const auto hopper_floor = [] (meters_t x) {
          return std::array { panel_point (x, 0.86f * u::m, -3.32f * u::m),
                              panel_point (x, 0.99f * u::m, -3.32f * u::m),
                              panel_point (x, 1.34f * u::m, -2.20f * u::m),
                              panel_point (x, 0.86f * u::m, -2.20f * u::m) };
        };
        section_mesh (dl,
                      hopper_floor (-0.98f * u::m),
                      hopper_floor (0.98f * u::m),
                      chassis_dark);
        emit_box (dl,
                  0.82f * u::m,
                  0.66f * u::m,
                  -3.26f * u::m,
                  1.06f * u::m,
                  0.84f * u::m,
                  -3.18f * u::m,
                  lamp_red);
        emit_box (dl,
                  -1.06f * u::m,
                  0.66f * u::m,
                  -3.26f * u::m,
                  -0.82f * u::m,
                  0.84f * u::m,
                  -3.18f * u::m,
                  lamp_red);
        emit_cyl_y (dl,
                    m0,
                    -2.55f * u::m,
                    2.46f * u::m,
                    2.68f * u::m,
                    0.11f * u::m,
                    0.09f * u::m,
                    8,
                    safety_orange);
        dl.state (render::DrawState ());

        // Animated rear hydraulic bin-lifter / compactor paddle mesh.
        render::DrawList lift;
        lift.state (solid);
        lift.lit (true);
        lift.fogged (true);
        lift.material (0.35f, 0.35f, 0.25f);
        emit_box (lift,
                  -0.82f * u::m,
                  -0.45f * u::m,
                  -0.18f * u::m,
                  0.82f * u::m,
                  0.10f * u::m,
                  0.06f * u::m,
                  safety_yellow);
        emit_box (lift,
                  -0.78f * u::m,
                  -0.58f * u::m,
                  -0.34f * u::m,
                  -0.58f * u::m,
                  0.14f * u::m,
                  -0.14f * u::m,
                  safety_orange);
        emit_box (lift,
                  0.58f * u::m,
                  -0.58f * u::m,
                  -0.34f * u::m,
                  0.78f * u::m,
                  0.14f * u::m,
                  -0.14f * u::m,
                  safety_orange);
        emit_box (lift,
                  -0.36f * u::m,
                  -0.62f * u::m,
                  -0.68f * u::m,
                  0.36f * u::m,
                  0.18f * u::m,
                  -0.22f * u::m,
                  body_green);
        emit_box (lift,
                  -0.39f * u::m,
                  0.16f * u::m,
                  -0.71f * u::m,
                  0.39f * u::m,
                  0.24f * u::m,
                  -0.19f * u::m,
                  chassis_dark);
        lift.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .lifter = r.create_mesh (lift),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

      // ------------------------------------------------------------------
      // 2. SWEDISH TIMBER TRUCK (Timmerbil)
      // ------------------------------------------------------------------
      struct TimberTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr crane_boom;
        render::MeshPtr wheel;
      };

      TimberTruckMeshes bake_timber_truck (render::Renderer& r) {
        const DisplayColor cab_blue (0.12f, 0.28f, 0.56f);
        const DisplayColor cab_stripe (0.93f, 0.92f, 0.88f);
        const DisplayColor stake_red (0.78f, 0.14f, 0.12f);
        const DisplayColor chassis_dark (0.16f, 0.17f, 0.19f);
        const DisplayColor deck_steel (0.28f, 0.29f, 0.31f);
        const DisplayColor chrome (0.84f, 0.87f, 0.90f);
        const DisplayColor glass_dark (0.13f, 0.20f, 0.27f);
        const DisplayColor amber (0.96f, 0.56f, 0.08f);
        const DisplayColor lamp_white (0.98f, 0.96f, 0.85f);
        const DisplayColor lamp_red (0.84f, 0.12f, 0.10f);

        render::DrawList dl;
        render::DrawState solid;
        solid.cull = false;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        dl.material (0.38f, 0.48f, 0.10f);
        emit_box (dl,
                  -1.04f * u::m,
                  0.24f * u::m,
                  -3.55f * u::m,
                  1.04f * u::m,
                  0.68f * u::m,
                  3.00f * u::m,
                  chassis_dark);
        emit_box (dl,
                  -1.16f * u::m,
                  0.22f * u::m,
                  2.90f * u::m,
                  1.16f * u::m,
                  0.56f * u::m,
                  3.16f * u::m,
                  chassis_dark);
        emit_box (dl,
                  -1.14f * u::m,
                  0.66f * u::m,
                  -3.45f * u::m,
                  1.14f * u::m,
                  0.82f * u::m,
                  0.88f * u::m,
                  deck_steel);

        dl.material (0.18f, 0.26f, 0.50f);
        emit_box (dl,
                  -1.10f * u::m,
                  0.68f * u::m,
                  1.08f * u::m,
                  1.10f * u::m,
                  2.66f * u::m,
                  3.00f * u::m,
                  cab_blue);
        emit_box (dl,
                  -1.12f * u::m,
                  1.24f * u::m,
                  1.10f * u::m,
                  1.12f * u::m,
                  1.42f * u::m,
                  3.02f * u::m,
                  cab_stripe);
        dl.material (0.35f, 0.42f, 0.12f);
        emit_box (dl,
                  -1.12f * u::m,
                  0.82f * u::m,
                  0.84f * u::m,
                  1.12f * u::m,
                  2.78f * u::m,
                  0.98f * u::m,
                  chassis_dark);
        dl.material (0.82f, 0.18f, 0.40f);
        for (const int side : { -1, 1 })
          emit_cyl_y (dl,
                      static_cast<float> (side) * 1.04f * u::m,
                      0.96f * u::m,
                      0.78f * u::m,
                      3.18f * u::m,
                      0.07f * u::m,
                      0.07f * u::m,
                      8,
                      chrome);

        dl.material (0.45f, 0.30f, 0.20f);
        emit_box (dl,
                  -0.82f * u::m,
                  0.72f * u::m,
                  2.99f * u::m,
                  0.82f * u::m,
                  1.32f * u::m,
                  3.05f * u::m,
                  chassis_dark);
        for (int g = 0; g < 4; ++g) {
          const meters_t gy =
            0.78f * u::m + static_cast<float> (g) * 0.14f * u::m;
          emit_box (dl,
                    -0.76f * u::m,
                    gy,
                    3.04f * u::m,
                    0.76f * u::m,
                    gy + 0.045f * u::m,
                    3.08f * u::m,
                    chrome);
        }
        emit_box (dl,
                  0.78f * u::m,
                  0.68f * u::m,
                  3.00f * u::m,
                  1.05f * u::m,
                  0.88f * u::m,
                  3.07f * u::m,
                  lamp_white);
        emit_box (dl,
                  -1.05f * u::m,
                  0.68f * u::m,
                  3.00f * u::m,
                  -0.78f * u::m,
                  0.88f * u::m,
                  3.07f * u::m,
                  lamp_white);
        dl.material (0.10f, 0.12f, 0.70f);
        emit_box (dl,
                  -0.98f * u::m,
                  1.56f * u::m,
                  2.98f * u::m,
                  0.98f * u::m,
                  2.40f * u::m,
                  3.04f * u::m,
                  glass_dark);
        emit_box (dl,
                  1.07f * u::m,
                  1.56f * u::m,
                  1.48f * u::m,
                  1.13f * u::m,
                  2.34f * u::m,
                  2.68f * u::m,
                  glass_dark);
        emit_box (dl,
                  -1.13f * u::m,
                  1.56f * u::m,
                  1.48f * u::m,
                  -1.07f * u::m,
                  2.34f * u::m,
                  2.68f * u::m,
                  glass_dark);
        dl.material (0.20f, 0.28f, 0.35f);
        emit_box (dl,
                  -1.08f * u::m,
                  2.42f * u::m,
                  2.98f * u::m,
                  1.08f * u::m,
                  2.58f * u::m,
                  3.16f * u::m,
                  cab_blue);
        for (const int side : { -1, 1 })
          emit_cyl_y (dl,
                      static_cast<float> (side) * 0.76f * u::m,
                      2.24f * u::m,
                      2.66f * u::m,
                      2.90f * u::m,
                      0.11f * u::m,
                      0.09f * u::m,
                      8,
                      amber);

        // 4 pairs of tall safety-red steel timber stanchion stakes (bankar)!
        dl.material (0.30f, 0.32f, 0.30f);
        for (const meters_t bz :
             { 0.32f * u::m, -0.68f * u::m, -1.68f * u::m, -2.68f * u::m }) {
          emit_box (dl,
                    -1.16f * u::m,
                    0.82f * u::m,
                    bz - 0.10f * u::m,
                    1.16f * u::m,
                    0.98f * u::m,
                    bz + 0.10f * u::m,
                    stake_red);
          for (const int side : { -1, 1 }) {
            const meters_t sx = static_cast<float> (side) * 1.08f * u::m;
            // The stake sockets transfer the load into the crossmember.
            emit_box (dl,
                      sx - 0.115f * u::m,
                      0.88f * u::m,
                      bz - 0.11f * u::m,
                      sx + 0.115f * u::m,
                      1.24f * u::m,
                      bz + 0.11f * u::m,
                      chassis_dark);
            emit_box (dl,
                      sx - 0.072f * u::m,
                      2.53f * u::m,
                      bz - 0.072f * u::m,
                      sx + 0.072f * u::m,
                      2.61f * u::m,
                      bz + 0.072f * u::m,
                      cab_stripe);
            emit_box (dl,
                      sx - 0.065f * u::m,
                      0.88f * u::m,
                      bz - 0.065f * u::m,
                      sx + 0.065f * u::m,
                      2.76f * u::m,
                      bz + 0.065f * u::m,
                      stake_red);
          }
        }
        emit_cyl_y (dl,
                    m0,
                    -3.18f * u::m,
                    0.82f * u::m,
                    1.72f * u::m,
                    0.22f * u::m,
                    0.19f * u::m,
                    8,
                    stake_red);
        emit_box (dl,
                  0.78f * u::m,
                  0.56f * u::m,
                  -3.58f * u::m,
                  1.04f * u::m,
                  0.74f * u::m,
                  -3.50f * u::m,
                  lamp_red);
        emit_box (dl,
                  -1.04f * u::m,
                  0.56f * u::m,
                  -3.58f * u::m,
                  -0.78f * u::m,
                  0.74f * u::m,
                  -3.50f * u::m,
                  lamp_red);
        dl.state (render::DrawState ());

        // Folding rear hydraulic timber crane arm.
        render::DrawList crane;
        crane.state (solid);
        crane.lit (true);
        crane.fogged (true);
        crane.material (0.32f, 0.30f, 0.32f);
        emit_box (crane,
                  -0.14f * u::m,
                  m0,
                  -0.14f * u::m,
                  0.14f * u::m,
                  1.38f * u::m,
                  0.14f * u::m,
                  stake_red);
        emit_box (crane,
                  -0.11f * u::m,
                  1.22f * u::m,
                  -1.65f * u::m,
                  0.11f * u::m,
                  1.44f * u::m,
                  0.12f * u::m,
                  stake_red);
        emit_box (crane,
                  -0.09f * u::m,
                  0.45f * u::m,
                  -1.72f * u::m,
                  0.09f * u::m,
                  1.34f * u::m,
                  -1.52f * u::m,
                  chassis_dark);
        emit_box (crane,
                  -0.34f * u::m,
                  0.14f * u::m,
                  -1.82f * u::m,
                  -0.18f * u::m,
                  0.54f * u::m,
                  -1.44f * u::m,
                  amber);
        emit_box (crane,
                  0.18f * u::m,
                  0.14f * u::m,
                  -1.82f * u::m,
                  0.34f * u::m,
                  0.54f * u::m,
                  -1.44f * u::m,
                  amber);
        crane.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .crane_boom = r.create_mesh (crane),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

      // ------------------------------------------------------------------
      // 3. BRICK-BUILT LEGO X-WING STARFIGHTER
      // ------------------------------------------------------------------
      struct XWingMeshes {
        render::MeshPtr hull;
        render::MeshPtr wing_left;
        render::MeshPtr wing_right;
      };

      XWingMeshes bake_x_wing (render::Renderer& r) {
        const DisplayColor lego_white (0.94f, 0.94f, 0.92f);
        const DisplayColor lego_red (0.80f, 0.11f, 0.10f);
        const DisplayColor lego_lgrey (0.66f, 0.68f, 0.70f);
        const DisplayColor lego_dgrey (0.30f, 0.32f, 0.35f);
        const DisplayColor lego_yellow (0.95f, 0.77f, 0.10f);
        const DisplayColor lego_blue (0.10f, 0.34f, 0.78f);
        const DisplayColor lego_black (0.12f, 0.12f, 0.14f);
        const DisplayColor canopy_glass (0.16f, 0.24f, 0.30f);

        render::DrawState solid;
        solid.cull = false;

        render::DrawList hull;
        hull.state (solid);
        hull.lit (true);
        hull.fogged (true);
        hull.material (0.04f, 0.20f, 0.58f);

        // Rear fuselage brick core
        emit_lego_brick (hull,
                         -0.78f * u::m,
                         0.68f * u::m,
                         -2.55f * u::m,
                         0.78f * u::m,
                         1.56f * u::m,
                         0.45f * u::m,
                         lego_white,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.82f * u::m,
                         0.92f * u::m,
                         -2.40f * u::m,
                         0.82f * u::m,
                         1.24f * u::m,
                         0.20f * u::m,
                         lego_red,
                         0.26f * u::m,
                         false);
        emit_lego_brick (hull,
                         -0.62f * u::m,
                         1.56f * u::m,
                         -2.35f * u::m,
                         0.62f * u::m,
                         1.80f * u::m,
                         -1.25f * u::m,
                         lego_lgrey,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.68f * u::m,
                         0.74f * u::m,
                         -2.72f * u::m,
                         0.68f * u::m,
                         1.50f * u::m,
                         -2.52f * u::m,
                         lego_dgrey,
                         0.26f * u::m,
                         false);

        // Stepped tapering LEGO brick nose cone (+Z forward!)
        emit_lego_brick (hull,
                         -0.66f * u::m,
                         0.74f * u::m,
                         0.45f * u::m,
                         0.66f * u::m,
                         1.48f * u::m,
                         1.75f * u::m,
                         lego_white,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.52f * u::m,
                         0.78f * u::m,
                         1.75f * u::m,
                         0.52f * u::m,
                         1.40f * u::m,
                         3.05f * u::m,
                         lego_white,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.36f * u::m,
                         0.82f * u::m,
                         3.05f * u::m,
                         0.36f * u::m,
                         1.32f * u::m,
                         4.15f * u::m,
                         lego_white,
                         0.24f * u::m);
        emit_lego_brick (hull,
                         -0.24f * u::m,
                         0.86f * u::m,
                         4.15f * u::m,
                         0.24f * u::m,
                         1.24f * u::m,
                         4.78f * u::m,
                         lego_lgrey,
                         0.24f * u::m);
        emit_lego_brick (hull,
                         -0.56f * u::m,
                         1.00f * u::m,
                         1.85f * u::m,
                         0.56f * u::m,
                         1.18f * u::m,
                         2.95f * u::m,
                         lego_red,
                         0.26f * u::m,
                         false);
        emit_lego_brick (hull,
                         -0.40f * u::m,
                         0.98f * u::m,
                         3.15f * u::m,
                         0.40f * u::m,
                         1.14f * u::m,
                         3.90f * u::m,
                         lego_red,
                         0.24f * u::m,
                         false);
        emit_lego_brick (hull,
                         -0.70f * u::m,
                         0.86f * u::m,
                         0.85f * u::m,
                         -0.62f * u::m,
                         1.08f * u::m,
                         1.42f * u::m,
                         lego_yellow,
                         0.24f * u::m,
                         false);
        emit_lego_brick (hull,
                         0.62f * u::m,
                         0.86f * u::m,
                         0.85f * u::m,
                         0.70f * u::m,
                         1.08f * u::m,
                         1.42f * u::m,
                         lego_yellow,
                         0.24f * u::m,
                         false);

        // Dark-smoke LEGO cockpit canopy + frame bars + pilot helmet
        hull.material (0.08f, 0.10f, 0.80f);
        emit_box (hull,
                  -0.52f * u::m,
                  1.46f * u::m,
                  -0.48f * u::m,
                  0.52f * u::m,
                  2.02f * u::m,
                  0.92f * u::m,
                  canopy_glass);
        emit_box (hull,
                  -0.42f * u::m,
                  1.44f * u::m,
                  0.92f * u::m,
                  0.42f * u::m,
                  1.82f * u::m,
                  1.62f * u::m,
                  canopy_glass);
        hull.material (0.04f, 0.20f, 0.58f);
        emit_box (hull,
                  -0.54f * u::m,
                  1.98f * u::m,
                  -0.46f * u::m,
                  0.54f * u::m,
                  2.08f * u::m,
                  0.88f * u::m,
                  lego_lgrey);
        emit_box (hull,
                  -0.54f * u::m,
                  1.46f * u::m,
                  0.82f * u::m,
                  0.54f * u::m,
                  2.04f * u::m,
                  0.94f * u::m,
                  lego_lgrey);
        emit_cyl_y (hull,
                    m0,
                    0.25f * u::m,
                    1.54f * u::m,
                    1.90f * u::m,
                    0.22f * u::m,
                    0.20f * u::m,
                    8,
                    DisplayColor (0.94f, 0.42f, 0.08f));

        // Brick-built R2 Astromech Droid behind the canopy!
        emit_cyl_y (hull,
                    m0,
                    -0.88f * u::m,
                    1.50f * u::m,
                    1.92f * u::m,
                    0.30f * u::m,
                    0.30f * u::m,
                    10,
                    lego_white);
        emit_cyl_y (hull,
                    m0,
                    -0.88f * u::m,
                    1.92f * u::m,
                    2.16f * u::m,
                    0.30f * u::m,
                    0.22f * u::m,
                    10,
                    lego_lgrey);
        emit_box (hull,
                  -0.14f * u::m,
                  1.96f * u::m,
                  -0.66f * u::m,
                  0.14f * u::m,
                  2.12f * u::m,
                  -0.56f * u::m,
                  lego_blue);
        emit_box (hull,
                  -0.05f * u::m,
                  2.00f * u::m,
                  -0.61f * u::m,
                  0.05f * u::m,
                  2.08f * u::m,
                  -0.54f * u::m,
                  lego_black);
        emit_box (hull,
                  -0.26f * u::m,
                  1.96f * u::m,
                  -1.04f * u::m,
                  0.26f * u::m,
                  2.08f * u::m,
                  -0.72f * u::m,
                  lego_blue);

        // Chunky LEGO landing skids underneath so it sits cleanly at y = 0!
        emit_lego_brick (hull,
                         -0.34f * u::m,
                         m0,
                         1.75f * u::m,
                         0.34f * u::m,
                         0.14f * u::m,
                         2.65f * u::m,
                         lego_dgrey,
                         0.24f * u::m,
                         false);
        emit_box (hull,
                  -0.12f * u::m,
                  0.14f * u::m,
                  2.05f * u::m,
                  0.12f * u::m,
                  0.78f * u::m,
                  2.35f * u::m,
                  lego_lgrey);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.78f * u::m;
          const meters_t st = static_cast<float> (side) * 0.74f * u::m;
          emit_lego_brick (hull,
                           sx - 0.22f * u::m,
                           m0,
                           -1.95f * u::m,
                           sx + 0.22f * u::m,
                           0.14f * u::m,
                           -0.95f * u::m,
                           lego_dgrey,
                           0.24f * u::m,
                           false);
          emit_box (hull,
                    st - 0.10f * u::m,
                    0.14f * u::m,
                    -1.62f * u::m,
                    st + 0.10f * u::m,
                    0.72f * u::m,
                    -1.32f * u::m,
                    lego_lgrey);
        }
        hull.state (render::DrawState ());

        const auto bake_wing = [&] (int side) {
          render::DrawList w;
          w.state (solid);
          w.lit (true);
          w.fogged (true);
          w.material (0.04f, 0.20f, 0.58f);

          const meters_t x_a = side > 0 ? m0 : -3.45f * u::m;
          const meters_t x_b = side > 0 ? 3.45f * u::m : m0;
          emit_lego_brick (w,
                           x_a,
                           -0.09f * u::m,
                           -1.25f * u::m,
                           x_b,
                           0.09f * u::m,
                           0.35f * u::m,
                           lego_white,
                           0.28f * u::m);
          const meters_t rx_a = side > 0 ? m0 : -2.65f * u::m;
          const meters_t rx_b = side > 0 ? 2.65f * u::m : m0;
          emit_lego_brick (w,
                           rx_a,
                           -0.08f * u::m,
                           -1.65f * u::m,
                           rx_b,
                           0.08f * u::m,
                           -1.25f * u::m,
                           lego_lgrey,
                           0.28f * u::m);
          const meters_t sx_a = side > 0 ? 1.55f * u::m : -2.35f * u::m;
          const meters_t sx_b = side > 0 ? 2.35f * u::m : -1.55f * u::m;
          emit_lego_brick (w,
                           sx_a,
                           -0.095f * u::m,
                           -1.18f * u::m,
                           sx_b,
                           0.105f * u::m,
                           0.28f * u::m,
                           lego_red,
                           0.26f * u::m);

          const meters_t ex = static_cast<float> (side) * 0.52f * u::m;
          w.material (0.28f, 0.28f, 0.40f);
          emit_cyl_z (w,
                      ex,
                      0.06f * u::m,
                      -1.88f * u::m,
                      0.55f * u::m,
                      0.29f * u::m,
                      0.31f * u::m,
                      10,
                      lego_lgrey,
                      lego_dgrey);
          emit_cyl_z (w,
                      ex,
                      0.06f * u::m,
                      0.48f * u::m,
                      0.64f * u::m,
                      0.25f * u::m,
                      0.25f * u::m,
                      10,
                      lego_dgrey,
                      lego_black);
          emit_cyl_z (w,
                      ex,
                      0.06f * u::m,
                      -2.18f * u::m,
                      -1.85f * u::m,
                      0.22f * u::m,
                      0.26f * u::m,
                      10,
                      lego_dgrey,
                      lego_red);

          // Fluted engine jacket and crossed intake splitter, built
          // into the moving foil in the same frame as the nacelle.
          for (int rib = 0; rib < 4; ++rib) {
            const meters_t z = (-1.70f + 0.19f * rib) * u::m;
            emit_cyl_z (w,
                        ex,
                        0.06f * u::m,
                        z,
                        z + 0.07f * u::m,
                        0.32f * u::m,
                        0.32f * u::m,
                        12,
                        lego_dgrey,
                        lego_dgrey);
          }
          for (int bar = 0; bar < 2; ++bar) {
            w.push ();
            w.translate (meters_value (ex), 0.06f, 0.65f);
            w.rotate ((bar ? 0.78f : -0.78f) * u::rad, axis_z);
            w.scale (0.49f, 0.045f, 0.045f);
            w.color (lego_lgrey);
            w.cube (1.0f);
            w.pop ();
          }

          const meters_t cx = static_cast<float> (side) * 3.48f * u::m;
          emit_lego_brick (w,
                           cx - 0.14f * u::m,
                           -0.14f * u::m,
                           -0.95f * u::m,
                           cx + 0.14f * u::m,
                           0.14f * u::m,
                           0.45f * u::m,
                           lego_lgrey,
                           0.24f * u::m,
                           false);
          emit_cyl_z (w,
                      cx,
                      m0,
                      0.42f * u::m,
                      2.35f * u::m,
                      0.065f * u::m,
                      0.055f * u::m,
                      8,
                      lego_lgrey,
                      lego_dgrey);
          emit_cyl_z (w,
                      cx,
                      m0,
                      2.25f * u::m,
                      2.68f * u::m,
                      0.095f * u::m,
                      0.045f * u::m,
                      6,
                      lego_dgrey,
                      lego_red);
          w.state (render::DrawState ());
          return r.create_mesh (w);
        };

        return {
          .hull = r.create_mesh (hull),
          .wing_left = bake_wing (1),
          .wing_right = bake_wing (-1),
        };
      }

      // ------------------------------------------------------------------
      // 4. SCANDINAVIAN PROPELLER BUSH PLANE (Flygplan)
      // ------------------------------------------------------------------
      struct PlaneMeshes {
        render::MeshPtr body;
        render::MeshPtr propeller;
      };

      PlaneMeshes bake_plane (render::Renderer& r) {
        const DisplayColor body_white (0.95f, 0.94f, 0.91f);
        const DisplayColor nordic_red (0.82f, 0.14f, 0.12f);
        const DisplayColor sunny_yellow (0.96f, 0.78f, 0.12f);
        const DisplayColor cowling_dark (0.17f, 0.18f, 0.21f);
        const DisplayColor glass_tint (0.14f, 0.24f, 0.32f);
        const DisplayColor tire_black (0.11f, 0.11f, 0.12f);
        const DisplayColor rim_silver (0.80f, 0.82f, 0.85f);
        const DisplayColor nav_red (0.95f, 0.16f, 0.12f);
        const DisplayColor nav_green (0.18f, 0.90f, 0.36f);
        const DisplayColor lamp_warm (0.99f, 0.95f, 0.80f);
        const DisplayColor pilot_orange (0.94f, 0.44f, 0.08f);

        render::DrawState solid;
        solid.cull = false;

        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.14f, 0.28f, 0.48f);

        // Sleek cabin fuselage (+Z forward, sitting cleanly on tundra wheels
        // touching y = 0).
        emit_box (dl,
                  -0.66f * u::m,
                  0.82f * u::m,
                  -0.75f * u::m,
                  0.66f * u::m,
                  1.88f * u::m,
                  1.42f * u::m,
                  body_white);
        // Red lower belly + crisp racing cheatline along fuselage sides!
        emit_box (dl,
                  -0.68f * u::m,
                  0.76f * u::m,
                  -0.78f * u::m,
                  0.68f * u::m,
                  1.16f * u::m,
                  1.44f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.69f * u::m,
                  1.16f * u::m,
                  -0.76f * u::m,
                  0.69f * u::m,
                  1.24f * u::m,
                  1.44f * u::m,
                  sunny_yellow);

        // Tapered forward engine nose cowling (+Z) with dark intake grille
        // and landing headlight!
        emit_box (dl,
                  -0.54f * u::m,
                  0.84f * u::m,
                  1.42f * u::m,
                  0.54f * u::m,
                  1.62f * u::m,
                  2.45f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.46f * u::m,
                  0.92f * u::m,
                  2.45f * u::m,
                  0.46f * u::m,
                  1.54f * u::m,
                  2.92f * u::m,
                  sunny_yellow);
        emit_box (dl,
                  -0.36f * u::m,
                  0.96f * u::m,
                  2.90f * u::m,
                  0.36f * u::m,
                  1.22f * u::m,
                  2.98f * u::m,
                  cowling_dark);
        // Bright warm landing lamp under the nose cowling
        emit_cyl_z (dl,
                    m0,
                    0.88f * u::m,
                    2.46f * u::m,
                    2.68f * u::m,
                    0.11f * u::m,
                    0.11f * u::m,
                    8,
                    cowling_dark,
                    lamp_warm);

        // Tapered rear tailcone fuselage (-Z)
        emit_box (dl,
                  -0.52f * u::m,
                  0.86f * u::m,
                  -2.15f * u::m,
                  0.52f * u::m,
                  1.66f * u::m,
                  -0.75f * u::m,
                  body_white);
        emit_box (dl,
                  -0.54f * u::m,
                  0.86f * u::m,
                  -2.15f * u::m,
                  0.54f * u::m,
                  1.16f * u::m,
                  -0.75f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.34f * u::m,
                  0.94f * u::m,
                  -3.55f * u::m,
                  0.34f * u::m,
                  1.46f * u::m,
                  -2.15f * u::m,
                  body_white);
        emit_box (dl,
                  -0.36f * u::m,
                  0.94f * u::m,
                  -3.55f * u::m,
                  0.36f * u::m,
                  1.14f * u::m,
                  -2.15f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.18f * u::m,
                  1.02f * u::m,
                  -4.25f * u::m,
                  0.18f * u::m,
                  1.34f * u::m,
                  -3.55f * u::m,
                  nordic_red);

        // Panoramic tinted cockpit windshield + side windows + pilot inside!
        dl.material (0.08f, 0.12f, 0.78f);
        emit_box (dl,
                  -0.58f * u::m,
                  1.34f * u::m,
                  1.38f * u::m,
                  0.58f * u::m,
                  1.82f * u::m,
                  1.52f * u::m,
                  glass_tint);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.65f * u::m;
          emit_box (dl,
                    sx - 0.03f * u::m,
                    1.34f * u::m,
                    -0.35f * u::m,
                    sx + 0.03f * u::m,
                    1.80f * u::m,
                    1.20f * u::m,
                    glass_tint);
        }
        // Pilot helmet visible inside the front cabin!
        dl.material (0.14f, 0.28f, 0.48f);
        emit_cyl_y (dl,
                    m0,
                    0.55f * u::m,
                    1.42f * u::m,
                    1.74f * u::m,
                    0.18f * u::m,
                    0.17f * u::m,
                    8,
                    pilot_orange);

        // The wing thickens behind the leading edge and tapers to a
        // narrow trailing edge. The painted bands share section vertices.
        const auto airfoil = [] (meters_t x) {
          const scale_factor_t tip =
            quantity_cast<scale_factor> (abs (x) / (4.92f * u::m));
          const meters_t y =
            (1.94f + 0.035f * tip.numerical_value_in (one)) * u::m;
          const meters_t chord =
            (1.0f - 0.21f * tip.numerical_value_in (one)) * u::m;
          return std::array {
            panel_point (x, y, 0.50f * u::m + 0.86f * chord),
            panel_point (x, y - 0.055f * chord, 0.50f * u::m + 0.68f * chord),
            panel_point (x, y - 0.085f * chord, 0.50f * u::m + 0.25f * chord),
            panel_point (x, y - 0.045f * chord, 0.50f * u::m - 0.90f * chord),
            panel_point (x, y + 0.045f * chord, 0.50f * u::m - 0.50f * chord),
            panel_point (x, y + 0.12f * chord, 0.50f * u::m + 0.27f * chord),
            panel_point (x, y + 0.07f * chord, 0.50f * u::m + 0.72f * chord)
          };
        };
        section_mesh (
          dl, airfoil (-3.30f * u::m), airfoil (3.30f * u::m), body_white);
        for (const int side : { -1, 1 }) {
          const auto band = [&] (meters_t a, meters_t b, DisplayColor paint) {
            section_mesh (dl,
                          airfoil (std::min (side * a, side * b)),
                          airfoil (std::max (side * a, side * b)),
                          paint);
          };
          band (3.30f * u::m, 3.70f * u::m, sunny_yellow);
          band (3.70f * u::m, 4.92f * u::m, nordic_red);
          // Wingtip navigation light pod (+X port = red, -X starboard = green)
          const meters_t tx = static_cast<float> (side) * 4.96f * u::m;
          emit_box (dl,
                    tx - 0.08f * u::m,
                    1.88f * u::m,
                    0.55f * u::m,
                    tx + 0.08f * u::m,
                    2.02f * u::m,
                    0.95f * u::m,
                    side > 0 ? nav_red : nav_green);

          // Angled wing V-strut bracing each high wing down to the lower
          // fuselage!
          dl.material (0.35f, 0.36f, 0.25f);
          dl.color (cowling_dark);
          dl.begin (render::Prim::Quads);
          const meters_t s_top = static_cast<float> (side) * 2.45f * u::m;
          const meters_t s_bot = static_cast<float> (side) * 0.64f * u::m;
          emit_normal (dl, axis_z);
          emit_vertex (dl, s_bot, 0.84f * u::m, 0.38f * u::m);
          emit_vertex (dl, s_top, 1.84f * u::m, 0.38f * u::m);
          emit_vertex (dl, s_top, 1.84f * u::m, 0.52f * u::m);
          emit_vertex (dl, s_bot, 0.84f * u::m, 0.52f * u::m);
          dl.end ();
          dl.material (0.14f, 0.28f, 0.48f);
        }

        // Classic swept vertical tailfin + horizontal stabilizer + rudder!
        emit_box (dl,
                  -1.78f * u::m,
                  1.22f * u::m,
                  -4.22f * u::m,
                  1.78f * u::m,
                  1.34f * u::m,
                  -3.36f * u::m,
                  body_white);
        emit_box (dl,
                  -1.80f * u::m,
                  1.21f * u::m,
                  -4.24f * u::m,
                  -1.30f * u::m,
                  1.35f * u::m,
                  -3.36f * u::m,
                  nordic_red);
        emit_box (dl,
                  1.30f * u::m,
                  1.21f * u::m,
                  -4.24f * u::m,
                  1.80f * u::m,
                  1.35f * u::m,
                  -3.36f * u::m,
                  nordic_red);
        // Vertical fin
        emit_box (dl,
                  -0.08f * u::m,
                  1.34f * u::m,
                  -4.28f * u::m,
                  0.08f * u::m,
                  2.68f * u::m,
                  -3.32f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.09f * u::m,
                  2.12f * u::m,
                  -4.29f * u::m,
                  0.09f * u::m,
                  2.32f * u::m,
                  -3.34f * u::m,
                  sunny_yellow);
        emit_box (dl,
                  -0.09f * u::m,
                  1.86f * u::m,
                  -4.29f * u::m,
                  0.09f * u::m,
                  2.12f * u::m,
                  -3.34f * u::m,
                  body_white);

        // Chunky bush-plane landing gear: two wide-stance struts + big black
        // tundra tires (touching y = 0) + steerable tailwheel!
        dl.material (0.30f, 0.65f, 0.08f);
        for (const int side : { -1, 1 }) {
          const meters_t wx = static_cast<float> (side) * 1.18f * u::m;
          const meters_t sx_in = static_cast<float> (side) * 0.56f * u::m;
          // Gear leg strut
          emit_box (dl,
                    std::min (sx_in, wx) - 0.05f * u::m,
                    0.34f * u::m,
                    0.72f * u::m,
                    std::max (sx_in, wx) + 0.05f * u::m,
                    0.46f * u::m,
                    0.88f * u::m,
                    cowling_dark);
          emit_box (dl,
                    sx_in - 0.06f * u::m,
                    0.38f * u::m,
                    0.72f * u::m,
                    sx_in + 0.06f * u::m,
                    0.86f * u::m,
                    0.88f * u::m,
                    cowling_dark);
          // Big round black bush tundra tire centered at y = 0.36 m, r = 0.36 m
          const int sides = 12;
          const meters_t cy = 0.36f * u::m;
          const meters_t cz = 0.80f * u::m;
          const meters_t tr = 0.36f * u::m;
          const meters_t tw = 0.16f * u::m;
          dl.color (tire_black);
          dl.begin (render::Prim::Quads);
          for (int k = 0; k < sides; ++k) {
            const radians_t a0 = tau * (static_cast<float> (k) / sides);
            const radians_t a1 = tau * (static_cast<float> (k + 1) / sides);
            const direction_t n0 =
              unit_direction (Vec3 (0.0f, libm::cos (a0), libm::sin (a0)));
            emit_normal (dl, n0);
            emit_vertex (
              dl, wx - tw, cy + tr * libm::cos (a0), cz + tr * libm::sin (a0));
            emit_vertex (
              dl, wx + tw, cy + tr * libm::cos (a0), cz + tr * libm::sin (a0));
            emit_vertex (
              dl, wx + tw, cy + tr * libm::cos (a1), cz + tr * libm::sin (a1));
            emit_vertex (
              dl, wx - tw, cy + tr * libm::cos (a1), cz + tr * libm::sin (a1));
          }
          dl.end ();
          // Side tire sidewalls + silver wheel hubs
          for (const int face : { -1, 1 }) {
            const meters_t fx = wx + static_cast<float> (face) * tw;
            dl.color (tire_black);
            dl.begin (render::Prim::Triangles);
            emit_normal (dl, face > 0 ? axis_x : -axis_x);
            for (int k = 0; k < sides; ++k) {
              const radians_t a0 = tau * (static_cast<float> (k) / sides);
              const radians_t a1 = tau * (static_cast<float> (k + 1) / sides);
              emit_vertex (dl, fx, cy, cz);
              emit_vertex (dl, fx, cy + tr * libm::cos (a0), cz + tr * libm::sin (a0));
              emit_vertex (dl, fx, cy + tr * libm::cos (a1), cz + tr * libm::sin (a1));
            }
            dl.end ();
            const meters_t hx = wx + static_cast<float> (face) * (tw + 0.01f * u::m);
            dl.color (rim_silver);
            dl.begin (render::Prim::Triangles);
            emit_normal (dl, face > 0 ? axis_x : -axis_x);
            for (int k = 0; k < sides; ++k) {
              const radians_t a0 = tau * (static_cast<float> (k) / sides);
              const radians_t a1 = tau * (static_cast<float> (k + 1) / sides);
              emit_vertex (dl, hx, cy, cz);
              emit_vertex (
                dl, hx, cy + 0.17f * u::m * libm::cos (a0), cz + 0.17f * u::m * libm::sin (a0));
              emit_vertex (
                dl, hx, cy + 0.17f * u::m * libm::cos (a1), cz + 0.17f * u::m * libm::sin (a1));
            }
            dl.end ();
          }
        }
        // Tailwheel strut + small tailwheel at the back (-Z)
        emit_box (dl,
                  -0.05f * u::m,
                  0.16f * u::m,
                  -3.75f * u::m,
                  0.05f * u::m,
                  1.04f * u::m,
                  -3.62f * u::m,
                  cowling_dark);
        emit_box (dl,
                  -0.09f * u::m,
                  m0,
                  -3.84f * u::m,
                  0.09f * u::m,
                  0.24f * u::m,
                  -3.56f * u::m,
                  tire_black);
        dl.state (render::DrawState ());

        // Spinning 2-blade propeller + yellow nose spinner cone (pivoted at
        // `(0, 1.24, 2.94)`).
        render::DrawList prop;
        prop.state (solid);
        prop.lit (true);
        prop.fogged (true);
        prop.material (0.28f, 0.25f, 0.45f);
        emit_cyl_z (prop,
                    m0,
                    m0,
                    m0,
                    0.34f * u::m,
                    0.22f * u::m,
                    0.04f * u::m,
                    10,
                    sunny_yellow,
                    sunny_yellow);
        // Two long carbon-dark blades with bright yellow safety tips!
        emit_box (prop,
                  -0.11f * u::m,
                  -1.08f * u::m,
                  0.06f * u::m,
                  0.11f * u::m,
                  1.08f * u::m,
                  0.13f * u::m,
                  cowling_dark);
        emit_box (prop,
                  -0.115f * u::m,
                  0.86f * u::m,
                  0.055f * u::m,
                  0.115f * u::m,
                  1.10f * u::m,
                  0.135f * u::m,
                  sunny_yellow);
        emit_box (prop,
                  -0.115f * u::m,
                  -1.10f * u::m,
                  0.055f * u::m,
                  0.115f * u::m,
                  -0.86f * u::m,
                  0.135f * u::m,
                  sunny_yellow);
        prop.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .propeller = r.create_mesh (prop),
        };
      }

      // ------------------------------------------------------------------
      // 5. MONSTER TRUCK (Lifted Neon-Purple Stunt Truck)
      // ------------------------------------------------------------------
      struct MonsterTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr wheel;
      };

      MonsterTruckMeshes bake_monster_truck (render::Renderer& r) {
        const DisplayColor body_purple (0.34f, 0.10f, 0.58f);
        const DisplayColor hot_pink (0.94f, 0.16f, 0.56f);
        const DisplayColor flame_orange (0.98f, 0.52f, 0.08f);
        const DisplayColor flame_yellow (0.98f, 0.86f, 0.14f);
        const DisplayColor neon_cyan (0.10f, 0.88f, 0.94f);
        const DisplayColor chrome (0.84f, 0.87f, 0.90f);
        const DisplayColor chassis_dark (0.14f, 0.15f, 0.18f);
        const DisplayColor glass_dark (0.12f, 0.18f, 0.26f);
        const DisplayColor lamp_warm (0.99f, 0.96f, 0.82f);

        render::DrawState solid;
        solid.cull = false;
        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        // Tall lifted tubular suspension frame & neon-cyan shock struts!
        dl.material (0.38f, 0.34f, 0.25f);
        for (const int side : { -1, 1 }) {
          const meters_t x = 0.72f * side * u::m;
          for (const meters_t y : { 0.80f * u::m, 1.22f * u::m }) {
            dl.push ();
            dl.translate (panel_point (x, y, m0));
            dl.scale (0.12f, 0.12f, 4.52f);
            dl.color (chassis_dark);
            dl.cube (1.0f);
            dl.pop ();
          }
          for (int bay = 0; bay < 6; ++bay) {
            dl.push ();
            dl.translate (
              panel_point (x, 1.01f * u::m, (-1.875f + 0.75f * bay) * u::m));
            dl.rotate ((bay % 2 ? 0.51f : -0.51f) * u::rad, axis_x);
            dl.scale (0.085f, 0.085f, 0.86f);
            dl.cube (1.0f);
            dl.pop ();
          }
        }
        // Heavy axle beams & bright cyan monster coilover shocks
        for (const meters_t az : { -1.65f * u::m, 1.65f * u::m }) {
          emit_box (dl,
                    -1.22f * u::m,
                    0.54f * u::m,
                    az - 0.14f * u::m,
                    1.22f * u::m,
                    0.72f * u::m,
                    az + 0.14f * u::m,
                    chassis_dark);
          for (const int side : { -1, 1 }) {
            const meters_t sx = static_cast<float> (side) * 0.82f * u::m;
            emit_cyl_y (dl,
                        sx,
                        az,
                        0.66f * u::m,
                        1.30f * u::m,
                        0.046f * u::m,
                        0.046f * u::m,
                        10,
                        chrome);
            emit_cyl_y (dl,
                        sx,
                        az,
                        0.92f * u::m,
                        1.32f * u::m,
                        0.084f * u::m,
                        0.084f * u::m,
                        12,
                        neon_cyan);
          }
        }

        // Lifted metallic-purple pickup body sitting way up high!
        dl.material (0.28f, 0.22f, 0.62f);
        emit_box (dl,
                  -1.14f * u::m,
                  1.22f * u::m,
                  -2.55f * u::m,
                  1.14f * u::m,
                  1.96f * u::m,
                  2.60f * u::m,
                  body_purple);
        // Pickup cab greenhouse on top
        emit_box (dl,
                  -1.06f * u::m,
                  1.96f * u::m,
                  -0.45f * u::m,
                  1.06f * u::m,
                  2.74f * u::m,
                  1.15f * u::m,
                  body_purple);
        // Hollow truck bed liner behind the cab
        emit_box (dl,
                  -0.96f * u::m,
                  1.82f * u::m,
                  -2.42f * u::m,
                  0.96f * u::m,
                  1.99f * u::m,
                  -0.54f * u::m,
                  chassis_dark);
        // Hot-pink, orange & yellow side racing flame stripes!
        emit_box (dl,
                  -1.17f * u::m,
                  1.40f * u::m,
                  -2.45f * u::m,
                  1.17f * u::m,
                  1.56f * u::m,
                  2.50f * u::m,
                  hot_pink);
        emit_box (dl,
                  -1.18f * u::m,
                  1.56f * u::m,
                  -1.65f * u::m,
                  1.18f * u::m,
                  1.72f * u::m,
                  2.52f * u::m,
                  flame_orange);
        emit_box (dl,
                  -1.19f * u::m,
                  1.66f * u::m,
                  0.25f * u::m,
                  1.19f * u::m,
                  1.78f * u::m,
                  2.54f * u::m,
                  flame_yellow);

        // Exposed chrome V8 supercharger blower sticking out of the hood!
        dl.material (0.85f, 0.16f, 0.45f);
        emit_box (dl,
                  -0.34f * u::m,
                  1.96f * u::m,
                  1.38f * u::m,
                  0.34f * u::m,
                  2.42f * u::m,
                  2.16f * u::m,
                  chrome);
        emit_box (dl,
                  -0.38f * u::m,
                  2.38f * u::m,
                  1.42f * u::m,
                  0.38f * u::m,
                  2.54f * u::m,
                  2.22f * u::m,
                  hot_pink);
        // Front chrome bull-bar bumper + grille + headlights
        emit_box (dl,
                  -1.22f * u::m,
                  1.16f * u::m,
                  2.58f * u::m,
                  1.22f * u::m,
                  1.48f * u::m,
                  2.82f * u::m,
                  chrome);
        emit_box (dl,
                  -0.84f * u::m,
                  1.50f * u::m,
                  2.58f * u::m,
                  0.84f * u::m,
                  1.88f * u::m,
                  2.66f * u::m,
                  chassis_dark);
        emit_box (dl,
                  0.86f * u::m,
                  1.54f * u::m,
                  2.59f * u::m,
                  1.10f * u::m,
                  1.78f * u::m,
                  2.67f * u::m,
                  lamp_warm);
        emit_box (dl,
                  -1.10f * u::m,
                  1.54f * u::m,
                  2.59f * u::m,
                  -0.86f * u::m,
                  1.78f * u::m,
                  2.67f * u::m,
                  lamp_warm);

        // Dark tinted windows
        dl.material (0.10f, 0.12f, 0.72f);
        emit_box (dl,
                  -0.94f * u::m,
                  2.04f * u::m,
                  1.12f * u::m,
                  0.94f * u::m,
                  2.62f * u::m,
                  1.19f * u::m,
                  glass_dark);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 1.07f * u::m;
          emit_box (dl,
                    sx - 0.03f * u::m,
                    2.04f * u::m,
                    -0.30f * u::m,
                    sx + 0.03f * u::m,
                    2.60f * u::m,
                    0.96f * u::m,
                    glass_dark);
        }

        // Tall chrome bed roll bar + 4 roof floodlight pods + twin nitro
        // exhaust stacks!
        dl.material (0.85f, 0.16f, 0.45f);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.94f * u::m;
          emit_cyl_y (dl,
                      sx,
                      -0.65f * u::m,
                      1.96f * u::m,
                      3.04f * u::m,
                      0.07f * u::m,
                      0.07f * u::m,
                      8,
                      chrome);
          // Twin tall chrome exhaust stacks angled up behind the cab
          const meters_t ex = static_cast<float> (side) * 1.08f * u::m;
          emit_cyl_y (dl,
                      ex,
                      -0.52f * u::m,
                      1.35f * u::m,
                      3.28f * u::m,
                      0.095f * u::m,
                      0.11f * u::m,
                      8,
                      chrome);
        }
        emit_box (dl,
                  -0.96f * u::m,
                  2.98f * u::m,
                  -0.72f * u::m,
                  0.96f * u::m,
                  3.10f * u::m,
                  -0.58f * u::m,
                  chrome);
        for (const meters_t lx :
             { -0.66f * u::m, -0.22f * u::m, 0.22f * u::m, 0.66f * u::m }) {
          emit_cyl_z (dl,
                      lx,
                      3.22f * u::m,
                      -0.72f * u::m,
                      -0.50f * u::m,
                      0.13f * u::m,
                      0.13f * u::m,
                      8,
                      chassis_dark,
                      lamp_warm);
        }
        dl.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

      // ------------------------------------------------------------------
      // 6. ICE CREAM TRUCK (Glassbil with Giant Roof Cone!)
      // ------------------------------------------------------------------
      struct IceCreamTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr roof_cone;
        render::MeshPtr wheel;
      };

      IceCreamTruckMeshes bake_ice_cream_truck (render::Renderer& r) {
        const DisplayColor pastel_mint (0.56f, 0.90f, 0.80f);
        const DisplayColor vanilla_cream (0.98f, 0.96f, 0.88f);
        const DisplayColor strawberry_pink (0.96f, 0.44f, 0.64f);
        const DisplayColor hot_pink (0.94f, 0.22f, 0.52f);
        const DisplayColor waffle_gold (0.82f, 0.58f, 0.28f);
        const DisplayColor cherry_red (0.90f, 0.10f, 0.14f);
        const DisplayColor lemon_yellow (0.98f, 0.86f, 0.22f);
        const DisplayColor sky_blue (0.34f, 0.72f, 0.96f);
        const DisplayColor chassis_dark (0.18f, 0.19f, 0.22f);
        const DisplayColor chrome (0.86f, 0.88f, 0.90f);
        const DisplayColor glass_dark (0.14f, 0.24f, 0.30f);
        const DisplayColor lamp_warm (0.99f, 0.95f, 0.80f);

        render::DrawState solid;
        solid.cull = false;
        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        // Undercarriage & chrome bumpers
        dl.material (0.35f, 0.45f, 0.12f);
        emit_box (dl,
                  -1.00f * u::m,
                  0.28f * u::m,
                  -2.65f * u::m,
                  1.00f * u::m,
                  0.62f * u::m,
                  2.55f * u::m,
                  chassis_dark);
        dl.material (0.80f, 0.20f, 0.42f);
        emit_box (dl,
                  -1.12f * u::m,
                  0.32f * u::m,
                  2.52f * u::m,
                  1.12f * u::m,
                  0.56f * u::m,
                  2.74f * u::m,
                  chrome);
        emit_box (dl,
                  -1.12f * u::m,
                  0.32f * u::m,
                  -2.82f * u::m,
                  1.12f * u::m,
                  0.56f * u::m,
                  -2.60f * u::m,
                  chrome);

        // Classic boxy two-tone van body: pastel mint lower half, vanilla cream
        // upper half, and a bright pink decorative ribbon stripe!
        dl.material (0.10f, 0.26f, 0.52f);
        emit_box (dl,
                  -1.08f * u::m,
                  0.56f * u::m,
                  -2.68f * u::m,
                  1.08f * u::m,
                  1.48f * u::m,
                  2.58f * u::m,
                  pastel_mint);
        emit_box (dl,
                  -1.06f * u::m,
                  1.48f * u::m,
                  -2.66f * u::m,
                  1.06f * u::m,
                  2.56f * u::m,
                  2.52f * u::m,
                  vanilla_cream);
        emit_box (dl,
                  -1.10f * u::m,
                  1.38f * u::m,
                  -2.70f * u::m,
                  1.10f * u::m,
                  1.54f * u::m,
                  2.60f * u::m,
                  strawberry_pink);
        // Cute rounded roof crown trim
        emit_box (dl,
                  -1.02f * u::m,
                  2.56f * u::m,
                  -2.58f * u::m,
                  1.02f * u::m,
                  2.68f * u::m,
                  2.44f * u::m,
                  strawberry_pink);

        // Serving counter window + pink-and-white striped awning on both sides!
        dl.material (0.10f, 0.12f, 0.72f);
        emit_box (dl,
                  -0.94f * u::m,
                  1.62f * u::m,
                  2.50f * u::m,
                  0.94f * u::m,
                  2.34f * u::m,
                  2.58f * u::m,
                  glass_dark);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 1.07f * u::m;
          emit_box (dl,
                    sx - 0.03f * u::m,
                    1.62f * u::m,
                    -1.75f * u::m,
                    sx + 0.03f * u::m,
                    2.30f * u::m,
                    0.55f * u::m,
                    glass_dark);
          // Front cab door window
          emit_box (dl,
                    sx - 0.03f * u::m,
                    1.62f * u::m,
                    1.05f * u::m,
                    sx + 0.03f * u::m,
                    2.30f * u::m,
                    2.22f * u::m,
                    glass_dark);
          // Pink & white striped serving awning over the serving counter!
          dl.material (0.05f, 0.55f, 0.15f);
          const meters_t ax0 =
            side > 0 ? 1.06f * u::m : -1.52f * u::m;
          const meters_t ax1 =
            side > 0 ? 1.52f * u::m : -1.06f * u::m;
          dl.push ();
          dl.translate (meters_value (sx), 2.40f, 0);
          dl.rotate (-0.23f * side * u::rad, axis_z);
          const meters_t edge = (side > 0 ? ax1 : ax0) - sx;
          for (int k = 0; k < 6; ++k) {
            const meters_t z = (-1.80f + 0.40f * k) * u::m;
            const auto cloth = k % 2 == 0 ? hot_pink : vanilla_cream;
            emit_box (dl,
                      ax0 - sx,
                      -0.035f * u::m,
                      z,
                      ax1 - sx,
                      m0,
                      z + 0.40f * u::m,
                      cloth);
            emit_box (dl,
                      edge - 0.012f * u::m,
                      -0.14f * u::m,
                      z,
                      edge + 0.012f * u::m,
                      m0,
                      z + 0.40f * u::m,
                      cloth);
          }
          dl.pop ();
          // Sliding sash rails and the meeting stile above the shelf.
          dl.material (0.65f, 0.32f, 0.15f);
          for (const meters_t y : { 1.65f * u::m, 2.26f * u::m })
            emit_box (dl,
                      sx - 0.05f * u::m,
                      y,
                      -1.75f * u::m,
                      sx + 0.05f * u::m,
                      y + 0.035f * u::m,
                      0.55f * u::m,
                      chrome);
          emit_box (dl,
                    sx - 0.05f * u::m,
                    1.66f * u::m,
                    -0.61f * u::m,
                    sx + 0.05f * u::m,
                    2.28f * u::m,
                    -0.56f * u::m,
                    chrome);
          // Serving counter shelf
          emit_box (dl,
                    side > 0 ? 1.06f * u::m : -1.28f * u::m,
                    1.52f * u::m,
                    -1.78f * u::m,
                    side > 0 ? 1.28f * u::m : -1.06f * u::m,
                    1.62f * u::m,
                    0.58f * u::m,
                    lemon_yellow);
          // Colorful ice-cream flavor menu tiles below the serving window
          const std::array<DisplayColor, 4> flavors {
            strawberry_pink,
            lemon_yellow,
            sky_blue,
            vanilla_cream,
          };
          for (int f = 0; f < 4; ++f) {
            const meters_t fz =
              -1.50f * u::m + static_cast<float> (f) * 0.52f * u::m;
            emit_box (dl,
                      sx - 0.04f * u::m,
                      0.82f * u::m,
                      fz,
                      sx + 0.04f * u::m,
                      1.22f * u::m,
                      fz + 0.36f * u::m,
                      flavors[static_cast<std::size_t> (f)]);
          }
          dl.material (0.10f, 0.12f, 0.72f);
        }

        // Cute round headlights, chrome grille, and cherry-red taillights
        dl.material (0.20f, 0.25f, 0.45f);
        emit_box (dl,
                  -0.68f * u::m,
                  0.78f * u::m,
                  2.56f * u::m,
                  0.68f * u::m,
                  1.22f * u::m,
                  2.64f * u::m,
                  chrome);
        for (const int side : { -1, 1 }) {
          const meters_t lx = static_cast<float> (side) * 0.86f * u::m;
          emit_cyl_z (dl,
                      lx,
                      0.98f * u::m,
                      2.54f * u::m,
                      2.66f * u::m,
                      0.14f * u::m,
                      0.14f * u::m,
                      8,
                      chrome,
                      lamp_warm);
          emit_cyl_z (dl,
                      lx,
                      0.88f * u::m,
                      -2.74f * u::m,
                      -2.64f * u::m,
                      0.13f * u::m,
                      0.13f * u::m,
                      8,
                      chrome,
                      cherry_red);
        }
        dl.state (render::DrawState ());

        // GIANT SPINNING SOFT-SERVE ICE CREAM CONE mounted on the roof!
        render::DrawList cone;
        cone.state (solid);
        cone.lit (true);
        cone.fogged (true);
        cone.material (0.06f, 0.42f, 0.32f);
        // Pedestal disc
        emit_cyl_y (cone,
                    m0,
                    m0,
                    m0,
                    0.12f * u::m,
                    0.54f * u::m,
                    0.46f * u::m,
                    12,
                    lemon_yellow);
        // Golden waffle cone tapering upward from pedestal
        emit_cyl_y (cone,
                    m0,
                    m0,
                    0.12f * u::m,
                    0.96f * u::m,
                    0.16f * u::m,
                    0.48f * u::m,
                    12,
                    waffle_gold);
        // Three stacked fluffy ice-cream swirl tiers (strawberry + vanilla +
        // mint) + glossy red cherry on top!
        emit_cyl_y (cone,
                    m0,
                    m0,
                    0.92f * u::m,
                    1.28f * u::m,
                    0.54f * u::m,
                    0.48f * u::m,
                    12,
                    strawberry_pink);
        emit_cyl_y (cone,
                    m0,
                    m0,
                    1.24f * u::m,
                    1.56f * u::m,
                    0.44f * u::m,
                    0.34f * u::m,
                    12,
                    vanilla_cream);
        emit_cyl_y (cone,
                    m0,
                    m0,
                    1.52f * u::m,
                    1.80f * u::m,
                    0.30f * u::m,
                    0.12f * u::m,
                    12,
                    pastel_mint);
        emit_cyl_y (cone,
                    m0,
                    m0,
                    1.76f * u::m,
                    1.98f * u::m,
                    0.13f * u::m,
                    0.11f * u::m,
                    10,
                    cherry_red);
        // Colorful candy sprinkles around the swirl!
        for (int s = 0; s < 8; ++s) {
          const radians_t a = tau * (static_cast<float> (s) / 8.0f);
          const meters_t sx = 0.46f * u::m * libm::cos (a);
          const meters_t sz = 0.46f * u::m * libm::sin (a);
          const DisplayColor sp = s % 3 == 0   ? lemon_yellow
                                  : s % 3 == 1 ? sky_blue
                                               : hot_pink;
          emit_box (cone,
                    sx - 0.045f * u::m,
                    1.05f * u::m + static_cast<float> (s % 2) * 0.24f * u::m,
                    sz - 0.045f * u::m,
                    sx + 0.045f * u::m,
                    1.14f * u::m + static_cast<float> (s % 2) * 0.24f * u::m,
                    sz + 0.045f * u::m,
                    sp);
        }
        cone.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .roof_cone = r.create_mesh (cone),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

      // ------------------------------------------------------------------
      // 7. FLYING SAUCER UFO (with Cute Green Alien & Tractor Beam!)
      // ------------------------------------------------------------------
      struct UfoMeshes {
        render::MeshPtr hull;
        render::MeshPtr rim;
      };

      UfoMeshes bake_ufo (render::Renderer& r) {
        const DisplayColor silver_bright (0.78f, 0.82f, 0.88f);
        const DisplayColor silver_mid (0.52f, 0.56f, 0.64f);
        const DisplayColor hull_dark (0.20f, 0.23f, 0.30f);
        const DisplayColor dome_emerald (0.16f, 0.72f, 0.66f);
        const DisplayColor alien_green (0.28f, 0.92f, 0.22f);
        const DisplayColor alien_eye (0.04f, 0.05f, 0.07f);
        const DisplayColor neon_cyan (0.12f, 0.94f, 0.98f);
        const DisplayColor neon_magenta (0.96f, 0.20f, 0.88f);
        const DisplayColor neon_lime (0.48f, 0.98f, 0.16f);

        render::DrawState solid;
        solid.cull = false;
        render::DrawList hull;
        hull.state (solid);
        hull.lit (true);
        hull.fogged (true);

        // Three subtle landing pads touching y = 0 so it sits cleanly on land
        hull.material (0.45f, 0.40f, 0.25f);
        for (int leg = 0; leg < 3; ++leg) {
          const radians_t a = tau * (static_cast<float> (leg) / 3.0f);
          const meters_t lx = 1.85f * u::m * libm::cos (a);
          const meters_t lz = 1.85f * u::m * libm::sin (a);
          emit_cyl_y (
            hull, lx, lz, m0, 0.14f * u::m, 0.32f * u::m, 0.26f * u::m, 8, hull_dark);
          emit_cyl_y (hull,
                      lx,
                      lz,
                      0.14f * u::m,
                      0.68f * u::m,
                      0.11f * u::m,
                      0.14f * u::m,
                      8,
                      silver_mid);
        }

        // Underside glowing tractor-beam emitter ring!
        hull.material (0.72f, 0.20f, 0.55f);
        emit_cyl_y (hull,
                    m0,
                    m0,
                    0.50f * u::m,
                    0.66f * u::m,
                    0.95f * u::m,
                    1.25f * u::m,
                    16,
                    neon_cyan);
        // Shallow formed shell around a recessed equatorial belt.
        const auto deck = [&] (meters_t y0,
                               meters_t y1,
                               meters_t r0,
                               meters_t r1,
                               DisplayColor finish) {
          emit_cyl_y (hull, m0, m0, y0, y1, r0, r1, 48, finish);
        };
        deck (
          0.62f * u::m, 0.75f * u::m, 1.45f * u::m, 2.34f * u::m, silver_mid);
        deck (
          0.75f * u::m, 0.96f * u::m, 2.34f * u::m, 3.20f * u::m, silver_mid);
        deck (0.96f * u::m,
              1.02f * u::m,
              3.20f * u::m,
              3.34f * u::m,
              silver_bright);
        deck (
          1.02f * u::m, 1.15f * u::m, 3.26f * u::m, 3.26f * u::m, hull_dark);
        deck (1.15f * u::m,
              1.20f * u::m,
              3.34f * u::m,
              3.27f * u::m,
              silver_bright);
        deck (1.20f * u::m,
              1.44f * u::m,
              3.27f * u::m,
              2.62f * u::m,
              silver_bright);
        deck (1.44f * u::m,
              1.62f * u::m,
              2.62f * u::m,
              1.62f * u::m,
              silver_bright);

        // Cute bright-green alien pilot sitting in the cockpit + dome collar!
        hull.material (0.15f, 0.30f, 0.45f);
        emit_cyl_y (hull,
                    m0,
                    m0,
                    1.60f * u::m,
                    1.74f * u::m,
                    1.54f * u::m,
                    1.48f * u::m,
                    16,
                    hull_dark);
        // Alien torso, big green head, two glossy black eyes, and twin antennas
        emit_cyl_y (hull,
                    m0,
                    0.10f * u::m,
                    1.68f * u::m,
                    2.05f * u::m,
                    0.28f * u::m,
                    0.22f * u::m,
                    10,
                    alien_green);
        emit_cyl_y (hull,
                    m0,
                    0.12f * u::m,
                    2.02f * u::m,
                    2.46f * u::m,
                    0.24f * u::m,
                    0.34f * u::m,
                    10,
                    alien_green);
        for (const int side : { -1, 1 }) {
          const meters_t ex = static_cast<float> (side) * 0.14f * u::m;
          emit_box (hull,
                    ex - 0.065f * u::m,
                    2.18f * u::m,
                    0.36f * u::m,
                    ex + 0.065f * u::m,
                    2.34f * u::m,
                    0.46f * u::m,
                    alien_eye);
          emit_cyl_y (hull,
                      ex,
                      0.12f * u::m,
                      2.44f * u::m,
                      2.66f * u::m,
                      0.025f * u::m,
                      0.025f * u::m,
                      6,
                      alien_green);
          emit_cyl_y (hull,
                      ex,
                      0.12f * u::m,
                      2.64f * u::m,
                      2.74f * u::m,
                      0.055f * u::m,
                      0.055f * u::m,
                      6,
                      neon_lime);
        }
        // Sleek swept rear glass visor arch framing the cockpit so the alien is
        // super visible from the front!
        hull.material (0.12f, 0.10f, 0.85f);
        emit_cyl_y (hull,
                    m0,
                    -0.25f * u::m,
                    1.72f * u::m,
                    2.15f * u::m,
                    1.12f * u::m,
                    0.82f * u::m,
                    12,
                    dome_emerald);
        hull.state (render::DrawState ());

        // Rotating equatorial ring of 12 colorful neon saucer lights!
        render::DrawList rim;
        rim.state (solid);
        rim.lit (true);
        rim.fogged (true);
        rim.material (0.20f, 0.25f, 0.55f);
        for (int i = 0; i < 12; ++i) {
          const radians_t a = tau * (static_cast<float> (i) / 12.0f);
          const meters_t rx = 3.30f * u::m * libm::cos (a);
          const meters_t rz = 3.30f * u::m * libm::sin (a);
          const DisplayColor col = i % 3 == 0   ? neon_cyan
                                   : i % 3 == 1 ? neon_magenta
                                                : neon_lime;
          emit_cyl_y (rim,
                      rx,
                      rz,
                      0.98f * u::m,
                      1.22f * u::m,
                      0.18f * u::m,
                      0.18f * u::m,
                      8,
                      col);
        }
        rim.state (render::DrawState ());

        return {
          .hull = r.create_mesh (hull),
          .rim = r.create_mesh (rim),
        };
      }
    }
  }

  void render_garbage_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders&,
                             const GarbageTruckEquip& equip,
                             std::uint64_t base) {
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static GarbageTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_garbage_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    draw_heavy_wheels (scene.r, frame, pose, *meshes.wheel, base);

    const radians_t lift_ang =
      (-1.65f *
       std::sin (equip.compactor_phase.numerical_value_in (one) * 3.14159265f)) *
      u::rad;
    const Mat4 lift_xf = frame * Mat4::translation (Vec3 (0.0f, 1.38f, -3.22f)) *
                         Mat4::rotation (lift_ang, Vec3 (1.0f, 0.0f, 0.0f));
    scene.r.draw_mesh (*meshes.lifter, lift_xf, base + 2);
  }

  void render_garbage_truck_beacons (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const GarbageTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time) {
    using namespace special_vehicle_parts;
    if (!equip.lights_on)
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

    const std::array<displacement_t, 3> pts {
      displacement (Vec3 (0.72f, 2.66f, 2.18f)),
      displacement (Vec3 (-0.72f, 2.66f, 2.18f)),
      displacement (Vec3 (0.0f, 2.64f, -2.55f)),
    };
    for (std::size_t i = 0; i < pts.size (); ++i) {
      const radians_t phase =
        (seconds_value (time) * 9.5f + static_cast<float> (i) * 2.1f) * u::rad;
      const proportion_t flash =
        std::pow (0.5f + 0.5f * libm::sin (phase), 2.5f) * proportion[one];
      const position_t p =
        position (frame.transform_point (displacement_value (pts[i])));
      emit_halo (dl,
                 camera,
                 p,
                 (0.45f + 0.55f * flash.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.56f, 0.08f),
                 (0.28f + 0.65f * flash.numerical_value_in (one)) *
                   proportion[one]);
    }
    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_timber_truck (const FleetScene& scene,
                            const CarPose& pose,
                            const Riders&,
                            const TimberTruckEquip& equip,
                            std::uint64_t base) {
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static TimberTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_timber_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    draw_heavy_wheels (scene.r, frame, pose, *meshes.wheel, base);

    const Mat4 crane_xf =
      frame * Mat4::translation (Vec3 (0.0f, 1.70f, -3.18f)) *
      Mat4::rotation (equip.crane_yaw, Vec3 (0.0f, 1.0f, 0.0f)) *
      Mat4::rotation (equip.boom_pitch, Vec3 (1.0f, 0.0f, 0.0f));
    scene.r.draw_mesh (*meshes.crane_boom, crane_xf, base + 2);

    static constexpr std::array<std::pair<meters_t, meters_t>, 10> slots { {
      { -0.68f * u::m, 1.18f * u::m },
      { -0.22f * u::m, 1.18f * u::m },
      { 0.24f * u::m, 1.18f * u::m },
      { 0.68f * u::m, 1.18f * u::m },
      { -0.46f * u::m, 1.56f * u::m },
      { 0.00f * u::m, 1.56f * u::m },
      { 0.46f * u::m, 1.56f * u::m },
      { -0.24f * u::m, 1.94f * u::m },
      { 0.24f * u::m, 1.94f * u::m },
      { 0.00f * u::m, 2.30f * u::m },
    } };
    static const std::array<DisplayColor, 3> barks {
      DisplayColor (0.48f, 0.28f, 0.16f),
      DisplayColor (0.76f, 0.74f, 0.68f),
      DisplayColor (0.29f, 0.21f, 0.15f),
    };
    const DisplayColor cut_wood (0.91f, 0.80f, 0.58f);
    const std::size_t n = std::min (equip.log_count, slots.size ());
    if (n > 0) {
      scene.dl.push ();
      scene.dl.mult (frame);
      scene.dl.lit (true);
      scene.dl.fogged (true);
      for (std::size_t i = 0; i < n; ++i) {
        const auto [lx, ly] = slots[i];
        const meters_t r =
          (0.20f - 0.01f * static_cast<float> (i % 3)) * u::m;
        emit_cyl_z (scene.dl,
                    lx,
                    ly,
                    -2.95f * u::m,
                    0.76f * u::m,
                    r,
                    r * 0.92f,
                    8,
                    barks[i % barks.size ()],
                    cut_wood);
      }
      scene.dl.pop ();
    }
  }

  void render_timber_truck_beacons (render::Renderer& renderer,
                                    const CarPose& pose,
                                    const TimberTruckEquip& equip,
                                    const position_t& camera,
                                    seconds_t time) {
    using namespace special_vehicle_parts;
    if (!equip.lights_on)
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

    for (int side = 0; side < 2; ++side) {
      const meters_t sx = (side == 0 ? 0.76f : -0.76f) * u::m;
      const radians_t phase =
        (seconds_value (time) * 10.0f + static_cast<float> (side) * 3.14159f) *
        u::rad;
      const proportion_t flash =
        std::pow (0.5f + 0.5f * libm::sin (phase), 2.5f) * proportion[one];
      const position_t p =
        position (frame.transform_point (Vec3 (meters_value (sx), 2.86f, 2.24f)));
      emit_halo (dl,
                 camera,
                 p,
                 (0.45f + 0.55f * flash.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.58f, 0.08f),
                 (0.28f + 0.65f * flash.numerical_value_in (one)) *
                   proportion[one]);
    }
    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_x_wing (const FleetScene& scene,
                      const HelicopterPose& pose,
                      const Riders&,
                      const XWingEquip& equip,
                      std::uint64_t base) {
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static XWingMeshes meshes;
    if (cached_r != &scene.r || !meshes.hull) {
      meshes = bake_x_wing (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.hull, frame, base + 1);

    const proportion_t open = std::clamp (equip.wings_open, p0, p1);
    const radians_t spread = (0.32f * open.numerical_value_in (one)) * u::rad;
    const displacement_t pivot_l = displacement (Vec3 (0.76f, 1.12f, -1.05f));
    const displacement_t pivot_r = displacement (Vec3 (-0.76f, 1.12f, -1.05f));
    const displacement_t dy = along (world_up, 0.14f * u::m);

    scene.r.draw_mesh (
      *meshes.wing_left,
      frame * Mat4::translation (displacement_value (pivot_l + dy)) *
        Mat4::rotation (spread, Vec3 (0.0f, 0.0f, 1.0f)),
      base + 2);
    scene.r.draw_mesh (
      *meshes.wing_left,
      frame * Mat4::translation (displacement_value (pivot_l - dy)) *
        Mat4::rotation (-spread, Vec3 (0.0f, 0.0f, 1.0f)),
      base + 3);
    scene.r.draw_mesh (
      *meshes.wing_right,
      frame * Mat4::translation (displacement_value (pivot_r + dy)) *
        Mat4::rotation (-spread, Vec3 (0.0f, 0.0f, 1.0f)),
      base + 4);
    scene.r.draw_mesh (
      *meshes.wing_right,
      frame * Mat4::translation (displacement_value (pivot_r - dy)) *
        Mat4::rotation (spread, Vec3 (0.0f, 0.0f, 1.0f)),
      base + 5);
  }

  void render_x_wing_glows (render::Renderer& renderer,
                            const HelicopterPose& pose,
                            const XWingEquip& equip,
                            const position_t& camera,
                            seconds_t time) {
    using namespace special_vehicle_parts;
    const proportion_t power =
      std::clamp (equip.wings_open, 0.15f * proportion[one], p1);
    if (power < 0.05f * proportion[one] && equip.bolts.empty ())
      return;

    const Mat4 frame = body_frame_for (pose);
    const proportion_t open = std::clamp (equip.wings_open, p0, p1);
    const radians_t spread = (0.32f * open.numerical_value_in (one)) * u::rad;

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
      struct Nacelle {
        displacement_t pivot;
        radians_t angle;
        meters_t ex;
      };
      const std::array<Nacelle, 4> nacelles = { {
        { displacement (Vec3 (0.76f, 1.26f, -1.05f)), spread, 0.52f * u::m },
        { displacement (Vec3 (0.76f, 0.98f, -1.05f)), -spread, 0.52f * u::m },
        { displacement (Vec3 (-0.76f, 1.26f, -1.05f)), -spread, -0.52f * u::m },
        { displacement (Vec3 (-0.76f, 0.98f, -1.05f)), spread, -0.52f * u::m },
      } };
      for (const Nacelle& n : nacelles) {
        const Mat4 wf = frame *
                        Mat4::translation (displacement_value (n.pivot)) *
                        Mat4::rotation (n.angle, Vec3 (0.0f, 0.0f, 1.0f));
        const position_t nozzle = position (
          wf.transform_point (Vec3 (meters_value (n.ex), 0.06f, -2.26f)));
        const position_t tail = position (wf.transform_point (
          Vec3 (meters_value (n.ex),
                0.06f,
                -2.75f - 0.6f * power.numerical_value_in (one))));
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

    // Vivid glowing red laser bolts fired from the wingtip cannons!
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
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static PlaneMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_plane (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);

    // Spinning front nose propeller!
    const Mat4 prop_xf =
      frame * Mat4::translation (Vec3 (0.0f, 1.24f, 2.94f)) *
      Mat4::rotation (equip.prop_angle, Vec3 (0.0f, 0.0f, 1.0f));
    scene.r.draw_mesh (*meshes.propeller, prop_xf, base + 2);
  }

  void render_plane_glows (render::Renderer& renderer,
                           const HelicopterPose& pose,
                           const PlaneEquip& equip,
                           const position_t& camera,
                           seconds_t time) {
    using namespace special_vehicle_parts;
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
                 position (frame.transform_point (Vec3 (4.98f, 1.95f, 0.78f))),
                 (0.45f + 0.35f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.16f, 0.12f),
                 (0.42f + 0.48f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (-4.98f, 1.95f, 0.78f))),
                 (0.45f + 0.35f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (0.18f, 1.0f, 0.42f),
                 (0.42f + 0.48f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 0.88f, 2.74f))),
                 0.72f * u::m,
                 DisplayColor (1.0f, 0.94f, 0.76f),
                 0.62f * proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 2.72f, -3.78f))),
                 (0.38f + 0.36f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.24f, 0.14f),
                 (0.30f + 0.55f * strobe.numerical_value_in (one)) *
                   proportion[one]);
    }

    // Soft spinning propeller disc sheen when the engine is revved up.
    if (equip.prop_blur >= 0.05f * proportion[one]) {
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 1.24f, 3.04f))),
                 1.12f * u::m,
                 DisplayColor (0.88f, 0.88f, 0.85f),
                 (0.18f * equip.prop_blur.numerical_value_in (one)) *
                   proportion[one]);
    }

    // Billowing bright white skywriting smoke puffs trailing behind the plane!
    for (const PlaneSmokePuff& p : equip.smoke) {
      const proportion_t life = std::clamp (
        proportion_t (p.age / p.lifetime), p0, p1);
      const meters_t rad =
        (0.55f + 1.65f * life.numerical_value_in (one)) * u::m;
      const proportion_t alpha =
        (0.52f * (1.0f - life.numerical_value_in (one))) * proportion[one];
      emit_halo (dl, camera, p.position, rad, DisplayColor (0.96f, 0.97f, 1.0f), alpha);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_monster_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders&,
                             const MonsterTruckEquip&,
                             std::uint64_t base) {
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static MonsterTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_monster_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);

    // Massive oversized 1.42x monster truck wheels pushed out to a wide stance!
    static const std::array<displacement_t, 4> pivots {
      displacement (Vec3 (1.28f, 0.72f, 1.65f)),
      displacement (Vec3 (-1.28f, 0.72f, 1.65f)),
      displacement (Vec3 (1.28f, 0.72f, -1.65f)),
      displacement (Vec3 (-1.28f, 0.72f, -1.65f)),
    };
    const radians_t flip = 3.14159265f * u::rad;
    for (int i = 0; i < 4; ++i) {
      const bool left = (i % 2) == 0;
      const displacement_t p =
        pivots[static_cast<std::size_t> (i)] -
        along (world_up, pose.wheel_drop[static_cast<std::size_t> (i)]);
      const radians_t steer = i < 2 ? -pose.steer : 0.0f * u::rad;
      const radians_t spin = left ? -pose.wheel_spin : pose.wheel_spin;
      const Mat4 mirror =
        left ? Mat4::rotation (flip, Vec3 (0.0f, 1.0f, 0.0f))
             : Mat4::identity ();
      const Mat4 xf = frame * Mat4::translation (displacement_value (p)) *
                      Mat4::rotation (steer, Vec3 (0.0f, 1.0f, 0.0f)) *
                      mirror *
                      Mat4::rotation (spin, Vec3 (1.0f, 0.0f, 0.0f)) *
                      Mat4::scaling (Vec3 (1.55f, 1.42f, 1.42f));
      scene.r.draw_mesh (
        *meshes.wheel, xf, base + 10 + static_cast<std::uint64_t> (i));
    }
  }

  void render_monster_truck_glows (render::Renderer& renderer,
                                   const CarPose& pose,
                                   const MonsterTruckEquip& equip,
                                   const position_t& camera,
                                   seconds_t time) {
    using namespace special_vehicle_parts;
    if (!equip.lights_on && !equip.nitro)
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
      for (const meters_t lx :
           { -0.66f * u::m, -0.22f * u::m, 0.22f * u::m, 0.66f * u::m }) {
        emit_halo (dl,
                   camera,
                   position (frame.transform_point (
                     Vec3 (meters_value (lx), 3.22f, -0.46f))),
                   0.55f * u::m,
                   DisplayColor (1.0f, 0.94f, 0.72f),
                   0.55f * proportion[one]);
      }
      // Neon-cyan underbody show glow!
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 0.72f, 0.0f))),
                 1.65f * u::m,
                 DisplayColor (0.12f, 0.92f, 1.0f),
                 0.35f * proportion[one]);
    }

    // Roaring twin exhaust NITRO FLAME PLUMES when boosting!
    if (equip.nitro) {
      const scale_factor_t flicker =
        (0.84f + 0.16f * std::sin (seconds_value (time) * 34.0f)) *
        scale_factor[one];
      for (const int side : { -1, 1 }) {
        const meters_t ex = static_cast<float> (side) * 1.08f * u::m;
        for (int k = 0; k < 3; ++k) {
          const meters_t fy =
            3.38f * u::m + static_cast<float> (k) * 0.42f * u::m;
          const DisplayColor fc = k == 0   ? DisplayColor (0.35f, 0.72f, 1.0f)
                                  : k == 1 ? DisplayColor (1.0f, 0.56f, 0.10f)
                                           : DisplayColor (1.0f, 0.88f, 0.24f);
          emit_halo (dl,
                     camera,
                     position (frame.transform_point (
                       Vec3 (meters_value (ex), meters_value (fy), -0.52f))),
                     (0.56f - 0.10f * static_cast<float> (k)) *
                       flicker.numerical_value_in (one) * u::m,
                     fc,
                     0.85f * proportion[one]);
        }
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_ice_cream_truck (const FleetScene& scene,
                               const CarPose& pose,
                               const Riders&,
                               const IceCreamTruckEquip& equip,
                               std::uint64_t base) {
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static IceCreamTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_ice_cream_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    draw_heavy_wheels (scene.r, frame, pose, *meshes.wheel, base);

    // Gently spinning giant roof ice-cream cone!
    const Mat4 cone_xf =
      frame * Mat4::translation (Vec3 (0.0f, 2.66f, -0.35f)) *
      Mat4::rotation (equip.cone_spin, Vec3 (0.0f, 1.0f, 0.0f));
    scene.r.draw_mesh (*meshes.roof_cone, cone_xf, base + 2);
  }

  void render_ice_cream_truck_glows (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const IceCreamTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time) {
    using namespace special_vehicle_parts;
    if (!equip.lights_on && equip.sparks.empty ())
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

    static const std::array<DisplayColor, 5> pastel {
      DisplayColor (1.0f, 0.42f, 0.72f),
      DisplayColor (0.35f, 0.96f, 0.80f),
      DisplayColor (1.0f, 0.90f, 0.25f),
      DisplayColor (0.45f, 0.78f, 1.0f),
      DisplayColor (1.0f, 0.56f, 0.24f),
    };

    if (equip.lights_on) {
      for (int i = 0; i < 6; ++i) {
        const meters_t lz =
          -2.15f * u::m + static_cast<float> (i) * 0.86f * u::m;
        const proportion_t twinkle =
          (0.60f + 0.40f * std::sin (seconds_value (time) * 6.5f +
                                     static_cast<float> (i) * 1.4f)) *
          proportion[one];
        for (const int side : { -1, 1 }) {
          emit_halo (dl,
                     camera,
                     position (frame.transform_point (Vec3 (
                       static_cast<float> (side) * 1.06f, 2.62f, meters_value (lz)))),
                     0.34f * u::m,
                     pastel[static_cast<std::size_t> (i) % pastel.size ()],
                     (0.55f * twinkle.numerical_value_in (one)) *
                       proportion[one]);
        }
      }
    }

    // Sparkling rainbow party confetti popping from the roof ice cream cone!
    for (const ConfettiSpark& sp : equip.sparks) {
      const proportion_t life = std::clamp (
        proportion_t (sp.age / sp.lifetime), p0, p1);
      emit_halo (dl,
                 camera,
                 sp.position,
                 (0.32f + 0.22f * life.numerical_value_in (one)) * u::m,
                 pastel[sp.color_index % pastel.size ()],
                 (0.92f * (1.0f - life.numerical_value_in (one))) *
                   proportion[one]);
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
    using namespace special_vehicle_parts;
    static const render::Renderer* cached_r = nullptr;
    static UfoMeshes meshes;
    if (cached_r != &scene.r || !meshes.hull) {
      meshes = bake_ufo (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.hull, frame, base + 1);
    const Mat4 rim_xf =
      frame * Mat4::rotation (equip.rim_angle, Vec3 (0.0f, 1.0f, 0.0f));
    scene.r.draw_mesh (*meshes.rim, rim_xf, base + 2);
  }

  void render_ufo_glows (render::Renderer& renderer,
                         const HelicopterPose& pose,
                         const UfoEquip& equip,
                         const position_t& camera,
                         seconds_t time) {
    using namespace special_vehicle_parts;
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
        const meters_t rx = 3.38f * u::m * libm::cos (a);
        const meters_t rz = 3.38f * u::m * libm::sin (a);
        const proportion_t pulse =
          (0.65f + 0.35f * std::sin (seconds_value (time) * 9.0f +
                                     static_cast<float> (i) * 1.1f)) *
          proportion[one];
        emit_halo (dl,
                   camera,
                   position (frame.transform_point (
                     Vec3 (meters_value (rx), 1.10f, meters_value (rz)))),
                   0.48f * u::m,
                   neon[static_cast<std::size_t> (i) % neon.size ()],
                   (0.68f * pulse.numerical_value_in (one)) * proportion[one]);
      }
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 2.05f, 0.0f))),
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
        const position_t pt = position (
          position_value (pose.position) -
          Vec3 (0.0f, meters_value (drop), 0.0f));
        const meters_t rad =
          (1.15f + 2.45f * frac.numerical_value_in (one)) * u::m;
        const proportion_t alpha =
          (0.46f * bp.numerical_value_in (one) *
           (1.0f - 0.55f * frac.numerical_value_in (one))) *
          proportion[one];
        emit_halo (dl, camera, pt, rad, DisplayColor (0.18f, 1.0f, 0.78f), alpha);
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }
}
