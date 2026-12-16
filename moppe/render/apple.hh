#ifndef MOPPE_RENDER_APPLE_HH
#define MOPPE_RENDER_APPLE_HH

#include <moppe/environment.hh>

namespace moppe::render {
  // Moppe stands at the autumn equinox. Stage the same orchard at other
  // points in the year without moving its trees or changing their wood.
  enum class AppleSeason { Spring, Summer, Autumn, Winter };

  inline AppleSeason apple_season () {
    const char* value = environment ("MOPPE_APPLE_SEASON");
    const std::string_view season = value ? value : "";
    if (season == "spring")
      return AppleSeason::Spring;
    if (season == "summer")
      return AppleSeason::Summer;
    if (season == "winter")
      return AppleSeason::Winter;
    return AppleSeason::Autumn;
  }
}

#endif
