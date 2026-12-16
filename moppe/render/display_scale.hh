// The density of the final drawable, independent of the scene scale.
#pragma once

#include <moppe/gfx/math.hh>

#include <cmath>
#include <cstdint>

namespace moppe::render {
  using DisplayScale = quantity<u::px / u::pt, float>;

  inline constexpr auto px_per_pt = u::px / u::pt;

  inline DisplayScale valid_density (DisplayScale value) {
    return isfinite (value) && value > DisplayScale {} ? value
                                                       : 1.f * px_per_pt;
  }

  inline points_t align_to_pixel (points_t position, DisplayScale density) {
    const pixels_t at = position * density;
    return std::round (pixels_value (at)) * u::px / density;
  }

  // The host rounds its request to whole pixels. Undo that rounding
  // when recovering layout points on a fractional-density display.
  inline int point_extent (std::uint32_t pixels, DisplayScale scale) {
    const points_t size = float (pixels) * u::px / scale;
    return int (std::lround (points_value (size)));
  }
}
