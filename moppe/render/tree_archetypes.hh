#ifndef MOPPE_RENDER_TREE_ARCHETYPES_HH
#define MOPPE_RENDER_TREE_ARCHETYPES_HH

#include <moppe/gfx/math.hh>
#include <moppe/render/forest_kinds.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace moppe::render {
  // Which structural tissue a vertex belongs to; packed into vertex metadata
  // for bark vs foliage shading and wind response.
  enum class TreePart : std::uint8_t {
    trunk = 0,
    branch = 1,
    foliage = 2,
    foliage_card = 3,
    fruit = 4,
  };

  // Which horizontal length scales a vertex's x and z coordinates at draw
  // time: the trunk's girth (matching the physics collider) or the crown's
  // spread.
  enum class RadialFrame : std::uint8_t { trunk_radius = 0, crown_radius = 1 };

  // Canonical proportions of a species: reference size for sculpting each
  // archetype, trunk girth ratio shared with physics trunk colliders, and
  // open-grown crown start height.
  struct TreeSpeciesProfile {
    meters_t reference_height;
    meters_t reference_crown_radius;
    proportion_t trunk_radius_ratio;
    proportion_t crown_base_ratio;
  };

  inline constexpr std::uint32_t forest_species_count = 7;

  TreeSpeciesProfile tree_species_profile (ForestSpecies species);

  // GPU storage-boundary vertex packed into three vec4 rows (48 bytes) for
  // direct vertex pulling across all NHAL backends:
  //   pos_scale : (x, y, z, radial_frame) -- y in height fractions; x,z in
  //               trunk_radius units (0) or crown_radius units (>= 1). For
  //               foliage_card (part 3), w encodes 1.0 + clump_seed.
  //   norm_ao   : (nx, ny, nz, ao) -- local outward normal and volumetric
  //               canopy ambient occlusion in [0.34..1.0].
  //   uv_meta   : (u, v, flutter, part) -- for bark (part < 1.5), u is
  //               circumferential arc and v is stem height fraction; for
  //               solid foliage (1.5 <= part < 2.5), u is clump seed [0..1]
  //               and v is crown height [0..1]; cards (part 3) use atlas
  //               coordinates. Fruit (part 4) carries skin blush in u.
  struct TreeArchetypeVertex {
    std::array<float, 4> pos_scale;
    std::array<float, 4> norm_ao;
    std::array<float, 4> uv_meta;
  };
  static_assert (sizeof (TreeArchetypeVertex) == 48);

  struct TreeArchetypeSlice {
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    // Trunk, root buttresses, branches and twigs come first so the
    // solid wood can draw with backface culling before the separate
    // pass for two-sided botanical cards.
    std::uint32_t wood_index_count = 0;
  };

  // Centre lines shared by the hero mesh and the soil. All lengths
  // are those of the original specimen, before instance scaling.
  struct TreeRoots {
    struct Segment {
      position_t start, end;
      meters_t base, tip;
    };
    meters_t radius {};
    std::vector<Segment> segments;
  };

  struct TreeArchetypeLibrary {
    std::vector<TreeArchetypeVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::uint32_t variants = 0;
    std::uint32_t tiers = 0;
    // Indexed as (species * variants + variant) * tiers + tier, where tier 0
    // is coarsest (far) and tiers-1 is finest (hero close-up).
    std::vector<TreeArchetypeSlice> slices;
    // One per species and variant. Reuse the stem skeleton and a
    // folded silhouette of the close sprays for the middle distance
    // and near shadows. No extra vertices or impostor textures.
    std::vector<TreeArchetypeSlice> boughs;
    std::vector<TreeRoots> roots;
    // One or two triangles per distant tuft, using only corners of
    // that tuft's folded bough. Like boughs, these are two-sided.
    std::vector<TreeArchetypeSlice> crowns;
    // One per species and variant, for trees within a few steps. A
    // spruce bough is then a woody axis with a spray on every side
    // shoot. Other species repeat their finest tier.
    std::vector<TreeArchetypeSlice> close;

    TreeArchetypeSlice slice_for (ForestSpecies species,
                                  std::uint32_t variant,
                                  std::uint32_t tier) const {
      const std::size_t idx =
        (std::size_t (species) * variants + variant) * tiers + tier;
      return slices[idx];
    }
  };

  // Builds the deterministic, bit-identical library of botanical tree
  // archetypes once at startup for all ForestSpecies, `variants`
  // silhouettes each, across `tiers` coverage-conserving LODs.
  // Single-sided surfaces wind CCW. All indices are 32-bit.
  TreeArchetypeLibrary
  build_tree_archetypes (std::uint32_t variants,
                         std::uint32_t tiers,
                         scale_factor_t growth = 1.f * scale_factor[one]);
}

#endif
