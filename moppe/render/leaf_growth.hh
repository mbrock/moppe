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
    const auto date = game::play_date ();
    const auto season = date.season ();
    if (season == Winter)
      return {};
    if (season != Spring)
      return 1.f * scale_factor[one];
    return (.17f + .83f * date.index / 90.f) * scale_factor[one];
  }
}
