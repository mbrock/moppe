#pragma once

#include <moppe/game/market_company.hh>

#include <array>
#include <span>

namespace moppe::game::market {
  // A short walk between the gate of an uncommitted garden and
  // a lived-in kitchen. The first path station is always the gate.
  struct Neighbours {
    std::size_t garden {}, farm {};
    SiteFrame gate, door;
    static constexpr meters_t hook_side = .545f * u::m;
    static constexpr meters_t hook_height = 1.124f * u::m;
    SiteTrail walk;
    std::vector<meters_t> stations;
    meters_t meeting {};
    std::array<seconds_t, 2> outward {}, back {};
    seconds_t leave {}, join {}, separate {};
    bool worn = false;
  };

  std::vector<Neighbours> neighbours (const MarketDay&,
                                      const ConvivialPlacesPlan&,
                                      const PlacesPlan&,
                                      const PlaceGround&);

  // Try a line that has actually been walked between these endpoints.
  // A low-cost detour can pull the route round a bend. It can never
  // excuse a wet boot, a wall or an unwalkable pitch.
  bool find_lane (Neighbours&,
                  const MarketDay&,
                  const ConvivialPlacesPlan&,
                  const PlacesPlan&,
                  const PlaceGround&,
                  std::span<const plan_position_t> footsteps = {});

  bool arrange (Neighbours&, const PlaceGround&);

  enum class Gift { flowers, bread };
  struct Basket {
    Gift gift {};
    SiteFrame handle;
  };

  struct Receiver {
    WalkerPose walker;
    std::array<displacement_t, 2> grip {};
    std::array<blend_weight_t, 2> grasp {};
    SiteFrame peg;
  };

  struct Exchange {
    std::array<Receiver, 2> people;
    std::array<Basket, 2> baskets;
  };

  Exchange exchange (const Neighbours&, seconds_t time, const GroundLevel&);
}
