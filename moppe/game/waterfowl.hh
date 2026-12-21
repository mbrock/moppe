#pragma once

#include <moppe/game/flocks.hh>

namespace moppe::game::sky {
  void settle_mallards (std::vector<Flock>&,
                        const WorldPlaces&,
                        const WorldGround&,
                        position_t,
                        unsigned);
  constexpr auto paddle_time = 1.4f * u::s;
  Pose swim (const Flock&, int, seconds_t time, seconds_t age);
  void draw_wakes (render::DrawList&,
                   std::span<const Flock>,
                   position_t,
                   plan_extent_t,
                   play_time_t,
                   const std::function<meters_t (position_t)>& level);
}
