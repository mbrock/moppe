#ifndef MOPPE_RENDER_FOLIAGE_ATLAS_HH
#define MOPPE_RENDER_FOLIAGE_ATLAS_HH

#include <moppe/render/forest_kinds.hh>

#include <cstdint>
#include <vector>

namespace moppe::render {
  // Deterministic procedural botanical foliage-cluster atlas (4x4 tile grid,
  // one row per foliated species, four botanical spray variants per species):
  //   Row 0: Silver birch (Betula pendula) weeping serrated leaf sprays
  //   Row 1: Norway spruce (Picea abies) feathery comb-like needle boughs
  //   Row 2: Scots pine (Pinus sylvestris) tufted needle rosettes on forks
  //   Row 3: Fell birch (Betula pubescens) compact subalpine leaf clusters
  //
  // Two RGBA8 mipmapped textures with per-tile coverage-preserving alpha mips
  // and edge color dilation:
  //   albedo_mips[lvl]: R=blade shade/veins, G=per-leaf autumn/tip shift,
  //                     B=woody twig mask, A=supersampled silhouette alpha
  //   normal_mips[lvl]: R=tangent nx, G=tangent ny,
  //                     B=local cluster AO, A=subsurface translucency
  struct FoliageAtlas {
    std::uint32_t size = 0;
    std::uint32_t tile_grid = 4;
    std::vector<std::vector<std::uint8_t>> albedo_mips;
    std::vector<std::vector<std::uint8_t>> normal_mips;
  };

  // Returns the atlas row (0..3) for a foliated ForestSpecies.
  std::uint32_t foliage_atlas_row (ForestSpecies species) noexcept;

  // Builds the deterministic 1024x1024 botanical foliage atlas and its full
  // coverage-preserving mipmap pyramid once at startup.
  FoliageAtlas build_foliage_atlas ();
}

#endif
