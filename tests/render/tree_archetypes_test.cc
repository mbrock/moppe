#include <moppe/gfx/math.hh>
#include <moppe/render/apple.hh>
#include <moppe/render/canopy_visibility.hh>
#include <moppe/render/crown_atlas.hh>
#include <moppe/render/flower_meshes.hh>
#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/spray_lod.hh>
#include <moppe/render/tree_archetypes.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace {
  using namespace moppe;
  using render::ForestSpecies;
  using render::TreeArchetypeLibrary;
  using render::TreeArchetypeSlice;
  using render::TreeArchetypeVertex;

  constexpr std::array<ForestSpecies, render::forest_species_count>
    all_species { ForestSpecies::Broadleaf, ForestSpecies::Conifer,
                  ForestSpecies::Pine,      ForestSpecies::FellBirch,
                  ForestSpecies::Snag,      ForestSpecies::Oak,
                  ForestSpecies::Apple };
}

MOPPE_TEST (winter_keeps_needles_and_bare_branches) {
  const auto winter = render::build_tree_archetypes (1, 3, {});
  const auto summer = render::build_tree_archetypes (1, 3);
  for (auto species : { ForestSpecies::Broadleaf,
                        ForestSpecies::FellBirch,
                        ForestSpecies::Oak,
                        ForestSpecies::Conifer,
                        ForestSpecies::Pine }) {
    const auto i = std::size_t (species);
    const auto& bare = winter.slices[i * 3 + 2];
    const auto& full = summer.slices[i * 3 + 2];
    MOPPE_CHECK (bare.wood_index_count == full.wood_index_count);
    MOPPE_CHECK (full.index_count > full.wood_index_count);
    if (species == ForestSpecies::Conifer || species == ForestSpecies::Pine)
      MOPPE_CHECK (bare.index_count == full.index_count);
    else {
      MOPPE_CHECK (bare.index_count == bare.wood_index_count);
      MOPPE_CHECK (winter.crowns[i].index_count ==
                   winter.crowns[i].wood_index_count);
    }
  }
}

MOPPE_TEST (tree_archetypes_are_bit_identical_across_calls) {
  const TreeArchetypeLibrary a = render::build_tree_archetypes (3, 3);
  const TreeArchetypeLibrary b = render::build_tree_archetypes (3, 3);
  MOPPE_CHECK (a.vertices.size () == b.vertices.size ());
  MOPPE_CHECK (a.indices == b.indices);
  MOPPE_CHECK (a.slices.size () ==
               std::size_t (render::forest_species_count) * 9);
  MOPPE_CHECK (
    std::memcmp (a.vertices.data (),
                 b.vertices.data (),
                 a.vertices.size () * sizeof (TreeArchetypeVertex)) == 0);
}

MOPPE_TEST (close_spruces_part_their_boughs_into_twigs) {
  const TreeArchetypeLibrary lib = render::build_tree_archetypes (3, 3);
  MOPPE_CHECK (lib.close.size () * 3u == lib.slices.size ());
  const auto cards = [] (const TreeArchetypeSlice& slice) {
    return slice.index_count - slice.wood_index_count;
  };
  for (std::size_t i = 0; i < lib.close.size (); ++i) {
    const TreeArchetypeSlice& close = lib.close[i];
    const TreeArchetypeSlice& finest = lib.slices[i * 3u + 2u];
    MOPPE_CHECK (close.wood_index_count <= close.index_count);
    MOPPE_CHECK (close.first_index + close.index_count <= lib.indices.size ());
    if (all_species[i / 3u] == ForestSpecies::Conifer) {
      MOPPE_CHECK (cards (close) > 4u * cards (finest));
      MOPPE_CHECK (close.wood_index_count > finest.wood_index_count);
    } else
      MOPPE_CHECK (close.first_index == finest.first_index);
  }
}

