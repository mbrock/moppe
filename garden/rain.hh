#pragma once

#include "plan.hh"

namespace moppe::garden {
  struct RainTrial {
    meters_t rain = .010f * u::m;
    proportion_t efficiency = .80f * proportion[one];
    bool half = false;
    int target = 0; // 0 shares the water evenly across all raised beds.
  };

  // One alternative at a time. The trial starts with an empty cylinder.
  // Never count the same roof again for a second proposal in the layout.
  struct Catchment {
    static constexpr auto roof_length = 6.058f * u::m;
    static constexpr auto roof_width = 2.438f * u::m;
    static constexpr auto brim = .95f * proportion[one];
    position_t eave, rim;
    std::array<position_t, 4> corners;
    square_meters_t area {}, base {};
    meters_t run {}, fall {}, waterline {};
    cubic_meters_t capacity {}, incoming {}, overflow {}, retained {},
      drawable {};
  };
  Catchment catchment (const Survey&, const Plant&, const RainTrial&);

  struct BedArea {
    int count = 0;
    square_meters_t soil {};
    std::optional<Plant> chosen;
  };
  BedArea
  watering_area (const Survey&, const Shade&, const Plan&, int target = 0);

  struct Gravity {
    meters_t head {}, run {};
    cubic_meters_t limit {};
  };
  Gravity gravity_limit (const Survey&,
                         const Plant& barrel,
                         const Catchment&,
                         const Plant& bed);
}
