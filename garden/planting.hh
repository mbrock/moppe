#pragma once

#include "plan.hh"

namespace moppe::garden {
  // Visual stages for a typical growing season. These never feed the
  // measured light study, the water balance or the saved planting.
  enum class Stage { resting, seedling, flowering, ripe, foliage };
  Stage crop_stage (Crop, unsigned month);
  void draw_crops (render::DrawList&, const Survey&, const Proposal&, Stage);

  // Permanent bed frames, paths and other retained garden furniture.
  void draw_planting (render::DrawList&,
                      const Survey&,
                      const Proposal&,
                      const render::Texture* materials);
}
