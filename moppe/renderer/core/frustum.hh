#ifndef MOPPE_RENDERER_CORE_FRUSTUM_HH
#define MOPPE_RENDERER_CORE_FRUSTUM_HH

#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::nhal::core {

  inline auto projection_row (const Mat4& view, int i) {
    return Vec3 (view.at (0, i), view.at (1, i), view.at (2, i));
  }

  // Multipliers for |clip.xy| <= clip.w + radius * scale.
  // Moving across a sphere changes w as well as x and y. Each side
  // plane is row_w +/- row_axis. Take the larger normal length per axis
  // so the shader can test both sides with abs, even off axis.
  inline std::array<scale_factor_t, 2> frustum_radius_scale (const Mat4& view) {
    const auto w = projection_row (view, 3);
    const auto extent = [&] (int i) -> scale_factor_t {
      const auto axis = projection_row (view, i);
      return std::max (length (w + axis), length (w - axis)) *
             scale_factor[one];
    };
    return { extent (0), extent (1) };
  }

  // Projection of a sphere into the depth pyramid. At a centre whose
  // NDC x is n, changing the position by d changes x/w by
  // dot(X - n W, d) / (w + dot(W, d)). Bound the squared numerator
  // scale with |n| <= 1, keeping the n² |W|² term for the shader.
  // The cross term accounts for jitter and off-axis projections.
  inline std::array<float, 4> hzb_cull_lanes (const Mat4& view) {
    const auto w = projection_row (view, 3);
    const auto bound = [&] (int i) -> magnitude_t {
      const auto axis = projection_row (view, i);
      return (dot (axis, axis) + 2.f * std::abs (dot (axis, w))) * one;
    };
    const scale_factor_t z =
      length (projection_row (view, 2)) * scale_factor[one];
    const scale_factor_t depth = length (w) * scale_factor[one];
    return { scalar_value (bound (0)),
             scalar_value (bound (1)),
             z.numerical_value_in (one),
             depth.numerical_value_in (one) };
  }

  // Trees and rocks share this GPU layout. The projected size of an
  // object depends on the lens (z) and scene height in pixels (w),
  // separately from the conservative side-plane scales (xy).
  inline std::array<float, 4> frustum_cull_lanes (const Mat4& view,
                                                  pixels_t height) {
    const auto [x, y] = frustum_radius_scale (view);
    const scale_factor_t lens =
      length (projection_row (view, 1)) * scale_factor[one];
    return { x.numerical_value_in (one),
             y.numerical_value_in (one),
             lens.numerical_value_in (one),
             pixels_value (height) };
  }

}

#endif
