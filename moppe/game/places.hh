#ifndef MOPPE_GAME_PLACES_HH
#define MOPPE_GAME_PLACES_HH

// Places worth arriving at: what stands at the ends of the roads
// (terrain/roads.hh). The landing has a jetty with the skiff moored at
// it; each peak sanctuary a stone fire platform inside a low enclosure
// wall, after Peatfield (1983), whose fire, once lit, shows from the
// sanctuaries on its sightlines; each lake outlet a little watermill and
// a farm. A place's history decides what is kept and what has fallen.
// Along the roads still in use, wherever the ground is level and dry,
// stand farmsteads still lived in: a house facing the road and a barn
// facing the house across the yard, its doors open on the byre where
// the horses, cows, pigs, and hens are kept (game/hens.hh).
// Near each, where the trees allow, an old fire ring marks a good camp,
// and a landing stage on the lake by the mill a place to fish from.

#include <moppe/frame_workers.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/tree_bench.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/forest_kinds.hh>
#include <moppe/render/ground_contact.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/building_materials.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/shared/place_ground.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/site_earthworks.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/work_cache.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace moppe::carpentry {
  struct Brygga;
}

namespace moppe::game {
  // The actual positions probed when fitting a static structure. Compare
  // only the terrain covering these samples across revisions of one world.
  class SiteFootprint {
  public:
    void include (plan_position_t p);
    void remember (const PlaceGround& ground);
    bool unchanged (const PlaceGround& ground) const;

  private:
    using Heights = terrain::FineTerrainSnapshot::HeightRevision;
    Heights heights (const terrain::FineTerrainSnapshot& fine) const;
    plan_position_t m_first {}, m_last {};
    bool m_empty = true;
    std::optional<Heights> m_heights;
  };

  // A jetty of planks on posts, from the shore out over the water.
  struct Jetty {
    // Where its deck meets the land (at the deck's height), the level
    // way it runs out, its length, and the deck's height.
    position_t root {};
    direction_t out {};
    meters_t length = 0.0f * u::m;
    terrain::SurfaceElevation deck {};
    meters_t half_width = 0.9f * u::m;
    // How far gone it is, 0 sound to 1 its planks mostly fallen in.
    proportion_t decay = 0.0f * proportion[one];
    // The survey pier has individually cut bearings and treads. Other
    // stages still use the original row of posts and planks.
    std::shared_ptr<const carpentry::Brygga> fitted;

    plan_position_t rowboat_position () const;
  };

  struct Landing {
    std::size_t place = 0;
    Jetty jetty;
    // Where the skiff lies alongside on the periodic torus, and which way
    // its bow points.
    terrain::torus_position_t berth {};
    direction_t berth_forward {};
    // The post its painter is tied to, on the periodic torus.
    terrain::torus_position_t bollard {};
  };

  // A peak sanctuary's stones.
  struct Sanctuary {
    std::size_t place = 0;
    // The middle of the platform's top, where its fire is laid.
    position_t hearth {};
    meters_t platform_radius = 1.4f * u::m;
    // The enclosure: its centre on the ground, radius, and the level way
    // out through its gap toward the footpath.
    position_t centre {};
    meters_t wall_radius = 7.0f * u::m;
    direction_t gate {};
    // How far the stones have tumbled, 0 kept to 1 a low ring of rubble.
    proportion_t ruin = 0.0f * proportion[one];
    bool kept = false;
    // The other sanctuaries (indices into PlacesPlan::sanctuaries) that
    // see this one.
    std::vector<std::size_t> seen_from;
  };

  // A building of the farm by an outlet, each one of the exported
  // models.
  struct Building {
    enum class Kind { mill, house, barn };
    Kind kind = Kind::mill;
    // Its origin on the ground and the level way its front faces.
    position_t at {};
    direction_t forward {};
  };

