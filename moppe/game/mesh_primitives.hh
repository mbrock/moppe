#ifndef MOPPE_GAME_MESH_PRIMITIVES_HH
#define MOPPE_GAME_MESH_PRIMITIVES_HH

// Shared typed procedural DrawList geometry and additive billboard-halo
// primitives used by the special vehicle renderers and the trailhead base.

#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <cstddef>

namespace moppe::game::mesh_primitives {
  inline constexpr radians_t tau = 6.2831853f * u::rad;
  inline constexpr meters_t m0 = 0.0f * u::m;
  inline constexpr proportion_t p0 = 0.0f * proportion[one];
  inline constexpr proportion_t p1 = 1.0f * proportion[one];

  inline const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
  inline const direction_t axis_x = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
  inline const direction_t axis_z = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  inline Mat4 body_frame_for (const CarPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
           Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                          pose.scale.numerical_value_in (one));
  }

  inline Mat4 body_frame_for (const HelicopterPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up);
  }

  inline void
  emit_vertex (render::DrawList& dl, meters_t x, meters_t y, meters_t z) {
    dl.vertex (meters_value (x), meters_value (y), meters_value (z));
  }

  inline void emit_normal (render::DrawList& dl, const direction_t& n) {
    dl.normal (direction_value (n));
  }

  inline void emit_box (render::DrawList& dl,
                        meters_t x0,
                        meters_t y0,
                        meters_t z0,
                        meters_t x1,
                        meters_t y1,
                        meters_t z1,
                        DisplayColor color) {
    const direction_t up = world_up;
    const direction_t ax = axis_x;
    const direction_t az = axis_z;
    dl.color (color);
    dl.begin (render::Prim::Quads);
    emit_normal (dl, up);
    emit_vertex (dl, x0, y1, z1);
    emit_vertex (dl, x1, y1, z1);
    emit_vertex (dl, x1, y1, z0);
    emit_vertex (dl, x0, y1, z0);
    emit_normal (dl, -up);
    emit_vertex (dl, x0, y0, z0);
    emit_vertex (dl, x1, y0, z0);
    emit_vertex (dl, x1, y0, z1);
    emit_vertex (dl, x0, y0, z1);
    emit_normal (dl, az);
    emit_vertex (dl, x0, y0, z1);
    emit_vertex (dl, x1, y0, z1);
    emit_vertex (dl, x1, y1, z1);
    emit_vertex (dl, x0, y1, z1);
    emit_normal (dl, -az);
    emit_vertex (dl, x1, y0, z0);
    emit_vertex (dl, x0, y0, z0);
    emit_vertex (dl, x0, y1, z0);
    emit_vertex (dl, x1, y1, z0);
    emit_normal (dl, ax);
    emit_vertex (dl, x1, y0, z1);
    emit_vertex (dl, x1, y0, z0);
    emit_vertex (dl, x1, y1, z0);
    emit_vertex (dl, x1, y1, z1);
    emit_normal (dl, -ax);
    emit_vertex (dl, x0, y0, z0);
    emit_vertex (dl, x0, y0, z1);
    emit_vertex (dl, x0, y1, z1);
    emit_vertex (dl, x0, y1, z0);
    dl.end ();
  }

  inline displacement_t panel_point (meters_t x, meters_t y, meters_t z) {
    return along (axis_x, x) + along (world_up, y) + along (axis_z, z);
  }

  // Loft between two convex cross sections, ordered counterclockwise
  // when viewed from the positive X end. Coordinates are mesh-local.
  template <std::size_t N>
  inline void section_mesh (render::DrawList& dl,
                            const std::array<displacement_t, N>& left,
                            const std::array<displacement_t, N>& right,
                            DisplayColor color) {
    const direction_t ax = axis_x;
    dl.color (color);
    dl.begin (render::Prim::Quads);
    for (std::size_t i = 0; i < N; ++i) {
      const std::size_t j = (i + 1) % N;
      dl.normal (normalized (cross (displacement_value (left[j] - left[i]),
                                    displacement_value (right[i] - left[i]))));
      dl.vertex (left[i]);
      dl.vertex (left[j]);
      dl.vertex (right[j]);
      dl.vertex (right[i]);
    }
    dl.end ();
    dl.begin (render::Prim::Triangles);
    for (std::size_t i = 1; i + 1 < N; ++i) {
      emit_normal (dl, -ax);
      dl.vertex (left[0]);
      dl.vertex (left[i + 1]);
      dl.vertex (left[i]);
      emit_normal (dl, ax);
      dl.vertex (right[0]);
      dl.vertex (right[i]);
      dl.vertex (right[i + 1]);
    }
    dl.end ();
  }

  // Cylinder along the Y axis centered at `(cx, cz)` from `y0` to `y1`.
  inline void emit_cyl_y (render::DrawList& dl,
                          meters_t cx,
                          meters_t cz,
                          meters_t y0,
                          meters_t y1,
                          meters_t r0,
                          meters_t r1,
                          int sides,
                          DisplayColor color) {
    const direction_t up = world_up;
    const grade_t slope = quantity_cast<grade> ((r0 - r1) / (y1 - y0));
    dl.color (color);
    dl.begin (render::Prim::Quads);
    for (int i = 0; i < sides; ++i) {
      const radians_t a0 = tau * (static_cast<float> (i) / sides);
      const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
      const direction_t n0 = unit_direction (normalized (
        Vec3 (libm::cos (a0), slope.numerical_value_in (one), libm::sin (a0))));
      const direction_t n1 = unit_direction (normalized (
        Vec3 (libm::cos (a1), slope.numerical_value_in (one), libm::sin (a1))));
      emit_normal (dl, n0);
      emit_vertex (dl, cx + r0 * libm::cos (a0), y0, cz + r0 * libm::sin (a0));
      emit_vertex (dl, cx + r1 * libm::cos (a0), y1, cz + r1 * libm::sin (a0));
      emit_normal (dl, n1);
      emit_vertex (dl, cx + r1 * libm::cos (a1), y1, cz + r1 * libm::sin (a1));
      emit_vertex (dl, cx + r0 * libm::cos (a1), y0, cz + r0 * libm::sin (a1));
    }
    dl.end ();
    dl.begin (render::Prim::Triangles);
    for (int i = 0; i < sides; ++i) {
      const radians_t a0 = tau * (static_cast<float> (i) / sides);
      const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
      emit_normal (dl, up);
      emit_vertex (dl, cx, y1, cz);
      emit_vertex (dl, cx + r1 * libm::cos (a1), y1, cz + r1 * libm::sin (a1));
      emit_vertex (dl, cx + r1 * libm::cos (a0), y1, cz + r1 * libm::sin (a0));
      emit_normal (dl, -up);
      emit_vertex (dl, cx, y0, cz);
      emit_vertex (dl, cx + r0 * libm::cos (a0), y0, cz + r0 * libm::sin (a0));
      emit_vertex (dl, cx + r0 * libm::cos (a1), y0, cz + r0 * libm::sin (a1));
    }
    dl.end ();
  }

  // Cylinder along the Z axis centered at `(cx, cy)` from `z0` to `z1`.
  inline void emit_cyl_z (render::DrawList& dl,
                          meters_t cx,
                          meters_t cy,
                          meters_t z0,
                          meters_t z1,
                          meters_t r0,
                          meters_t r1,
                          int sides,
                          DisplayColor side_color,
                          DisplayColor cap_color) {
    const direction_t az = axis_z;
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
    emit_normal (dl, az);
    for (int i = 0; i < sides; ++i) {
      const radians_t a0 = tau * (static_cast<float> (i) / sides);
      const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
      emit_vertex (dl, cx, cy, z1);
      emit_vertex (dl, cx + r1 * libm::cos (a0), cy + r1 * libm::sin (a0), z1);
      emit_vertex (dl, cx + r1 * libm::cos (a1), cy + r1 * libm::sin (a1), z1);
    }
    emit_normal (dl, -az);
    for (int i = 0; i < sides; ++i) {
      const radians_t a0 = tau * (static_cast<float> (i) / sides);
      const radians_t a1 = tau * (static_cast<float> (i + 1) / sides);
      emit_vertex (dl, cx, cy, z0);
      emit_vertex (dl, cx + r0 * libm::cos (a1), cy + r0 * libm::sin (a1), z0);
      emit_vertex (dl, cx + r0 * libm::cos (a0), cy + r0 * libm::sin (a0), z0);
    }
    dl.end ();
  }

  inline const render::Texture* glow_disc (render::Renderer& renderer) {
    return soft_disc_texture (renderer);
  }

  inline void emit_disc (render::DrawList& dl,
                         const direction_t& normal,
                         const position_t& center,
                         meters_t radius,
                         DisplayColor color,
                         proportion_t alpha) {
    if (alpha <= 0.004f * proportion[one])
      return;
    const direction_t up_axis = world_up;
    const direction_t right = [&] {
      const Vec3 raw =
        cross (direction_value (up_axis), direction_value (normal));
      return length2 (raw) < 1e-5f ? axis_x : unit_direction (normalized (raw));
    }();
    const direction_t up = unit_direction (
      cross (direction_value (normal), direction_value (right)));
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

  inline void emit_halo (render::DrawList& dl,
                         const position_t& camera,
                         const position_t& center,
                         meters_t radius,
                         DisplayColor color,
                         proportion_t alpha) {
    const displacement_t to_cam = camera - center;
    if (to_cam.magnitude () >= 0.01f * u::m)
      emit_disc (dl, direction_of (to_cam), center, radius, color, alpha);
  }

  // Draws four rolling/steering heavy truck wheels on the fire-truck wheelbase.
  inline void draw_heavy_wheels (render::Renderer& r,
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
    const direction_t up = world_up;
    const radians_t flip = 3.14159265f * u::rad;
    for (int i = 0; i < 4; ++i) {
      const bool left = (i % 2) == 0;
      const displacement_t p =
        pivots[static_cast<std::size_t> (i)] -
        along (up, pose.wheel_drop[static_cast<std::size_t> (i)]);
      const radians_t steer = i < 2 ? -pose.steer : 0.0f * u::rad;
      const radians_t spin = left ? -pose.wheel_spin : pose.wheel_spin;
      const Mat4 mirror = left ? Mat4::rotation (flip, Vec3 (0.0f, 1.0f, 0.0f))
                               : Mat4::identity ();
      const Mat4 xf = frame * Mat4::translation (displacement_value (p)) *
                      Mat4::rotation (steer, Vec3 (0.0f, 1.0f, 0.0f)) * mirror *
                      Mat4::rotation (spin, Vec3 (1.0f, 0.0f, 0.0f));
      r.draw_mesh (wheel_mesh, xf, base + 10 + static_cast<std::uint64_t> (i));
    }
  }
}

#endif
