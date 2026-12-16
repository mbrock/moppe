#ifndef MOPPE_TERRAIN_ROUTE_GRAPH_HH
#define MOPPE_TERRAIN_ROUTE_GRAPH_HH

#include <moppe/terrain/domain.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/roads.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace moppe::terrain {
  inline constexpr std::uint32_t no_route_node =
    std::numeric_limits<std::uint32_t>::max ();
  inline constexpr std::uint32_t no_route_place =
    std::numeric_limits<std::uint32_t>::max ();

  // A hierarchy of reasons to stop, after Leopold Kohr's "The City as
  // Convivial Centre" and Christopher Alexander's structure-preserving
  // unfolding (plan/rfc-016-convivial-route-networks.md).
  enum class PlaceKind : std::uint8_t {
    Harbor,
    Village,
    Crossroads,
    LakeOutlet,
    Trailhead,
    Pass,
    Sanctuary,
    Waterfall,
    Beach,
    Meadow,
    Garden,
    Fountain,
    Campsite,
    Summit,
    ViewBench,
    Waypoint,
    Count,
  };

  inline constexpr std::size_t place_kind_count =
    static_cast<std::size_t> (PlaceKind::Count);

  enum class PlaceScale : std::uint8_t {
    Macro,
    Meso,
    Micro,
  };

  const char* place_kind_name (PlaceKind kind) noexcept;
  PlaceScale default_place_scale (PlaceKind kind) noexcept;

  struct RoutePlace {
    PlaceKind kind = PlaceKind::Village;
    PlaceScale scale = PlaceScale::Meso;
    plan_position_t at {};
    SurfaceElevation height {};
    // Optional orientation: vista ray for ViewBench, waterfall/water view for
    // Waterfall/Beach, shelter facing for Campsite.
    plan_direction_t facing = plan_unit_direction (Vec2 (1.0f, 0.0f));
    bool has_facing = false;
    // Convivial pull in gravity demand and positive-control-point routing.
    scale_factor_t attraction = 1.0f * scale_factor[one];
    // Viewshed regard score (Peatfield / vista openness).
    scale_factor_t regard = 0.0f * scale_factor[one];
    age_t founded {};
    age_t abandoned {};
    // Attached RouteGraph::nodes index, or no_route_node when standalone.
    std::uint32_t node = no_route_node;
    // True when precipitated by the route network during Alexandrian unfolding
    // (e.g. crossroads, trailheads, wayside benches, gardens, fountains).
    bool emergent = false;

    friend bool operator== (const RoutePlace&, const RoutePlace&) = default;
  };

  enum class RouteNodeKind : std::uint8_t {
    Place,
    Junction,
    Pass,
    Trailhead,
    Bridgehead,
  };

  struct RouteNode {
    RouteNodeKind kind = RouteNodeKind::Junction;
    plan_position_t at {};
    SurfaceElevation height {};
    std::uint32_t place = no_route_place;

    friend bool operator== (const RouteNode&, const RouteNode&) = default;
  };

  struct RouteWay {
    std::uint32_t from = no_route_node;
    std::uint32_t to = no_route_node;
    WayTier tier = WayTier::CountryRoad;
    bool loop = false;
    // Carried flow from the adaptive-conductance simulation.
    scale_factor_t flux = 0.0f * scale_factor[one];
    age_t age {};
    age_t abandoned {};
    meters_t length = 0.0f * u::m;
    grade_t mean_grade = 0.0f * grade[one];
    grade_t max_grade = 0.0f * grade[one];
    // Share of segments respecting California State Parks' half-rule
    // (longitudinal grade <= 0.5 * local sideslope where sideslope > 12%).
    proportion_t half_rule_compliance = 1.0f * proportion[one];
    std::uint32_t switchbacks = 0;
    // Unwrapped continuous alignment across the torus period.
    std::vector<plan_position_t> points;
    std::vector<SurfaceElevation> heights;

    friend bool operator== (const RouteWay&, const RouteWay&) = default;
  };

  struct RouteGraphReport {
    std::array<std::size_t, way_tier_count> ways_by_tier {};
    std::array<meters_f64_t, way_tier_count> length_by_tier {};
    std::array<std::size_t, place_kind_count> places_by_kind {};
    std::size_t macro_places = 0;
    std::size_t meso_places = 0;
    std::size_t micro_places = 0;
    std::size_t emergent_places = 0;
    std::size_t connected_places = 0;
    std::size_t total_switchbacks = 0;
    proportion_t trail_half_rule_compliance = 1.0f * proportion[one];
    seconds_f64_t total_seconds = 0.0 * u::s;
    seconds_f64_t lattice_seconds = 0.0 * u::s;
    seconds_f64_t centers_seconds = 0.0 * u::s;
    seconds_f64_t macro_seconds = 0.0 * u::s;
    seconds_f64_t trails_seconds = 0.0 * u::s;
    seconds_f64_t micro_seconds = 0.0 * u::s;
  };

  struct RouteGraph {
    plan_extent_t period {};
    std::vector<RoutePlace> places;
    std::vector<RouteNode> nodes;
    std::vector<RouteWay> ways;
    // The first N ways form the winding highway, in travel order. Each is
    // a separate edge for routing, but together they grade as one Road.
    std::uint32_t circuit_ways = 0;
    // Per-node incident way indices (explicit graph incidence).
    std::vector<std::vector<std::uint32_t>> incident;
    // Intervisible sanctuary pairs (indices into places).
    std::vector<std::pair<std::uint32_t, std::uint32_t>> sightlines;
    RouteGraphReport report;

    void rebuild_incidence ();
  };

  struct RoutePlanOptions {
    // Target number of adaptive-conductance + Alexandrian precipitation rounds.
    std::uint32_t conductance_rounds = 10;
    // Exponent for flux reinforcement (mu > 1 consolidates trunks).
    scaling_exponent_t reinforcement_exponent = 1.18f * scaling_exponent[one];
    // Detour threshold above which a loop edge is kept despite low flux.
    scale_factor_t loop_detour_threshold = 1.75f * scale_factor[one];
    // Positive-control-point pull strength (0 = ignore scenic benches/meadows,
    // 1 = full convivial bending).
    proportion_t convivial_pull = 0.35f * proportion[one];
    // Maximum macro planning lattice side (bounds memory on 80-160 km worlds).
    int max_macro_lattice = 1024;
    // Regional trail window spacing target (metres) for crisp local trails.
    meters_t regional_trail_spacing = 18.0f * u::m;
    // Whether to generate regional trail webs and micro-stops.
    bool generate_regional_trails = true;
    bool generate_micro_stops = true;
  };

  // True on macro worlds (>= 20 km on either axis) or when MOPPE_ROUTE_GRAPH=1
  // requests the full 5-tier Alexandrian route network (MOPPE_ROUTE_GRAPH=0
  // forces the legacy <= 10 km RoadNetwork).
  [[nodiscard]] bool
  wants_convivial_route_graph (const TerrainDomain& domain) noexcept;

  // An explicit switch to the other planner needs a separate finished
  // world cache. Both planners still share the ungraded land.
  [[nodiscard]] bool
  uses_default_route_policy (const TerrainDomain& domain) noexcept;

  // Plans the full convivial multi-tier RouteGraph over the world torus:
  // latent center readings -> macro hubs & passes -> candidate corridor mesh
  // -> adaptive-conductance & Alexandrian center precipitation -> continental
  // & regional mountain trail webs -> oriented view-benches, campsites,
  // gardens, fountains, and waypoints.
  [[nodiscard]] RouteGraph
  plan_route_graph (const TerrainDomain& domain,
                    std::span<const SurfaceElevation> elevations,
                    const FloodField& flood,
                    const DrainageGraph& drainage,
                    const RiverNetwork& rivers,
                    const RoadGround& ground,
                    square_meters_t river_area,
                    CellIndex home_base,
                    SurfaceElevation sea_level,
                    std::uint32_t seed,
                    const RoutePlanOptions& options = {});

  // Projects a planned RouteGraph into a RoadNetwork for earthwork formation,
  // bridges, culverts, bus routes, fingerposts, and legacy consumers, keeping
  // every way's WayTier intact on Road::tier.
  [[nodiscard]] RoadNetwork to_road_network (const RouteGraph& graph);

  // Builds a convivial RouteGraph anchored on an existing legacy RoadNetwork
  // (for <= 10 km worlds), populating waterfalls, meadows, beaches, passes,
  // gardens, fountains, campsites, oriented view-benches, and waypoint cairns
  // alongside the real roads and footpaths.
  [[nodiscard]] RouteGraph
  enrich_convivial_route_graph (const TerrainDomain& domain,
                                std::span<const SurfaceElevation> elevations,
                                const FloodField& flood,
                                const DrainageGraph& drainage,
                                const RiverNetwork& rivers,
                                const RoadGround& ground,
                                const RoadNetwork& roads,
                                square_meters_t river_area,
                                SurfaceElevation sea_level,
                                std::uint32_t seed);
}

#endif
