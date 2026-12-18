#pragma once

#include "sun.hh"

#include <moppe/mov/trunk_field.hh>

namespace moppe::garden {
  struct YardPart {
    render::IndexedMesh mesh;
    bool roof = false;
    int leaf = -1;
    bool textured = false;
  };
  game::KalnaSite fittings (const Survey&);
  std::array<mov::SolidBox, 4> bed_solids (const Survey&);
  std::optional<Bed> surveyed_bed (const Survey&, plan_position_t);

  // Only sites opting into the corresponding measured set use these
  // models. The historical scan is a separate, mutually exclusive layer.
  std::vector<YardPart>
  yard (Survey&, Shade&, const render::Texture* materials);
}
