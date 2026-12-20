#pragma once

#include <moppe/render/tree_archetypes.hh>

#include <array>
#include <vector>

namespace moppe::nhal::world {
  // A plan section in units of trunk radius. The root spread and its
  // signed distances scale together with the actual tree. One small table
  // serves every instance of the same botanical variant in the window.
  struct RootField {
    using Lane = std::array<float, 4>;
    static constexpr int side = 96;

    explicit RootField (const render::TreeRoots& roots);
    scale_factor_t extent {};
    scale_factor_t reach {};
    std::vector<Lane> rows;
  };
}
