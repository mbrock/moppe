#ifndef MOPPE_GAME_OAK_PLACEMENT_HH
#define MOPPE_GAME_OAK_PLACEMENT_HH

#include <moppe/game/forest_plan.hh>

namespace moppe::game {
  inline constexpr std::optional<ForestForm> oak_form = ForestForm::Oak;

  inline bool place_oak (map::ForestCover cover,
                         map::GrazingPressure grazing,
                         meters_t verge,
                         proportion_t draw) {
    constexpr auto closed = 0.65f * map::forest_cover[one];
    constexpr auto pasture = 0.08f * map::grazing_pressure[one];
    constexpr auto margin = 7.0f * u::m;
    constexpr auto remnant = 0.006f * proportion[one];
    constexpr auto edge = 0.06f * proportion[one];
    constexpr auto pasture_edge = 0.22f * proportion[one];
    if (cover > closed)
      return draw < remnant;
    return draw < (grazing > pasture || verge < margin ? pasture_edge : edge);
  }
}

#endif