MOPPE_TEST (tree_archetypes_fit_uint32_with_valid_normals_and_bounds) {
  const TreeArchetypeLibrary lib = render::build_tree_archetypes (3, 3);
  MOPPE_CHECK (!lib.vertices.empty ());
  MOPPE_CHECK (lib.vertices.size () < 250000u);

  for (const TreeArchetypeVertex& v : lib.vertices) {
    for (int i = 0; i < 4; ++i) {
      MOPPE_CHECK (std::isfinite (v.pos_scale[i]));
      MOPPE_CHECK (std::isfinite (v.norm_ao[i]));
      MOPPE_CHECK (std::isfinite (v.uv_meta[i]));
    }
    const magnitude_t normal_len =
      std::sqrt (v.norm_ao[0] * v.norm_ao[0] + v.norm_ao[1] * v.norm_ao[1] +
                 v.norm_ao[2] * v.norm_ao[2]) *
      one;
    MOPPE_CHECK_NEAR (scalar_value (normal_len), 1.0f, 0.01f);
    const proportion_t ao = v.norm_ao[3] * proportion[one];
    const proportion_t flutter = v.uv_meta[2] * proportion[one];
    MOPPE_CHECK (ao >= 0.34f * proportion[one] &&
                 ao <= 1.001f * proportion[one]);
    MOPPE_CHECK (flutter >= 0.0f * proportion[one] &&
                 flutter <= 1.001f * proportion[one]);
  }

  for (const ForestSpecies sp : all_species) {
    const render::TreeSpeciesProfile profile =
      render::tree_species_profile (sp);
    MOPPE_CHECK (profile.reference_height > 3.0f * u::m);
    MOPPE_CHECK (profile.reference_crown_radius > 1.5f * u::m);
    MOPPE_CHECK (profile.trunk_radius_ratio > 0.005f * proportion[one]);

    for (std::uint32_t var = 0; var < 3; ++var) {
      std::uint32_t prev_count = 0;
      for (std::uint32_t tier = 0; tier < 3; ++tier) {
        const TreeArchetypeSlice slice = lib.slice_for (sp, var, tier);
        MOPPE_CHECK (slice.index_count > 0);
        MOPPE_CHECK (slice.index_count % 3 == 0);
        // Finer LOD tiers strictly add geometric detail.
        MOPPE_CHECK (slice.index_count > prev_count);
        prev_count = slice.index_count;

        meters_t y_min = 100.0f * u::m;
        meters_t y_max = -100.0f * u::m;
        bool fruit = false;
        for (std::uint32_t k = 0; k < slice.index_count; k += 3) {
          const std::uint32_t ia = lib.indices[slice.first_index + k];
          const std::uint32_t ib = lib.indices[slice.first_index + k + 1];
          const std::uint32_t ic = lib.indices[slice.first_index + k + 2];
          MOPPE_CHECK (ia < lib.vertices.size ());
          MOPPE_CHECK (ib < lib.vertices.size ());
          MOPPE_CHECK (ic < lib.vertices.size ());
          MOPPE_CHECK (ia != ib && ib != ic && ia != ic);
          if (lib.vertices[ia].uv_meta[3] == float (render::TreePart::fruit)) {
            MOPPE_CHECK (k < slice.wood_index_count);
            fruit = true;
          }
          for (std::uint32_t id : { ia, ib, ic }) {
            const meters_t y =
              profile.reference_height * lib.vertices[id].pos_scale[1];
            y_min = std::min (y_min, y);
            y_max = std::max (y_max, y);
          }
        }
        const auto season = render::apple_season ();
        MOPPE_CHECK (fruit == (sp == ForestSpecies::Apple && tier == 2 &&
                               (season == render::AppleSeason::Summer ||
                                season == render::AppleSeason::Autumn)));
        // Every tree roots below ground and reaches near its nominal height.
        MOPPE_CHECK (y_min < 0.0f * u::m);
        MOPPE_CHECK (y_max > profile.reference_height * 0.85f);
        MOPPE_CHECK (y_max < profile.reference_height * 1.38f);
      }
    }
  }
}

