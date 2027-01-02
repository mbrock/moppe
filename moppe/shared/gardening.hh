#pragma once

#include <moppe/shared/game_clock.hh>

#include <algorithm>
#include <cstdint>

namespace moppe::garden {
  enum class Crop { soil, greens, carrots, tomatoes, berries, sisters };
  enum class Care { water, growing, harvest };

  // One planted bed. A dose lasts until picking; mulch carries part of
  // that dose into the next crop. This is play time, not a soil forecast.
  struct CropBed {
    static constexpr auto dose = .00014f * u::m * u::m * u::m;
    Crop crop;
    meters_t mulch {};
    proportion_t ripe = .12f * proportion[one];
    cubic_meters_t moisture {};
    std::uint32_t harvests = 0;
    game::play_time_t watering = game::play_time (-100.);
    game::play_time_t picked = game::play_time (-100.);

    Care care () const {
      if (ripe >= 1.f * proportion[one])
        return Care::harvest;
      return moisture >= dose ? Care::growing : Care::water;
    }

    void wet (cubic_meters_t amount) {
      moisture = std::min (dose, moisture + amount);
    }

    void grow (seconds_t elapsed) {
      if (care () == Care::growing)
        ripe = std::min (1.f * proportion[one],
                         ripe + scalar_value (elapsed / (90.f * u::s)) *
                                  proportion[one]);
    }

    bool tend (Care action, game::play_time_t now) {
      if (action != care () || action == Care::growing)
        return false;
      if (action == Care::water) {
        wet (dose);
        watering = now;
      } else {
        ++harvests;
        ripe = .12f * proportion[one];
        moisture = dose * std::min (.8f, scalar_value (mulch / (.1f * u::m)));
        picked = now;
      }
      return true;
    }
  };
}
