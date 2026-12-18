#pragma once

#include "survey.hh"

namespace moppe::garden {
  // Ornament the actual leaf triangles so clusters follow the individual
  // specimen, its rotation and its two measured crown radii.
  void draw_orchard (render::DrawList& blossom,
                     render::DrawList& fruit,
                     const Tree& tree,
                     const render::DrawList& leaves);

  void fallen_leaves (render::DrawList&, const Survey&);
}
