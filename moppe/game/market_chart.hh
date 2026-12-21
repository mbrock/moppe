#pragma once

#include <moppe/shared/game_clock.hh>
#include <moppe/terrain/domain.hh>

#include <cstddef>
#include <optional>

namespace moppe::game {
  struct GameLogicState;
  struct MarketDay;
}

namespace moppe::game::market {
  struct Haul;
  struct Provisions;

  // What a visitor can read from the place they are in. References
  // belong to today's plan. The atlas never sets a driving waypoint.
  struct Reading {
    std::optional<std::size_t> hall;
    const Haul* service = nullptr;
    const Provisions* trail = nullptr;
    bool aboard = false;
    bool back = false;
    bool after_supper = false;
  };

  // The return departure you can weigh against waiting for supper.
  // Keep the offer at the fire and the line on the map in agreement.
  const Haul* last_pickup (const MarketDay&, std::size_t hall);

  Reading chart (const MarketDay& day,
                 const GameLogicState& logic,
                 position_t here,
                 plan_extent_t period);

  struct Sheet {
    plan_position_t middle;
    meters_t width;
  };
  std::optional<Sheet>
  unfold (const MarketDay& day, Reading reading, plan_extent_t period);
}