MOPPE_TEST (tree_boughs_preserve_the_same_sprays_and_stems) {
  const auto lib = render::build_tree_archetypes (3, 3);
  MOPPE_CHECK (lib.boughs.size () ==
               render::forest_species_count * lib.variants);

  MOPPE_CHECK (lib.crowns.size () == lib.boughs.size ());

  // The atlas cuts holes in the close sprays. Their opaque triangles
  // should keep roughly a quarter of the uncut area, across species
  // and variants, including spruces with different topology.
  auto area = [&] (TreeArchetypeSlice s, render::TreeSpeciesProfile tree) {
    auto point = [&] (std::uint32_t k) {
      auto i = lib.indices.at (s.first_index + k);
      const auto& v = lib.vertices.at (i);
      MOPPE_CHECK (v.uv_meta[3] > 2.5f);
      const auto& p = v.pos_scale;
      return Vec3 (p[0] * meters_value (tree.reference_crown_radius),
                   p[1] * meters_value (tree.reference_height),
                   p[2] * meters_value (tree.reference_crown_radius));
    };
    struct Area {
      square_meters_t total {};
      std::array<square_meters_t, 3> projected {};
    };
    Area result;
    for (auto k = s.wood_index_count; k < s.index_count; k += 3) {
      const auto a = point (k);
      const auto n = cross (point (k + 1) - a, point (k + 2) - a);
      result.total += 0.5f * length (n) * u::m * u::m;
      for (int axis = 0; axis < 3; ++axis)
        result.projected[axis] += 0.5f * std::abs (n[axis]) * u::m * u::m;
    }
    return result;
  };

  for (const auto sp : all_species) {
    for (std::uint32_t v = 0; v < lib.variants; ++v) {
      const auto hero = lib.slice_for (sp, v, lib.tiers - 1);
      const auto stem = lib.slice_for (sp, v, 0);
      const auto index = std::size_t (sp) * lib.variants + v;
      const auto mid = lib.boughs.at (index);
      const auto far = lib.crowns.at (index);
      MOPPE_CHECK (5 * mid.index_count < hero.index_count);
      MOPPE_CHECK (far.index_count <= mid.index_count);
      auto check_subset = [&] (TreeArchetypeSlice child,
                               TreeArchetypeSlice parent) {
        MOPPE_CHECK (child.index_count % 3 == 0);
        MOPPE_CHECK (child.wood_index_count == stem.wood_index_count);
        MOPPE_CHECK (child.index_count >= child.wood_index_count);
        const auto begin = lib.indices.begin () + parent.first_index;
        const auto end = begin + parent.index_count;
        for (std::uint32_t k = 0; k < child.index_count; ++k) {
          const auto i = lib.indices.at (child.first_index + k);
          if (k < child.wood_index_count) {
            MOPPE_CHECK (i == lib.indices.at (stem.first_index + k));
          } else {
            MOPPE_CHECK (std::find (begin + parent.wood_index_count, end, i) !=
                         end);
          }
        }
      };
      check_subset (mid, hero);
      check_subset (far, mid);
      if (sp == ForestSpecies::Snag ||
          (sp == ForestSpecies::Apple &&
           render::apple_season () == render::AppleSeason::Winter)) {
        MOPPE_CHECK (hero.index_count == hero.wood_index_count);
        MOPPE_CHECK (mid.index_count == mid.wood_index_count);
      } else {
        const auto tree = render::tree_species_profile (sp);
        const auto card = area (hero, tree);
        const auto folded = area (mid, tree);
        const auto crown = area (far, tree);
        MOPPE_CHECK (folded.total > 0.15f * card.total);
        MOPPE_CHECK (folded.total < 0.35f * card.total);
        // Keep the side profile and the view from overhead. Matching
        // total area alone allows a whole crown to vanish edge-on.
        for (int axis = 0; axis < 3; ++axis) {
          MOPPE_CHECK (crown.projected[axis] > 0.70f * folded.projected[axis]);
          MOPPE_CHECK (crown.projected[axis] < 1.30f * folded.projected[axis]);
        }
      }
    }
  }
}

