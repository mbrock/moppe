#pragma once

#include <moppe/game/harbor.hh>

#include <span>
#include <string_view>
#include <vector>

namespace moppe::game {
  // A reading of one finished world, shared by its paths, signs,
  // market buildings and travellers. No part of it is baked into land.
  struct MarketDay {
    std::vector<Harbor> ports;

    const Harbor* harbor (std::string_view name = {}) const;
  };

  void sound_harbors (PlacesPlan& places,
                      const terrain::RouteGraph& graph,
                      const PlaceGround& ground,
                      std::span<const std::string> names);
}
