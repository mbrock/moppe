#pragma once

#include "plan.hh"

namespace moppe::garden {
  struct BedFill {
    cubic_meters_t volume {};
    meters_t shallowest {}, deepest {};
  };
  BedFill soil_fill (const Survey&, const Proposal&);

  // A local surface for the surveyed timber beds and their planned peers.
  void draw_soil (render::DrawList&, const Survey&, const Proposal&);
  DisplayColor wet_soil (const Bed&, cubic_meters_t landed);
}