MOPPE_TEST (stand_crowns_preserve_both_projections_at_every_mip) {
  const auto lib = render::build_tree_archetypes (3, 3);
  const auto atlas = render::build_crown_atlas (lib);
  MOPPE_CHECK (atlas.mips == render::build_crown_atlas (lib).mips);

  int tile = atlas.tile;
  for (const auto& image : atlas.mips) {
    const int size = tile * atlas.grid;
    MOPPE_CHECK (image.size () == std::size_t (size * size * 4));
    for (int y = 0; y < size; y += tile) {
      for (int x = 0; x < size; x += tile) {
        for (int channel : { 0, 2 }) {
          std::uint32_t mass = 0;
          std::uint32_t light = 0;
          for (int j = 0; j < tile; ++j) {
            for (int i = 0; i < tile; ++i) {
              const int k = ((y + j) * size + x + i) * 4 + channel;
              // Exposure must stay premultiplied across the ragged edge.
              MOPPE_CHECK (image[k + 1] <= image[k]);
              if (tile == atlas.tile &&
                  (i == 0 || j == 0 || i == tile - 1 || j == tile - 1))
                MOPPE_CHECK (image[k] == 0);
              mass += image[k];
              light += image[k + 1];
            }
          }
          // Avoid empty profiles, solid rectangles and all-black masks.
          const auto solid = std::uint32_t (tile * tile * 255);
          MOPPE_CHECK (mass > solid / 5 && mass < 3 * solid / 4);
          MOPPE_CHECK (light > mass / 4 && light < 3 * mass / 4);
        }
      }
    }
    tile /= 2;
  }
}

MOPPE_TEST (tree_archetypes_compute_volumetric_canopy_occlusion) {
  const TreeArchetypeLibrary lib = render::build_tree_archetypes (3, 3);
  for (const ForestSpecies sp : { ForestSpecies::Broadleaf,
                                  ForestSpecies::Conifer,
                                  ForestSpecies::Pine,
                                  ForestSpecies::FellBirch }) {
    const TreeArchetypeSlice hero = lib.slice_for (sp, 0, 2);
    proportion_t min_ao = 1.0f * proportion[one];
    proportion_t max_ao = 0.0f * proportion[one];
    for (std::uint32_t k = 0; k < hero.index_count; ++k) {
      const TreeArchetypeVertex& v =
        lib.vertices[lib.indices[hero.first_index + k]];
      if (v.uv_meta[3] > 1.5f) {
        const proportion_t ao = v.norm_ao[3] * proportion[one];
        min_ao = std::min (min_ao, ao);
        max_ao = std::max (max_ao, ao);
      }
    }
    // Crown interiors carry genuine shade while outer tips stay sunlit.
    MOPPE_CHECK (min_ao < 0.72f * proportion[one]);
    MOPPE_CHECK (max_ao > 0.86f * proportion[one]);
    MOPPE_CHECK (max_ao - min_ao > 0.22f * proportion[one]);
  }
}

