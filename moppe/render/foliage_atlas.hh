#ifndef MOPPE_RENDER_FOLIAGE_ATLAS_HH
#define MOPPE_RENDER_FOLIAGE_ATLAS_HH

#include <moppe/render/tree_archetypes.hh>

#include <cstdint>
#include <vector>

namespace moppe::render {
  // One row per living species, as in forest.lisp's spray-grid.
  inline constexpr auto foliage_grid = forest_species_count - 1u;
  inline constexpr auto foliage_tile = 256u;
  // Single spruce shoots at twice that detail, for trees close enough to
  // show their needles. Both atlases are equally wide, since the shader
  // picks a mip from the width. The last row hangs in combs.
  inline constexpr auto shoot_grid = foliage_grid / 2u;
  inline constexpr auto shoot_tile = foliage_tile * 2u;
  inline constexpr auto comb_row = shoot_grid - 1u;

  // Deterministic botanical foliage clusters:
  //   Row 0: Silver birch (Betula pendula) weeping serrated leaf sprays
  //   Row 1: Norway spruce (Picea abies) feathery comb-like needle boughs
  //   Row 2: Scots pine (Pinus sylvestris) tufted needle rosettes on forks
  //   Row 3: Fell birch (Betula pubescens) compact subalpine leaf clusters
  //   Row 4: Pedunculate oak (Quercus robur) lobed leaves on short spurs
  //   Row 5: Apple (Malus domestica) rosettes with spring blossom
  //
  // Two RGBA8 mipmapped textures with per-tile coverage-preserving alpha mips
  // and edge color dilation:
  //   albedo_mips[lvl]: R=blade shade/veins, G=per-leaf autumn/tip shift,
  //                     B=woody twig mask, A=supersampled silhouette alpha
  //   normal_mips[lvl]: R=tangent nx, G=tangent ny,
  //                     B=local cluster AO, A=subsurface translucency
  struct FoliageAtlas {
    std::uint32_t size = 0;
    std::uint32_t tile_grid = foliage_grid;
    std::vector<std::vector<std::uint8_t>> albedo_mips;
    std::vector<std::vector<std::uint8_t>> normal_mips;
  };

  // Returns the atlas row for a foliated ForestSpecies.
  std::uint32_t foliage_atlas_row (ForestSpecies species) noexcept;

  // Builds the deterministic botanical foliage atlas and its full
  // coverage-preserving mipmap pyramid once at startup.
  FoliageAtlas build_foliage_atlas ();
  FoliageAtlas build_shoot_atlas ();
}

#endif
