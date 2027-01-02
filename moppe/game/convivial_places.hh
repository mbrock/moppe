#ifndef MOPPE_GAME_CONVIVIAL_PLACES_HH
#define MOPPE_GAME_CONVIVIAL_PLACES_HH

// Stage 4 of RFC-016: 3D convivial places worth stopping at along the
// multi-tier route graph (terrain/route_graph.hh):
// - ViewBench: weathered Nordic timber overlook bench facing its peak vista ray
// - Campsite: open-fronted timber lean-to shelter (vindskydd) with a fireside
//   bench, stacked firewood, and a lightable hearth with a cooking grate
// - Fountain: coursed granite basin with bronze spouts and travelling ripples
// - Garden: split-rail enclosed herb & flower beds with stepping stones
// - Trailhead: roofed timber noticeboard with a survey of the local routes
// - Cairn: hand-stacked granite fieldstone marker at passes, summits, and
//   multi-way trail junctions.
//
// Sites share their baked solids. Each kiosk owns its printed survey and
// each campsite grounds its shelter, seat and hearth independently.

#include <moppe/game/places.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/site_earthworks.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct Fingerpost;

  enum class ConvivialPropKind : std::uint8_t {
    ViewBench,
    Campsite,
    Fountain,
    Garden,
    Trailhead,
    Cairn,
    Count,
  };

  inline constexpr std::size_t convivial_prop_kind_count =
    static_cast<std::size_t> (ConvivialPropKind::Count);

  struct ConvivialProp {
    ConvivialPropKind kind = ConvivialPropKind::ViewBench;
    position_t at {};
    // Level horizontal direction the prop's front faces (+Z in prop space):
    // for ViewBench and Campsite, aligned with the viewshed peak vista ray.
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    scale_factor_t scale = 1.0f * scale_factor[one];
    meters_t clearing_radius = 3.5f * u::m;
    meters_t reach = 320.0f * u::m;
    // Optional Slug lettering carried by Trailhead kiosks, Summit/Pass cairn
    // elevation plaques, and Village/Crossroads entrance signs.
    std::string title;
    std::string subtitle;
    // True on Waterfall overlooks to ground a cantilevered timber viewing deck
    // and rustic railing beneath the bench.
    bool has_overlook_deck = false;
    // True on Meadow rest stops to pair the bench with a Nordic timber picnic
    // table (rastplatsbord).
    bool has_picnic_table = false;
    // True on Harbor & Beach waterfront benches to pair with a coastal wooden
    // fishing-net drying rack (nätställning) and stacked pine crates.
    bool has_harbor_rack = false;
    // The trail can leave on either verge, independently of the map.
    struct TrailArch {
      plan_position_t at;
      direction_t forward;
    };
    std::optional<TrailArch> trail_arch;
    // The neighbours' seat, treads and rain posts share the surveyed
    // level in at. Refining the hillside must move none of these alone.
    bool has_footboard = false;
    // A roadside prop can stand on a different verge from its map pin.
    std::optional<std::size_t> route_place;
  };

  struct ConvivialPlacesPlan {
    std::vector<ConvivialProp> props;
    // Fire ring positions belonging to sheltered Campsites and Beach/Harbor
    // gathering rings (merged into PlacesPlan::hearths so players can light
    // campfires in them).
    std::vector<position_t> campsite_hearths;
    // Nested Village, Crossroads, and Harbor cottages/barns (merged into
    // PlacesPlan::farms so they share textured LODs, walkable rooms, nests,
    // livestock, and dusk barn lanterns).
    std::vector<Farm> center_farms;
    // Waterfront timber jetties for Harbor and Beach centers (merged into
    // PlacesPlan::stages).
    std::vector<Jetty> center_jetties;
    // Plaza and yard clearings for nested centers.
    std::vector<PlacesPlan::Clearing> center_clearings;
    // Cut-and-fill grading pads for nested centers and wayside terraces.
    terrain::SiteEarthworks earthworks;
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };

  // Plans grounded 3D nested centers (Village/Crossroads squares, Harbor &
  // Beach waterfronts, Waterfall overlooks, Meadow rests) and wayside stops
  // along `graph`, with cut-and-fill grading pads and anti-overlap checks
  // against existing places and engineered earthworks.
  [[nodiscard]] ConvivialPlacesPlan plan_convivial_places (
    const terrain::RouteGraph& graph,
    const PlaceGround& ground,
    std::uint32_t seed,
    const PlacesPlan* existing_places = nullptr,
    const terrain::SiteEarthworks* existing_earthworks = nullptr,
    std::span<const std::string> route_names = {});

  // Merges nested center farms, waterfront jetties, and clearings into
  // `places` before rooms, nest boxes, and forest/boulder streaming are built.
  void append_convivial_centers (const ConvivialPlacesPlan& convivial,
                                 PlacesPlan& places);

  // Registers each convivial prop's clearing radius in `places.clearings`
  // before forest and boulder generation so trees never intersect benches,
  // shelters, gardens, or fountains.
  void append_convivial_clearings (const ConvivialPlacesPlan& convivial,
                                   PlacesPlan& places);

  // Fit the optional gateways after grading and sign placement, before
  // growing the forest. Their clearings must not displace other sites.
  void fit_trail_arches (ConvivialPlacesPlan& convivial,
                         PlacesPlan& places,
                         const terrain::RouteGraph& graph,
                         const terrain::RoadNetwork& network,
                         const PlaceGround& ground,
                         std::span<const Fingerpost> signs);

  // Registers each sheltered Campsite's stone fire ring in `places.hearths`
  // so existing hearth rendering and campfire lighting work directly there.
  void append_convivial_hearths (const ConvivialPlacesPlan& convivial,
                                 PlacesPlan& places);

  // Baked shared meshes, per-instance transforms, and Trunk colliders for all
  // convivial place props in the world.
  class ConvivialPlacesLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const ConvivialPlacesPlan& plan,
                  const terrain::RouteGraph& routes,
                  const PlaceGround& ground);

    bool settle (const PlaceGround& ground,
                 render::Renderer* renderer = nullptr);

    void draw_water (render::Renderer& renderer,
                     const position_t& camera) const;
    void draw (render::Renderer& renderer,
               const position_t& camera,
               std::uint64_t motion_base,
               seconds_t time) const;

    void draw_glows (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time) const;

    void cast_shadows (render::Renderer& renderer,
                       const position_t& camera) const;

    const std::vector<position_t>& lantern_bulbs () const noexcept {
      return m_lantern_bulbs;
    }

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }

    const std::vector<mov::SolidBox>& box_colliders () const noexcept {
      return m_box_colliders;
    }

    // Puts the posts and the decks, walls, and roofs into `obstacles` under
    // `key`, replacing whatever this landscape published there before.
    void publish_colliders (mov::TrunkField& obstacles,
                            std::uint64_t key) const;

    std::size_t instance_count () const noexcept {
      return m_instances.size ();
    }

  private:
    struct Floors {
      meters_t floor {}, seat_floor {}, hearth_floor {};
      meters_t wood_floor {};
      std::array<meters_t, 2> lantern_floor {};
      std::array<meters_t, 2> wall_floor {};
      std::array<meters_t, 2> planter_floor {};
      std::array<meters_t, 12> plaza_floor {};
      meters_t flag_floor {};
      meters_t sign_floor {};
      meters_t mailbox_floor {};
      meters_t fence_floor {};
      meters_t plaque_floor {};
      meters_t table_floor {};
      meters_t rack_floor {};
      meters_t arch_floor {};
      std::array<meters_t, 2> kiosk_step_floor {};
      std::array<meters_t, 10> garden_floor {};
      bool operator== (const Floors&) const = default;
    };

    struct Instance : Floors {
      ConvivialProp prop;
      SiteFootprint footprint;
      bool settled = false;
      Mat4 frame {};
      Mat4 arch_frame {};
      render::TexturePtr chart;
      render::MeshPtr panel;
    };

    void submit (render::Renderer& renderer,
                 const position_t& camera,
                 std::uint64_t motion_base,
                 seconds_t time,
                 bool shadow) const;
    void rebuild_kiosk_text (render::Renderer& renderer);

    render::TexturePtr m_wood, m_stone, m_granite;
    std::array<render::MeshPtr, 3> m_garden_meshes;
    render::MeshPtr m_fireside_seat, m_hearth, m_water;
    render::MeshPtr m_lantern_post, m_eave_lantern;
    render::MeshPtr m_flagstone_slab, m_stone_wall, m_flagpole;
    render::MeshPtr m_firewood_stack, m_overlook_deck;
    render::MeshPtr m_summit_plaque, m_village_sign, m_gardesgard;
    render::MeshPtr m_picnic_table, m_bike_rack;
    render::MeshPtr m_trail_arch, m_harbor_rack, m_mailbox_stand;
    render::MeshPtr m_flower_box;
    std::array<render::MeshPtr, convivial_prop_kind_count> m_meshes;
    std::unique_ptr<render::Font> m_font;
    render::WorldTextPtr m_kiosk_text;
    bool m_text_dirty = false;
    std::vector<Instance> m_instances;
    std::vector<position_t> m_lantern_bulbs;
    std::vector<position_t> m_camp_hearths;
    std::vector<mov::Trunk> m_colliders;
    std::vector<mov::SolidBox> m_box_colliders;
    plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };
}

#endif
