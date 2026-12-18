#pragma once

#include "survey.hh"

namespace moppe::garden {
  struct Transect {
    plan_position_t from, to;
    proportion_t station = .5f * proportion[one];
    plan_position_t marker () const {
      return from + (to - from) * station.numerical_value_in (one);
    }
  };

  // Elevations here include the survey datum. The ruler follows bare ground,
  // independently of the crops, board tops and other objects under the cursor.
  struct Section {
    struct Point {
      plan_position_t at;
      meters_t offset, elevation;
    };
    std::vector<Point> points;
    meters_t low {}, high {}, run {}, surface {}, rise {};
    grade_t slope {};
    fs::path save (const Survey&, const fs::path& directory) const;
  };
  Section section (const Survey&, plan_position_t from, plan_position_t to);

  struct Contour {
    plan_position_t a, b;
    meters_t elevation;
    bool major;
  };
  inline constexpr auto contour_step = .25f * u::m;
  std::vector<Contour> contours (const Survey&);
}
