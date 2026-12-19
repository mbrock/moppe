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
  void load_fittings (Survey&);
  meters_t store_floor (const game::KalnaSite&, plan_position_t, meters_t);
  std::array<mov::SolidBox, 4> bed_solids (const Survey&);
  std::optional<Bed> surveyed_bed (const Survey&, plan_position_t);

  using YardParts = std::vector<YardPart>;

  // Build once before either host begins its work. Both see the same
  // obstacles, measured beds, water equipment and indexed light study.
  // Mesh storage is transient: upload it, print it, or let it go.
  YardParts prepare_site (Survey&, Shade&, const render::Texture* = nullptr);

  // The measured set is optional. Its rendering geometry alone can be
  // recovered after upload without changing walls or building a second BVH.
  YardParts yard_meshes (const Survey&);
  YardParts yard (Survey&, Shade&, const render::Texture*);
}
