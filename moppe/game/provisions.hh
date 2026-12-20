#pragma once

#include <moppe/game/market_walk.hh>

#include <optional>
#include <vector>

namespace moppe::game::market {
  // The keeper passes within arm's reach of the open side on the
  // way to market. Meet is measured on the public service clock.
  struct Cupboard {
    SiteFrame shelf;
    meters_t station {};
    seconds_t meet {};
  };

  // One walk from a public table to a shelter. The two orders can
  // come from different places, on entirely different vehicles.
  struct Provisions {
    std::size_t hall {}, delivery {};
    std::optional<std::size_t> second;
    // When present the parcel travels in this supplier's actual box.
    std::optional<std::size_t> errand;
    SiteFrame table, fire;
    SiteTrail walk;
    std::vector<SiteTrail> detours;
    std::vector<meters_t> stations;
    seconds_t ready {}, leave_fire {}, at_table {}, leave_table {}, home {};
    seconds_t second_ready {};
    bool remembered = false;
    std::optional<Cupboard> cupboard;
  };

  std::vector<Provisions> provisions (const MarketDay&,
                                      const terrain::RouteGraph&,
                                      const ConvivialPlacesPlan&,
                                      const PlacesPlan&,
                                      const PlaceGround&);

  // The mapped trail goes right through the centres of village and
  // fire. Find the actual walk between them, including both yards.
  bool reach_shelter (Provisions&,
                      const MarketDay&,
                      const terrain::RouteGraph&,
                      const ConvivialPlacesPlan&,
                      const PlacesPlan&,
                      const PlaceGround&);
}
