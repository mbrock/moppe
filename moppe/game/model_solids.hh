#pragma once

#include <moppe/gfx/mat4.hh>
#include <moppe/mov/trunk_field.hh>

namespace moppe::game {
  // Blender storage in metres, in the same local axes as model_mesh::Mesh.
  struct ModelSolid {
    displacement_t center;
    spatial_extent_t half;
    bool floor = false;
    direction_t x = unit_direction ({ 1, 0, 0 });
    direction_t y = unit_direction ({ 0, 1, 0 });
  };

  inline void place_solids (std::span<const ModelSolid> solids,
                            const Mat4& frame,
                            std::vector<mov::SolidBox>& out) {
    for (const auto& s : solids) {
      const auto x =
        normalized (frame.transform_vector (direction_value (s.x)));
      const auto z =
        normalized (cross (x, frame.transform_vector (direction_value (s.y))));
      out.push_back (
        { position (frame.transform_point (displacement_value (s.center))),
          unit_direction (x),
          unit_direction (cross (z, x)),
          unit_direction (z),
          s.half,
          s.floor });
    }
  }
}
