// Deterministic 4x4x4 SGGX voxel brick library baked from hero botanical tree
// archetypes (docs/foliage-voxel-lod.md).
#ifndef MOPPE_RENDER_TREE_VOXELS_HH
#define MOPPE_RENDER_TREE_VOXELS_HH

#include <moppe/gfx/math.hh>
#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/tree_archetypes.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace moppe::render {
  // Maximum linear optical thickness (tau per voxel step) encoded in a cell's
  // 8-bit density lane. Beer-Lambert transmittance across local chord dt is
  // exp(-density * voxel_max_tau * sggx_sigma(view) * dt).
  inline constexpr scale_factor_t tree_voxel_max_tau = 4.5f * scale_factor[one];

  // Compact GPU storage-boundary header for one 4x4x4 voxel brick (32 bytes,
  // two vec4 rows):
  //   origin_sx : (min_x, min_y, min_z, size_x) in normalized archetype tree
  //               space (x,z in crown_radius units; y in height fractions).
  //   size_occ  : (size_y, size_z, bit_cast<float>(occ_lo),
  //               bit_cast<float>(occ_hi)) where occ_lo/occ_hi pack the 64-bit
  //               occupancy mask as bit = vx + 4 * vz + 16 * vy.
  struct TreeVoxelBrickHeader {
    std::array<float, 4> origin_sx {};
    std::array<float, 4> size_occ {};
  };
  static_assert (sizeof (TreeVoxelBrickHeader) == 32);

  // Per-voxel optical & SGGX microflake payload (8 bytes = two uint32 words):
  //   word0: [0..7]   sggx principal axis X mapped [-1, 1] -> [0, 255]
  //          [8..15]  sggx principal axis Y mapped [-1, 1] -> [0, 255]
  //          [16..23] sggx principal axis Z mapped [-1, 1] -> [0, 255]
  //          [24..31] sggx roughness/aspect alpha in [0.08, 1.0] -> [0, 255]
  //   word1: [0..7]   linear optical density tau / tree_voxel_max_tau [0..1]
  //          [8..15]  volumetric canopy AO [0..1]
  //          [16..23] clump autumn/variation seed [0..1]
  //          [24..30] crown height fraction [0..1] (7 bits)
  //          [31]     wood/bark flag (1 = wood, 0 = foliage)
  struct TreeVoxelCell {
    std::uint32_t word0 = 0;
    std::uint32_t word1 = 0;
  };
  static_assert (sizeof (TreeVoxelCell) == 8);

  // Single-prism 2-level hierarchical header for one (species, variant, octave)
  // tree volume (32 bytes = two vec4 rows). Lets the GPU render an entire
  // 4x8x4 or 8x16x8 tree inside ONE 6-triangle front-3-face prism with zero
  // intra-tree brick overdraw:
  //   origin_sx : (min_x, min_y, min_z, size_x) in normalized tree space
  //   size_meta : (size_y, size_z, bit_cast<float>(grid_mask),
  //               bit_cast<float>(map_first))
  //   grid_mask : [0..3] bx_count, [4..7] by_count, [8..11] bz_count,
  //               [16..31] 16-bit macro occupancy mask over (bx, bz, by)
  //               bricks.
  struct TreeVoxelTreeHeader {
    std::array<float, 4> origin_sx {};
    std::array<float, 4> size_meta {};
  };
  static_assert (sizeof (TreeVoxelTreeHeader) == 32);

  // Slice of non-empty 4x4x4 bricks belonging to one (species, variant)
  // archetype at two octaves:
  //   coarse : 1x2x1 grid of 4x4x4 bricks (4x8x4 voxels, <= 2 bricks)
  //   fine   : 2x4x2 grid of 4x4x4 bricks (8x16x8 voxels, <= 16 bricks)
  struct TreeVoxelArchetypeSlice {
    std::uint32_t coarse_first = 0;
    std::uint32_t coarse_count = 0;
    std::uint32_t fine_first = 0;
    std::uint32_t fine_count = 0;
    std::uint32_t coarse_tree_index = 0;
    std::uint32_t fine_tree_index = 0;
  };

  struct TreeVoxelLibrary {
    std::uint32_t variants = 0;
    std::vector<TreeVoxelBrickHeader> headers;
    // Dense 64 cells per brick, indexed as brick_index * 64 + bit.
    std::vector<TreeVoxelCell> cells;
    // Two single-prism tree headers per archetype (coarse, fine).
    std::vector<TreeVoxelTreeHeader> tree_headers;
    // Dense macro-brick lookup per tree header; 0xffffffffu marks an empty
    // 4x4x4 sub-brick.
    std::vector<std::uint32_t> brick_map;
    // Indexed as species * variants + variant.
    std::vector<TreeVoxelArchetypeSlice> slices;

    TreeVoxelArchetypeSlice slice_for (ForestSpecies species,
                                       std::uint32_t variant) const {
      return slices[std::size_t (species) * variants + variant];
    }
  };

  // Unpacked typed CPU view of one voxel cell, used by tests and diagnostics.
  struct UnpackedTreeVoxel {
    direction_t sggx_axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    proportion_t sggx_alpha = 1.0f * proportion[one];
    proportion_t density = 0.0f * proportion[one];
    proportion_t ao = 1.0f * proportion[one];
    proportion_t clump_seed = 0.5f * proportion[one];
    proportion_t crown_h = 0.5f * proportion[one];
    bool is_wood = false;
  };

  // Result of tracing a ray through a single 4x4x4 brick in brick-local
  // [0, 4]^3 space (CPU mirror of the GPU Amanatides-Woo DDA shader).
  struct TreeVoxelRayHit {
    bool hit = false;
    std::uint32_t bit = 0;
    scale_factor_t t_hit = 0.0f * scale_factor[one];
    proportion_t transmittance = 1.0f * proportion[one];
    UnpackedTreeVoxel voxel {};
  };

  UnpackedTreeVoxel unpack_tree_voxel (const TreeVoxelCell& cell) noexcept;

  // SGGX directional projected area sigma(dir) for principal axis w_m and
  // roughness/aspect alpha (Heitz et al. 2015).
  proportion_t sggx_projected_area (const direction_t& dir,
                                    const direction_t& axis,
                                    proportion_t alpha) noexcept;

  // CPU mirror of the 4x4x4 bitmask DDA traversal used on the GPU. `origin`
  // is in brick-local [0, 4]^3 grid units (`dir` unit direction); `threshold`
  // in (0, 1] selects stochastic hit acceptance (1 - u).
  TreeVoxelRayHit trace_tree_voxel_brick (
    const TreeVoxelLibrary& lib,
    std::uint32_t brick_index,
    const position_t& origin,
    const direction_t& dir,
    proportion_t threshold = 0.5f * proportion[one]) noexcept;

  // CPU mirror of the single-prism 2-level hierarchical DDA (2x4x2 or 1x2x1
  // macro brick mask -> 4x4x4 voxel mask) in grid-local [0, nx]x[0, ny]x[0, nz]
  // coordinates.
  TreeVoxelRayHit trace_tree_voxel_tree (
    const TreeVoxelLibrary& lib,
    std::uint32_t tree_index,
    const position_t& origin,
    const direction_t& dir,
    proportion_t threshold = 0.5f * proportion[one]) noexcept;

  // Deterministically voxelizes every hero (species, variant) archetype into
  // coarse (4x8x4) and fine (8x16x8) 4x4x4 SGGX voxel bricks, weighting hero
  // foliage cards by the botanical spray atlas alpha.
  TreeVoxelLibrary build_tree_voxel_bricks (const TreeArchetypeLibrary& lib,
                                            const FoliageAtlas& atlas);
}

#endif
