// Terrain tiles intersecting an orthographic sun map.
#ifndef MOPPE_RENDERER_WORLD_TERRAIN_SHADOW_HH
#define MOPPE_RENDERER_WORLD_TERRAIN_SHADOW_HH

#include <moppe/renderer/core/shadow_inset.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace moppe::nhal::world {

  // Use the entire light box for both near projections. A radial cutoff
  // about the focus loses hills that cast long shadows at a low sun. The
  // far level retains its terrain budget: the full depth there exceeds
  // twelve kilometres, even on a small periodic island.
  template <typename Visit>
  void visit_shadow_tiles (const render::ShadowCascade& cascade,
                           bool near,
                           meters_t width,
                           meters_t depth,
                           Visit visit) {
    const auto& clip = cascade.focus_light_view_proj;
    const meters_t reach = cascade.radius + 0.5f * hypot (width, depth);
    // Leave room for the GPU rounding the wrapped vertices in world
    // space before subtracting the focus, even at 160 km.
    constexpr meters_t rim = .05f * u::m;
    const auto range = [&] (int axis, meters_t focus, meters_t step) {
      auto span = core::shadow_span (clip, axis);
      if (!isfinite (span.from) || !isfinite (span.to))
        return std::pair (0, -1);
      span.from -= rim;
      span.to += rim;
      if (!near) {
        span.from = std::max (span.from, -reach);
        span.to = std::min (span.to, reach);
      }
      // Round outwards, including both neighbours of a shared edge.
      // Do the addition in double before crossing a periodic seam.
      const auto at = [&] (meters_t offset) {
        return ((meters_f64_t (focus) + offset) / step)
          .numerical_value_in (one);
      };
      return std::pair (int (std::ceil (at (span.from))) - 1,
                        int (std::floor (at (span.to))));
    };
    const meters_t cx = x_of (cascade.focus), cz = z_of (cascade.focus);
    const auto [x0, x1] = range (0, cx, width);
    const auto [z0, z1] = range (2, cz, depth);
    // The projected inset can be a long diagonal a few metres wide.
    // Combine its two clip coordinates so the height terms cancel.
    // |a * clip.x - b * clip.y| cannot exceed |a| + |b| inside the
    // map. Expand by the tile's half extent along that horizontal axis.
    const auto across = [&] (int i) {
      return clip.at (1, 1) * clip.at (i, 0) - clip.at (1, 0) * clip.at (i, 1);
    };
    const auto sx = across (0), sz = across (2);
    const meters_t offset = across (3) * u::m;
    const meters_t limit =
      (std::abs (clip.at (1, 1)) + std::abs (clip.at (1, 0))) * u::m +
      std::abs (sx) * (width * .5f + rim) + std::abs (sz) * (depth * .5f + rim);
    for (int z = z0; z <= z1; ++z)
      for (int x = x0; x <= x1; ++x) {
        const meters_t dx = (x + .5f) * width - cx;
        const meters_t dz = (z + .5f) * depth - cz;
        if (abs (sx * dx + sz * dz + offset) > limit)
          continue;
        if (!near && dx * dx + dz * dz > reach * reach)
          continue;
        visit (x, z);
      }
  }
}

#endif
