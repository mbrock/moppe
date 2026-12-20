#pragma once

#include <moppe/map/surface.hh>
#include <moppe/spatial/footprint.hh>

#include <functional>

namespace moppe::game {
  struct Affordance;
  class Affordances;
  class GameSession;
  struct GameLogicState;
  struct MachineBody;
  struct MarketDay;
  struct Surroundings;
}

namespace moppe::game::market {
  void offer_ride (Affordances&, const GameSession&, const Surroundings&);
  void take_ride (const Affordance&, GameSession&, const Surroundings&);
  void follow_ride (GameSession&, const Surroundings&);

  // The door on the verge, beside the passenger seat.
  plan_position_t door (spatial::PlanFrame frame);
  void each_truck (const GameLogicState&,
                   const MarketDay&,
                   const map::SurfaceGeometry&,
                   position_t near,
                   plan_extent_t period,
                   const std::function<void (const MachineBody&)>&);
}
