#pragma once

#include <moppe/game/frame_view.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_freight.hh>

#include <array>
#include <optional>

namespace moppe::game::market {
  enum class Custody { supplier, driver, truck, receiver };
  struct LoadPose {
    Custody by = Custody::supplier;
    SiteFrame frame;
    direction_t up = unit_direction (Vec3 (0, 1, 0));
  };
  struct Service {
    CarPose pickup;
    // Empty while at the wheel. The driver has the same figure
    // and stream identity from the cab to the table and back.
    std::optional<WalkerPose> walking;
    // Indexed by shelf number. Empty shelves have no representative.
    std::array<LoadPose, 2> box;
  };

  namespace company {
    LoadPose counter (const Hall& h, std::size_t slot);
  }

  Service service (const MarketDay& day,
                   const Haul& job,
                   seconds_t now,
                   plan_extent_t period,
                   const GroundLevel& ground);
  bool handed_over (const MarketDay& day, const Errand& e, seconds_t now);
}
