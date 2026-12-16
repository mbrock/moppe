#ifndef MOPPE_RENDER_SURVEY_HH
#define MOPPE_RENDER_SURVEY_HH

#include <moppe/terrain/domain.hh>

#include <cstdint>
#include <span>

namespace moppe::render {
  // A pair of successive snapshots of the same, periodic surface. The
  // spans are borrowed only during begin_survey_frame. Revision changes
  // whenever the pair changes, even when the worker reuses a buffer.
  struct Survey {
    std::span<const terrain::SurfaceElevation> before, after;
    std::uint32_t side = 0;
    std::uint64_t revision = 0;
    terrain::SurfaceElevation sea_level {};
    scale_factor_t before_gain = 1.f * scale_factor[one],
                   after_gain = 1.f * scale_factor[one];
    meters_t contour = 20.f * u::m;
    heading_t bearing {};
    inclination_t tilt {};
    blend_weight_t weight {};
    seconds_t elapsed {};

    // Blend in model space. Multiplying interpolated heights by an
    // interpolated gain would make exaggerated coastal foothills shoot
    // up into spires as a real mountain range arrives.
    struct Relief {
      scale_factor_t gain;
      blend_weight_t weight;

      meters_t level (terrain::SurfaceElevation sea) const {
        return terrain::surface_elevation_value (sea) * u::m *
               gain.numerical_value_in (one);
      }
    };
    Relief relief () const {
      const auto t = weight.numerical_value_in (one);
      const scale_factor_t a = before_gain * (1.f - t);
      const scale_factor_t b = after_gain * t;
      const scale_factor_t gain = a + b;
      return { gain, scalar_value (b / gain) * blend_weight[one] };
    }
  };
}

#endif
