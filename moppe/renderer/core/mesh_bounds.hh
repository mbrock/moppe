#ifndef MOPPE_RENDERER_CORE_MESH_BOUNDS_HH
#define MOPPE_RENDERER_CORE_MESH_BOUNDS_HH

#include <moppe/gfx/mat4.hh>
#include <moppe/render/viewport.hh>

#include <cmath>

namespace moppe::nhal::core {
  struct MeshBounds {
    position_t centre {};
    displacement_t half_extent {};

    // Support of the local box against each clip plane. Jitter needs a
    // guard band on the sides. NHAL depth is [0,w] in both projections,
    // with z=0 the far plane for a reversed perspective camera.
    bool visible (const Mat4& m, render::Viewport output = {}) const {
      const auto& c = position_value (centre);
      const auto& e = displacement_value (half_extent);
      constexpr magnitude_t guard = 1.01f * one;
      const auto outside = [&] (int axis, int sign, magnitude_t w) {
        magnitude_t reach = w * m.at (3, 3) + sign * m.at (3, axis) * one;
        for (int i = 0; i < 3; ++i) {
          const magnitude_t n = w * m.at (i, 3) + sign * m.at (i, axis) * one;
          reach += n * c[i] + abs (n) * e[i];
        }
        return reach < magnitude_t {};
      };
      for (int axis : { 0, 1 })
        if (outside (axis, -1, guard) || outside (axis, 1, guard))
          return false;
      if (outside (2, 1, {}) || outside (2, -1, 1.f * one))
        return false;
      if (!output.width || !output.height)
        return true;

      // For two visible points, |x/w - x'/w'| is at most
      // (|dx| + guard*|dw|) / min(w), likewise for y. Use the whole
      // box's spans and the reconstructed image size, so a change of
      // internal resolution never makes a parked machine blink out.
      const auto radius = [&] (int row) {
        return (std::abs (m.at (0, row)) * e[0] +
                std::abs (m.at (1, row)) * e[1] +
                std::abs (m.at (2, row)) * e[2]) *
               one;
      };
      const magnitude_t rw = radius (3);
      magnitude_t nearest = m.at (3, 3) * one - rw;
      for (int i = 0; i < 3; ++i)
        nearest += m.at (i, 3) * c[i] * one;
      // The factor of two from radius to diameter cancels the factor
      // of one half from clip coordinates to pixels. Keep eye crossings.
      const pixels_t width = float (output.width) * u::px;
      const pixels_t height = float (output.height) * u::px;
      return nearest <= magnitude_t {} ||
             width * (radius (0) + guard * rw) >= nearest * (1.f * u::px) ||
             height * (radius (1) + guard * rw) >= nearest * (1.f * u::px);
    }
  };
}

#endif
