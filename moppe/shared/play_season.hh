#pragma once

#include <moppe/environment.hh>
#include <moppe/shared/season.hh>

#include <atomic>
#include <ctime>
#include <string_view>

namespace moppe::game {
  // Read once. The outfit, sky and streamed forest must agree even if
  // a session runs through midnight on the last day of the season.
  inline std::atomic<Season>& active_season () {
    static std::atomic<Season> chosen { [] {
      if (const char* value = moppe::environment ("MOPPE_SEASON")) {
        const std::string_view name (value);
        if (name == "spring")
          return Season::Spring;
        if (name == "summer")
          return Season::Summer;
        if (name == "autumn" || name == "fall")
          return Season::Autumn;
        if (name == "winter")
          return Season::Winter;
      }
      const auto now = std::time (nullptr);
      const auto* local = std::localtime (&now);
      return local ? season_for_month (local->tm_mon + 1) : Season::Autumn;
    }() };
    return chosen;
  }

  inline Season play_season () {
    return active_season ().load (std::memory_order_relaxed);
  }
}
