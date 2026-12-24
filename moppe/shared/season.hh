#pragma once

namespace moppe::game {
  enum class Season { Spring, Summer, Autumn, Winter };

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
