#ifndef MOPPE_RENDERER_CORE_FRUSTUM_HH
#define MOPPE_RENDERER_CORE_FRUSTUM_HH

#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>

namespace moppe::nhal::core {

  // Multipliers for |clip.xy| <= clip.w + radius * scale.
  // Moving across a sphere changes w as well as x and y. Each side
  // plane is row_w +/- row_axis. Take the larger normal length per axis
  // so the shader can test both sides with abs, even off axis.
  inline std::array<scale_factor_t, 2> frustum_radius_scale (const Mat4& view) {
    const auto row = [&] (int i) {
      return Vec3 (view.at (0, i), view.at (1, i), view.at (2, i));
    };
    const auto w = row (3);
    const auto extent = [&] (int i) -> scale_factor_t {
      const auto axis = row (i);
      return std::max (length (w + axis), length (w - axis)) *
             scale_factor[one];
    };
    return { extent (0), extent (1) };
  }

  // Trees and rocks share this GPU layout. The projected size of an
  // object depends on the lens (z) and scene height in pixels (w),
  // separately from the conservative side-plane scales (xy).
  inline std::array<float, 4> frustum_cull_lanes (const Mat4& view,
                                                  pixels_t height) {
    const auto [x, y] = frustum_radius_scale (view);
    const scale_factor_t lens =
      length (Vec3 (view.at (0, 1), view.at (1, 1), view.at (2, 1))) *
      scale_factor[one];
    return { x.numerical_value_in (one),
             y.numerical_value_in (one),
             lens.numerical_value_in (one),
             pixels_value (height) };
  }

}

#endif