  struct Farm {
    std::size_t place = 0;
    std::vector<Building> buildings;
    // Lived in and the wheel turning, or long left and roofless.
    bool kept = true;
    bool ruined = false;
    // A farmstead by a road rather than at one of the network's places
    // (`place` then means nothing).
    bool homestead = false;
  };

  // Outer masonry dimensions from tools/figure/farm.py. Shared by site
  // selection, cut and fill, and the sky occluded around the foundations.
  [[nodiscard]] plan_extent_t footing_half_size (Building::Kind kind);

  void add_farm_pads (terrain::SiteEarthworks& works,
                      std::span<const Farm> farms);

  // A standing building's frame: x to the left of its front, y up, z out
  // of its front, the origin on the ground at its middle.
  [[nodiscard]] Mat4 building_frame (const Building& b);

  struct GaragePlan;
  // Supply the previous opening only for updates to an existing tile.
  // Omit it on placement, reset or relocation.
  void sync_garage_door (mov::TrunkField& field,
                         std::uint64_t key,
                         const GaragePlan& garage,
                         proportion_t open,
                         std::optional<proportion_t> previous = {});

  namespace building_solids {
    void add_collection_shelves (const Mat4& frame,
                                 std::vector<mov::SolidBox>& out);
    void add_local_box (const Mat4& frame,
                        meters_t x0,
                        meters_t y0,
                        meters_t z0,
                        meters_t x1,
                        meters_t y1,
                        meters_t z1,
                        bool walkable_floor,
                        std::vector<mov::SolidBox>& out);
    void add_pitched_roof_boxes (const Mat4& frame,
                                 meters_t x_lo,
                                 meters_t x_hi,
                                 meters_t z_lo,
                                 meters_t z_hi,
                                 meters_t eave,
                                 meters_t ridge,
                                 bool ridge_along_z,
                                 meters_t thickness,
                                 std::vector<mov::SolidBox>& out);
    void add_farmhouse_solids (const Mat4& frame,
                               std::vector<mov::SolidBox>& boxes);
  }

  // Height above the plinth origin, including both front steps.
  [[nodiscard]] std::optional<meters_t> farmhouse_floor (meters_t x,
                                                         meters_t z);

  // The barn's inside, in its frame (tools/figure/farm.py): the floor's
  // half extents within the walls, and its ramp out of the doorway.
  inline constexpr meters_t barn_inside_half_x = 5.86f * u::m;
  inline constexpr meters_t barn_inside_half_z = 3.86f * u::m;
  inline constexpr meters_t barn_front = 4.0f * u::m;
  inline constexpr meters_t barn_door_half = 1.7f * u::m;
  inline constexpr meters_t barn_ramp_length = 1.9f * u::m;

  struct Boatyard;
  struct MarketDay;
  class TrailBridges;

  struct PlacesPlan {
    std::optional<Landing> landing;
    std::vector<Sanctuary> sanctuaries;
    std::vector<Farm> farms;
    // Short stages over the water to fish from.
    std::vector<Jetty> stages;
    std::optional<TreeBench> tree_bench;
    // The survey runs before the trees stand. A final copy keeps the
    // fitted jetty and the soundings to the as-built receiving pier.
    std::shared_ptr<const Boatyard> boatyard;
    std::shared_ptr<const MarketDay> market;
    std::shared_ptr<const TrailBridges> footbridges;
    // Old fire rings by trees fit for a hammock: good camps.
    std::vector<position_t> hearths;
    // Ground kept clear of trees and loose rock round what is built.
    struct Clearing {
      position_t centre {};
      meters_t radius = 0.0f * u::m;
      // Aprons and drives need the trees gone, but a path can cross.
      bool open_ground = false;
    };
    std::vector<Clearing> clearings;
    // Deliberately retained trees inside a clearing. The forest stream
    // fits their roots to the same ground as the surrounding wild ones.
    struct Planting {
      plan_position_t at {};
      meters_t height {};
      meters_t crown_radius {};
      render::ForestSpecies species = render::ForestSpecies::Broadleaf;
    };
    std::vector<Planting> plantings;
    // After the last placement, index the clearings and farm floors by
    // latitude. Indices preserve plan order and survive copying the plan.
    void index_footprints ();
    const Building* cottage_at (position_t feet) const;
    std::vector<std::vector<std::size_t>> clearing_rows;
    std::size_t indexed_clearings = 0;
    std::vector<std::vector<std::size_t>> farm_rows;
    std::size_t indexed_farms = 0;
    // A periodic four-metre mask for the long, narrow right of way.
    std::vector<bool> track;
    std::size_t track_cell (const position_t& at) const;
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };

