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
#include <moppe/game/bus.hh>
#include <moppe/game/bus_render.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hens.hh>
#include <moppe/game/lift_bridge.hh>
#include <moppe/game/places.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/world_ground.hh>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct WorldPlaces {
    // Where the places' things stand, planned before the trees and rocks,
    // which keep out of their clearings; with the barns' nest boxes and
    // the eggs first laid in them, the sanctuaries' beacons, the rooms
    // the camera keeps inside, and the bus's stops, named among `names`
    // (the network's places', place_names.hh).
    void plan (const WorldGround& ground,
               GameSession& session,
               std::uint32_t world_seed,
               std::span<const std::string> names,
               const position_t& spawn,
               std::span<const std::string> route_names = {});

    // Once the trees stand: the camps among them, and, with a renderer,
    // the built things with their colliders. When `gather_trunks` is supplied,
    // distant camps query trunks on demand instead of requiring a whole-world
    // resident TrunkField.
    using TrunkGatherer =
      std::function<std::vector<mov::Trunk> (const position_t&, meters_t)>;
    void build (render::Renderer* renderer,
                const WorldGround& ground,
                const TrunkGatherer& gather_trunks = {});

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

    // The barns of the farms still lived in, in the plan's order.
    std::vector<const Building*> kept_barns () const;

    std::uint32_t egg_seed () const {
      return m_seed ^ 0xe665u;
    }

    // Each barn's stock: two horses and two cows tied in their stalls
    // with their heads to the manger, and the pigs loose in their pen.
    std::vector<Stall> barn_stalls () const;

    // What the animals read of the world: the ground and its water, the
    // grazing and the plants, and the trunks and walls about.
    AnimalGround animal_ground (const WorldGround& ground) const;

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
    void light_beacons (FrameView& frame,
                        std::span<const proportion_t> burn) const;

    // A barn lived in keeps its lantern lit in the dark hours; by day the
    // light from its open doors fills it. Near the eye, it is the lamp,
    // unless a fire is nearer.
    void light_barn (FrameView& frame) const;

    PlacesPlan layout;
    // The trailhead station: fire garage, walkable little house, and helipad.
    TrailheadBasePlan base;
    TrailheadBaseLandscape base_landscape;
    // The barns' nest boxes (the eggs in them are the logic's m_nests).
    std::vector<Nest> nests;
    PlacesLandscape landscape;
    // RFC-016 Stage 4–5 convivial places and nested centers: village squares,
    // harbor/beach waterfronts, waterfall overlooks, view-benches, sheltered
    // campsites, gardens, fountains, trailhead kiosks, and cairns.
    ConvivialPlacesPlan convivial;
    ConvivialPlacesLandscape convivial_landscape;
    // Unified engineered grading pads from TrailheadBasePlan and
    // ConvivialPlacesPlan, applied once to terrain and physics.
    terrain::SiteEarthworks earthworks;
    // The bus round the loop, and its stops and buses as drawn.
    BusLine bus;
    BusView bus_view;
    BusLine rail;
    Railway railway;
    LiftBridge lift;
    AlpineCity city;

  private:
    std::uint32_t m_seed = 0;
    std::uint64_t m_site_revision = 0;
  };
}

#endif
