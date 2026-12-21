#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>

namespace moppe::render {
  // A resolution step can otherwise move an entire forest through a
  // handoff in one frame. Filter only sample density. A real zoom or
  // camera cut must still change what the lens resolves immediately.
  // Culling and all partners of a handoff read the same frame's values.
  class SceneLod {
  public:
    void update (pixels_t scene,
                 scale_factor_t projection,
                 seconds_t dt,
                 bool reset) {
      if (reset || m_height == pixels_t {})
        m_height = scene;
      else {
        const auto elapsed = std::clamp (dt, .004f * u::s, .05f * u::s);
        m_height +=
          pixels_t ((scene - m_height) * smoothing_alpha (8.f / u::s, elapsed));
      }
      m_lens = 0.5f * projection;
    }

    pixels_t height () const {
      return m_height;
    }
    pixels_t focal () const {
      return m_height * m_lens.numerical_value_in (one);
    }

    // Reconstruction can still resolve a silhouette after fine surface
    // detail has gone. Give it at least 70% of the output sampling rate.
    pixels_t silhouette_height (pixels_t output) const {
      return std::max (m_height, 0.70f * output);
    }
    pixels_t silhouette_focal (pixels_t output) const {
      return silhouette_height (output) * m_lens.numerical_value_in (one);
    }

  private:
    pixels_t m_height {};
    scale_factor_t m_lens {};
  };
}
