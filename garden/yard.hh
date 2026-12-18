#pragma once

#include "sun.hh"

namespace moppe::garden {
  struct YardPart {
    render::IndexedMesh mesh;
    bool roof = false;
    int leaf = -1;
  };
  game::KalnaSite fittings (const Survey&);

  // Only sites opting into the corresponding measured set use these
  // models. The historical scan is a separate, mutually exclusive layer.
  std::vector<YardPart>
  yard (Survey&, Shade&, const render::Texture* materials);
}
