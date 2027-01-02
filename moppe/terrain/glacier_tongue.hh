#pragma once

#include <moppe/terrain/biome_study.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace moppe::terrain {
  // A surviving outlet on the west face of the published massif. Follow
  // the bed one section at a time. This is a design envelope for remnant
  // ice, not another glacial epoch or a change to the drainage survey.
  class GlacierTongue {
  public:
    GlacierTongue (const map::SurfaceReadings& readings,
                   const map::SurfaceGeometry& ground,
                   const WaterSheets& water) {
      const auto& grid = ground.domain ();
      if (!biome_study (grid) || grid.spacing_x () != grid.spacing_z ())
        return;
      const auto step = grid.spacing_x ();
      const auto cells = [step] (meters_t distance) {
        return int (std::lround ((distance / step).numerical_value_in (one)));
      };
      const int head = cells (49414.f * u::m);
      int centre = cells (38418.f * u::m);
      const int run = cells (1850.f * u::m);
      const int halo = cells (360.f * u::m);
      if (halo < 2)
        return;
      m_stride = grid.width ();
      m_left = head - run - halo;
      m_top = centre - run - halo;
      m_width = run + 2 * halo + 1;
      m_height = 2 * (run + halo) + 1;
      m_field.resize (m_width * m_height);
      const auto& bed = spatial::get<surface_elevation> (ground);
      const auto& sheet = spatial::get<surface_elevation> (water);
      const auto& shore = spatial::get<map::waterline_distance> (readings);
      const auto& path = spatial::get<map::trail_influence> (readings);
      const auto& home = spatial::get<map::home_base_influence> (readings);
      auto floor = bed[centre * m_stride + head];
      if (floor < surface_elevation_point (950.f * u::m))
        return;
      for (int x = head; x > head - run; --x) {
        // A shallow crossfall doesn't deflect the whole ice stream.
        int next = centre;
        for (int side : { -1, 1 })
          if (bed[(centre + side) * m_stride + x] + .077f * step <
              bed[next * m_stride + x])
            next = centre + side;
        centre = next;
        const auto level = bed[centre * m_stride + x];
        floor = std::min (floor, level);
        if (level > floor + 45.f * u::m ||
            floor < surface_elevation_point (465.f * u::m))
          break;
        const meters_t depth = std::clamp (
          .21f * (meters_t (floor.delta_from_zero ()) - 440.f * u::m),
          20.f * u::m,
          125.f * u::m);
        const auto radius = 65.f * u::m + 1.9f * depth;
        // Union of signed disc offsets, clipped against the enclosing
        // walls and the dry side of the finished waterline. Reserve the
        // first part of the outside apron for dark lateral till.
        for (int dz = -halo; dz <= halo; ++dz)
          for (int dx = -halo; dx <= halo; ++dx) {
            const auto i = (centre + dz) * m_stride + x + dx;
            if (sheet[i] > bed[i] || path[i] > .01f * proportion[one] ||
                home[i] > .01f * proportion[one])
              continue;
            const auto inset =
              std::min ({ radius - length (plan_displacement (
                                     float (dx) * step, float (dz) * step)),
                          2.f * (depth - meters_t (bed[i] - floor)),
                          meters_t (shore[i]) - 75.f * u::m });
            auto& cover =
              m_field[(centre + dz - m_top) * m_width + x + dx - m_left];
            cover = std::max (cover, band (-40.f * u::m, 45.f * u::m, inset));
          }
      }
    }

    proportion_t operator[] (std::size_t i) const {
      if (m_field.empty ())
        return {};
      const auto z = i / m_stride - m_top;
      const auto x = i % m_stride - m_left;
      return x < m_width && z < m_height ? m_field[z * m_width + x]
                                         : proportion_t {};
    }

  private:
    std::size_t m_stride {}, m_left {}, m_top {}, m_width {}, m_height {};
    std::vector<proportion_t> m_field;
  };
}