MOPPE_TEST (foliage_atlas_is_deterministic_and_preserves_mip_coverage) {
  const render::FoliageAtlas a = render::build_foliage_atlas ();
  const render::FoliageAtlas b = render::build_foliage_atlas ();
  MOPPE_CHECK (a.size == a.tile_grid * 256u);
  MOPPE_CHECK (a.tile_grid == render::forest_species_count - 1u);
  MOPPE_CHECK (a.albedo_mips.size () >= 9u);
  MOPPE_CHECK (a.albedo_mips == b.albedo_mips);
  MOPPE_CHECK (a.normal_mips == b.normal_mips);

  // Every species row must have airy
  // coverage between 20% and 82% at mip 0 and stay within 15% at mip 3.
  auto row_cov = [&] (std::size_t lvl, std::uint32_t row) -> proportion_t {
    const std::uint32_t side = a.size >> lvl;
    const std::uint32_t tside = side / a.tile_grid;
    std::size_t passed = 0;
    const std::size_t total = std::size_t (tside) * side;
    const auto& buf = a.albedo_mips[lvl];
    for (std::uint32_t y = 0; y < tside; ++y) {
      const std::size_t r = std::size_t (row * tside + y) * side;
      for (std::uint32_t x = 0; x < side; ++x)
        if (buf[(r + x) * 4u + 3u] >= 107u)
          ++passed;
    }
    return (float (passed) / float (total)) * proportion[one];
  };
  for (std::uint32_t row = 0; row < a.tile_grid; ++row) {
    const proportion_t c0 = row_cov (0, row);
    const proportion_t c3 = row_cov (3, row);
    MOPPE_CHECK (c0 > 0.20f * proportion[one] && c0 < 0.82f * proportion[one]);
    MOPPE_CHECK (std::abs ((c3 - c0).numerical_value_in (one)) < 0.15f);
  }
}

MOPPE_TEST (canopy_admits_less_sky_under_overlapping_sprays) {
  // Two probes straddle a square of leaves. Start partway through
  // the library as a shrub following the wildflowers would.
  const auto bake = [] (int layers, meters_t size) {
    constexpr std::uint32_t base = 17;
    constexpr int side = 16;
    std::vector<render::FlowerVertex> points;
    std::vector<std::uint32_t> faces;
    const auto add = [&] (int x, int y, int z) {
      const auto step = size / side;
      render::FlowerVertex v {};
      v.pos_part = { meters_value (x * step),
                     meters_value (y * step),
                     meters_value (z * step),
                     7.0f };
      v.norm_ao[3] = 0.95f;
      points.push_back (v);
    };
    add (8, -3, 8);
    add (8, 3, 8);
    for (int z = 0; z <= side; ++z)
      for (int x = 0; x <= side; ++x) {
        add (x, 0, z);
        if (x == 0 || z == 0)
          continue;
        const auto d = base + std::uint32_t (points.size ()) - 1;
        const auto b = d - side - 1;
        for (int i = 0; i < layers; ++i)
          faces.insert (faces.end (), { b - 1, b, d - 1, b, d, d - 1 });
      }
    render::CanopyVisibility {}.bake (points, faces, base);
    MOPPE_CHECK_NEAR (points[1].norm_ao[3], 0.95f, 0.001f);
    return points[0].norm_ao[3] * proportion[one];
  };
  const auto single = bake (1, 1.f * u::m);
  const auto double_layer = bake (2, 1.f * u::m);
  MOPPE_CHECK (double_layer < single && single < .85f * proportion[one]);
  MOPPE_CHECK (double_layer >= .4f * proportion[one]);
  MOPPE_CHECK_NEAR (single.numerical_value_in (one),
                    bake (1, 0.25f * u::m).numerical_value_in (one),
                    0.001f);
}

