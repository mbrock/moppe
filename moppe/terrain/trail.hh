#ifndef MOPPE_TERRAIN_TRAIL_HH
#define MOPPE_TERRAIN_TRAIL_HH

#include <moppe/spatial/bundle.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/drainage.hh>

#include <cstddef>
#include <string>
#include <vector>

namespace moppe::terrain {
  // A grade summed or averaged over a whole route, kept in double.
  using grade_f64_t = mp_units::quantity<grade[mp_units::one], double>;

  // The Motorcycle Association's brief for one deliberately made circuit.
  // Site selection and routing express intent; cut and fill then reconcile
  // that intent with the terrain rather than letting drainage draw the route.
  struct TrailFormation {
    SurfaceElevation sea_level =
      surface_elevation_point (50.0f * mp_units::si::metre);
    square_meters_t minimum_catchment_area =
      5000.0f * mp_units::si::metre * mp_units::si::metre;
    square_meters_t maximum_catchment_area =
      100000.0f * mp_units::si::metre * mp_units::si::metre;
    meters_t minimum_height_above_sea = 1.5f * mp_units::si::metre;
    meters_t width = 12.0f * mp_units::si::metre;
    meters_t shoulder_blend = 8.0f * mp_units::si::metre;
    meters_t maximum_cut = 4.0f * mp_units::si::metre;
    meters_t maximum_fill = 3.0f * mp_units::si::metre;
    // Grade is longitudinal rise over distance along the route: following a
    // contour is zero grade even on a steep sidehill. The formation pass
    // separately benches the path cross-section toward its centerline height.
    // Designed grade is the ordinary leisure-path target. Maximum grade is a
    // local exception after the available cut and fill have been accounted
    // for, not the grade that the route search should routinely accept.
    grade_t maximum_grade = 0.08f * grade[mp_units::one];
    grade_t designed_grade = 0.03f * grade[mp_units::one];
    // The compacted tread gently falls toward the naturally lower side so
    // rain crosses the trail instead of being held on a level bench.
    grade_t crossfall = 0.01f * grade[mp_units::one];
    IterationCount grading_iterations = iteration_count (40);
    meters_t home_base_water_distance = 90.0f * mp_units::si::metre;
    meters_t home_base_pad_radius = 18.0f * mp_units::si::metre;
    meters_t desired_circuit_radius = 900.0f * mp_units::si::metre;
    // The first built circuit should visit foothills and viewpoints without
    // becoming an alpine summit route. The quadratic preference begins at the
    // first height and becomes strong at the second; neither is a hard wall.
    // Height is measured from sea so the policy survives datum changes.
    meters_t highland_preference_height_above_sea =
      180.0f * mp_units::si::metre;
    meters_t alpine_avoidance_height_above_sea = 285.0f * mp_units::si::metre;

    void validate () const;
  };

  struct TrailFormationReport {
    CellCount centerline_cells = cell_count (0);
    CellCount shaped_cells = cell_count (0);
    meters_f64_t circuit_length = 0.0 * mp_units::si::metre;
    cubic_meters_f64_t cut_volume =
      0.0 * mp_units::si::metre * mp_units::si::metre * mp_units::si::metre;
    cubic_meters_f64_t fill_volume =
      0.0 * mp_units::si::metre * mp_units::si::metre * mp_units::si::metre;
    grade_f64_t mean_centerline_grade = 0.0 * grade[mp_units::one];
    grade_f64_t maximum_centerline_grade = 0.0 * grade[mp_units::one];
    std::size_t grade_exceptions = 0;
    meters_f64_t maximum_centerline_height_above_sea =
      0.0 * mp_units::si::metre;
    meters_f64_t maximum_centerline_step = 0.0 * mp_units::si::metre;
    meters_f64_t mean_absolute_change = 0.0 * mp_units::si::metre;
    meters_f64_t maximum_absolute_change = 0.0 * mp_units::si::metre;
  };

  struct TrailPlan {
    CellIndex home_base = no_cell;
    CellIndex scenic_focus = no_cell;
    std::vector<CellIndex> control_sites;
    std::vector<CellIndex> circuit;
  };

