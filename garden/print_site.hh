#pragma once

#include "pdf.hh"
#include "survey.hh"

namespace moppe::garden {
  struct YardPart;
}

namespace moppe::garden::sheets {
  // At 1:200, one metre on site occupies five millimetres on paper.
  struct Plot {
    static constexpr float left = 11, top = 29, width = 196, height = 366;
    int denominator = 200;
    float scale = 5;
    bool north_right = false;
    plan_position_t centre;
    explicit Plot (const Survey&);
    pdf::Point at (plan_position_t) const;
    void project (pdf::Book&, const Survey&, std::span<const YardPart>) const;
  };
}
