#pragma once

#include <moppe/environment.hh>
#include <moppe/shared/season.hh>

#include <atomic>
#include <ctime>
#include <string_view>

namespace moppe::game {
  // The simulation publishes the date to the streamed forest and renderer.
  inline std::atomic<GameDate>& active_date () {
    static std::atomic<GameDate> chosen { [] () -> GameDate {
      if (const char* value = moppe::environment ("MOPPE_SEASON")) {
        const std::string_view name (value);
        if (name == "spring")
          return { 0 };
        if (name == "summer")
          return { 90 };
        if (name == "autumn" || name == "fall")
          return { 180 };
        if (name == "winter")
          return { 270 };
      }
      const auto now = std::time (nullptr);
      const auto* local = std::localtime (&now);
      return local
               ? GameDate::from_month_day (local->tm_mon + 1, local->tm_mday)
               : GameDate { 180 };
    }() };
    return chosen;
  }

  inline GameDate play_date () {
    return active_date ().load (std::memory_order_relaxed);
  }

  inline Season play_season () {
    return play_date ().season ();
  }
}
