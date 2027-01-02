// What stands at the ends of the roads in the active world (places.hh) and
// what lives there: the plan of the farms, the landing, and the
// sanctuaries; the barns' nest boxes; the built things as drawn and
// collided with; the stock and the poultry let out round them; and the
// lamps they light by night; and the bus round the loop through the
// landing, with its stops (bus.hh).
#ifndef MOPPE_GAME_WORLD_PLACES_HH
#define MOPPE_GAME_WORLD_PLACES_HH

#include <moppe/game/alpine_city.hh>
#include <moppe/game/animals.hh>
#include <moppe/game/build_steps.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/bus_render.hh>
#include <moppe/game/cliff_tiles.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hens.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/lift_bridge.hh>
#include <moppe/game/market.hh>
#include <moppe/game/orchard_coast.hh>
#include <moppe/game/places.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/riga_landscape.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/game/shore_plan.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/shared/riga_walk.hh>
#include <moppe/shared/sand_play.hh>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  class SceneLights;
  class StructureShading;

  // One plan for a whole region. A worker builds this value against
  // the read-only ground. It contains neither a session nor live meshes.
  // Lift and city only acquire GPU resources later, in
  // WorldPlaces::begin_build.
  struct WorldLayout {
    WorldLayout () = default;
    WorldLayout (const WorldGround& ground,
                 std::uint32_t world_seed,
                 std::span<const std::string> names,
                 const position_t& spawn,
                 std::span<const std::string> route_names = {});

    PlacesPlan layout;
    std::optional<SaunaSite> sauna;
    SiteTrail sauna_trail;
    std::optional<ShoreVisit> shore;
    struct LakeLanding {
      terrain::WaterBodyId lake;
      terrain::RiverReachId outlet;
      std::size_t stage; // layout.stages, facing out into the lake
      position_t berth;
      LakeApproach approach;
      bool ice_on_approach;
      // The connected sheet sampled while fitting the pier. The full
      // flood census is released before the player opens the chart.
      std::vector<terrain::TerrainIndex> sheet;
    };
    std::vector<LakeLanding> lake_landings;
    RigaSites riga;
    TrailheadBasePlan base;
    ConvivialPlacesPlan convivial;
    // The grading pads are shared by terrain, rendering and physics.
    terrain::SiteEarthworks earthworks;
    BusLine bus, rail;
    LiftBridge lift;
    AlpineCity city;

  protected:
    std::uint32_t m_seed = 0;
  };

  struct WorldPlaces : WorldLayout {
    // Replace the plan on the render thread, then give the session its
    // beacons, nests and rooms. The trees will respect its clearings.
    void install (WorldLayout&& draft, GameSession& session);

    // Once the trees stand: the camps among them, and, with a renderer,
    // the built things with their colliders. When `gather_trunks` is supplied,
    // distant camps query trunks on demand instead of requiring a whole-world
    // resident TrunkField.
    using TrunkGatherer =
      std::function<std::vector<mov::Trunk> (const position_t&, meters_t)>;
    BuildSteps begin_build (render::Renderer* renderer,
                            WorldGround ground,
                            TrunkGatherer gather_trunks = {},
                            StructureShading* shading = nullptr,
                            WorkCache* work = nullptr);

    void settle_sites (render::Renderer& renderer,
                       const WorldGround& ground,
                       mov::TrunkField& obstacles,
                       Camp& camp,
                       std::uint64_t revision,
                       std::optional<PlacesLandscape::Stream> stream);
    void finish_sites (render::Renderer& renderer, mov::TrunkField& obstacles);

    // Independent of the streamed forest and boulder tile keys.
    static constexpr std::uint64_t site_trunks = std::uint64_t { 2 } << 62;

    static constexpr std::uint64_t landscape_trunks = site_trunks + 1;
    // The bathhouse door occupies landscape_trunks + 1.
    static constexpr std::uint64_t garden_obstacles = landscape_trunks + 2;
    static constexpr std::uint64_t repair_obstacle = landscape_trunks + 3;
    static constexpr std::uint64_t sign_obstacles = landscape_trunks + 4;
    static constexpr std::uint64_t cable_site = landscape_trunks + 5;
    static constexpr std::uint64_t run_site = landscape_trunks + 6;
    static constexpr std::uint64_t range_site = landscape_trunks + 7;
    static constexpr std::uint64_t garage_door = landscape_trunks + 8;
    static constexpr std::uint64_t market_site = landscape_trunks + 9;
    static constexpr std::uint64_t sand_site = landscape_trunks + 10;
    std::optional<sand::ObstacleState> published_sand;
    market::Obstacles market_obstacles;
    std::optional<proportion_t> published_door;
    std::array<bool, 8> fallen_targets {};
    std::optional<ShoreRepair::Rest> published_plank;

    // The barns of the farms still lived in, in the plan's order.
    std::vector<const Building*> kept_barns () const;

    std::uint32_t egg_seed () const {
      return m_seed ^ 0xe665u;
    }

    // Each barn's stock: two horses and two cows tied in their stalls
    // with their heads to the manger, and the pigs loose in their pen.
    std::vector<Stall> barn_stalls () const;

    // The floor is shared by the herd, its drawing and its shadows.
    // These callbacks borrow both the places and the ground for the
    // duration of one step, planning pass or draw.
    terrain::ElevationField animal_floor (const WorldGround& ground) const;
    AnimalGround animal_ground (const WorldGround& ground) const;
    terrain::ElevationField animal_floor (const WorldGround&&) const = delete;
    AnimalGround animal_ground (const WorldGround&&) const = delete;

    // The stock goes out round the places still lived in, and the wild
    // ones are where their country is; the poultry to their barns.
    void let_out_animals (const WorldGround& ground,
                          GameSession& session,
                          const position_t& home_base,
                          const position_t& spawn) const;

    // The places' stones, timber, and buildings; each beacon's laid wood;
    // and the old fire rings, cold until a camp's fire is lit in one. The
    // buses and their stops are bus_view's.
    void draw (render::Renderer& r,
               render::DrawList& dl,
               const FrameView& frame,
               const GameLogicState& logic);

    // A burning beacon near the eye lights what stands round it.
    void light_beacons (const FrameView& frame,
                        std::span<const proportion_t> burn,
                        SceneLights& lights) const;

    // Kept houses burn wood. The nearest barn has a lantern by night
    // and the light from its open doors by day.
    void light_farms (FrameView& frame, SceneLights& lights) const;

    TrailheadBaseLandscape base_landscape;
    // The barns' nest boxes (the eggs in them are the logic's m_nests).
    std::vector<Nest> nests;
    PlacesLandscape landscape;
    ConvivialPlacesLandscape convivial_landscape;
    RigaWalkways riga_walk;
    RigaLandscape riga_landscape;
    OrchardCoast orchard;
    CliffTiles cliffs;
    BusView bus_view;
    Railway railway;
    SaunaModel sauna_model;

    void sauna_obstacles (mov::TrunkField&) const;
    void sauna_doors (mov::TrunkField&, bool entry, bool inner) const;
    void draw_sauna (render::Renderer&,
                     const FrameView&,
                     const SaunaRoom&,
                     bool shadows) const;
    void light_sauna (FrameView&, const SaunaRoom&, SceneLights&) const;

  private:
    std::uint64_t m_site_revision = 0;
  };
}

#endif
