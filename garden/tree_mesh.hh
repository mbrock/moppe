#pragma once

#include "survey.hh"

#include <moppe/render/renderer.hh>

namespace moppe::garden {
  struct Canopy {
    Tree tree;
    render::MeshPtr leaves, blossom, fruit;
  };

  struct TreeMeshes {
    std::vector<Canopy> local;
    render::MeshPtr trunks, canopy, far_trunks, far_canopy;
    // Keep distant stands visible in winter without one draw per tree.
    render::MeshPtr needles;
    void load (render::Renderer&, const Survey&);
  };

  // A proposal and its eventual permanent tree have the same silhouette.
  Canopy plant_tree (render::Renderer&, const Tree&, render::DrawList& wood);
}
