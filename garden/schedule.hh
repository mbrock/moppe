#pragma once

#include "access.hh"

namespace moppe::garden {
  // Common item numbers and access estimates for the site, water and
  // schedule sheets. Keep the results after releasing the walking grid.
  struct Schedule {
    struct Row {
      Proposal p;
      std::string id;
      bool fixed;
      std::optional<meters_t> gate, tap;
    };
    std::vector<Row> rows;
    HoseStudy reach;
    plan_position_t origin;
    Station other;
    std::optional<Trip> to_pin, to_tap;

    Schedule (const Survey&,
              const Shade&,
              const Plan&,
              const game::Waterworks&,
              plan_position_t sensor);
  };
}
