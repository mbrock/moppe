// The fleet at its garages, landmarks and moorings, including overflow
// parking for companions and the course the water autopilot follows.
#ifndef MOPPE_GAME_PARKING_HH
#define MOPPE_GAME_PARKING_HH

#include <moppe/game/game_session.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/places.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/world_ground.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace moppe::game {
  // What parking reads and moves: the session's machines, the world
  // under them, the places, and where the player started.
  struct ParkingLot {
    GameSession& session;
    WorldGround ground;
    const PlacesPlan& places;
    const mov::TrunkField& trunks;
    position_t spawn;
    const TrailheadBasePlan* base = nullptr;
    // Where the slow searches keep what they found, for the next launch.
    WorkCache* work = nullptr;
  };

  class Parking {
  public:
    struct Neighbour {
      Machine machine;
      position_t at;
      bool senior;
      scale_factor_t scale = 1.f * scale_factor[one];
      bool priority_driver = false;
    };
    // Includes room for trailers, rotors and moored watercraft.
    static meters_t bay_radius (Machine machine);
    static meters_t clearance (Machine machine, scale_factor_t size);
    static std::optional<position_t>
    landing (const ParkingLot& lot,
             Machine machine,
             position_t at,
             direction_t heading,
             std::span<const Neighbour> neighbours,
             int rank = 0);
    // Returns a bit per machine moved to a new bay.
    std::uint32_t make_room (const ParkingLot& lot,
                             std::span<const Neighbour> neighbours,
                             int rank,
                             bool placing = false);

    // The boat lies at the water's edge of the sea, the nearest open
    // shore of it to the spawn (or, with no sea in reach or with
    // `MOPPE_BOAT=lake`, of a lake big enough to take it out on): afloat
    // a few metres out with its bow drawn up toward the land, as left by
    // someone gone ashore. `outward` turns it to face the open water.
    // MOPPE_BOAT=river: the boat lies on the greatest river, as far up
    // from the sea as the water stays deep enough to drive it the whole
    // way down, facing downstream.
    void park_boat (const ParkingLot& lot, bool outward = false);

    // The jet ski lies afloat by the boat: at the landing, alongside the
    // jetty's other side; on an open shore or a river, a few metres
    // along from the boat, wherever the water there will float it. Its
    // bow is to the land as the boat's is, or with `outward` to the
    // open water.
    void park_jet_ski (const ParkingLot& lot, bool outward = false);

    // The garage vehicles use outdoor spots only if their bay is missing.
    void park_jeep (const ParkingLot& lot) const;

    void park_tractor (const ParkingLot& lot) const;

    void park_caddy (const ParkingLot& lot) const;
    void park_snowmobile (const ParkingLot& lot) const;
    void park_fire_truck (const ParkingLot& lot) const;
    void park_pickup (const ParkingLot& lot) const;
    void park_harvester (const ParkingLot& lot) const;
    void park_rally_car (const ParkingLot& lot) const;
    void park_timber_truck (const ParkingLot& lot) const;
    void park_plane (const ParkingLot& lot) const;
    void park_spaceship (const ParkingLot& lot) const;
    void park_nasa_shuttle (const ParkingLot& lot) const;
    // Parks every land and air machine in its trailhead bay or thematic world
    // landmark (everything except the bike, watercraft, survey shuttle, and
    // NASA Space Shuttle).
    void park_land_and_air (const ParkingLot& lot);

    // The mountainbike is left at the top of the trail's nearest climb,
    // the highest point of it within a kilometre or so, off the tread and
    // facing back down the way it came up, ready for the descent; a few
    // steps off the motocross when the trail does not climb.
    void park_mountain_bike (const ParkingLot& lot) const;

    // The Long John, a cargo bike for errands, stands outside the nearest
    // farmhouse still lived in, or else at the nearest hamlet the roads
    // join -- a lake's outlet or the landing -- pointed home toward the
    // trailhead; back down the trail behind the motocross when none is
    // near.
    void park_long_john (const ParkingLot& lot) const;

    // The helicopter stands on a pad of its own a few hundred metres
    // from the trailhead: the levellest open ground round there, raised
    // above its surroundings where it can be, as a knoll or a shoulder
    // makes a landing site, with no tree within reach of its rotor.
    void park_helicopter (const ParkingLot& lot) const;

    // What the water autopilot steers: how fast it is going, for how
    // far ahead it must mind the shallows; whether it follows the
    // river's course where there is one; how far it looks for open
    // water; and how much of that it cares to have ahead of it before
    // the weave matters more.
    struct WaterPilot {
      speed_t speed = 0.0f * u::m / u::s;
      bool follow_route = false;
      meters_t sight = 90.0f * u::m;
      meters_t room = 60.0f * u::m;
    };

    // Steers something afloat at `at`, heading `heading`, along the
    // river's course the boat was moored on if there is one to follow,
    // and otherwise over open water in a lazy weave, steering clear of
    // shallows it sees ahead.
    InputFrame water_autopilot (const WorldGround& ground,
                                seconds_t t,
                                const position_t& at,
                                direction_t heading,
                                const WaterPilot& craft);

  private:
    bool moor_on_river (const ParkingLot& lot);
    bool moor_boat (const ParkingLot& lot, bool prefer_sea, bool outward);

    // The trailhead's frame: the bike's heading on the level, and its
    // left.
    static std::pair<direction_t, direction_t>
    bike_frame (const ParkingLot& lot);

    // Whether a machine `room` round at `at` keeps clear of the
    // machines already parked there.
    static bool clear_of_machines (const ParkingLot& lot,
                                   const position_t& at,
                                   meters_t room);

    static void report_parked (const ParkingLot& lot,
                               const char* name,
                               const position_t& at,
                               const char* where);

    // The shore the boat was left at, when it was.
    std::optional<position_t> m_mooring;
    // The way out to open water from there.
    std::optional<direction_t> m_mooring_out;
    // MOPPE_BOAT=river: the river's course down to the sea, which the
    // boat autopilot follows, and the next point of it ahead.
    std::vector<position_t> m_boat_route;
    std::size_t m_boat_route_at = 0;
  };

  // Where a point unwrapped across the world's seam stands in the lap
  // nearest `spawn`, on the ground.
  position_t near_spawn (const WorldGround& ground,
                         const position_t& spawn,
                         const position_t& at);

  // How far `at` stands from `spawn` on the level.
  meters_t from_spawn (const position_t& spawn, const position_t& at);

  // MOPPE_WALK=haul: the tractor is stuck where it stands and the walker
  // stands before it, facing away, to haul it out on a rope.
  // MOPPE_WALK=bump or trailer: a clear run at the tractor or its trailer.
  void stage_rescue (const ParkingLot& lot);
}

#endif