  // The deliberately built, continuous plan-view route. A* supplies the
  // discrete corridor above; this alignment is the geometric authority for
  // grading, materials, and traversal-facing presentation. Points are stored
  // in an unwrapped chart so a toroidal seam cannot introduce a false corner;
  // the closing segment from the last point to the first is implicit.
  struct TrailAlignment {
    std::vector<plan_position_t> points;
    meters_f64_t length = 0.0 * mp_units::si::metre;

    friend bool operator== (const TrailAlignment&,
                            const TrailAlignment&) = default;
  };

  using TrailUseMap =
    spatial::Bundle<TerrainDomain, TrailInfluence, HomeBaseInfluence>;

  // The club builds these short, one-way diversions after the public
  // ways have settled. The last station repeats the first in one chart.
  struct DownhillRun {
    bool rally = false;
    meters_t half_width = 3.4f * u::m;
    // Keep the grid clear of the merge with the climbing trail.
    static constexpr std::size_t start = 6;
    static constexpr auto pitch = 2.f * u::m;

    plan_direction_t heading () const {
      return direction_of (points[start + 4] - points[start]);
    }

    struct Jump {
      std::size_t lip;
      std::size_t landing;
    };
    std::vector<plan_position_t> points;
    std::vector<SurfaceElevation> heights;
    std::vector<grade_t> outslope;
    std::vector<Jump> jumps;
    std::string name;
    // From the public way along the club circuit to the starting grid.
    std::vector<plan_position_t> approach;
    meters_t length {};
    cubic_meters_t cut {};
    cubic_meters_t fill {};
  };

  // The plan's one circuit, its continuous alignment, and its two physical
  // surface readings. The ordered circuit is connected by construction.
  struct TrailNetwork {
    TerrainDomain domain;
    TrailPlan plan;
    TrailAlignment alignment;
    meters_t formed_width = 0.0f * mp_units::si::metre;
    // Each cell's change relative to the terrain entering TrailFormation.
    // The renderer and physics still consume the typed surface geometry, while
    // this retained construction layer remains inspectable and reversible.
    std::vector<ElevationChange> earthwork_delta;
    TrailUseMap use;
    // Derived from the finished roads and water, never serialized.
    std::vector<DownhillRun> downhills {};
  };

  struct TrailFormationResult {
    spatial::LargeVector<SurfaceElevation> heights;
    TrailNetwork network;
    TrailFormationReport report;
  };

  // Recover the same ground and home-base footprints from a stored circuit.
  // Use the standing water on the land where the route was planned.
  TrailNetwork trace_trail_plan (const TerrainDomain& grid,
                                 const TrailFormation& parameters,
                                 const FloodField& flood,
                                 TrailPlan plan,
                                 TrailAlignment alignment);

  namespace detail {
    TrailNetwork
    analyze_trail_network (const TerrainDomain& domain,
                           std::span<const SurfaceElevation> elevations,
                           const TrailFormation& parameters,
                           const DrainageGraph& drainage,
                           const FloodField& flood);
    TrailNetwork
    analyze_trail_network (const TerrainDomain& domain,
                           std::span<const SurfaceElevation> elevations,
                           const TrailFormation& parameters);
    TrailFormationResult
    form_trails (const TerrainDomain& domain,
                 std::span<const SurfaceElevation> elevations,
                 const TrailFormation& parameters);
  }

  template <TerrainElevations Terrain>
  TrailNetwork analyze_trail_network (const Terrain& terrain,
                                      const TrailFormation& parameters,
                                      const DrainageGraph& drainage,
                                      const FloodField& flood) {
    return detail::analyze_trail_network (
      terrain.domain (), elevations (terrain), parameters, drainage, flood);
  }

  template <TerrainElevations Terrain>
  TrailNetwork analyze_trail_network (const Terrain& terrain,
                                      const TrailFormation& parameters = {}) {
    return detail::analyze_trail_network (
      terrain.domain (), elevations (terrain), parameters);
  }

  template <TerrainElevations Terrain>
  TrailFormationResult form_trails (const Terrain& terrain,
                                    const TrailFormation& parameters = {}) {
    return detail::form_trails (
      terrain.domain (), elevations (terrain), parameters);
  }
}

#endif
