#ifndef MOPPE_RENDER_APPLE_HH
#define MOPPE_RENDER_APPLE_HH

#include <moppe/environment.hh>
#include <moppe/shared/play_season.hh>

namespace moppe::render {
  using AppleSeason = game::Season;

  inline AppleSeason apple_season () {
    const char* value = environment ("MOPPE_APPLE_SEASON");
    if (!value)
      return game::play_season ();
    const std::string_view season = value;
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
