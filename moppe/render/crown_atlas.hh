#ifndef MOPPE_RENDER_CROWN_ATLAS_HH
#define MOPPE_RENDER_CROWN_ATLAS_HH

#include <array>
#include <cstdint>
#include <vector>

namespace moppe::render {
  struct TreeArchetypeLibrary;

  // Four views per stand species, rows in the order of its two-bit code.
  // RG and BA are the side and top projections respectively. Each pair
  // holds coverage and the shade of the sprays multiplied by coverage.
  struct CrownAtlas {
    static constexpr int grid = 4;
    static constexpr int tile = 64;
    static constexpr int size = grid * tile;
    std::array<std::vector<std::uint8_t>, 4> mips;
  };

  CrownAtlas build_crown_atlas (const TreeArchetypeLibrary& lib);
}

#endif
