#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/render/tree_voxels.hh>

#include <tests/test.hh>

#include <array>
#include <bit>
#include <cmath>
#include <cstring>

namespace {
  using namespace moppe;
  using render::FoliageAtlas;
  using render::ForestSpecies;
  using render::TreeArchetypeLibrary;
  using render::TreeVoxelArchetypeSlice;
  using render::TreeVoxelBrickHeader;
  using render::TreeVoxelCell;
  using render::TreeVoxelLibrary;
  using render::TreeVoxelRayHit;
  using render::UnpackedTreeVoxel;

  constexpr std::array<ForestSpecies, render::forest_species_count>
    voxel_test_species { ForestSpecies::Broadleaf,
                         ForestSpecies::Conifer,
                         ForestSpecies::Pine,
                         ForestSpecies::FellBirch,
                         ForestSpecies::Snag };
}

MOPPE_TEST (tree_voxels_are_bit_identical_across_calls) {
  const TreeArchetypeLibrary arch = render::build_tree_archetypes (3, 3);
  const FoliageAtlas atlas = render::build_foliage_atlas ();
  const TreeVoxelLibrary a = render::build_tree_voxel_bricks (arch, atlas);
  const TreeVoxelLibrary b = render::build_tree_voxel_bricks (arch, atlas);

  MOPPE_CHECK (!a.headers.empty ());
  MOPPE_CHECK (a.headers.size () == b.headers.size ());
  MOPPE_CHECK (a.cells.size () == a.headers.size () * 64u);
  MOPPE_CHECK (a.cells.size () == b.cells.size ());
  MOPPE_CHECK (a.slices.size () ==
               std::size_t (render::forest_species_count) * 3u);
  MOPPE_CHECK (
    std::memcmp (a.headers.data (),
                 b.headers.data (),
                 a.headers.size () * sizeof (TreeVoxelBrickHeader)) == 0);
  MOPPE_CHECK (std::memcmp (a.cells.data (),
                            b.cells.data (),
                            a.cells.size () * sizeof (TreeVoxelCell)) == 0);
}

MOPPE_TEST (tree_voxels_cover_all_species_with_valid_sggx_and_masks) {
  const TreeArchetypeLibrary arch = render::build_tree_archetypes (3, 3);
  const FoliageAtlas atlas = render::build_foliage_atlas ();
  const TreeVoxelLibrary vox = render::build_tree_voxel_bricks (arch, atlas);

  for (const ForestSpecies sp : voxel_test_species) {
    for (std::uint32_t var = 0; var < 3u; ++var) {
      const TreeVoxelArchetypeSlice sl = vox.slice_for (sp, var);
      MOPPE_CHECK (sl.coarse_count >= 1u && sl.coarse_count <= 2u);
      MOPPE_CHECK (sl.fine_count >= 1u && sl.fine_count <= 16u);
      MOPPE_CHECK (sl.coarse_first + sl.coarse_count <= vox.headers.size ());
      MOPPE_CHECK (sl.fine_first + sl.fine_count <= vox.headers.size ());

      auto check_brick_range = [&] (std::uint32_t first, std::uint32_t count) {
        std::uint32_t occupied_total = 0;
        for (std::uint32_t bi = first; bi < first + count; ++bi) {
          const TreeVoxelBrickHeader& h = vox.headers[bi];
          for (int k = 0; k < 4; ++k)
            MOPPE_CHECK (std::isfinite (h.origin_sx[k]));
          MOPPE_CHECK (h.origin_sx[3] > 0.0f);
          MOPPE_CHECK (h.size_occ[0] > 0.0f);
          MOPPE_CHECK (h.size_occ[1] > 0.0f);
          const std::uint32_t occ_lo =
            std::bit_cast<std::uint32_t> (h.size_occ[2]);
          const std::uint32_t occ_hi =
            std::bit_cast<std::uint32_t> (h.size_occ[3]);
          MOPPE_CHECK ((occ_lo | occ_hi) != 0u);

          for (std::uint32_t bit = 0; bit < 64u; ++bit) {
            const bool mask_on = bit < 32u
                                   ? (((occ_lo >> bit) & 1u) != 0u)
                                   : (((occ_hi >> (bit - 32u)) & 1u) != 0u);
            const TreeVoxelCell& raw = vox.cells[std::size_t (bi) * 64u + bit];
            if (!mask_on) {
              MOPPE_CHECK ((raw.word1 & 0xffu) == 0u);
              continue;
            }
            ++occupied_total;
            const UnpackedTreeVoxel u = render::unpack_tree_voxel (raw);
            const magnitude_t nlen =
              length (direction_value (u.sggx_axis)) * one;
            MOPPE_CHECK_NEAR (scalar_value (nlen), 1.0f, 0.03f);
            MOPPE_CHECK (u.sggx_alpha >= 0.08f * proportion[one] &&
                         u.sggx_alpha <= 1.001f * proportion[one]);
            MOPPE_CHECK (u.density > 0.0f * proportion[one] &&
                         u.density <= 1.001f * proportion[one]);
            MOPPE_CHECK (u.ao >= 0.19f * proportion[one] &&
                         u.ao <= 1.001f * proportion[one]);
            MOPPE_CHECK (u.clump_seed >= 0.0f * proportion[one] &&
                         u.clump_seed <= 1.001f * proportion[one]);
            MOPPE_CHECK (u.crown_h >= 0.0f * proportion[one] &&
                         u.crown_h <= 1.001f * proportion[one]);
          }
        }
        return occupied_total;
      };

      const std::uint32_t coarse_occ =
        check_brick_range (sl.coarse_first, sl.coarse_count);
      const std::uint32_t fine_occ =
        check_brick_range (sl.fine_first, sl.fine_count);
      MOPPE_CHECK (coarse_occ >= 4u);
      MOPPE_CHECK (fine_occ >= coarse_occ);
    }
  }
}

