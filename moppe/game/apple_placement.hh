#ifndef MOPPE_GAME_APPLE_PLACEMENT_HH
#define MOPPE_GAME_APPLE_PLACEMENT_HH

#include <moppe/game/forest_plan.hh>
#include <moppe/game/places.hh>
#include <moppe/terrain/torus.hh>

#include <array>

namespace moppe::game {
  inline constexpr std::optional<ForestForm> apple_form = ForestForm::Apple;

  inline bool wild_apple (map::ForestCover cover,
                          map::GrazingPressure grazing,
                          proportion_t draw) {
    constexpr auto meadow = 0.32f * map::forest_cover[one];
    constexpr auto escape = 0.014f * proportion[one];
    return cover < meadow && grazing > 0.04f * map::grazing_pressure[one] &&
           draw < escape;
  }

  // One garden tree beside the house and two short rows behind it. Keep
  // the positions tied to the house, even across the world's seam.
  inline auto garden_sites (const Building& house, plan_extent_t period) {
    const auto& f = direction_value (house.forward);
    const auto side = plan_unit_direction (Vec2 (-f[2], f[0]));
    const auto at = [&] (meters_t across, meters_t back) {
      return terrain::wrap (plan (house.at) + along (side, across) -
                              plan (along (house.forward, back)),
                            period);
    };
    constexpr auto pitch = 8.0f * u::m;
    constexpr auto first_row = 15.0f * u::m;
    std::array<plan_position_t, 7> sites;
    sites[0] = at (12.0f * u::m, 0.0f * u::m);
    for (int i = 0; i < 6; ++i)
      sites[i + 1] = at ((i % 3 - 1) * pitch, first_row + (i / 3) * pitch);
    return sites;
  }
}

#endif