  // Where everything stands; deterministic for a world. Camps are added
  // once the trees are known (place_camps). When `routes` is supplied,
  // roadside homesteads yield space to RouteGraph convivial centers.
  [[nodiscard]] PlacesPlan
  plan_places (const terrain::RoadNetwork& network,
               const PlaceGround& ground,
               std::uint32_t seed,
               const terrain::RouteGraph* routes = nullptr);

  // The floor underfoot at a point inside a standing house or barn, or on
  // a barn's ramp: its height, for what walks there (the animals, the
  // hens) to stand on rather than the ground beneath it. The ramp's foot
  // is set into the ground, so take the higher of this and the ground.
  [[nodiscard]] std::optional<terrain::SurfaceElevation>
  floor_at (const PlacesPlan& plan, const plan_position_t& at);

  // Fit the planned hearths to the bearing surface before building their walls.
  void fit_sanctuaries (PlacesPlan& places, const PlaceGround& ground);

  // Whether a point lies in one of the plan's clearings.
  [[nodiscard]] bool cleared (const PlacesPlan& plan, const position_t& at);

  // An old fire ring by a fit pair of hammock trees near each place,
  // found by `hammock_near` (a pair's middle near a point, if any).
  void place_camps (
    PlacesPlan& plan,
    const terrain::RoadNetwork& network,
    const PlaceGround& ground,
    const std::function<std::optional<position_t> (const position_t&)>&
      hammock_near);

  // The sanctuary whose platform someone standing at `feet` is beside.
  [[nodiscard]] std::optional<std::size_t>
  sanctuary_at_hand (const PlacesPlan& plan, const position_t& feet);
  // The old fire ring within a step or two of `feet`, at the copy of the
  // world nearest them.
  [[nodiscard]] std::optional<position_t>
  hearth_at_hand (const PlacesPlan& plan, const position_t& feet);

  // How fiercely a beacon lit at `lit` (or put out, if `lit` is
  // negative, at `out`) burns at `now`, 0..1.
  [[nodiscard]] proportion_t
  beacon_burn (play_time_t lit, play_time_t out, play_time_t now);

