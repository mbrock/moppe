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

  // The footprint of the view at *any* height. A road may climb a bank
  // or cross a bridge, and a water tile has no single elevation. Project
  // the four side planes onto the map once instead of guessing that height.
  class PlanFrustum {
  public:
    explicit PlanFrustum (const Mat4& relative) {
      // Each plane either constrains x,z directly, or puts a lower or
      // upper bound on y. Pair each lower bound with every upper bound
      // and cancel y. At most four constraints survive (2 x 2).
      std::array<std::array<magnitude_t, 4>, 4> planes;
      for (int i = 0; i < 4; ++i) {
        auto& p = planes[i];
        for (int c = 0; c < 4; ++c)
          p[c] = (1.01f * relative.at (c, 3) +
                  (i % 2 ? -1.f : 1.f) * relative.at (c, i / 2)) *
                 one;
        if (p[1] == magnitude_t {})
          add (p[0], p[2], p[3]);
      }
      for (const auto& a : planes)
        if (a[1] > magnitude_t {})
          for (const auto& b : planes)
            if (b[1] < magnitude_t {})
              add (a[1] * b[0] - b[1] * a[0],
                   a[1] * b[2] - b[1] * a[2],
                   a[1] * b[3] - b[1] * a[3]);
    }

    bool admits (meters_t x, meters_t z, meters_t rx, meters_t rz) const {
      for (int i = 0; i < m_count; ++i) {
        const auto& p = m_sides[i];
        if (p.x * x + p.z * z + p.bias + abs (p.x) * rx + abs (p.z) * rz <
            meters_t {})
          return false;
      }
      return true;
    }

  private:
    void add (magnitude_t x, magnitude_t z, magnitude_t bias) {
      m_sides[m_count++] = { x, z, scalar_value (bias) * u::m };
    }
    struct Side {
      magnitude_t x, z;
      meters_t bias;
    };
    std::array<Side, 4> m_sides;
    int m_count = 0;
  };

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
