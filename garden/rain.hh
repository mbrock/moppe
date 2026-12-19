#pragma once

#include "plan.hh"

namespace moppe::garden {
  struct RainTrial {
    meters_t rain = .010f * u::m;
    proportion_t efficiency = .80f * proportion[one];
    bool half = false;
    int source = -1; // Nearest eave unless a particular roof is selected.
    int target = 0;  // 0 shares the water evenly across all raised beds.
  };

  // One alternative at a time. The trial starts with an empty cylinder.
  // Never count the same roof again for a second proposal in the layout.
  struct Catchment {
    std::string roof;
    static constexpr auto brim = .95f * proportion[one];
    position_t eave, rim;
    std::array<position_t, 4> corners;
    square_meters_t area {}, base {};
    meters_t run {}, fall {}, waterline {};
    cubic_meters_t capacity {}, incoming {}, overflow {}, retained {},
      drawable {};
  };
  int roof_count (const Survey&, const Plan&);
  Catchment catchment (const Survey&,
                       const Proposal&,
                       const RainTrial&,
                       const Plan& = {});

  struct BedArea {
    int count = 0;
    square_meters_t soil {};
    std::optional<Proposal> chosen;
  };
  BedArea
  watering_area (const Survey&, const Shade&, const Plan&, int target = 0);

  struct Gravity {
    meters_t head {}, run {};
    cubic_meters_t limit {};
  };
  Gravity gravity_limit (const Survey&,
                         const Proposal& barrel,
                         const Catchment&,
                         const Proposal& bed);
}