  // The built things as baked meshes and their colliders.
  class PlacesLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const PlacesPlan& plan,
                  const PlaceGround& ground,
                  StructureShading* shading = nullptr,
                  WorkCache* work = nullptr);

    void poll_shading (render::Renderer& renderer);
    // Keep nearby changes synchronous. Distant walls can be fitted to
    // this frame's immutable ground while the previous mesh is drawn.
    struct Stream {
      FrameWorkers::Batch& batch;
      position_t camera;
      position_t player;
    };
    bool settle_summits (render::Renderer& renderer,
                         PlacesPlan& plan,
                         const PlaceGround& ground,
                         std::optional<Stream> stream = {});
    // Call after joining the batch, before the next simulation tick.
    bool finish_summits (render::Renderer& renderer, PlacesPlan& plan);

    // The stones, timber, and buildings near the camera; the mill wheel
    // turns with `time`.
    void draw (render::Renderer& renderer,
               const position_t& camera,
               seconds_t time,
               std::uint64_t motion_base) const;
    // The same meshes, lent to the sun's shadow.
    void cast_shadows (render::Renderer& renderer,
                       const position_t& camera) const;

    // Unlit beacons' laid wood and lit ones' fires: the stack burning on
    // each platform near the camera, and from afar a glow and a column
    // of smoke over each that burns. `burn` is each sanctuary's.
    void draw_beacons (render::DrawList& dl,
                       const position_t& camera,
                       std::span<const proportion_t> burn) const;
    void draw_beacon_fires (render::Renderer& renderer,
                            const position_t& camera,
                            std::span<const proportion_t> burn,
                            proportion_t daylight,
                            seconds_t time) const;
    // Warm candlelit amber window glow on kept cottages during dusk and night.
    void draw_window_glows (render::Renderer& renderer,
                            const position_t& camera,
                            proportion_t daylight,
                            seconds_t time) const;
    void light_cottage (const Building& b);
    std::size_t lit_house_count () const noexcept {
      return m_lit_houses.size ();
    }
    const std::vector<position_t>& harbor_lanterns () const noexcept {
      return m_harbor_lanterns;
    }
    const std::vector<position_t>& pendants () const noexcept {
      return m_pendants;
    }
    struct MooredBoat {
      position_t origin {};
      position_t tie {};
      direction_t out = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      std::uint32_t seed = 0;
    };
    std::span<const MooredBoat> moored_boats () const noexcept {
      return m_boats;
    }

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }
    std::span<const render::GroundContact> contacts () const {
      return m_contacts;
    }
    const render::Texture* pier_timber () const {
      return m_timber.get ();
    }
    std::span<const mov::SolidBox> floors () const {
      return m_floors;
    }

  private:
    struct Piece {
      // The mesh near to, and (for a building or the wheel) two coarser
      // tiers, which take over once the finer one's finest parts --
      // `detail` metres and twice that -- would span under a pixel.
      render::MeshPtr mesh;
      std::array<render::MeshPtr, 2> coarser;
      meters_t detail = 0.0f * u::m;
      position_t origin {};
      meters_t reach = 0.0f * u::m;
      // Placement of a shared farm mesh. The wheel turns about its axle.
      std::optional<Mat4> frame;
      bool wheel = false;
      bool turning = false;
    };
    position_t near_copy (const position_t& at, const position_t& camera) const;
    const render::Mesh&
    tier (const Piece& piece, meters_t distance, float focal) const;

    struct Summit {
      std::size_t piece {};
      std::uint32_t seed {};
      std::array<terrain::SurfaceElevation, 10> ground {};
      SiteFootprint footprint;
      std::vector<mov::Trunk> colliders;
      std::unique_ptr<render::DrawList> pending;
    };
    struct Refit {
      std::size_t index;
      Sanctuary site;
      std::vector<mov::Trunk> colliders;
      std::unique_ptr<render::DrawList> recording;
      render::IndexedMesh mesh;
    };
    std::vector<std::unique_ptr<Refit>> m_refits;
    void record_summit (render::Renderer& renderer,
                        const Sanctuary& s,
                        const PlaceGround& ground,
                        Summit& summit,
                        StructureShading* shading = nullptr);
    void collect_summit_colliders ();
    struct LitHouse {
      position_t origin {};
      Mat4 frame {};
      std::uint32_t seed = 0;
    };
    std::size_t m_static_colliders {};
    render::TexturePtr m_fieldstone, m_timber;
    render::MeshPtr m_rowboat;
    std::vector<Summit> m_summits;
    BuildingMaterials m_materials;
    std::unique_ptr<render::Font> m_sign_paint;
    render::WorldTextPtr m_market_boards;
    std::vector<Piece> m_pieces;
    std::unique_ptr<StructureShading> m_shading;
    std::vector<LitHouse> m_lit_houses;
    std::vector<MooredBoat> m_boats;
    std::vector<position_t> m_harbor_lanterns;
    std::vector<position_t> m_pendants;
    std::vector<mov::Trunk> m_colliders;
    std::vector<render::GroundContact> m_contacts;
    std::vector<mov::SolidBox> m_floors;
    std::vector<position_t> m_beacons;
    plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };
}

#endif
