// The window is in points, the display in pixels and the device can
// choose a third size. Keep those three apart across display moves.
#pragma once

#include <moppe/render/display_scale.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace moppe::platform::sdl {
  struct WindowSize {
    int width, height;            // SDL points
    int pixels_wide, pixels_high; // 0 when only density is known
    render::DisplayScale density;
  };

  // One play view high, even on a letterboxed ultrawide display.
  inline constexpr pixels_t reduced_height = 1080.f * u::px;

  inline render::DisplayScale reduced_density (WindowSize window) {
    return reduced_height /
           display_points (float (std::max (1, window.height)));
  }

  struct Drawable {
    std::uint32_t width, height;
    render::DisplayScale density;

    // Some devices pick their own resolution. Preserve *only* that
    // multiplier. A phone's cap must be reapplied to the new display.
    scale_factor_t magnification (std::uint32_t actual) const {
      return (actual ? float (actual) / float (width) : 1.f) *
             scale_factor[one];
    }
  };

  inline Drawable drawable (WindowSize window,
                            render::DisplayScale limit,
                            scale_factor_t device = 1.f * scale_factor[one]) {
    const bool cap = limit > render::DisplayScale {} && limit < window.density;
    const auto scale = cap ? limit : window.density;
    const auto extent = [scale, cap, device] (int points, int pixels) {
      // Prefer exact platform backing sizes. At a cap, round the
      // logical size only once, even on a fractional-density display.
      const pixels_t size = !cap && pixels > 0
                              ? float (pixels) * u::px
                              : display_points (float (points)) * scale;
      return std::uint32_t (std::max<long> (
        1,
        std::lround (pixels_value (size) * device.numerical_value_in (one))));
    };
    return { extent (window.width, window.pixels_wide),
             extent (window.height, window.pixels_high),
             scale * device.numerical_value_in (one) };
  }
}
