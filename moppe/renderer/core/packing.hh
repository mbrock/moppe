#ifndef MOPPE_RENDERER_CORE_PACKING_HH
#define MOPPE_RENDERER_CORE_PACKING_HH

#include <moppe/color.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::nhal::core {
  inline std::array<float, 16> matrix (const Mat4& m) {
    std::array<float, 16> out;
    for (int i = 0; i < 16; ++i)
      out[i] = m.element (i);
    return out;
  }

  inline std::array<float, 4> lanes (const Vec3& v, float w = 0) {
    return { v[0], v[1], v[2], w };
  }

  inline std::array<float, 4> linear (DisplayColor c, float w = 0) {
    auto lin = [] (float x) { return std::pow (std::max (x, 0.0f), 2.2f); };
    return { lin (c.red), lin (c.green), lin (c.blue), w };
  }

  // Length of row `r`'s XYZ part in a column-major 4x4 projection matrix.
  inline float row_length (const Mat4& m, int r) {
    return std::sqrt (m.element (r) * m.element (r) +
                      m.element (4 + r) * m.element (4 + r) +
                      m.element (8 + r) * m.element (8 + r));
  }
}

#endif
