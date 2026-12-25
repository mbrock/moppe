#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/render/forest_kinds.hh>
#include <moppe/shared/play_season.hh>

namespace moppe::render {
  constexpr bool sheds_leaves (ForestSpecies tree) {
    using enum ForestSpecies;
    // Apple has its own seasonal model, including fruit and blossoms.
    return tree == Broadleaf || tree == FellBirch || tree == Oak;
  }

  inline scale_factor_t leaf_growth () {
    static const auto growth = [] () -> scale_factor_t {
      using enum game::Season;
      if (game::play_season () == Winter)
        return {};
      if (game::play_season () != Spring)
        return 1.f * scale_factor[one];
      // A staged spring is always mid-April. On the local calendar
      // grow the sprays each day from small buds to the full June size.
      if (!environment ("MOPPE_SEASON")) {
        const auto now = std::time (nullptr);
        if (const auto* d = std::localtime (&now)) {
          const int days = (d->tm_mon - 2) * 31 + d->tm_mday - 1;
          return (.17f + .83f * days / 93.f) * scale_factor[one];
        }
      }
      return .58f * scale_factor[one];
    }();
    return growth;
  }
}
