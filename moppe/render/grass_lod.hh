#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>

namespace moppe::render {
  // The scene can shed several resolution steps in one frame. Adjust
  // plant density over the next few frames so whole banks of shoots
  // never thin at once. Lens changes still take effect immediately.
  struct GrassLod {
    pixels_t focal (pixels_t height,
                    scale_factor_t projection,
                    seconds_t dt,
                    bool reset) {
      if (reset || m_height == pixels_t {})
        m_height = height;
      else {
        const auto elapsed = std::clamp (dt, .004f * u::s, .05f * u::s);
        m_height += pixels_t ((height - m_height) *
                              smoothing_alpha (8.f / u::s, elapsed));
      }
      return .5f * m_height * projection.numerical_value_in (one);
    }

  private:
    pixels_t m_height {};
  };
}
