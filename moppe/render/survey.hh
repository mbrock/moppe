#ifndef MOPPE_RENDER_SURVEY_HH
#define MOPPE_RENDER_SURVEY_HH

#include <moppe/terrain/domain.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace moppe::render {
  // The lens shared by the relief mesh and the Slug roads and pins.
  // The flight camera can also look down +Z with +X to the right.
  struct SurveyAxes {
    position_t eye;
    direction_t right, up, forward;
  };

  inline SurveyAxes survey_axes (position_t target,
                                 heading_t bearing,
                                 inclination_t tilt,
                                 meters_t distance,
                                 bool positive_z = false) {
    // This is a view, outside deterministic world generation.
    const auto pitch = std::clamp (tilt,
                                   -1.5f * inclination[si::radian],
                                   1.56f * inclination[si::radian])
                         .numerical_value_in (si::radian);
    const auto yaw = bearing.numerical_value_in (si::radian);
    const auto handedness = positive_z ? -1.0f : 1.0f;
    const auto forward =
      unit_direction (Vec3 (std::cos (pitch) * std::sin (yaw),
                            -std::sin (pitch),
                            -handedness * std::cos (pitch) * std::cos (yaw)));
    const auto x = cross (direction_value (forward), Vec3 (0, handedness, 0));
    const auto right = unit_direction (x * (1.f / std::sqrt (dot (x, x))));
    const auto up = unit_direction (
      cross (direction_value (right), direction_value (forward)) * handedness);
    const auto eye =
      target - quantity_cast<isq::position_vector> (along (forward, distance));
    return { eye, right, up, forward };
  }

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

    // The survey fits each region to the same 5 km wide model. Road
    // positions are in this chart, elevations in the solver's metres.
    static constexpr meters_t width = 5000.f * u::m;
    static constexpr radians_t fov = .7f * u::rad;
    plan_position_t centre = plan_position (width / 2.f, width / 2.f);
    meters_t distance = 2440.f * u::m;
    meters_t aim_above_sea = 86.f * u::m;

    position_t target () const {
      return at_height (centre, relief ().level (sea_level) + aim_above_sea);
    }

    // Sample exactly the two triangles of Genesis, including the
    // clamp at the sea on each vertex and the wrap at the last cell.
    meters_t elevation (plan_position_t at) const {
      const auto plate = relief ();
      const meters_t sea = plate.level (sea_level);
      if (!side)
        return sea;
      const auto coord = [&] (meters_t a) {
        // Wrap in metres first, preserving the same sample weights for
        // a seam crossing drawn in either neighbouring copy.
        const auto wrapped = a - std::floor (scalar_value (a / width)) * width;
        return scalar_value (wrapped / width) * side;
      };
      const auto x = coord (x_of (at)), z = coord (z_of (at));
      const auto i = std::uint32_t (x), j = std::uint32_t (z);
      const auto vertex = [&] (std::uint32_t ix, std::uint32_t iz) {
        const auto k = (iz % side) * side + ix % side;
        const auto t = plate.weight.numerical_value_in (one);
        const auto a = plate.level (before[k]);
        const auto b = plate.level (after[k]);
        return std::max (sea, a + t * (b - a));
      };
      const auto u = x - i, v = z - j;
      const auto b = vertex (i + 1, j), c = vertex (i, j + 1);
      if (u + v <= 1.f)
        return (1.f - u - v) * vertex (i, j) + u * b + v * c;
      return (u + v - 1.f) * vertex (i + 1, j + 1) + (1.f - v) * b +
             (1.f - u) * c;
    }
  };
}

#endif