MOPPE_TEST (flower_meshes_are_deterministic_and_botanically_valid) {
  const render::FlowerMeshLibrary a = render::build_flower_meshes ();
  const render::FlowerMeshLibrary b = render::build_flower_meshes ();
  MOPPE_CHECK (!a.vertices.empty ());
  MOPPE_CHECK (a.indices == b.indices);
  MOPPE_CHECK (
    std::memcmp (a.vertices.data (),
                 b.vertices.data (),
                 a.vertices.size () * sizeof (render::FlowerVertex)) == 0);
  for (const render::FlowerVertex& v : a.vertices) {
    const magnitude_t nlen =
      std::sqrt (v.norm_ao[0] * v.norm_ao[0] + v.norm_ao[1] * v.norm_ao[1] +
                 v.norm_ao[2] * v.norm_ao[2]) *
      one;
    MOPPE_CHECK_NEAR (scalar_value (nlen), 1.0f, 0.02f);
    const proportion_t ao = v.norm_ao[3] * proportion[one];
    MOPPE_CHECK (ao >= 0.40f * proportion[one] &&
                 ao <= 1.001f * proportion[one]);
  }
  for (std::uint32_t sp = 0; sp < render::botanical_slice_count; ++sp) {
    const render::FlowerMeshSlice s = a.slices[sp];
    MOPPE_CHECK (s.index_count > 0);
    if (sp < render::flower_species_count)
      MOPPE_CHECK (s.index_count >= 180u);
    MOPPE_CHECK (s.index_count % 3u == 0u);
    for (std::uint32_t k = 0; k < s.index_count; ++k)
      MOPPE_CHECK (a.indices.at (s.first_index + k) < a.vertices.size ());
  }
}

MOPPE_TEST (distant_flowers_keep_the_same_heads_and_wind_samples) {
  const auto lib = render::build_flower_meshes ();
  // Petal area is a proxy for how much colour a whole drift loses
  // when the head becomes a few pixels wide. Include the hanging bell.
  auto petal_area = [&] (render::FlowerMeshSlice s) {
    square_meters_t area = 0.0f * u::m * u::m;
    auto vertex = [&] (std::uint32_t i) {
      return lib.vertices.at (lib.indices.at (s.first_index + i)).pos_part;
    };
    auto point = [&] (std::uint32_t i) {
      const auto p = vertex (i);
      return Vec3 (p[0], p[1], p[2]);
    };
    for (std::uint32_t i = 0; i < s.index_count; i += 3) {
      if (vertex (i)[3] != 2.0f)
        continue;
      const auto a = point (i);
      area += 0.5f * length (cross (point (i + 1) - a, point (i + 2) - a)) *
              u::m * u::m;
    }
    return area;
  };
  for (std::uint32_t i = 0; i < render::flower_species_count; ++i) {
    const auto full = lib.slices[i];
    const auto outline = lib.slices[i + render::flower_species_count];
    MOPPE_CHECK (outline.index_count % 3 == 0);
    MOPPE_CHECK (3 * outline.index_count < full.index_count);
    const auto begin = lib.indices.begin () + full.first_index;
    const auto end = begin + full.index_count;
    for (std::uint32_t k = 0; k < outline.index_count; ++k) {
      const auto index = lib.indices.at (outline.first_index + k);
      MOPPE_CHECK (std::find (begin, end, index) != end);
    }
    const auto detailed = petal_area (full);
    const auto distant = petal_area (outline);
    MOPPE_CHECK (distant > 0.85f * detailed);
    MOPPE_CHECK (distant < 1.15f * detailed);
  }
}

