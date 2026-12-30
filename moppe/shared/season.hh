#pragma once

namespace moppe::game {
  enum class Season { Spring, Summer, Autumn, Winter };

  // Day zero is March 1, so winter spans December through February.
  struct GameDate {
    int index;

    static constexpr GameDate from_month_day (int month, int day) {
      return { (month + 9) % 12 * 30 + (day > 30 ? 30 : day) - 1 };
    }

    constexpr GameDate after (int days) const {
      return { (index + days % 360 + 360) % 360 };
    }

    constexpr Season season () const {
      return Season (index / 90);
    }

    // Only spring changes the canopy between season boundaries.
    constexpr int foliage_stage () const {
      return season () == Season::Spring ? index : int (season ()) * 90;
    }
  };

  // Northern meteorological seasons, one-based local calendar months.
  constexpr Season season_for_month (int month) noexcept {
    if (month >= 3 && month <= 5)
      return Season::Spring;
    if (month >= 6 && month <= 8)
      return Season::Summer;
    if (month >= 9 && month <= 11)
      return Season::Autumn;
    return Season::Winter;
  }
}
