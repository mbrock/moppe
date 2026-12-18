#pragma once

#include "plan.hh"

namespace moppe::garden {
  // Retained geometry. Rebuild when a proposal changes, never on a walk.
  void draw_planting (render::DrawList&,
                      const Survey&,
                      const Plant&,
                      const render::Texture* materials);
}
