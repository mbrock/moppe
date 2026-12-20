#pragma once

#include <moppe/game/market_walk.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/shared/walker_pose.hh>

#include <functional>
#include <optional>

namespace moppe::game::market {
  // The day book admits orders for 4300 seconds. A new round begins
  // after the last unloading and the local walks home. Like buses, the
  // market keeps running when the player is on the other side of a hill.
  inline constexpr seconds_t round_time = 4500.f * u::s;
  seconds_t phase (play_time_t clock);

  enum class Support { source, hands, table, freight };
  struct Visit {
    WalkerPose walker;
    bool on_deck = false;
    bool greeting = false;
    Support support = Support::source;
    std::optional<SiteFrame> box;
  };

  using GroundLevel = std::function<meters_t (plan_position_t)>;
  // The same instant is used for hands, freight, shadow and a visitor
  // looking up from the bench. No dependence on framerate or camera.
  Visit visit (const MarketDay& day,
               const Errand& e,
               seconds_t now,
               plan_extent_t period,
               const GroundLevel& ground);
}
