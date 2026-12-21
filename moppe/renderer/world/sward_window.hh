#pragma once

#include <moppe/gfx/math.hh>

#include <cmath>
#include <cstdint>

namespace moppe::nhal::world {
  constexpr std::uint32_t sward_window_side = 160;
  constexpr meters_t sward_reach = 1200.f * u::m;

  // Four quads across a patch. Scale by whole powers of two to keep
  // the canopy aligned with the terrain subdivision on either side of
  // a wrapped seam. Even the smallest pitch leaves two spare patches
  // for rounding the origin and covering the far edge of the window.
  inline meters_t sward_patch_size (meters_t cell) {
    constexpr meters_t minimum = 15.625f * u::m;
    static_assert ((sward_window_side - 2) * minimum > 2.f * sward_reach);
    if (!(cell > meters_t {}) || !std::isfinite (meters_value (cell)))
      return minimum;
    while (cell < minimum)
      cell *= 2.f;
    while (cell >= 2.f * minimum)
      cell *= .5f;
    return cell;
  }
}
