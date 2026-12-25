#ifndef MOPPE_GAME_MESH_PRIMITIVES_HH
#define MOPPE_GAME_MESH_PRIMITIVES_HH

// Shared typed procedural DrawList geometry and additive billboard-halo
// primitives used by the special vehicle renderers and the trailhead base.

#include <moppe/game/frame_view.hh>
#include <moppe/game/sprite_geometry.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/model_mesh.hh>

namespace moppe::game::mesh_primitives {
  inline Mat4 body_frame_for (const CarPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
           Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                          pose.scale.numerical_value_in (one));
  }

  inline Mat4 body_frame_for (const HelicopterPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up);
  }
}

#endif