MOPPE_TEST (tree_voxels_sggx_projected_area_satisfies_ellipsoid_bounds) {
  const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
  const direction_t side = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
  const direction_t diag =
    unit_direction (normalized (Vec3 (1.0f, 1.0f, 0.0f)));
  const proportion_t flat = 0.25f * proportion[one];
  const proportion_t iso = 1.0f * proportion[one];

  MOPPE_CHECK_NEAR (
    render::sggx_projected_area (up, up, flat).numerical_value_in (one),
    1.0f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    render::sggx_projected_area (side, up, flat).numerical_value_in (one),
    0.25f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    render::sggx_projected_area (diag, up, flat).numerical_value_in (one),
    std::sqrt (0.5f + 0.5f * 0.25f * 0.25f),
    1e-4f);

  MOPPE_CHECK_NEAR (
    render::sggx_projected_area (up, up, iso).numerical_value_in (one),
    1.0f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    render::sggx_projected_area (side, up, iso).numerical_value_in (one),
    1.0f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    render::sggx_projected_area (diag, up, iso).numerical_value_in (one),
    1.0f,
    1e-4f);
}

MOPPE_TEST (tree_voxels_dda_hits_canopy_and_misses_outside_box) {
  const TreeArchetypeLibrary arch = render::build_tree_archetypes (3, 3);
  const FoliageAtlas atlas = render::build_foliage_atlas ();
  const TreeVoxelLibrary vox = render::build_tree_voxel_bricks (arch, atlas);

  const TreeVoxelArchetypeSlice conifer =
    vox.slice_for (ForestSpecies::Conifer, 0);
  MOPPE_CHECK (conifer.coarse_count >= 1u);

  const direction_t along_z = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  const proportion_t half = 0.5f * proportion[one];
  int hits = 0;
  for (std::uint32_t b = 0; b < conifer.coarse_count; ++b) {
    const std::uint32_t bi = conifer.coarse_first + b;
    for (int ry = 0; ry < 4; ++ry) {
      for (int rx = 0; rx < 4; ++rx) {
        const position_t origin =
          position (Vec3 (0.5f + float (rx), 0.5f + float (ry), -2.0f));
        const TreeVoxelRayHit hit =
          render::trace_tree_voxel_brick (vox, bi, origin, along_z, half);
        if (hit.hit) {
          ++hits;
          MOPPE_CHECK (hit.t_hit >= 2.0f * scale_factor[one] &&
                       hit.t_hit <= 6.01f * scale_factor[one]);
          MOPPE_CHECK (hit.transmittance <= 0.5001f * proportion[one]);
          MOPPE_CHECK (hit.voxel.density > 0.0f * proportion[one]);
        }
      }
    }
    const TreeVoxelRayHit miss = render::trace_tree_voxel_brick (
      vox, bi, position (Vec3 (10.0f, 2.0f, -2.0f)), along_z, half);
    MOPPE_CHECK (!miss.hit);
    MOPPE_CHECK_NEAR (miss.transmittance.numerical_value_in (one), 1.0f, 1e-5f);
  }
  MOPPE_CHECK (hits >= 8);

  // Single-prism 2-level hierarchical DDA (8x16x8 fine and 4x8x4 coarse).
  MOPPE_CHECK (vox.tree_headers.size () ==
               std::size_t (render::forest_species_count) * 6u);
  int fine_hits = 0;
  for (int ry = 2; ry < 14; ry += 2) {
    for (int rx = 1; rx < 7; rx += 2) {
      const position_t origin =
        position (Vec3 (0.5f + float (rx), 0.5f + float (ry), -2.0f));
      const TreeVoxelRayHit h = render::trace_tree_voxel_tree (
        vox, conifer.fine_tree_index, origin, along_z, half);
      if (h.hit) {
        ++fine_hits;
        MOPPE_CHECK (h.t_hit >= 2.0f * scale_factor[one] &&
                     h.t_hit <= 10.01f * scale_factor[one]);
        MOPPE_CHECK (h.transmittance <= 0.5001f * proportion[one]);
      }
    }
  }
  MOPPE_CHECK (fine_hits >= 8);
}
