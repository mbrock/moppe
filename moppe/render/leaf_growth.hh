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
    using enum game::Season;
    const auto season = game::play_season ();
    if (season == Winter)
      return {};
    if (season != Spring)
      return 1.f * scale_factor[one];
    static const auto growth = [] () -> scale_factor_t {
      // A staged spring is always mid-April. On the local calendar
      // grow the sprays each day from small buds to the full June size.
      if (!environment ("MOPPE_SEASON")) {
        const auto now = std::time (nullptr);
        if (const auto* d = std::localtime (&now);
            d && game::season_for_month (d->tm_mon + 1) == Spring) {
          const int days = (d->tm_mon - 2) * 31 + d->tm_mday - 1;
          return (.17f + .83f * days / 93.f) * scale_factor[one];
        }
      }
      return .58f * scale_factor[one];
    }();
    return growth;
  }
}
