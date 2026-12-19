#ifndef MOPPE_GAME_MESH_PRIMITIVES_HH
#define MOPPE_GAME_MESH_PRIMITIVES_HH

// Shared typed procedural DrawList geometry and additive billboard-halo
// primitives used by the special vehicle renderers and the trailhead base.

#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/sprite_geometry.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/model_mesh.hh>

#include <array>
#include <cstddef>

namespace moppe::game::mesh_primitives {
  inline Mat4 body_frame_for (const CarPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
           Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                          pose.scale.numerical_value_in (one));
  }

  inline Mat4 body_frame_for (const HelicopterPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up);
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
