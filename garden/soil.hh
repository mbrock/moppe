#pragma once

#include "plan.hh"

namespace moppe::garden {
  // A local surface for the surveyed timber beds and their planned peers.
  void draw_soil (render::DrawList&, const Survey&, const Plant&);
  DisplayColor wet_soil (const Bed&, cubic_meters_t landed);
}
