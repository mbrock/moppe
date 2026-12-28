#ifndef MOPPE_TERRAIN_ROADS_HH
#define MOPPE_TERRAIN_ROADS_HH

#include <moppe/terrain/domain.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/roadbed.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace moppe::terrain {
  // A first reading of how the world might be made passable: the places it
  // already points at, and the roads and footpaths that would join them.
  // Nothing here edits the ground; it is drawn on the map to be judged
  // (ideas/second-author.md's centers and route network, as an overlay).
  struct RoadPlace {
    enum class Kind {
      // Where the trail and the machines start.
      Trailhead,
      // Where the road reaches the sea most easily.
      Landing,
      // Where a lake's water leaves it: a ford, a mill, a hamlet's site.
      LakeOutlet,
      // A peak sanctuary, after Peatfield (1983): on or just off a summit,
      // where it best sees and is seen by the low country round it.
      Sanctuary,
    };

    Kind kind = Kind::Trailhead;
    plan_position_t at {};
    SurfaceElevation height {};
    // A history rolled for each place from the world's seed, by its kind:
    // the sanctuaries oldest and often gone quiet, the landing and the
    // outlets old, the trailhead young and in use. Abandoned is zero for a
    // place still lived in or kept.
    age_t founded {};
    age_t abandoned {};

    friend bool operator== (const RoadPlace&, const RoadPlace&) = default;
  };

  // A bridge's span along a road: the points (indices into Road::points)
  // its two abutments stand at. Between them the tread is the deck,
  // straight from one abutment's height to the other's, and the ground
  // beneath is left to the river.
  struct RoadBridge {
    std::uint32_t first = 0;
    std::uint32_t last = 0;

    friend bool operator== (const RoadBridge&, const RoadBridge&) = default;
  };

  // A tunnel's bore along a road: the points (indices into Road::points)
  // its two portals stand at. Between them the tread runs smoothly from
  // one portal's height to the other's while the mountain above stays intact.
  struct RoadTunnel {
    std::uint32_t first = 0;
    std::uint32_t last = 0;

    friend bool operator== (const RoadTunnel&, const RoadTunnel&) = default;
  };

  // Where a cart road crosses a stream or a pond on an embankment, the pipe
  // that lets the water through under it: at point `at` of the road, its
  // floor (invert) at `invert` and `diameter` across.
  struct RoadCulvert {
    std::uint32_t at = 0;
    SurfaceElevation invert {};
    meters_t diameter {};

    friend bool operator== (const RoadCulvert&, const RoadCulvert&) = default;
  };

  // Unified five-tier way ladder from arterial highway down to faint ridge or
  // desire paths. Each tier couples mover physics (grade cap, directional
  // persistence, water-crossing rule) with physical formation width.
  enum class WayTier : std::uint8_t {
    Highway,
    CountryRoad,
    ForestTrack,
    Trail,
    FaintPath,
    Count,
  };

  inline constexpr std::size_t way_tier_count =
    static_cast<std::size_t> (WayTier::Count);

  struct TierSpec {
    WayTier tier = WayTier::CountryRoad;
    const char* name = "country";
    meters_t half_width = 3.0f * u::m;
    meters_t shoulder = 0.75f * u::m;
    grade_t designed_grade = 0.05f * grade[one];
    grade_t maximum_grade = 0.10f * grade[one];
    meters_t min_turn_radius = 16.0f * u::m;
    // Hague & Gilks directional persistence (0 = pivot freely, 1 = stiff).
    proportion_t persistence = 0.5f * proportion[one];
    square_meters_t bridge_area = 175000.0f * u::m * u::m;
  };

  const TierSpec& tier_spec (WayTier tier) noexcept;

  struct Road {
    enum class Kind {
      // A cart road: gentle grades, bridges where it must.
      Road,
      // A walker's path, steep where the hill is.
      Footpath,
    };

    Kind kind = Kind::Road;
    // Unwrapped: each point follows the last across the torus's seam, so
    // the line may run beyond the period and is to be read modulo it.
    std::vector<plan_position_t> points;
    // The height of the finished tread's centre at each point; empty until
    // form_roads solves it.
    std::vector<SurfaceElevation> heights;
    // Where it crosses a river on a bridge, in order along it; set by
    // form_roads.
    std::vector<RoadBridge> bridges;
    // Where it bores through a ridge or coastal headland in a rock tunnel;
    // set by form_roads.
    std::vector<RoadTunnel> tunnels;
    // Where it crosses smaller water on an embankment; set by form_roads.
    std::vector<RoadCulvert> culverts;
    // How many of the journeys between every pair of places go this way
    // along the network.
    std::uint32_t traffic = 0;
    // Since the oldest pair of places it joins have both stood: a way is as
    // old as the oldest journey along it.
    age_t age {};
    // Zero while some journey along it joins two places still in use;
    // otherwise since the last such journey ended.
    age_t abandoned {};
    // The road once round the world through the landing, which the bus
    // keeps to (game/bus.hh): closed on itself, its last point its first a
    // period on. It is paved, and its ends join each other, not a turning
    // place.
    bool loop = false;
    // Explicit way tier when planned by RouteGraph; WayTier::Count falls back
    // to legacy Road/Footpath rules.
    WayTier tier = WayTier::Count;

    // Signed rise toward the left at each benched trail station. Empty on
    // cart roads and informal treads laid after the earthworks.
    std::vector<grade_t> outslope;

    friend bool operator== (const Road&, const Road&) = default;
  };

  struct RoadNetwork {
    std::vector<RoadPlace> places;
    std::vector<Road> roads;
    // Pairs of sanctuaries (indices into places) that see each other: a
    // fire on one shows on the other.
    std::vector<std::pair<std::size_t, std::size_t>> sightlines;

    friend bool operator== (const RoadNetwork&, const RoadNetwork&) = default;
  };

  // Two hikes can commission the same stretch from opposite ends. Keep
  // one physical bench for it, including in previously saved surveys.
  [[nodiscard]] RoadNetwork consolidate_trails (RoadNetwork network,
                                                plan_extent_t period);

  // What grows on and soaks the ground, per terrain cell, each 0 to 1; an
  // empty span counts as none. Roads are dearer to clear through forest,
  // keep out of mires (the sphagnum's cover), and shun wet ground;
  // footpaths mind them less.
  struct RoadGround {
    std::span<const quantity<map::forest_cover[one], float>> forest_cover;
    std::span<const quantity<map::sphagnum_abundance[one], float>> mire;
    std::span<const SoilWetness> wetness;
  };

  // How a road is built into the ground. The tread is a crowned
  // carriageway with shoulders; beyond it the ground is cut back or filled
  // out at the batters' slopes until they meet it. Slopes and the crown's
  // fall are rise over run across the road, the grade along it.
  struct RoadFormation {
    // Room for the bus in its lane, and for a car to pass it.
    meters_t half_width = 3.0f * u::m;
    meters_t shoulder = 0.75f * u::m;
    slope_t crown = 0.025f * terrain_slope[one];
    slope_t cut_slope = 1.0f * terrain_slope[one];
    slope_t fill_slope = 0.6f * terrain_slope[one];
    // The roadside ditch along cuts: a trench just outside the shoulder
    // that intercepts hillside runoff before it can reach the tread.
    meters_t ditch_depth = 0.55f * u::m;
    meters_t ditch_width = 1.5f * u::m;
    // The steepest a cart road climbs, and the length over which a change
    // of grade is eased (its vertical curves).
    grade_t maximum_grade = 0.10f * grade[one];
    meters_t vertical_curve = 30.0f * u::m;
    // The most the tread's centre should lie under or over the natural
    // ground; where a hump or a hollow asks for more, the road keeps its
    // grade and cuts or fills deeper.
    meters_t maximum_cut = 4.0f * u::m;
    meters_t maximum_fill = 2.5f * u::m;
    // A road crosses any watercourse draining more than this, and any
    // standing water, on an embankment over a culvert: its tread at least
    // `freeboard` over the water, and over the pipe's crown.
    square_meters_t culvert_area = 20000.0f * u::m * u::m;
    meters_t freeboard = 0.5f * u::m;
    // A road bridges any river draining more than this, where the rivers
    // are drawn (river.hh: five metres wide), its deck `clearance` above
    // the river's spate (rising to `navigable_clearance` over deeper
    // navigable rivers so boats and jet skis pass cleanly underneath) and
    // its abutments on the banks, at most `bridge_reach` either side.
    square_meters_t bridge_area = 175000.0f * u::m * u::m;
    square_meters_t navigable_area = 2000000.0f * u::m * u::m;
    meters_t clearance = 1.2f * u::m;
    meters_t navigable_clearance = 2.8f * u::m;
    meters_t bridge_reach = 55.0f * u::m;
    meters_t longest_bridge = 165.0f * u::m;
    // Bare ground under a crossing. The road itself sets the kerb width.
    meters_t deck_half_width = 2.9f * u::m;
    // How deep the deck and its stringers stand under the tread: the
    // ground under a span is kept at least this far below it.
    meters_t deck_depth = 0.6f * u::m;
    // Half the tread of a path without an explicit tier.
    meters_t footpath_half_width = 0.8f * u::m;
  };

  struct RoadFormationResult {
    std::vector<SurfaceElevation> heights;
    // Ground laid down (positive) or cut away (negative).
    std::vector<ElevationChange> change;
    // How much of each cell the tread covers, 0 to 1.
    std::vector<proportion_t> influence;
    cubic_meters_f64_t cut = 0.0 * u::m * u::m * u::m;
    cubic_meters_f64_t fill = 0.0 * u::m * u::m * u::m;
    // Points where a cart road's grade exceeds maximum_grade, of all its
    // points.
    std::size_t steep_points = 0;
    std::size_t points = 0;
    std::size_t bridges = 0;
    std::size_t tunnels = 0;
  };

  // Solves each road's profile into network.roads[i].heights and builds
  // the roads into the ground. Roads are taken in order, so each branch
  // meets the road it leaves at that road's own height. A cart road whose
  // end lies in water (a lake's outlet is planned on its stream) is cut
  // back to the bank; its tread keeps a freeboard over any standing water
  // beside it; and each end that joins no other road is built out into a
  // level turning place (RoadTurning).
  [[nodiscard]] RoadFormationResult
  form_roads (const TerrainDomain& domain,
              std::span<const SurfaceElevation> elevations,
              RoadNetwork& network,
              const FloodField& flood,
              const DrainageGraph& drainage,
              const RoadFormation& parameters = {});

  // Raises or bridges any unbridged cart-road stretch that still lies below
  // the final painted water sheet (e.g. river backwater behind a sill or
  // bank-side river stage), keeping every deck and approach within the
  // road's grade. Returns the number of bridges added.
  std::size_t bridge_wet_roads (const TerrainDomain& domain,
                                std::span<const SurfaceElevation> ground,
                                std::span<const SurfaceElevation> water,
                                RoadNetwork& network,
                                const RoadFormation& parameters = {});

  // Where a cart road ends without joining another it ends in a turning
  // place, so that it reads as a road's end and a cart can come about: a
  // round pad some ten metres across, the tread carried once round a
  // ring that passes through the road's end and lies back along its last
  // few metres, so that nothing is built past the end. `points` go round
  // from the end and back to it, unwrapped like the road's; `heights`
  // (empty until the road's are solved) lie in the plane the road's last
  // stretch climbs in, which form_roads makes level, so the pad meets
  // the road it ends without a step.
  struct RoadTurning {
    static constexpr meters_t radius = 2.0f * u::m;
    static constexpr std::size_t segments = 24;

    // Into RoadNetwork::roads, and which end: its last point or its first.
    std::size_t road = 0;
    bool back = false;
    std::vector<plan_position_t> points;
    std::vector<SurfaceElevation> heights;
  };

  // The turning places of a network's cart roads, in the roads' order: one
  // at each end that no other cart road comes within a tread's width of
  // (a footpath may go on from it). The period is the world's.
  [[nodiscard]] std::vector<RoadTurning>
  road_turnings (const RoadNetwork& network, plan_extent_t period);

  // A quiet drive can be the width of a club course. Read the kind of
  // passage from the survey independently of its dimensions.
  enum class TreadPrint : std::uint8_t { Bike, Sole, Pair };

  // Old journeys leave a mark even after the last people keeping
  // the way open have gone.
  struct TreadUse {
    proportion_t wear {};
    proportion_t upkeep {};
    TreadPrint print = TreadPrint::Bike;

    friend bool operator== (const TreadUse&, const TreadUse&) = default;
  };

  // What the nearest road makes of a point: how far it lies from the line
  // (signed, positive to the left going along), how far along the road,
  // the height of the line there, and the line's rise per metre along.
  struct RoadSample {
    bool found = false;
    Road::Kind kind = Road::Kind::Road;
    // On a bridge's span: the deck, not the ground.
    bool bridge = false;
    // Inside a rock tunnel's bore: the mountain roof sits overhead.
    bool tunnel = false;
    // A paved lane (paved_roads), whose asphalt lies on the tread.
    bool paved = false;
    WayTier tier = WayTier::CountryRoad;
    meters_t half_width = 3.0f * u::m;
    meters_t shoulder = 0.75f * u::m;
    meters_t across {};
    meters_t along {};
    // Centre of the formation including any local junction adjustment.
    // The survey station and grade still belong to the selected road.
    SurfaceElevation centre {};
    grade_t grade {};
    bool benched = false;
    SurfaceElevation bench_height {};
    // Clearance to a free end (circuits have none). A bench can also
    // run into the verge of a higher-priority carriageway.
    meters_t to_end = 1.0e6f * u::m;
    meters_t bench_clearance = 1.0e6f * u::m;
    // Winning segment in RoadSurface. Keep the identity as well as the
    // tangent so a driver can choose one road through a crossing.
    std::uint32_t segment = 0;
    // The line's direction across the ground.
    plan_direction_t direction = Vec2 (1.0f, 0.0f) * moppe::direction[one];
  };

  // A guardrail along a paved lane where the ground falls away beside it:
  // a galvanized W-beam on steel posts, one run of posts in order along
  // the road. Unwrapped like the road it follows, so read modulo the
  // period.
  struct Guardrail {
    struct Post {
      plan_position_t at {};
      // The beam's middle, and the ground at the post's foot.
      SurfaceElevation rail {};
      SurfaceElevation foot {};
      // Away from the road, level.
      plan_direction_t out {};
    };
    std::vector<Post> posts;
  };

  struct DownhillRun;

  // The built roads exactly, finer than the height field's samples: the
  // authority the renderer's near ground and every body's footing read, so
  // that what is drawn is what is driven on. Over a built road's tread the
  // ground is the crowned carriageway, under a paved lane's asphalt or a
  // gravel road's crown (asphalt, gravel, as the renderer's road ribbon
  // lays them); it blends back into the height field over `blend` past
  // the shoulder. Over a bridge's span it
  // is the deck, out to the kerbs, and beyond them the field below.
  // A trail has its own outsloped bench. Only late paths lack a profile.
  //
  // The tread's height is continuous round a bend: how far along a segment
  // a point lies is measured between the mitres it shares with its
  // neighbours, the lines bisecting the bends at its ends, so that both
  // segments give a point on their mitre the same height; outside the
  // bend the wedge between them is level at their shared point. (Measured
  // square to each segment instead, the inside of every bend on a grade
  // would be a stair of steps a few centimetres high.)
  class RoadSurface {
  public:
    // Segments are found by a grid of buckets, each no more than
    // `bucket` square and listing every segment that passes within
    // `reach` of it.
    static constexpr meters_t bucket = 16.0f * u::m;
    static constexpr meters_t reach = 11.5f * u::m;
    static constexpr meters_t blend = 1.5f * u::m;
    static constexpr meters_t asphalt = 0.065f * u::m;
    static constexpr meters_t pavement_base = 0.080f * u::m;
    static constexpr meters_t gravel = 0.03f * u::m;
    // Blasted granite tunnel cross-section: flat springline walls plus a
    // parabolic vault crown, matching terrain.lisp and Box3D portal holes.
    static constexpr meters_t tunnel_half_width = 4.2f * u::m;
    static constexpr meters_t tunnel_wall_height = 2.7f * u::m;
    static constexpr meters_t tunnel_arch_rise = 2.7f * u::m;
    static constexpr meters_t tunnel_crown_height =
      tunnel_wall_height + tunnel_arch_rise;

    static meters_t
    tunnel_vault_height (meters_t across,
                         meters_t half_width = tunnel_half_width) noexcept {
      const proportion_t u_norm =
        std::clamp (
          abs (across / half_width).numerical_value_in (one), 0.0f, 1.0f) *
        proportion[one];
      return tunnel_wall_height +
             tunnel_arch_rise * (1.0f - u_norm.numerical_value_in (one) *
                                          u_norm.numerical_value_in (one));
    }

    RoadSurface () = default;
    RoadSurface (const RoadNetwork& network,
                 plan_extent_t period,
                 const RoadFormation& formation = {});

    // Lay an ungraded tread once building sites are known. Points are
    // continuous across seams. No new links in the driving network.
    void add_footpath (std::span<const plan_position_t> points);

    void add_driveway (std::span<const plan_position_t> points);

    // Register an auxiliary rock tunnel bore (e.g. a railway tunnel planned
    // after road formation) so terrain/foliage portal cutouts, Box3D portal
    // holes, rain shelter, and tunnel audio share one spatial index.
    void add_tunnel_bore (std::span<const plan_position_t> points,
                          std::span<const SurfaceElevation> heights,
                          meters_t half_width,
                          meters_t extra_vault = 0.0f * u::m);

    // The association's old circuit closes across the map seam. It
    // can serve many starts, or remain the only trail in a quiet year.
    void add_circuit (std::span<const plan_position_t> line);
    void add_downhill (const DownhillRun& run);

    // From here to the racing line six stations ahead, only on the
    // association's one-way runs. Ordinary footpaths have no such line.
    std::optional<plan_displacement_t> downhill_aim (
      plan_position_t here, const RoadSample& lane, std::size_t lead = 5) const;

    bool empty () const noexcept {
      return m_segment_count == 0;
    }

    const RoadFormation& formation () const noexcept {
      return m_formation;
    }

    // The nearest deck can influence a ground triangle even when a
    // different segment owns its corner. Collect both in one bucket
    // walk. Beyond is zero on the span, increasing out from its ends
    // and the sides of its shoulders in units of triangle reach.
    // Compare with one mesh step to tell whether this vertex matters.
    struct DeckClearance {
      meters_t beyond = std::numeric_limits<float>::max () * u::m;
      SurfaceElevation height {};
    };
    // An unsealed road as its builders left it, or as it lies now, with
    // ruts, stones and turf. Wheels ride the worn road. A house beside it
    // is laid out from the formed one.
    enum class Bed { Formed, Worn };

    RoadSample nearest (plan_position_t at,
                        DeckClearance* deck = nullptr,
                        Bed bed = Bed::Worn) const;
    // Read back the same quantized values used for turf and wheel contact.
    [[nodiscard]] TreadUse tread_use (const RoadSample& lane) const noexcept;

    // What the bed is made of here, between two readings of the survey.
    [[nodiscard]] BedGround bed_ground (const RoadSample& lane) const noexcept;
    // Read the land under every unsealed road. Its upkeep stays with
    // the traffic. Roads laid without a survey have ordinary till.
    void read_ground (const std::function<BedGround (plan_position_t)>& survey);
    // Whether a road within reach is wet enough to keep its puddles.
    [[nodiscard]] bool boggy_near (plan_position_t centre,
                                   meters_t reach) const;

    // Original polyline and the indices [first, first+1] on it.
    // Turning circles have no through route.
    struct Link {
      std::size_t road, first;
    };
    std::optional<Link> link (const RoadSample& sample) const;

    // This itinerary crosses on another road's bridge. It has no second
    // structure or parapets of its own.
    bool shared_deck (std::size_t road, std::size_t first) const;

    // The ground's height at a point, given the height field's there.
    SurfaceElevation ground (plan_position_t at,
                             SurfaceElevation field,
                             Bed bed = Bed::Worn) const;
    SurfaceElevation section (const RoadSample& sample,
                              SurfaceElevation field,
                              Bed bed = Bed::Worn) const;

    // Guardrails: the beam's line stands `guardrail_offset` from the
    // road's centre and its middle `guardrail_height` over the tread's
    // edge, on posts every `guardrail_spacing`.
    static constexpr meters_t guardrail_offset = 4.1f * u::m;
    static constexpr meters_t guardrail_height = 0.6f * u::m;
    static constexpr meters_t guardrail_spacing = 2.0f * u::m;

    // Lays the guardrails along the paved lanes of `network` (the one
    // this surface was built from) wherever the ground, as `field` gives
    // the height field (unwrapped points, to be read modulo the period),
    // falls away from the road's edge. Bridges keep their own railings,
    // and junctions are left open.
    void place_guardrails (const RoadNetwork& network,
                           const ElevationField& field);

    std::span<const Guardrail> guardrails () const noexcept {
      return m_guardrails;
    }

    // One span between consecutive posts of a guardrail:
    // `guardrails()[run].posts[post - 1]` to `guardrails()[run].posts[post]`.
    struct GuardrailSpan {
      std::uint32_t run = 0;
      std::uint32_t post = 0;

      friend bool operator== (const GuardrailSpan&,
                              const GuardrailSpan&) = default;
    };

    // Indices of bridge-deck segments (into segment_rows() / rows_per_segment)
    // in buckets overlapping the square `half_extent` around `centre`,
    // deduplicated and in ascending order.
    // The span nearest the caller, including the half-width used by
    // the bridge mesh. The index comes from bridge_segments_near.
    struct Deck {
      position_t a, b;
      meters_t half_width;
    };
    Deck deck (std::uint32_t segment, plan_position_t here) const;

    std::vector<std::uint32_t>
    bridge_segments_near (plan_position_t centre, meters_t half_extent) const;

    bool has_tunnels () const noexcept {
      return m_has_tunnels;
    }

    // Indices of tunnel-bore segments (into segment_rows() / rows_per_segment)
    // in buckets overlapping the square `half_extent` around `centre`.
    std::vector<std::uint32_t>
    tunnel_segments_near (plan_position_t centre, meters_t half_extent) const;

    struct TunnelPiece {
      Deck deck;
      meters_t along {};
      bool start_portal = false;
      bool end_portal = false;
    };
    void append_tunnel (std::vector<TunnelPiece>& pieces,
                        std::uint32_t segment,
                        plan_position_t here) const;

    // 3D query for bodies, walkers, and cameras: returns the local floor and
    // vault ceiling when `at` lies inside a tunnel bore envelope (below the
    // rock crown, never triggered when hiking or skiing on the mountain above).
    struct TunnelInterior {
      SurfaceElevation floor {};
      SurfaceElevation ceiling {};
      meters_t across {};
      meters_t half_width {};
      plan_direction_t direction = Vec2 (1.0f, 0.0f) * moppe::direction[one];
      meters_t portal_clearance {};
    };
    std::optional<TunnelInterior> inside_tunnel (position_t at) const;

    // True where the heightfield at `at` (with surface elevation `field`)
    // passes through a tunnel portal aperture and must be opened in Box3D
    // and terrain shaders while leaving higher mountain overburden intact.
    bool portal_hole (plan_position_t at, SurfaceElevation field) const;

    // Uninterrupted pieces of each parapet, with the same openings
    // for the timber, steering and collision at a bridge junction.
    struct Parapet {
      int side = 0;
      blend_weight_t first {}, last = 1.f * blend_weight[one];
    };
    std::span<const Parapet> parapets (std::uint32_t segment) const;
    std::span<const Parapet> parapets (std::size_t road,
                                       std::size_t first) const;

    // Tessellate a bent deck once by the same rule for its mesh, wheel
    // contact, rail collisions and driver. Keep the original survey
    // indices and junction openings. Reuse the caller's scratch space.
    struct DeckPiece {
      Deck deck;
      direction_t side_a, side_b;
      blend_weight_t first, last;
      std::span<const Parapet> edges;
      std::optional<Parapet> clip (Parapet rail) const;
    };
    void append_deck (std::vector<DeckPiece>& pieces,
                      std::uint32_t segment,
                      plan_position_t here) const;
    void append_deck (std::vector<DeckPiece>& pieces,
                      std::size_t road,
                      std::size_t first,
                      plan_position_t here) const;

    // Guardrail spans in buckets overlapping the square `half_extent` around
    // `centre`, deduplicated and in ascending order.
    std::vector<GuardrailSpan>
    guardrail_spans_near (plan_position_t centre, meters_t half_extent) const;

    // As the renderer takes them, metres, the GPU's layout: three rows a
    // segment, (ax, az, bx, bz), (height at a, at b, distance along at a, 0
    // country road, 1 trail/footpath, 2 a bridge's deck, 3 paved/highway,
    // 4 forest track, or 5 faint path), and (the tangents of half the bends
    // at a and at b, positive turning left, road or deck half-width, segment
    // shoulder); and per bucket, row by row, the offset into the entries
    // and their count. Six words per segment follow the directory.
    // The first gives length in centimetres, zero for continuous
    // circuits and turning_code for a turning place without lanes.
    // The second packs the lighting grades at its ends (low half first,
    // biased by 32768 and scaled by 32767). The third flags an approach
    // to a deck at the start (bit 30) or end (bit 31). On the deck those
    // bits instead carry its surface (0 path, 1 gravel, 2 paved, 3 track).
    // Low bits are zero or an offset to a list of junctions (count, five words
    // each) after the bucket entries. See fit_aprons and road-apron.
    // Paths use this word for two packed outslopes, or zero if ungraded.
    // The fourth holds historical wear and present upkeep in its first
    // and second bytes respectively, each normalized over 0..255.
    // Its third byte gives the TreadPrint left by this passage.
    // On the first chord of a drive, the high byte locates the
    // shoulder along that chord in 1/32 m steps. Zero means no turn.
    // The other four hold the BedGround at the segment's two ends: a
    // byte each for damp, stone, care and lime, then rock and wood.
    static constexpr std::size_t rows_per_segment = 3;
    static constexpr std::size_t words_per_segment = 8;
    static constexpr std::uint32_t turning_code = 0x7fffffffu;

    std::span<const std::array<float, 4>> segment_rows () const noexcept {
      return m_rows;
    }

    std::span<const std::uint32_t> index () const noexcept {
      return m_index;
    }

    int buckets_x () const noexcept {
      return m_buckets_x;
    }

    int buckets_z () const noexcept {
      return m_buckets_z;
    }

    // A bucket's sides: the periods divided evenly.
    meters_t bucket_x () const noexcept {
      return plan_value (m_period).x () / static_cast<float> (m_buckets_x) *
             u::m;
    }

    meters_t bucket_z () const noexcept {
      return plan_value (m_period).z () / static_cast<float> (m_buckets_z) *
             u::m;
    }

  private:
    void add_path (std::span<const plan_position_t> points,
                   meters_t half_width,
                   std::span<const SurfaceElevation> heights,
                   std::span<const grade_t> slopes,
                   TreadUse use);
    auto paver (auto file, auto& ramps);
    RoadFormation m_formation;
    plan_extent_t m_period {};
    int m_buckets_x = 0;
    int m_buckets_z = 0;
    struct RunSegments {
      std::size_t first, end;
    };
    std::vector<RunSegments> m_downhills;
    std::size_t m_segment_count = 0;
    bool m_has_bridges = false;
    bool m_has_tunnels = false;
    std::vector<std::array<float, 4>> m_rows;
    std::vector<std::uint32_t> m_index;
    struct Run {
      std::uint32_t end;
      WayTier tier;
    };
    std::vector<Run> m_road_ends;
    std::vector<bool> m_shared;
    struct Junction {
      std::uint32_t segment;
      std::vector<Parapet> rails;
    };
    std::vector<Junction> m_junctions;
    SurfaceElevation tread_height (const RoadSample& lane, Bed bed) const;
    void fit_aprons (const RoadNetwork&);
    void apply_apron (RoadSample&, plan_position_t, std::uint32_t, Bed) const;
    void cut_parapets ();
    std::size_t bucket_at (plan_position_t wrapped) const;
    // What each square of the search grid holds, in the order it came. An
    // 80 km map has four million squares, nearly all empty, so they share
    // one array. Add everything, then settle, then read.
    class BucketLists {
    public:
      explicit BucketLists (std::size_t count) : m_starts (count + 1) {}

      void add (std::size_t bucket, std::uint32_t value) {
        m_added.emplace_back (static_cast<std::uint32_t> (bucket), value);
      }
      void settle ();

      std::size_t size () const {
        return m_starts.size () - 1;
      }
      std::span<const std::uint32_t> operator[] (std::size_t bucket) const {
        return std::span (m_values).subspan (
          m_starts[bucket], m_starts[bucket + 1] - m_starts[bucket]);
      }

    private:
      std::vector<std::pair<std::uint32_t, std::uint32_t>> m_added;
      std::vector<std::uint32_t> m_starts, m_values;
    };
    void share_crossings (const RoadNetwork& network,
                          const BucketLists& buckets,
                          const std::vector<bool>& paved);
    WayTier way_tier (const RoadSample& lane) const;
    std::vector<Guardrail> m_guardrails;
    std::vector<GuardrailSpan> m_guardrail_spans;
    std::vector<std::uint32_t> m_guardrail_index;
  };

  // Which of the network's ways are paved, one flag a road: the loop, and
  // the cart roads still in use that carry at least half the busiest one's
  // traffic, the lanes the country keeps up. The rest stay gravel.
  [[nodiscard]] std::vector<bool> paved_roads (const RoadNetwork& network);

  // Plans the network over one period of the world: from the trailhead to
  // the landing, a loop round the world through the landing (the cheaper
  // way round of the two) when one can be built, joined by a road from the
  // trailhead; and from that network the rest. `home_base` is the
  // trail's (the trailhead); `river_area` the least catchment drawn as a
  // river, which a road must bridge; `seed` rolls the places' histories.
  [[nodiscard]] RoadNetwork
  plan_roads (const TerrainDomain& domain,
              std::span<const SurfaceElevation> elevations,
              const FloodField& flood,
              const DrainageGraph& drainage,
              const RoadGround& ground,
              square_meters_t river_area,
              CellIndex home_base,
              SurfaceElevation sea_level,
              std::uint32_t seed);
}

#endif