MOPPE_TEST (water_plants_keep_their_waterline_and_landmarks_at_distance) {
  const auto lib = render::build_flower_meshes ();
  for (const auto species : { render::WaterPlant::Reeds,
                              render::WaterPlant::Lily,
                              render::WaterPlant::LilyInBloom }) {
    const auto i = render::flower_slice_count + std::uint32_t (species);
    const auto full = lib.slices[i];
    const auto distant = lib.slices[i + render::water_plant_count];
    MOPPE_CHECK (full.index_count % 3 == 0);
    MOPPE_CHECK (distant.index_count % 3 == 0);
    MOPPE_CHECK (full.index_count <= 1600u * 3);
    MOPPE_CHECK (distant.index_count <= 192u * 3);
    MOPPE_CHECK (distant.index_count * 5 < full.index_count);
    for (const auto slice : { full, distant }) {
      meters_t bottom = 10.0f * u::m;
      meters_t top = -10.0f * u::m;
      bool petals = false, pads = false, plumes = false;
      for (std::uint32_t k = 0; k < slice.index_count; ++k) {
        const auto id = lib.indices.at (slice.first_index + k);
        const auto& v = lib.vertices.at (id);
        const auto y = v.pos_part[1] * u::m;
        if (v.pos_part[3] == 4.0f) {
          MOPPE_CHECK (y >= -0.01f * u::m && y < 0.02f * u::m);
          pads = true;
        }
        petals |= v.pos_part[3] == 2.0f;
        plumes |= v.pos_part[3] == 6.0f;
        bottom = std::min (bottom, y);
        top = std::max (top, y);
      }
      const bool rush = species == render::WaterPlant::Reeds;
      MOPPE_CHECK (plumes == rush && pads != rush);
      MOPPE_CHECK (petals == (species == render::WaterPlant::LilyInBloom));
      if (rush) {
        MOPPE_CHECK (bottom < -0.50f * u::m);
        MOPPE_CHECK (top > 1.0f * u::m);
      }
    }
  }
}

MOPPE_TEST (berry_canopies_keep_leaf_tips_and_only_large_fruit_clusters) {
  const auto lib = render::build_flower_meshes ();
  for (auto species : { render::Shrub::Bilberry,
                        render::Shrub::Lingonberry,
                        render::Shrub::SeaBuckthorn }) {
    const bool strand = species == render::Shrub::SeaBuckthorn;
    const auto i = render::woodland_start + std::uint32_t (species);
    const auto full = lib.slices[i];
    const auto distant = lib.slices[i + render::shrub_count];
    MOPPE_CHECK (full.index_count % 3 == 0 && distant.index_count % 3 == 0);
    MOPPE_CHECK (full.index_count < (strand ? 10000u : 1900u) * 3);
    MOPPE_CHECK (distant.index_count < (strand ? 1600u : 240u) * 3);
    std::vector<bool> used (lib.vertices.size ());
    meters_t top = -1.f * u::m;
    for (auto slice : { full, distant }) {
      bool fruit = false;
      auto highest = 0.f * u::m;
      auto lowest = 1.f * u::m;
      for (std::uint32_t j = 0; j < slice.index_count; ++j) {
        const auto id = lib.indices.at (slice.first_index + j);
        if (slice.first_index == full.first_index)
          used.at (id) = true;
        else
          MOPPE_CHECK (used.at (id));
        const auto& v = lib.vertices.at (id);
        const auto y = v.pos_part[1] * u::m;
        lowest = std::min (lowest, y);
        if (v.pos_part[3] == 7)
          highest = std::max (highest, y);
        if (v.pos_part[3] == 8) {
          fruit = true;
          MOPPE_CHECK (y > 0.06f * u::m);
        }
      }
      MOPPE_CHECK (fruit == (strand || slice.first_index == full.first_index));
      MOPPE_CHECK (lowest < 0.f * u::m && highest > 0.15f * u::m);
      if (slice.first_index == full.first_index)
        top = highest;
      else
        MOPPE_CHECK (highest + 0.01f * u::m >= top);
    }
  }
}

MOPPE_TEST (low_willows_share_leaf_tips_between_the_two_draws) {
  const auto lib = render::build_flower_meshes ();
  const auto index =
    render::woodland_start + std::uint32_t (render::Shrub::Willow);
  const auto near = lib.slices[index];
  const auto far = lib.slices[index + render::shrub_count];
  MOPPE_CHECK (near.index_count > far.index_count * 2);
  MOPPE_CHECK (far.index_count <= 300 * 3);
  std::vector<bool> used (lib.vertices.size ());
  for (std::uint32_t j = 0; j < near.index_count; ++j)
    used.at (lib.indices.at (near.first_index + j)) = true;
  meters_t top = 0.0f * u::m;
  meters_t bottom = 1.0f * u::m;
  for (std::uint32_t j = 0; j < far.index_count; ++j) {
    const auto id = lib.indices.at (far.first_index + j);
    MOPPE_CHECK (used.at (id));
    const auto& v = lib.vertices.at (id);
    const auto height = v.pos_part[1] * u::m;
    bottom = std::min (bottom, height);
    if (v.pos_part[3] == 7)
      top = std::max (top, height);
    MOPPE_CHECK (v.pos_part[3] != 8);
  }
  MOPPE_CHECK (bottom < 0.f * u::m);
  MOPPE_CHECK (top > 0.92f * u::m && top < 1.38f * u::m);
}

