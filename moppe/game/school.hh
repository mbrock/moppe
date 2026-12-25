#pragma once
#include <moppe/game/places.hh>

namespace moppe::game {
  inline const Building* school_at (const PlacesPlan& plan) {
    const Building* spare = nullptr;
    int kept = 0;
    for (const auto& farm : plan.farms)
      if (!farm.ruined)
        for (const auto& b : farm.buildings)
          if (b.kind == Building::Kind::barn) {
            if (!farm.kept)
              return &b;
            ++kept;
            spare = &b;
          }
    return kept > 1 ? spare : nullptr;
  }
}
