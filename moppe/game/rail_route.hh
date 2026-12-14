#ifndef MOPPE_GAME_RAIL_ROUTE_HH
#define MOPPE_GAME_RAIL_ROUTE_HH

#include <moppe/game/bus.hh>

namespace moppe::game {
  struct WorldGround;

  // One lap of elevated track. Stops zero and two serve the cities;
  // each sign marks the ground-level lift entrance.
  [[nodiscard]] BusLine plan_rail_route (const WorldGround& ground,
                                         const PlacesPlan& places,
                                         const BusLine& bus);
}

#endif