MOPPE_TEST (distant_shrubs_carry_the_same_sprays_in_three_projections) {
  using namespace render;
  const auto lib = build_flower_meshes ();
  std::vector<bool> used (lib.vertices.size ());
  for (auto i = 0u; i < shrub_count; ++i) {
    const auto branches = lib.slices[woodland_start + shrub_count + i];
    const auto crown = lib.slices[crown_start + i];
    MOPPE_CHECK (crown.index_count <= 120 * 3);
    MOPPE_CHECK (crown.index_count * 6 < branches.index_count);
    std::fill (used.begin (), used.end (), false);
    auto measure = [&] (FlowerMeshSlice slice, bool close) {
      ProjectedArea area {};
      auto top = 0.f * u::m;
      auto foot = 1.f * u::m;
      const auto position = [&] (std::uint32_t j) {
        const auto id = lib.indices.at (slice.first_index + j);
        if (close)
          used.at (id) = true;
        else
          MOPPE_CHECK (used.at (id));
        const auto& p = lib.vertices.at (id).pos_part;
        top = std::max (top, p[1] * u::m);
        foot = std::min (foot, p[1] * u::m);
        return moppe::position (Vec3 (p[0], p[1], p[2]));
      };
      for (std::uint32_t j = 0; j < slice.index_count; j += 3) {
        const auto tri =
          spray_area (position (j), position (j + 1), position (j + 2));
        for (int d = 0; d < 3; ++d)
          area[d] += tri[d];
      }
      MOPPE_CHECK (foot < 0.f * u::m);
      return std::pair { top, area };
    };
    const auto [near_top, near_area] = measure (branches, true);
    const auto [far_top, far_area] = measure (crown, false);
    MOPPE_CHECK (far_top >= .94f * near_top);
    for (int d = 0; d < 3; ++d) {
      MOPPE_CHECK (far_area[d] >= .69f * near_area[d]);
      MOPPE_CHECK (far_area[d] <= 1.21f * near_area[d]);
    }
  }
}

MOPPE_TEST (deadfall_lies_in_the_tangent_plane_of_one_sward_cell) {
  const auto lib = render::build_flower_meshes ();
  for (auto kind : { render::Fallen::Branch, render::Fallen::Leaves }) {
    const auto slice = lib.slices[render::fallen_start + std::uint32_t (kind)];
    MOPPE_CHECK (slice.index_count % 3 == 0);
    MOPPE_CHECK (slice.index_count > 0 && slice.index_count < 260 * 3);
    auto lowest = 1.f * u::m;
    auto tallest = 0.f * u::m;
    for (std::uint32_t k = 0; k < slice.index_count; ++k) {
      const auto i = lib.indices.at (slice.first_index + k);
      const auto& p = lib.vertices.at (i).pos_part;
      const auto height = p[1] * u::m;
      lowest = std::min (lowest, height);
      tallest = std::max (tallest, height);
      MOPPE_CHECK (std::hypot (p[0], p[2]) * u::m < 0.39f * u::m);
      MOPPE_CHECK ((p[3] == 9) == (kind == render::Fallen::Leaves));
    }
    MOPPE_CHECK (lowest > -0.01f * u::m && lowest < 0.005f * u::m);
    MOPPE_CHECK (tallest < 0.10f * u::m);
  }
}
