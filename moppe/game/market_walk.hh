#pragma once

#include <moppe/game/market_routes.hh>
#include <moppe/game/site_trail.hh>
#include <moppe/shared/site_frame.hh>

#include <vector>

namespace moppe::game {
  struct MarketDay;
  struct ConvivialPlacesPlan;
  struct PlaceGround;
  struct PlacesPlan;
}

namespace moppe::game::market {
  struct Hall;

  // One person can carry the first box of a lot. Other consignments
  // on the same van remain on its manifest. Each entry points all the
  // way back to the order the kitchen placed.
  struct Errand {
    std::size_t hall {}, delivery {};
    Goods goods {};
    std::size_t slot {};
    SiteTrail walk;
    std::size_t fork {}; // The approach up to here is already walked.
    std::vector<meters_t> stations;
    meters_t deck_length {};
    meters_t deck_height {};
    seconds_t leave {}, arrive {}, depart {};
    position_t shelf {};
    direction_t facing {};
  };

  position_t shelf (const Hall&, std::size_t slot);

  // Keep the wings of the parked truck clear. Both ends of a
  // loading walk are on the side where hands can reach the load.
  SiteTrail yard_walk (const MarketDay&,
                       const ConvivialPlacesPlan&,
                       const PlacesPlan&,
                       const PlaceGround&,
                       spatial::PlanFrame truck,
                       plan_position_t from,
                       plan_position_t to);

  // The paths use the actual gates, quay, worktop and terrain. A
  // manifest can still stand even where we cannot stage a safe walk.
  std::vector<Errand> errands (const MarketDay& day,
                               const terrain::RouteGraph& graph,
                               const ConvivialPlacesPlan& built,
                               const PlacesPlan& places,
                               const PlaceGround& land);
}
