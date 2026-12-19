#pragma once

#include <moppe/map/surface.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/terrain/sea_waves.hh>
#include <moppe/terrain/water_view.hh>

#include <algorithm>

namespace moppe::game {
  // The bed and the sheet at one horizontal place. The walker, camera
  // and hulls all use this column, including the dry-bank fallback.
  class WaterColumn {
  public:
    WaterColumn (const map::SurfaceGeometry& ground,
                 terrain::WaterView water,
                 position_t at)
        : m_water (water), m_at (at_height (plan (at), 0.f * u::m)) {
      if (water) {
        m_bed = spatial::sample<terrain::surface_elevation> (ground, m_at);
        m_sheet = water.sample<terrain::surface_elevation> (m_at);
      }
    }

    meters_t still (meters_t sea) const {
      return m_water && m_sheet > m_bed ? std::max (level (), sea) : sea;
    }

    terrain::SeaWaves waves (play_time_t at) const {
      if (!m_water)
        return {};
      const auto depth = (m_sheet - m_bed).numerical_value_in (u::m) * u::m;
      const auto amplitude = m_water.sample<terrain::wave_amplitude> (m_at);
      return terrain::sea_waves_at (plan (m_at),
                                    at - play_began,
                                    terrain::sea_wave_scale (amplitude, depth));
    }

    velocity_t current (meters_t sea, const terrain::SeaWaves& waves) const {
      if (!m_water || m_sheet <= m_bed || level () <= sea + .05f * u::m)
        return waves.velocity;
      // The river supplies the horizontal drift. Only waves lift the hull.
      const auto flow =
        m_water.sample<terrain::water_velocity> (m_at).numerical_value_in (
          u::m / u::s);
      return waves.velocity + velocity (Vec3 (flow[0], 0.f, flow[2]));
    }

  private:
    meters_t level () const {
      return terrain::surface_elevation_value (m_sheet) * u::m;
    }

    terrain::WaterView m_water;
    position_t m_at;
    terrain::SurfaceElevation m_bed {}, m_sheet {};
  };
}
