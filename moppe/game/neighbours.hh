#pragma once

#include <moppe/game/market_company.hh>

#include <array>
#include <span>

namespace moppe::game::market {
  // A little open front facing the lane. Both feet are behind the seat.
  // If both approaches fit, neighbours step under the lip to trade.
  // Leave the older path open to everyone going straight past.
  struct SeatRoof {
    static constexpr auto half_width = 1.21f * u::m;
    static constexpr auto radius = .976f * u::m;
    static constexpr auto post = -.357f * u::m;
    static constexpr auto rear = -.638f * u::m;
    static constexpr auto height = 2.532f * u::m;
    static constexpr auto rise = .317f * u::m;
    // Two people stand shoulder to the lane, either side of the guest.
    static constexpr auto row = 1.294f * u::m;
    meters_t front {}, lowest {};
    std::array<meters_t, 2> feet {};
    SiteTrail through;

    meters_t depth () const {
      return front - rear;
    }
    meters_t middle () const {
      return (rear + front) / 2;
    }
    static meters_t top (meters_t x);
  };

  // A short walk between the gate of an uncommitted garden and
  // a lived-in kitchen. The first path station is always the gate.
  struct Neighbours {
    std::size_t garden {}, farm {};
    SiteFrame gate, door;
    static constexpr auto reach = .513f * u::m;
    static constexpr meters_t hook_side = .545f * u::m;
    static constexpr meters_t hook_height = 1.124f * u::m;
    SiteTrail walk;
    std::vector<meters_t> stations;
    meters_t meeting {};
    std::array<seconds_t, 2> outward {}, back {};
    seconds_t leave {}, join {}, separate {};
    bool worn = false;
    std::optional<plan_position_t> pause;
    std::optional<SiteFrame> bench;
    std::optional<SeatRoof> roof;
    bool at_seat (position_t, plan_extent_t) const;
    bool covered (position_t, plan_extent_t) const;
    // The seat slats and ankle stations are shared with wayside.py
    // and the seated pose. The three front boards carry the boots.
    static constexpr meters_t half_board = .826f * u::m;
    static constexpr meters_t tread = .437f * u::m;
    static constexpr meters_t half_depth = .287f * u::m;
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

  bool arrange (Neighbours&,
                const PlaceGround&,
                std::optional<meters_t> meeting = {});

  bool share_roof (Neighbours&,
                   const MarketDay&,
                   const ConvivialPlacesPlan&,
                   const PlacesPlan&,
                   const PlaceGround&,
                   const GroundLevel&);

  const Neighbours* lane_by (const MarketDay*, position_t, plan_extent_t);

  struct Crossing;
  bool follow (Neighbours&,
               const Crossing&,
               const MarketDay&,
               const ConvivialPlacesPlan&,
               const PlacesPlan&,
               const PlaceGround&,
               const GroundLevel& fine = {});

  std::optional<SeatRoof>
  shelter (const Neighbours&, plan_extent_t, const GroundLevel&);

  enum class Gift { flowers, bread };
  // Map bearing of a moving basket. Leave both arrows off the paper
  // while all four hands share the same spot.
  std::optional<SiteFrame>
  passing_basket (const Neighbours&, Gift, seconds_t time);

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
