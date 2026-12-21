#pragma once

#include <moppe/map/surface.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/terrain/sea_waves.hh>
#include <moppe/terrain/water_view.hh>

#include <algorithm>
#include <optional>

namespace moppe::game {
  // The bed and the sheet at one horizontal place. The walker, camera
  // and hulls all use this column, including the dry-bank fallback.
  class WaterColumn {
  public:
    WaterColumn (const map::SurfaceGeometry& ground,
                 terrain::WaterView water,
                 position_t at);

    // Batch users supply the bed from one pinned terrain snapshot. Signed
    // bank samples describe a water plane even on the dry side. Compare
    // that plane to the local bed wherever a wet corner contributes.
    WaterColumn (const map::SurfaceGeometry& ground,
                 terrain::WaterView water,
                 position_t at,
                 std::optional<terrain::SurfaceElevation> refined)
        : m_water (water), m_at (at_height (plan (at), 0.f * u::m)) {
      const auto coarse =
        spatial::sample<terrain::surface_elevation> (ground, m_at);
      m_bed = refined.value_or (coarse);
      if (!water)
        return;
      m_sheet = water.sample<terrain::surface_elevation> (m_at);
      if (m_sheet > m_bed && m_sheet <= coarse &&
          !water.wet_support (spatial::get<terrain::surface_elevation> (ground),
                              m_at))
        m_sheet = m_bed;
    }

    // The camera needs the actual surface. A dry inland basin can lie
    // below sea level, so the gameplay fallback must stay out of this test.
    std::optional<terrain::SurfaceElevation>
    visible_level (meters_t sea, play_time_t when) const {
      const auto level = m_water ? m_sheet + waves (when).height
                                 : terrain::surface_elevation_point (sea);
      if (level > m_bed)
        return level;
      return std::nullopt;
    }

    meters_t still (meters_t sea) const {
      return m_water && m_sheet > m_bed ? std::max (level (), sea) : sea;
    }

    terrain::SeaWaves waves (play_time_t at) const {
      if (!m_water || m_sheet <= m_bed)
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
      // A hull following a descending stream moves down with it. Treating
      // that descent as impact speed makes the keel skip. A free waterfall
      // can fall much faster than the surface a hull can follow, so limit
      // the contribution to a 1:1 grade. Waves still provide all lift.
      const auto flow =
        m_water.sample<terrain::water_velocity> (m_at).numerical_value_in (
          u::m / u::s);
      const auto along = length (plan (flow));
      const auto descent = std::clamp (flow[1], -along, 0.f);
      return waves.velocity + velocity (Vec3 (flow[0], descent, flow[2]));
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
