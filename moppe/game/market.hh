#pragma once

#include <moppe/game/harbor.hh>
#include <moppe/game/market_routes.hh>

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace moppe::game {
  struct ConvivialPlacesPlan;

  // A reading of one finished world, shared by its paths, signs,
  // market buildings and travellers. No part of it is baked into land.
  struct MarketDay {
    std::vector<Harbor> ports;
    std::vector<std::string> names;
    std::vector<std::optional<position_t>> doors;
    market::Day traffic;

    void dispatch (const PlacesPlan&,
                   const ConvivialPlacesPlan&,
                   const terrain::RouteGraph&);
    void report () const;
    std::string_view name (std::size_t place) const;

    const Harbor* harbor (std::string_view name = {}) const;
  };

  void sound_harbors (PlacesPlan& places,
                      const terrain::RouteGraph& graph,
                      const PlaceGround& ground,
                      std::span<const std::string> names);
}
