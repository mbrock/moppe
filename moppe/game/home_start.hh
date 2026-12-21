#pragma once

#include <moppe/game/world_ground.hh>

#include <optional>
#include <span>

namespace moppe::game {
  struct HomeStart {
    plan_position_t bike, feet;
    plan_direction_t out;
  };

  // Walk down the drive from the yard. Leave the bike pointing out, the
  // rider looking back at it and the house, and the junction clear.
  inline std::optional<HomeStart>
  home_start (const WorldGround& ground,
              std::span<const plan_position_t> driveway) {
    if (driveway.size () < 2)
      return {};
    auto next = 2.f * u::m;
    for (auto i = driveway.size () - 1; i > 0; --i) {
      const auto run = driveway[i - 1] - driveway[i];
      const auto len = length (run);
      for (; next < len; next += 1.f * u::m) {
        const auto out = direction_of (run);
        const auto bike = driveway[i] + along (out, next);
        if (length (bike - driveway.front ()) < 8.f * u::m)
          continue;
        const auto clear = [&] (meters_t ahead) {
          return ground.open (
            bike + along (out, ahead), 1.f * u::m, .85f * u::m);
        };
        if (!clear (meters_t {}) || !clear (2.f * u::m) || !clear (4.f * u::m))
          continue;
        const auto d = plan_value (out);
        const auto across = plan_unit_direction (Vec2 (-d[1], d[0]));
        for (auto side : { 1.f * u::m, -1.f * u::m }) {
          const auto feet =
            bike + along (out, 1.4f * u::m) + along (across, side);
          if (ground.open (feet, .6f * u::m, .5f * u::m))
            return HomeStart { bike, feet, out };
        }
      }
      next -= len;
    }
    return {};
  }
}
