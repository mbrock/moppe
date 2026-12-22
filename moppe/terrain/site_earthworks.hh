// Engineered site earthworks: cut-and-fill grading pads for buildings,
// garages, helipads, runways, and launch complexes. A pad levels its interior
// footprint (or follows a gentle longitudinal runway grade) and smoothly
// blends into natural terrain with physical cut and fill batter slopes.
#ifndef MOPPE_TERRAIN_SITE_EARTHWORKS_HH
#define MOPPE_TERRAIN_SITE_EARTHWORKS_HH

#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/torus.hh>

#include <cstddef>
#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace moppe::terrain {
  // One graded site pad on the periodic world torus.
  struct GradingPad {
    plan_position_t center {};
    plan_direction_t forward = plan_unit_direction (Vec2 (0.0f, 1.0f));
    // Level interior half-extents. When half_z <= 0, circular pad of radius
    // half_x.
    meters_t half_x {};
    meters_t half_z {};
    // Corner rounding radius for rectangular pads (0..min(half_x, half_z)).
    meters_t corner_radius {};
    // Target elevation at `center` and optional longitudinal grade along
    // `forward` (zero for level pads, gentle slope for valley runways).
    SurfaceElevation elevation {};
    grade_t along_grade {};
    // Earthwork batter bounds and physical cut/fill slopes (rise over run).
    meters_t min_batter = 4.0f * u::m;
    meters_t max_batter = 16.0f * u::m;
    slope_t cut_slope = 0.75f * terrain_slope[one];
    slope_t fill_slope = 0.45f * terrain_slope[one];
    // Optional approach ramp extension along +forward (for garage driveways).
    // When > 0, extends the graded terrace smoothly out along +forward.
    meters_t apron_forward {};
    meters_t apron_half_x {};
    // A natural bank can rise to a shelf without cutting the hill
    // behind it or marking the whole shelf as a compacted tread.
    bool raise_bank = false;
    // A landscaped garden keeps its turf: neither a compacted tread
    // across the level interior nor a raw scar on the cut and fill.
    bool landscaped = false;
  };

  struct EarthworkSample {
    SurfaceElevation height {};
    proportion_t weight {};
    ElevationChange delta {};
  };

  class SiteEarthworks {
  public:
    SiteEarthworks () = default;
    explicit SiteEarthworks (plan_extent_t period) : m_period (period) {}

    void clear () {
      m_pads.clear ();
    }
    void set_period (plan_extent_t period) noexcept {
      m_period = period;
    }
    void add (const GradingPad& pad) {
      m_pads.push_back (pad);
    }

    bool empty () const noexcept {
      return m_pads.empty ();
    }
    std::size_t size () const noexcept {
      return m_pads.size ();
    }
    const plan_extent_t& period () const noexcept {
      return m_period;
    }
    std::span<const GradingPad> pads () const noexcept {
      return m_pads;
    }

    // Retain pads that can affect this rectangle, in grading order.
    [[nodiscard]] SiteEarthworks overlapping (plan_position_t center,
                                              meters_t half_x,
                                              meters_t half_z) const;

    // Evaluates all pads at `at` over natural terrain `field`.
    [[nodiscard]] EarthworkSample sample (plan_position_t at,
                                          SurfaceElevation field) const;

    // Convenience returning just the graded elevation.
    [[nodiscard]] SurfaceElevation ground (plan_position_t at,
                                           SurfaceElevation field) const {
      return sample (at, field).height;
    }

    // Grades the coarse terrain surface in-place over each pad's influence
    // footprint and rebuilds normals (and optional soil exposure on batters).
    void apply_to_surface (map::SurfaceGeometry& surface,
                           map::SurfaceReadings* readings,
                           std::span<SurfaceElevation> sheet) const;

    // Grades a refined fine-terrain tile in-place whenever its bounds overlap
    // any pad's influence footprint.
    void apply_to_tile (const TerrainDomain& coarse_domain,
                        int tx,
                        int tz,
                        std::size_t tile_coarse,
                        std::size_t factor,
                        std::span<SurfaceElevation> tile_heights) const;

    // Computes a balanced cut-and-fill elevation over a rectangular or circular
    // footprint (median ground elevation clamped safely above `min_elevation`).
    [[nodiscard]] static SurfaceElevation
    balanced_elevation (const ElevationField& ground,
                        plan_position_t center,
                        plan_direction_t forward,
                        meters_t half_x,
                        meters_t half_z,
                        SurfaceElevation min_elevation);

    // Fits a linear centerline elevation and clamped longitudinal grade along
    // a runway corridor ([-half_z, +half_z] along `forward`), minimizing cut
    // and fill while keeping the grade within `max_grade`.
    [[nodiscard]] static std::pair<SurfaceElevation, grade_t>
    fitted_corridor_plane (const ElevationField& ground,
                           plan_position_t center,
                           plan_direction_t forward,
                           meters_t half_x,
                           meters_t half_z,
                           grade_t max_grade,
                           SurfaceElevation min_elevation);

  private:
    plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
    std::vector<GradingPad> m_pads;
  };
}

#endif
