#include <moppe/correct_math.hh>
#include <moppe/game/apple_placement.hh>
#include <moppe/game/forest.hh>
#include <moppe/game/forest_recruitment.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/oak_placement.hh>
#include <moppe/game/places.hh>
#include <moppe/game/raster_cache.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/render/leaf_growth.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/shared/play_season.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <span>
#include <vector>

namespace moppe::game {
  namespace {
    using LeafAreaIndex =
      mp_units::quantity<leaf_area_index[mp_units::one], float>;
    constexpr meters_t spruce_height = 15.0f * u::m;
    constexpr meters_t pine_height = 14.0f * u::m;
    constexpr meters_t birch_height = 13.4f * u::m;
    constexpr meters_t oak_height = 12.0f * u::m;

    scale_factor_t tree_vigour (map::ForestCover cover,
                                map::SurfaceMoisture moisture) {
      return (0.82f + 0.30f * cover.numerical_value_in (one) +
              0.26f * moisture.numerical_value_in (one)) *
             scale_factor[one];
    }

    constexpr scale_factor_t stand_radius = 0.19f * scale_factor[one];

    // Without competing crowns, a birch keeps its lateral limbs and a
    // Scots pine spreads. A spruce retains its spire. The area integrated
    // over a distant stand must follow the same change in aspect ratio.
    scale_factor_t crown_width (ForestForm form, map::ForestCover cover) {
      if (form == ForestForm::Apple) {
        const auto graft = render::tree_species_profile (form);
        return quantity_cast<scale_factor> (graft.reference_crown_radius /
                                            graft.reference_height);
      }
      if (form == ForestForm::FellBirch)
        return 0.34f * scale_factor[one];
      const proportion_t open =
        1.0f * proportion[one] - band (0.08f * map::forest_cover[one],
                                       0.38f * map::forest_cover[one],
                                       cover);
      if (form == ForestForm::Oak)
        return (0.31f + 0.19f * open.numerical_value_in (one)) *
               scale_factor[one];
      const scale_factor_t extra = (form == ForestForm::Broadleaf ? 0.068f
                                    : form == ForestForm::Pine    ? 0.042f
                                    : form == ForestForm::Conifer ? 0.018f
                                                                  : 0.0f) *
                                   scale_factor[one];
      return stand_radius + extra * open.numerical_value_in (one);
    }
  }

  // The forest stands at the height of a mature stand -- most conifers 20
  // to 35 metres.
  meters_t tree_height (const ForestSite& site) noexcept {
    if (site.form == ForestForm::Apple)
      return render::tree_species_profile (site.form).reference_height *
             site.size.numerical_value_in (one);
    // Cover and moisture both favour a taller stand.
    const auto vigour = tree_vigour (site.cover, site.moisture);
    const meters_t species =
      site.form == ForestForm::Pine  ? pine_height
      : site.form == ForestForm::Oak ? oak_height
      : site.form == ForestForm::Broadleaf || site.form == ForestForm::FellBirch
        ? birch_height
        : spruce_height;
    return 1.5f * site.size.numerical_value_in (one) * species *
           vigour.numerical_value_in (one);
  }

  namespace {
    // moppe_forest_hash from shaders/metal/forest_medium.h: trunk colliders
    // must draw the same per-individual lean and girth the shader does.
    std::uint32_t forest_mix (std::uint32_t value) {
      value ^= value >> 16;
      value *= 0x7feb352du;
      value ^= value >> 15;
      value *= 0x846ca68bu;
      value ^= value >> 16;
      return value;
    }

    // A uniform draw from [0, 1): how far along that range this
    // individual's lane falls.
    proportion_t forest_hash (std::uint32_t seed, std::uint32_t lane) {
      return static_cast<float> (forest_mix (seed ^ lane * 0x9e3779b9u) &
                                 0x00ffffffu) /
             static_cast<float> (0x01000000u) * proportion[one];
    }

    // Most stems stand nearly plumb and a few do not: wind, snow and an
    // old neighbour's fall. A spruce rights itself best.
    std::array<grade_t, 2> chance_lean (const render::ForestInstance& tree) {
      using enum render::ForestSpecies;
      const auto turn =
        6.2831853f * forest_hash (tree.seed, 3u).numerical_value_in (one);
      const auto draw = forest_hash (tree.seed, 4u).numerical_value_in (one);
      const grade_t most = (tree.species == Conifer     ? .040f
                            : tree.species == Pine      ? .110f
                            : tree.species == FellBirch ? .170f
                            : tree.species == Snag      ? .130f
                            : tree.species == Oak       ? .075f
                                                        : .125f) *
                           grade[one];
      const auto drift = most * (.12f + .88f * draw * draw * draw);
      return { drift * cr::cos (turn), drift * cr::sin (turn) };
    }

    // A tree beside a road grows towards the strip of open sky.
    void lean_to_light (render::ForestInstance& tree,
                        const terrain::RoadSample& road,
                        meters_t margin) {
      using enum render::ForestSpecies;
      const auto keen = tree.species == Broadleaf || tree.species == Oak ? .115f
                        : tree.species == Pine                           ? .055f
                                                                         : 0.f;
      const auto edge = band (1.f * u::m, 9.f * u::m, margin);
      const auto own = forest_hash (tree.seed, 21u).numerical_value_in (one);
      const auto way =
        plan_value (road.direction) * (road.across < meters_t {} ? -1.f : 1.f);
      const grade_t pull = keen * (.15f + .85f * own) *
                           (1.f - edge.numerical_value_in (one)) * grade[one];
      tree.lean[0] += pull * way.z ();
      tree.lean[1] -= pull * way.x ();
    }

    // The trunk of forest_trunks.metal's trunk_tree: nearly vertical with a
    // small lean, girth proportional to height. The collider runs up into
    // the crown, where a rider or walker can no longer reach anyway.
    mov::Trunk trunk_of (const render::ForestInstance& tree) {
      const Vec3 ground = tree.ground_normal.numerical_value_in (one);
      const bool conifer = tree.species == render::ForestSpecies::Conifer;
      const bool pine = tree.species == render::ForestSpecies::Pine;
      const bool fell = tree.species == render::ForestSpecies::FellBirch;
      const bool oak = tree.species == render::ForestSpecies::Oak;
      const bool apple = tree.species == render::ForestSpecies::Apple;
      // A snag stands its whole broken height, a spruce's girth.
      const bool snag = tree.species == render::ForestSpecies::Snag;
      const meters_t height = tree.height;
      return {
        .root = tree.root,
        .axis = unit_direction (normalized (
          Vec3 (0.0f, 1.0f, 0.0f) + Vec3 (ground[0], 0.0f, ground[2]) * 0.08f +
          Vec3 (tree.lean[0].numerical_value_in (one),
                0.0f,
                tree.lean[1].numerical_value_in (one)))),
        // A fell birch's main stem: short and stout for its height. Its
        // other stems spring from the same base and are not obstacles.
        .height = (height * (conifer ? 0.9f
                             : snag  ? 0.95f
                             : apple ? 0.35f
                             : fell  ? 0.55f
                                     : 0.7f)),
        .radius =
          (height *
           render::tree_species_profile (tree.species)
             .trunk_radius_ratio.numerical_value_in (one) *
           (0.85f +
            0.3f * forest_hash (tree.seed, 6u).numerical_value_in (one))),
        // The crown's base, as the forest program's grow-tree places it:
        // low on an open-grown tree, higher in a closed stand, and far
        // higher on a birch than on a spruce.
        .clear =
          (height *
           (std::lerp (conifer ? 0.04f
                       : pine  ? 0.50f
                       : fell  ? 0.10f
                       : snag  ? 0.25f
                       : oak   ? 0.26f
                       : apple ? 0.28f
                               : 0.40f,
                       conifer ? 0.20f
                       : pine  ? 0.66f
                       : fell  ? 0.18f
                       : snag  ? 0.40f
                       : oak   ? 0.40f
                       : apple ? 0.28f
                               : 0.60f,
                       band (0.12f * proportion[one],
                             0.42f * proportion[one],
                             tree.canopy_cover)
                         .numerical_value_in (one)) +
            0.08f *
              (forest_hash (tree.seed, 5u).numerical_value_in (one) - 0.5f))),
        .tree_seed = tree.seed,
      };
    }

    render::ForestInstance present (const ForestSite& site) {
      // The forest stands at the height of a mature stand -- most conifers
      // 20 to 35 metres -- with stout spruce cones and broad broadleaf crowns
      // lifted on clear trunks.
      const meters_t height = tree_height (site);
      // A fell birch spreads as wide as it stands tall.
      render::ForestInstance tree {
        .root = site.position,
        .ground_normal = site.normal,
        .height = height,
        .crown_radius =
          crown_width (site.form, site.cover).numerical_value_in (one) * height,
        .canopy_cover = site.cover,
        .moisture = site.moisture,
        .seed = site.seed,
        .species = site.form,
        .age = site.age,
      };
      tree.lean = chance_lean (tree);
      return tree;
    }
  }

  void ForestLandscape::rebuild (render::Renderer& renderer,
                                 const map::SurfaceGeometry& surface,
                                 const map::SurfaceReadings& readings,
                                 const terrain::WaterSheets& water,
                                 std::uint32_t seed) {
    MOPPE_PROFILE_ZONE ("ForestLandscape::rebuild");
    rebuild (renderer, plan_global_forest (surface, readings, water, seed));
  }

  namespace {
    // Autumn arrives early across the northern woods and deepens uphill.
    // Even the valley groves around the trailhead and roads show a lively
    // mosaic of olive, lemon, and golden birch (with fallen leaf carpets
    // beneath), climbing into full amber and russet on the higher slopes.
    void turn_autumn (spatial::LargeVector<render::ForestInstance>& instances,
                      spatial_extent_t period) {
      if (instances.empty ())
        return;
      const auto standing = [] (const render::ForestInstance& tree) {
        return position_value (tree.root)[1] * u::m;
      };
      spatial::LargeVector<meters_t> heights (instances.size ());
      parallel_for (
        instances.size (), 4096, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t i = begin; i < end; ++i)
            heights[i] = standing (instances[i]);
        });
      const auto quantile = [&] (proportion_t q) {
        auto at = heights.begin () +
                  static_cast<std::ptrdiff_t> (q.numerical_value_in (one) *
                                               (heights.size () - 1));
        std::nth_element (heights.begin (), at, heights.end ());
        return *at;
      };
      const meters_t low = quantile (0.08f * proportion[one]);
      const meters_t high = quantile (0.58f * proportion[one]);
      const meters_t span = std::max (high - low, 1.0f * u::m);
      const meters_t width = extent_value (period)[0] * u::m;
      const meters_t depth = extent_value (period)[2] * u::m;
      // Groves some three hundred metres across.
      const auto laps = [] (meters_t extent) {
        return std::max<std::uint32_t> (
          1,
          static_cast<std::uint32_t> (
            std::round ((extent / (300.0f * u::m)).numerical_value_in (one))));
      };
      const std::uint32_t width_laps = laps (width);
      parallel_for (
        instances.size (), 2048, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t i = begin; i < end; ++i) {
            render::ForestInstance& tree = instances[i];
            if (tree.species != render::ForestSpecies::Broadleaf &&
                tree.species != render::ForestSpecies::Oak &&
                tree.species != render::ForestSpecies::FellBirch)
              continue;
            const plan_position_t at = plan (tree.root);
            const noise_signal_t grove = periodic_noise (
              x_of (at) / width, z_of (at) / depth, width_laps, 0xa07ae1u);
            // How far along autumn turning the tree stands: a warm lowland
            // floor that varies strongly by grove and individual, rising to
            // full autumn on the mid-slopes and uplands.
            const proportion_t relative =
              std::clamp (
                0.28f +
                  0.78f *
                    ((standing (tree) - low) / span).numerical_value_in (one) +
                  0.30f *
                    (forest_hash (tree.seed, 8u).numerical_value_in (one) -
                     0.5f) +
                  0.50f * (grove.numerical_value_in (one) - 0.5f),
                0.0f,
                1.0f) *
              proportion[one];
            tree.autumn =
              band (0.0f * proportion[one], 1.0f * proportion[one], relative);
          }
        });
    }
  }

  namespace {
    // Turned leaves fall around and a little beyond each crown. Every
    // broadleaf spreads its turned leaf area over a Gaussian footprint
    // normalised on the lattice, so a grove's carpet is proportional to the
    // leaf area that has actually turned, and closes where crowns crowd.
    std::vector<std::uint8_t>
    spread_litter (std::span<const render::ForestInstance> instances,
                   const spatial_extent_t& period,
                   std::uint32_t size) {
      std::vector<std::uint8_t> cover;
      const meters_t period_x = extent_value (period)[0] * u::m;
      const meters_t period_z = extent_value (period)[2] * u::m;
      if (size == 0 || period_x <= 0.0f * u::m || period_z <= 0.0f * u::m)
        return cover;
      const meters_t step_x = period_x / static_cast<float> (size);
      const meters_t step_z = period_z / static_cast<float> (size);
      const square_meters_t cell_area = step_x * step_z;
      const int count = static_cast<int> (size);
      const auto wrap = [count] (int value) {
        value %= count;
        return value < 0 ? value + count : value;
      };
      const auto weight = [&] (const plan_position_t& root,
                               square_meters_t spread_squared,
                               int x,
                               int z) {
        const meters_t dx = terrain::minimum_image_delta (
          (static_cast<float> (x) + 0.5f) * step_x - x_of (root), period_x);
        const meters_t dz = terrain::minimum_image_delta (
          (static_cast<float> (z) + 0.5f) * step_z - z_of (root), period_z);
        return cr::exp ((-0.5f * (dx * dx + dz * dz) / spread_squared)
                          .numerical_value_in (one)) *
               scale_factor[one];
      };
      struct LitterTree {
        plan_position_t root;
        square_meters_t spread_squared;
        square_meters_t leaf_area;
        scale_factor_t sum_scale;
        int centre_x;
        int centre_z;
        int reach;
      };
      const scale_factor_t least = 0.0001f * scale_factor[one];
      const std::size_t chunks = std::min<std::size_t> (
        parallel_width (), std::max<std::size_t> (1, instances.size () / 2048));
      std::vector<std::vector<LitterTree>> chunk_trees (chunks);
      parallel_for (
        chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
          for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
            const std::size_t begin = instances.size () * chunk / chunks;
            const std::size_t end = instances.size () * (chunk + 1) / chunks;
            auto& local = chunk_trees[chunk];
            for (std::size_t i = begin; i < end; ++i) {
              const render::ForestInstance& tree = instances[i];
              if ((tree.species != render::ForestSpecies::Broadleaf &&
                   tree.species != render::ForestSpecies::Oak &&
                   tree.species != render::ForestSpecies::FellBirch) ||
                  tree.autumn <= 0.0f * proportion[one])
                continue;
              const plan_position_t root = plan (tree.root);
              const meters_t radius = tree.crown_radius;
              const meters_t spread =
                std::max (0.95f * radius, 0.45f * std::max (step_x, step_z));
              const square_meters_t spread_squared = spread * spread;
              const int reach =
                std::max (1,
                          static_cast<int> (std::ceil (
                            (2.4f * spread / std::min (step_x, step_z))
                              .numerical_value_in (one))));
              const int centre_x = static_cast<int> (
                std::floor ((x_of (root) / step_x).numerical_value_in (one)));
              const int centre_z = static_cast<int> (
                std::floor ((z_of (root) / step_z).numerical_value_in (one)));
              scale_factor_t sum = 0.0f * scale_factor[one];
              for (int z = centre_z - reach; z <= centre_z + reach; ++z) {
                const int wz = wrap (z);
                for (int x = centre_x - reach; x <= centre_x + reach; ++x)
                  sum += weight (root, spread_squared, wrap (x), wz);
              }
              const square_meters_t leaf_area =
                0.70f * 3.14159265f * radius * radius *
                tree.autumn.numerical_value_in (one);
              local.push_back ({ .root = root,
                                 .spread_squared = spread_squared,
                                 .leaf_area = leaf_area,
                                 .sum_scale = std::max (sum, least),
                                 .centre_x = centre_x,
                                 .centre_z = centre_z,
                                 .reach = reach });
            }
          }
        });
      std::size_t tree_total = 0;
      for (const auto& local : chunk_trees)
        tree_total += local.size ();
      if (tree_total == 0)
        return cover;
      std::vector<LitterTree> trees;
      trees.reserve (tree_total);
      for (const auto& local : chunk_trees)
        trees.insert (trees.end (), local.begin (), local.end ());
      chunk_trees.clear ();

      // Partition destination rows across threads so every cell accumulates
      // trees in exact original order without atomics.
      const std::size_t bands = std::min<std::size_t> (parallel_width (), size);
      std::vector<std::vector<std::size_t>> band_trees (bands);
      for (std::size_t idx = 0; idx < trees.size (); ++idx) {
        const LitterTree& tree = trees[idx];
        if (2 * tree.reach + 1 >= count) {
          for (std::size_t band = 0; band < bands; ++band)
            band_trees[band].push_back (idx);
          continue;
        }
        const int z_lo = wrap (tree.centre_z - tree.reach);
        const int z_hi = wrap (tree.centre_z + tree.reach);
        for (std::size_t band = 0; band < bands; ++band) {
          const int row_begin = static_cast<int> (size * band / bands);
          const int row_end = static_cast<int> (size * (band + 1) / bands) - 1;
          const bool overlaps = z_lo <= z_hi
                                  ? (row_end >= z_lo && row_begin <= z_hi)
                                  : (row_end >= z_lo || row_begin <= z_hi);
          if (overlaps)
            band_trees[band].push_back (idx);
        }
      }

      // Turned leaf area over each texel's ground.
      spatial::LargeVector<LeafAreaIndex> depth (
        static_cast<std::size_t> (size) * size, 0.0f * leaf_area_index[one]);
      cover.resize (depth.size ());
      parallel_for (
        bands, 1, [&] (std::size_t first_band, std::size_t last_band) {
          for (std::size_t band = first_band; band < last_band; ++band) {
            const int row_begin = static_cast<int> (size * band / bands);
            const int row_end = static_cast<int> (size * (band + 1) / bands);
            for (const std::size_t idx : band_trees[band]) {
              const LitterTree& tree = trees[idx];
              for (int z = tree.centre_z - tree.reach;
                   z <= tree.centre_z + tree.reach;
                   ++z) {
                const int wz = wrap (z);
                if (wz < row_begin || wz >= row_end)
                  continue;
                const std::size_t row_offset =
                  static_cast<std::size_t> (wz) * size;
                for (int x = tree.centre_x - tree.reach;
                     x <= tree.centre_x + tree.reach;
                     ++x) {
                  const int wx = wrap (x);
                  depth[row_offset + wx] +=
                    (tree.leaf_area *
                     weight (tree.root, tree.spread_squared, wx, wz) /
                     (cell_area * tree.sum_scale))
                      .numerical_value_in (one) *
                    leaf_area_index[one];
                }
              }
            }
            const std::size_t cell_begin =
              static_cast<std::size_t> (row_begin) * size;
            const std::size_t cell_end =
              static_cast<std::size_t> (row_end) * size;
            for (std::size_t index = cell_begin; index < cell_end; ++index)
              cover[index] = static_cast<std::uint8_t> (std::lround (
                255.0f *
                (1.0f -
                 cr::exp (-2.5f * depth[index].numerical_value_in (one)))));
          }
        });
      return cover;
    }
  }

  proportion_t ForestLandscape::litter_at (const plan_position_t& at) const {
    if (m_litter.empty ())
      return 0.0f * proportion[one];
    // Where on the lattice, in texels.
    const float size = static_cast<float> (m_litter_size);
    float gx = (x_of (at) / (extent_value (m_period)[0] * u::m))
                   .numerical_value_in (one) *
                 size -
               0.5f;
    float gz = (z_of (at) / (extent_value (m_period)[2] * u::m))
                   .numerical_value_in (one) *
                 size -
               0.5f;
    gx -= std::floor (gx / size) * size;
    gz -= std::floor (gz / size) * size;
    const auto x0 = static_cast<std::uint32_t> (gx) % m_litter_size;
    const auto z0 = static_cast<std::uint32_t> (gz) % m_litter_size;
    const std::uint32_t x1 = (x0 + 1) % m_litter_size;
    const std::uint32_t z1 = (z0 + 1) % m_litter_size;
    const float fx = gx - std::floor (gx);
    const float fz = gz - std::floor (gz);
    const auto texel = [&] (std::uint32_t x, std::uint32_t z) {
      return static_cast<float> (m_litter[z * m_litter_size + x]) / 255.0f *
             proportion[one];
    };
    return (texel (x0, z0) * (1 - fx) + texel (x1, z0) * fx) * (1 - fz) +
           (texel (x0, z1) * (1 - fx) + texel (x1, z1) * fx) * fz;
  }

  void ForestLandscape::rebuild (render::Renderer& renderer,
                                 const ForestPlan& plan) {
    MOPPE_PROFILE_ZONE ("ForestLandscape::upload_instances");
    struct SpeciesTally {
      std::size_t birches = 0;
      std::size_t pines = 0;
      std::size_t fell_birches = 0;
      std::size_t snags = 0;
    };
    const std::size_t site_count = plan.sites.size ();
    const std::size_t chunks = std::min<std::size_t> (
      parallel_width (), std::max<std::size_t> (1, site_count / 4096));
    std::vector<spatial::LargeVector<render::ForestInstance>> chunk_instances (
      chunks);
    std::vector<SpeciesTally> chunk_tallies (chunks);
    parallel_for (
      chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
        for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
          const std::size_t begin = site_count * chunk / chunks;
          const std::size_t end = site_count * (chunk + 1) / chunks;
          auto& local = chunk_instances[chunk];
          local.reserve (end - begin);
          SpeciesTally tally;
          for (std::size_t i = begin; i < end; ++i) {
            const ForestSite& site = plan.sites[i];
            switch (site.form) {
            case ForestForm::Broadleaf:
              ++tally.birches;
              break;
            case ForestForm::Pine:
              ++tally.pines;
              break;
            case ForestForm::FellBirch:
              ++tally.fell_birches;
              break;
            case ForestForm::Snag:
              ++tally.snags;
              break;
            case ForestForm::Oak:
            case ForestForm::Apple:
            case ForestForm::Conifer:
              break;
            }
            local.push_back (present (site));
          }
          chunk_tallies[chunk] = tally;
        }
      });
    SpeciesTally totals;
    for (const SpeciesTally& tally : chunk_tallies) {
      totals.birches += tally.birches;
      totals.pines += tally.pines;
      totals.fell_birches += tally.fell_birches;
      totals.snags += tally.snags;
    }
    spatial::LargeVector<render::ForestInstance> instances;
    if (chunks == 1) {
      instances = std::move (chunk_instances[0]);
    } else {
      std::vector<std::size_t> offsets (chunks + 1, 0);
      for (std::size_t chunk = 0; chunk < chunks; ++chunk)
        offsets[chunk + 1] = offsets[chunk] + chunk_instances[chunk].size ();
      instances.resize (offsets.back ());
      parallel_for (
        chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
          for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
            std::ranges::copy (chunk_instances[chunk],
                               instances.begin () +
                                 static_cast<std::ptrdiff_t> (offsets[chunk]));
            spatial::LargeVector<render::ForestInstance> ().swap (
              chunk_instances[chunk]);
          }
        });
      chunk_instances.clear ();
    }
    m_streaming = false;
    m_tiles.reset ();
    m_felled_ids.clear ();
    m_period = plan.period;
    m_litter.clear ();
    m_litter_size = 0;
    turn_autumn (instances, plan.period);
    // About four metres a texel: two samples across a birch crown.
    const meters_t longest =
      std::max (extent_value (m_period)[0], extent_value (m_period)[2]) * u::m;
    const auto size = static_cast<std::uint32_t> (std::clamp (
      std::ceil ((longest / (4.0f * u::m)).numerical_value_in (one)),
      64.0f,
      1024.0f));
    m_litter = spread_litter (instances, m_period, size);
    m_litter_size = m_litter.empty () ? 0 : size;
    renderer.set_forest ({ .period = plan.period,
                           .litter = m_litter,
                           .litter_size = m_litter_size },
                         instances);
    m_trunks.resize (instances.size ());
    parallel_for (
      instances.size (), 2048, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          mov::Trunk trunk = trunk_of (instances[i]);
          trunk.tree_index = static_cast<std::uint32_t> (i);
          trunk.species = static_cast<std::uint8_t> (instances[i].species);
          m_trunks[i] = trunk;
        }
      });
    m_tree_count = instances.size ();
    std::cerr << "moppe: forest plan: " << plan.sites.size () << " sites, "
              << totals.birches << " birch, " << totals.pines << " pine, "
              << totals.fell_birches << " fell birch, " << totals.snags
              << " snags" << std::endl;
    m_resident_bytes = instances.size () * sizeof (render::ForestInstance);
  }

  namespace {
    constexpr meters_t stream_tile_target = 128.0f * u::m;
    constexpr meters_t visual_load_radius = 1280.0f * u::m;
    constexpr meters_t visual_evict_radius = 1472.0f * u::m;
    constexpr meters_t physics_load_radius = 384.0f * u::m;
    constexpr meters_t physics_evict_radius = 512.0f * u::m;
    constexpr meters_t spawn_physics_prime_radius = 900.0f * u::m;
    constexpr meters_t teleport_prime_radius = 768.0f * u::m;

    struct PlayStencil {
      std::array<terrain::TerrainIndex, 4> sites;
      std::array<blend_weight_t, 4> weights;

      PlayStencil (const terrain::TerrainDomain& domain,
                   meters_t x_pos,
                   meters_t z_pos) {
        const std::size_t width = domain.width ();
        const std::size_t height = domain.height ();
        const proportion_t x =
          terrain::wrap_coordinate (
            (x_pos / domain.spacing_x ()).numerical_value_in (one),
            static_cast<float> (width)) *
          proportion[one];
        const proportion_t z =
          terrain::wrap_coordinate (
            (z_pos / domain.spacing_z ()).numerical_value_in (one),
            static_cast<float> (height)) *
          proportion[one];
        const std::size_t x0 =
          static_cast<std::size_t> (std::floor (x.numerical_value_in (one)));
        const std::size_t z0 =
          static_cast<std::size_t> (std::floor (z.numerical_value_in (one)));
        const std::size_t x1 = (x0 + 1) % width;
        const std::size_t z1 = (z0 + 1) % height;
        const blend_weight_t tx =
          (x.numerical_value_in (one) - static_cast<float> (x0)) *
          blend_weight[one];
        const blend_weight_t tz =
          (z.numerical_value_in (one) - static_cast<float> (z0)) *
          blend_weight[one];
        const blend_weight_t sx = 1.0f * blend_weight[one] - tx;
        const blend_weight_t sz = 1.0f * blend_weight[one] - tz;
        const auto prod = [] (blend_weight_t a, blend_weight_t b) {
          return quantity_cast<blend_weight> (
            quantity_cast<dimensionless> (a * b));
        };
        sites = { terrain::TerrainIndex { x0, z0 },
                  terrain::TerrainIndex { x1, z0 },
                  terrain::TerrainIndex { x0, z1 },
                  terrain::TerrainIndex { x1, z1 } };
        weights = {
          prod (sx, sz), prod (tx, sz), prod (sx, tz), prod (tx, tz)
        };
      }

      template <auto Field>
      auto sample (const GeneratedWorld& generated) const {
        using Value =
          decltype (generated.template reading_at_cell<Field> (sites[0]));
        Value result {};
        for (std::size_t k = 0; k < 4; ++k)
          result += weights[k].numerical_value_in (one) *
                    generated.template reading_at_cell<Field> (sites[k]);
        return result;
      }

      terrain::SurfaceElevation
      sample_elevation (const map::SurfaceGeometry& surface) const {
        const auto& col = spatial::get<terrain::surface_elevation> (surface);
        const terrain::TerrainDomain& domain = surface.domain ();
        const terrain::SurfaceElevation anchor = col[domain.offset (sites[0])];
        terrain::ElevationChange offset {};
        for (std::size_t k = 0; k < 4; ++k)
          offset += weights[k].numerical_value_in (one) *
                    (col[domain.offset (sites[k])] - anchor);
        return anchor + offset;
      }
    };

    terrain::TerrainNormal sample_coarse_normal (
      const map::SurfaceGeometry& surface, meters_t x, meters_t z) {
      const terrain::TerrainDomain& domain = surface.domain ();
      const meters_t step_x = domain.spacing_x ();
      const meters_t step_z = domain.spacing_z ();
      const auto h = [&] (meters_t px, meters_t pz) {
        return PlayStencil (domain, px, pz).sample_elevation (surface);
      };
      const grade_t dx = quantity_cast<grade> (
        quantity_cast<isq::length> (h (x + step_x, z) - h (x - step_x, z)) /
        (2.0f * step_x));
      const grade_t dz = quantity_cast<grade> (
        quantity_cast<isq::length> (h (x, z + step_z) - h (x, z - step_z)) /
        (2.0f * step_z));
      const Vec3 n = normalized (Vec3 (
        -dx.numerical_value_in (one), 1.0f, -dz.numerical_value_in (one)));
      return n * terrain::terrain_normal[one];
    }

    bool stream_roots_dry (const map::SurfaceGeometry& surface,
                           const terrain::WaterView& water,
                           meters_t x,
                           meters_t z) {
      const terrain::TerrainDomain& domain = surface.domain ();
      return woodland::roots_dry (x, z, [&] (meters_t px, meters_t pz) {
        const terrain::SurfaceElevation ground =
          PlayStencil (domain, px, pz).sample_elevation (surface);
        const position_t where = position (Vec3 (
          px.numerical_value_in (u::m), 0.0f, pz.numerical_value_in (u::m)));
        const terrain::SurfaceElevation level =
          water.sample<terrain::surface_elevation> (where);
        return level - ground;
      });
    }

    proportion_t stream_autumn_at (const AutumnBand& autumn,
                                   meters_t x,
                                   meters_t z,
                                   meters_t width,
                                   meters_t depth,
                                   meters_t elev,
                                   std::uint32_t seed) {
      const noise_signal_t grove =
        periodic_noise (x / width, z / depth, autumn.width_laps, 0xa07ae1u);
      const proportion_t relative =
        std::clamp (
          0.28f +
            0.78f *
              ((elev - autumn.low) / autumn.span).numerical_value_in (one) +
            0.30f * (forest_hash (seed, 8u).numerical_value_in (one) - 0.5f) +
            0.50f * (grove.numerical_value_in (one) - 0.5f),
          0.0f,
          1.0f) *
        proportion[one];
      return band (0.0f * proportion[one], 1.0f * proportion[one], relative);
    }

  }

  GlobalStandRasters synthesize_global_stand (const GeneratedWorld& generated,
                                              std::uint32_t seed,
                                              const PlacesPlan* places,
                                              const RasterFiles& files) {
    MOPPE_PROFILE_ZONE ("Forest::synthesize_global_stand");
    GlobalStandRasters out;
    const map::SurfaceGeometry& surface = generated.surface ();
    const terrain::TerrainDomain& domain = surface.domain ();
    const terrain::WaterView water = generated.water_view ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    if (width <= 0.0f * u::m || depth <= 0.0f * u::m)
      return out;

    // Analytic autumn elevation quantiles across dry forested cells.
    out.autumn.width_laps = std::max<std::uint32_t> (
      1,
      static_cast<std::uint32_t> (
        std::round ((width / (300.0f * u::m)).numerical_value_in (one))));
    const std::size_t stride = std::max<std::size_t> (
      1, std::max (domain.width (), domain.height ()) / 512);
    const auto& elev_col = spatial::get<terrain::surface_elevation> (surface);
    std::vector<meters_t> forested_elevs;
    forested_elevs.reserve ((domain.width () / stride + 1) *
                            (domain.height () / stride + 1) / 2);
    constexpr terrain::ElevationChange wet_depth =
      0.02f * terrain::surface_elevation[u::m];
    for (std::size_t rz = 0; rz < domain.height (); rz += stride) {
      for (std::size_t rx = 0; rx < domain.width (); rx += stride) {
        const terrain::TerrainIndex site { rx, rz };
        const map::ForestCover cover =
          generated.reading_at_cell<map::forest_cover> (site);
        const map::PineAbundance pine =
          generated.reading_at_cell<map::pine_abundance> (site);
        const map::MountainBirchAbundance fell =
          generated.reading_at_cell<map::mountain_birch_abundance> (site);
        if (cover <= 0.08f * map::forest_cover[one] &&
            pine <= 0.10f * map::pine_abundance[one] &&
            fell <= 0.10f * map::mountain_birch_abundance[one])
          continue;
        const terrain::SurfaceElevation ground = elev_col[domain.offset (site)];
        const position_t pos =
          position (Vec3 ((static_cast<float> (rx) * domain.spacing_x ())
                            .numerical_value_in (u::m),
                          0.0f,
                          (static_cast<float> (rz) * domain.spacing_z ())
                            .numerical_value_in (u::m)));
        if (water.sample<terrain::surface_elevation> (pos) - ground > wet_depth)
          continue;
        forested_elevs.push_back (
          ground.delta_from_zero ().numerical_value_in (u::m) * u::m);
      }
    }
    if (!forested_elevs.empty ()) {
      const auto quantile = [&] (proportion_t q) {
        auto at = forested_elevs.begin () +
                  static_cast<std::ptrdiff_t> (q.numerical_value_in (one) *
                                               (forested_elevs.size () - 1));
        std::nth_element (forested_elevs.begin (), at, forested_elevs.end ());
        return *at;
      };
      out.autumn.low = quantile (0.08f * proportion[one]);
      const meters_t high = quantile (0.58f * proportion[one]);
      out.autumn.span = std::max (high - out.autumn.low, 1.0f * u::m);
    }

    const meters_t longest = std::max (width, depth);
    const auto size = static_cast<std::uint32_t> (std::clamp (
      std::ceil ((longest / (3.0f * u::m)).numerical_value_in (one)),
      256.0f,
      1024.0f));
    const meters_t step_x = width / static_cast<float> (size);
    const meters_t step_z = depth / static_cast<float> (size);
    const woodland::Groves groves { width, depth, seed };
    const std::size_t texels = std::size_t (size) * size;
    RasterCache cache;
    const auto fields = generated.play_field_key ();
    if (!files.empty () && !fields.empty ()) {
      MOPPE_PROFILE_ZONE ("startup.lookup_stand");
      // Increment for a change to the stand shading or the play-field
      // sampling and quantization. The autumn band also feeds local tree
      // placement, so compute it directly on every launch.
      constexpr std::uint64_t version = 1;
      const auto bits = [] (meters_t distance) {
        return std::bit_cast<std::uint32_t> (meters_value (distance));
      };
      cache.files = files;
      cache.key = { version,
                    seed,
                    size,
                    domain.width (),
                    domain.height (),
                    bits (width),
                    bits (depth),
                    bits (out.autumn.low),
                    bits (out.autumn.span),
                    out.autumn.width_laps };
      cache.key.insert (cache.key.end (), fields.begin (), fields.end ());
      if (places) {
        // Only the horizontal clearings and railway mask enter cleared().
        cache.key.push_back (bits (x_of (places->period)));
        cache.key.push_back (bits (z_of (places->period)));
        for (const auto& c : places->clearings) {
          cache.key.push_back (bits (x_of (c.centre)));
          cache.key.push_back (bits (z_of (c.centre)));
          cache.key.push_back (bits (c.radius));
        }
        std::vector<std::uint64_t> track;
        for (auto i = places->track.begin (); i != places->track.end ();) {
          i = std::find (i, places->track.end (), true);
          if (i == places->track.end ())
            break;
          track.push_back (
            static_cast<std::uint64_t> (i - places->track.begin ()));
          ++i;
        }
        cache.key.push_back (places->track.size ());
        cache.key.push_back (RasterCache::digest (track));
      }
    }
    out.closure_size = size;
    out.closure_rgba.resize (texels * 4);
    out.species_size = size;
    out.species_rgba.resize (texels * 4);
    out.litter_size = size;
    out.litter.resize (texels);
    if (!cache.files.empty ()) {
      MOPPE_PROFILE_ZONE ("startup.read_stand");
      if (cache.load ({ out.closure_rgba, out.species_rgba, out.litter }))
        return out;
    }

    std::vector<proportion_t> raw_closure (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_height (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_density (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_warmth (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_broadleaf (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_pine (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_autumn (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_peak (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> raw_litter (texels, 0.0f * proportion[one]);

    constexpr meters_t max_canopy_height = 48.0f * u::m;
    parallel_for (size, 16, [&] (std::size_t z_begin, std::size_t z_end) {
      for (std::size_t tz = z_begin; tz < z_end; ++tz) {
        const meters_t z = (static_cast<float> (tz) + 0.5f) * step_z;
        const std::size_t row = tz * size;
        for (std::uint32_t tx = 0; tx < size; ++tx) {
          const meters_t x = (static_cast<float> (tx) + 0.5f) * step_x;
          const PlayStencil stencil (domain, x, z);
          const terrain::SurfaceElevation ground =
            stencil.sample_elevation (surface);
          const position_t pos = position (Vec3 (
            x.numerical_value_in (u::m), 0.0f, z.numerical_value_in (u::m)));
          if (water.sample<terrain::surface_elevation> (pos) - ground >
              wet_depth)
            continue;
          if (places &&
              cleared (*places,
                       position (Vec3 (
                         x.numerical_value_in (u::m),
                         ground.delta_from_zero ().numerical_value_in (u::m),
                         z.numerical_value_in (u::m)))))
            continue;
          const proportion_t substrate = woodland::soil_suitability (
            stencil.sample<map::bedrock_exposure> (generated),
            stencil.sample<map::alvar_abundance> (generated),
            sample_coarse_normal (surface, x, z));
          if (substrate <= 0.01f * proportion[one])
            continue;
          const map::ForestCover cover =
            stencil.sample<map::forest_cover> (generated);
          const map::PineAbundance pine =
            stencil.sample<map::pine_abundance> (generated);
          const map::MountainBirchAbundance fell =
            stencil.sample<map::mountain_birch_abundance> (generated);
          const map::BurnRecency burn =
            stencil.sample<map::burn_recency> (generated);
          const auto unrouted = woodland::off_routes (
            stencil.sample<map::trail_influence> (generated),
            stencil.sample<map::home_base_influence> (generated));
          auto pop = woodland::canopy_population (cover, substrate);
          const auto open_pop =
            woodland::open_population (pine, fell, unrouted, substrate);
          const proportion_t grove = groves (x, z);
          const map::SurfaceMoisture moisture =
            stencil.sample<map::surface_moisture> (generated);
          const auto pioneer_pop =
            grove > 0.0f * proportion[one]
              ? woodland::pioneer_population (
                  grove,
                  moisture,
                  stencil.sample<map::tree_habitat> (generated),
                  unrouted,
                  substrate)
              : 0.0f * proportion[one];
          const bool pioneer = pioneer_pop > pop && pioneer_pop >= open_pop;
          pop = std::max ({ pop, open_pop, pioneer_pop });
          const bool burnt = burn > 1e-6f * map::burn_recency[one];
          const proportion_t snag_pop =
            (burnt
               ? 0.42f *
                   cr::exp (0.4f * cr::log (burn.numerical_value_in (one))) *
                   substrate.numerical_value_in (one)
               : 0.0f) *
            proportion[one];
          const proportion_t total_pop =
            std::min (pop + snag_pop, 1.0f * proportion[one]);
          if (total_pop <= 0.005f * proportion[one])
            continue;

          const map::SpruceAbundance spruce =
            stencil.sample<map::spruce_abundance> (generated);
          const map::BirchAbundance birch =
            stencil.sample<map::birch_abundance> (generated);
          const map::SphagnumAbundance bog =
            stencil.sample<map::sphagnum_abundance> (generated);
          const map::StandRecovery recovery =
            stencil.sample<map::stand_recovery> (generated);

          const proportion_t sp_total = spruce + pine + birch + fell;
          const scale_factor_t inv_sp =
            (sp_total > 1e-4f * proportion[one]
               ? 1.0f / sp_total.numerical_value_in (one)
               : 0.0f) *
            scale_factor[one];
          const bool young = recovery < 0.5f * map::stand_recovery[one];
          const auto share = [inv_sp] (auto species, proportion_t fallback) {
            return inv_sp > 0.0f * scale_factor[one]
                     ? species.numerical_value_in (one) *
                         inv_sp.numerical_value_in (one) * proportion[one]
                     : fallback;
          };
          proportion_t w_spruce =
            share (spruce, (young ? 0.0f : 1.0f) * proportion[one]);
          proportion_t w_pine = share (pine, {});
          proportion_t w_birch =
            share (birch, (young ? 1.0f : 0.0f) * proportion[one]);
          const proportion_t w_fell = share (fell, {});
          // Shift spruce share toward birch inside birch groves / pioneer
          // stands.
          const proportion_t birch_shift =
            (pioneer ? 1.0f
                     : std::clamp (
                         woodland::birch_probability (cover, grove, moisture)
                           .numerical_value_in (one),
                         0.0f,
                         1.0f)) *
            proportion[one];
          w_birch += w_spruce * birch_shift.numerical_value_in (one);
          w_spruce *= (1.0f - birch_shift.numerical_value_in (one));
          if (pioneer) {
            w_birch += w_pine;
            w_pine = {};
          }

          const proportion_t live_share =
            (pop / std::max (total_pop, 1e-4f * proportion[one]))
              .numerical_value_in (one) *
            proportion[one];
          const proportion_t snag_share = 1.0f * proportion[one] - live_share;
          w_spruce *= live_share.numerical_value_in (one);
          w_pine *= live_share.numerical_value_in (one);
          w_birch *= live_share.numerical_value_in (one);
          const proportion_t wf = w_fell * live_share.numerical_value_in (one);

          const auto rec_shrink = woodland::recovery_scale (recovery);
          const auto vigour = tree_vigour (cover, moisture);
          // From above it is the area of each crown that contributes colour.
          // Use the same height and radius ratios as the streamed instances,
          // including the spreading fell birches and the stunted bog pines.
          const meters_t spruce_size =
            spruce_height * (1.0f - 0.6f * w_fell.numerical_value_in (one));
          const meters_t pine_size =
            pine_height *
            std::lerp (1.0f, 0.28f, bog.numerical_value_in (one)) *
            (1.0f - 0.4f * w_fell.numerical_value_in (one));
          constexpr meters_t fell_size =
            birch_height * woodland::fell_shrink.numerical_value_in (one);
          const scale_factor_t growth =
            1.5f * vigour * rec_shrink.numerical_value_in (one);
          const meters_t h_spruce =
            spruce_size * growth.numerical_value_in (one) * 0.86f;
          const meters_t h_pine =
            pine_size * growth.numerical_value_in (one) * 0.92f;
          const meters_t h_birch =
            birch_height * growth.numerical_value_in (one) * 0.90f;
          const meters_t h_fell =
            fell_size * growth.numerical_value_in (one) * 0.82f;

          const auto relative_area = [cover] (meters_t size, ForestForm form) {
            constexpr meters_t reference =
              spruce_height * stand_radius.numerical_value_in (one);
            const meters_t radius =
              size * crown_width (form, cover).numerical_value_in (one);
            const auto ratio = (radius / reference).numerical_value_in (one);
            return ratio * ratio;
          };
          const float opt_spruce =
            w_spruce.numerical_value_in (one) * 0.92f *
            relative_area (spruce_size, ForestForm::Conifer);
          const float opt_pine =
            w_pine.numerical_value_in (one) * 0.52f *
            relative_area (1.22f * pine_size, ForestForm::Pine);
          const float opt_birch =
            w_birch.numerical_value_in (one) * 0.68f *
            relative_area (birch_height, ForestForm::Broadleaf);
          const float opt_fell =
            wf.numerical_value_in (one) * 0.45f *
            relative_area (fell_size, ForestForm::FellBirch);
          const float opt_snag = snag_share.numerical_value_in (one) * 0.06f;
          const float opt_weight =
            opt_spruce + opt_pine + opt_birch + opt_fell + opt_snag;
          const meters_t top_height =
            opt_weight > 1e-4f ? (opt_spruce * h_spruce + opt_pine * h_pine +
                                  opt_birch * h_birch + opt_fell * h_fell) /
                                   opt_weight
                               : 0.0f * u::m;

          const float crown_depth =
            1.15f * total_pop.numerical_value_in (one) *
            std::lerp (0.55f, 1.0f, rec_shrink.numerical_value_in (one));
          const float opt_depth = crown_depth * opt_weight;
          const meters_t elev_m =
            ground.delta_from_zero ().numerical_value_in (u::m) * u::m;
          const noise_signal_t autumn_grove = periodic_noise (
            x / width, z / depth, out.autumn.width_laps, 0xa07ae1u);
          const proportion_t autumn_val =
            band (0.0f * proportion[one],
                  1.0f * proportion[one],
                  std::clamp (
                    0.28f +
                      0.78f * ((elev_m - out.autumn.low) / out.autumn.span)
                                .numerical_value_in (one) +
                      0.50f * (autumn_grove.numerical_value_in (one) - 0.5f),
                    0.0f,
                    1.0f) *
                    proportion[one]);
          const proportion_t broadleaf_share =
            (opt_weight > 1e-4f ? (opt_birch + opt_fell) / opt_weight : 0.0f) *
            proportion[one];
          const proportion_t warmth =
            broadleaf_share * autumn_val.numerical_value_in (one);
          const proportion_t pine_share =
            (opt_weight > 1e-4f ? opt_pine / opt_weight : 0.0f) *
            proportion[one];
          // Emergent mature and ancient trees rise up to ~1.48x above the
          // stand mean crown top; keep the bounding shell conservative.
          const meters_t peak_height =
            opt_depth > 0.015f ? top_height * 1.48f : 0.0f * u::m;
          const float litter_depth = 0.35f * crown_depth *
                                     unrouted.numerical_value_in (one) *
                                     (w_birch + wf).numerical_value_in (one) *
                                     autumn_val.numerical_value_in (one);

          const std::size_t idx = row + tx;
          raw_closure[idx] = (1.0f - cr::exp (-crown_depth)) * proportion[one];
          raw_height[idx] =
            std::clamp (
              (top_height / max_canopy_height).numerical_value_in (one),
              0.0f,
              1.0f) *
            proportion[one];
          raw_density[idx] = (1.0f - cr::exp (-opt_depth)) * proportion[one];
          raw_warmth[idx] =
            std::clamp (warmth, 0.0f * proportion[one], 1.0f * proportion[one]);
          raw_broadleaf[idx] = std::clamp (
            broadleaf_share, 0.0f * proportion[one], 1.0f * proportion[one]);
          raw_pine[idx] = std::clamp (
            pine_share, 0.0f * proportion[one], 1.0f * proportion[one]);
          raw_autumn[idx] = autumn_val;
          raw_peak[idx] =
            std::clamp (
              (peak_height / max_canopy_height).numerical_value_in (one),
              0.0f,
              1.0f) *
            proportion[one];
          raw_litter[idx] =
            (1.0f - cr::exp (-2.5f * litter_depth)) * proportion[one];
        }
      }
    });

    // Blur stand closure over two 3x3 passes (matching spread_stand) and litter
    // over one pass so ground shading reads a stand rather than a sharp texel.
    const auto box_blur = [size] (std::vector<proportion_t>& grid, int passes) {
      std::vector<proportion_t> temp (grid.size ());
      for (int pass = 0; pass < passes; ++pass) {
        parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t z = begin; z < end; ++z) {
            const proportion_t* src = grid.data () + z * size;
            proportion_t* dst = temp.data () + z * size;
            dst[0] = (src[size - 1] + src[0] + src[1]) / 3.0f;
            for (std::uint32_t x = 1; x + 1 < size; ++x)
              dst[x] = (src[x - 1] + src[x] + src[x + 1]) / 3.0f;
            dst[size - 1] = (src[size - 2] + src[size - 1] + src[0]) / 3.0f;
          }
        });
        parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t z = begin; z < end; ++z) {
            const std::size_t zp = z == 0 ? size - 1 : z - 1;
            const std::size_t zn = z + 1 == size ? 0 : z + 1;
            const proportion_t* s0 = temp.data () + zp * size;
            const proportion_t* s1 = temp.data () + z * size;
            const proportion_t* s2 = temp.data () + zn * size;
            proportion_t* dst = grid.data () + z * size;
            for (std::uint32_t x = 0; x < size; ++x)
              dst[x] = (s0[x] + s1[x] + s2[x]) / 3.0f;
          }
        });
      }
    };
    box_blur (raw_closure, 2);
    box_blur (raw_litter, 1);

    // Dilate peak crown height by one 3x3 periodic neighbourhood so the lifted
    // canopy bounding shell covers stand edges, lakeshores, and road walls
    // conservatively without clipping emergent edge crowns. Also bleed species
    // and autumn shares one texel into empty neighbours so bilinear edge
    // filtering never turns shoreline birches falsely green.
    std::vector<proportion_t> dilated_peak (texels, 0.0f * proportion[one]);
    std::vector<proportion_t> edge_broadleaf = raw_broadleaf;
    std::vector<proportion_t> edge_pine = raw_pine;
    std::vector<proportion_t> edge_autumn = raw_autumn;
    {
      std::vector<proportion_t> peak_x (texels, 0.0f * proportion[one]);
      parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t z = begin; z < end; ++z) {
          const proportion_t* src = raw_peak.data () + z * size;
          proportion_t* dst = peak_x.data () + z * size;
          dst[0] = std::max ({ src[size - 1], src[0], src[1] });
          for (std::uint32_t x = 1; x + 1 < size; ++x)
            dst[x] = std::max ({ src[x - 1], src[x], src[x + 1] });
          dst[size - 1] = std::max ({ src[size - 2], src[size - 1], src[0] });
        }
      });
      parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t z = begin; z < end; ++z) {
          const std::size_t zp = z == 0 ? size - 1 : z - 1;
          const std::size_t zn = z + 1 == size ? 0 : z + 1;
          const proportion_t* s0 = peak_x.data () + zp * size;
          const proportion_t* s1 = peak_x.data () + z * size;
          const proportion_t* s2 = peak_x.data () + zn * size;
          proportion_t* dst = dilated_peak.data () + z * size;
          for (std::uint32_t x = 0; x < size; ++x) {
            dst[x] = std::max ({ s0[x], s1[x], s2[x] });
            const std::size_t idx = z * size + x;
            if (raw_density[idx] > 0.004f * proportion[one] ||
                dst[x] <= 0.0f * proportion[one])
              continue;
            proportion_t w_sum = 0.0f * proportion[one];
            proportion_t b_sum = 0.0f * proportion[one];
            proportion_t p_sum = 0.0f * proportion[one];
            proportion_t a_sum = 0.0f * proportion[one];
            const std::size_t xp = x == 0 ? size - 1 : x - 1;
            const std::size_t xn = x + 1 == size ? 0 : x + 1;
            const std::array<std::size_t, 3> zs { zp, z, zn };
            const std::array<std::size_t, 3> xs { xp, x, xn };
            for (const std::size_t nz : zs) {
              const std::size_t row_off = nz * size;
              for (const std::size_t nx : xs) {
                const std::size_t ni = row_off + nx;
                const proportion_t w = raw_density[ni];
                if (w <= 0.004f * proportion[one])
                  continue;
                w_sum += w;
                b_sum += w.numerical_value_in (one) * raw_broadleaf[ni];
                p_sum += w.numerical_value_in (one) * raw_pine[ni];
                a_sum += w.numerical_value_in (one) * raw_autumn[ni];
              }
            }
            if (w_sum > 1e-4f * proportion[one]) {
              const magnitude_t inv_w =
                (1.0f / w_sum.numerical_value_in (one)) * one;
              edge_broadleaf[idx] = b_sum * inv_w;
              edge_pine[idx] = p_sum * inv_w;
              edge_autumn[idx] = a_sum * inv_w;
            }
          }
        }
      });
    }

    auto pack = [] (proportion_t v) {
      return static_cast<std::uint8_t> (std::lround (
        255.0f * std::clamp (v.numerical_value_in (one), 0.0f, 1.0f)));
    };
    parallel_for (texels, 16384, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i) {
        out.closure_rgba[i * 4 + 0] = pack (raw_closure[i]);
        out.closure_rgba[i * 4 + 1] = pack (raw_height[i]);
        out.closure_rgba[i * 4 + 2] = pack (raw_density[i]);
        out.closure_rgba[i * 4 + 3] = pack (raw_warmth[i]);
        out.species_rgba[i * 4 + 0] = pack (edge_broadleaf[i]);
        out.species_rgba[i * 4 + 1] = pack (edge_pine[i]);
        out.species_rgba[i * 4 + 2] = pack (edge_autumn[i]);
        out.species_rgba[i * 4 + 3] = pack (dilated_peak[i]);
        out.litter[i] = pack (raw_litter[i]);
      }
    });
    if (!cache.files.empty ()) {
      MOPPE_PROFILE_ZONE ("startup.save_stand");
      cache.save ({ out.closure_rgba, out.species_rgba, out.litter });
    }
    return out;
  }

  void plan_forest_tile (const ForestStreamContext& ctx,
                         const AutumnBand& autumn,
                         int tiles_x,
                         int tiles_z,
                         int tx,
                         int tz,
                         const std::unordered_set<std::uint32_t>& felled_ids,
                         std::vector<render::ForestInstance>& out_instances,
                         std::vector<mov::Trunk>* out_trunks,
                         const terrain::FineTerrainCache::Snapshot* fine_snap) {
    out_instances.clear ();
    if (out_trunks)
      out_trunks->clear ();
    if (!ctx.generated || tiles_x <= 0 || tiles_z <= 0)
      return;
    const auto owned_snap = (!fine_snap && ctx.fine_terrain)
                              ? ctx.fine_terrain->snapshot ()
                              : nullptr;
    const terrain::FineTerrainCache::Snapshot* fine =
      fine_snap ? fine_snap : owned_snap.get ();
    const GeneratedWorld& generated = *ctx.generated;
    const map::SurfaceGeometry& surface = generated.surface ();
    const terrain::TerrainDomain& domain = surface.domain ();
    const terrain::WaterView water = generated.water_view ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    if (width <= 0.0f * u::m || depth <= 0.0f * u::m)
      return;

    const int wx_tile = terrain::wrap_index (tx, tiles_x);
    const int wz_tile = terrain::wrap_index (tz, tiles_z);
    const meters_t tile_w = width / static_cast<float> (tiles_x);
    const meters_t tile_d = depth / static_cast<float> (tiles_z);
    const meters_t x_lo = static_cast<float> (wx_tile) * tile_w;
    const meters_t x_hi = static_cast<float> (wx_tile + 1) * tile_w;
    const meters_t z_lo = static_cast<float> (wz_tile) * tile_d;
    const meters_t z_hi = static_cast<float> (wz_tile + 1) * tile_d;

    const meters_t spacing = ctx.spacing;
    const std::uint32_t micro_nx =
      std::max<std::uint32_t> (1u,
                               static_cast<std::uint32_t> (std::round (
                                 (width / spacing).numerical_value_in (one))));
    const std::uint32_t micro_nz =
      std::max<std::uint32_t> (1u,
                               static_cast<std::uint32_t> (std::round (
                                 (depth / spacing).numerical_value_in (one))));
    const meters_t micro_w = width / static_cast<float> (micro_nx);
    const meters_t micro_d = depth / static_cast<float> (micro_nz);
    const meters_t exclusion =
      spacing * woodland::exclusion_ratio.numerical_value_in (one);
    const square_meters_t exclusion_sq = exclusion * exclusion;
    const int halo_x =
      std::max (1,
                static_cast<int> (
                  std::ceil ((exclusion / micro_w).numerical_value_in (one))));
    const int halo_z =
      std::max (1,
                static_cast<int> (
                  std::ceil ((exclusion / micro_d).numerical_value_in (one))));

    const int gx_begin =
      static_cast<int> (std::floor ((x_lo / micro_w).numerical_value_in (one)));
    const int gx_end =
      static_cast<int> (std::ceil ((x_hi / micro_w).numerical_value_in (one)));
    const int gz_begin =
      static_cast<int> (std::floor ((z_lo / micro_d).numerical_value_in (one)));
    const int gz_end =
      static_cast<int> (std::ceil ((z_hi / micro_d).numerical_value_in (one)));
    const int gx0 = gx_begin - halo_x;
    const int gz0 = gz_begin - halo_z;
    const int span_x = (gx_end + halo_x) - gx0;
    const int span_z = (gz_end + halo_z) - gz0;

    const woodland::Groves groves { width, depth, ctx.seed };

    struct TileCandidate {
      woodland::Candidate tree {};
      std::uint32_t id = 0;
    };
    struct CellSlot {
      std::array<TileCandidate, 2> items {};
      std::uint8_t count = 0;
    };
    std::vector<CellSlot> grid (static_cast<std::size_t> (span_x) * span_z);

    // Reserve orchard cells before the random proposals, including the
    // halo so neighbours across a tile or world seam see the same rows.
    std::uint32_t last_id = 2u * micro_nx * micro_nz;
    if (apple_form && ctx.places) {
      const auto period = plan_extent (width, depth);
      const auto centre = plan_position ((x_lo + x_hi) / 2, (z_lo + z_hi) / 2);
      constexpr auto reach = 26.0f * u::m;
      for (const Farm& farm : ctx.places->farms) {
        for (const Building& house : farm.buildings) {
          if (house.kind != Building::Kind::house)
            continue;
          const auto offset =
            terrain::minimum_image (plan (house.at) - centre, period);
          last_id += 7;
          if (!farm.kept || farm.ruined ||
              abs (x_of (offset)) > tile_w / 2 + reach + halo_x * micro_w ||
              abs (z_of (offset)) > tile_d / 2 + reach + halo_z * micro_d)
            continue;
          auto tree_id = last_id - 7;
          for (const auto spot : garden_sites (house, period)) {
            ++tree_id;
            const meters_t x = x_of (spot), z = z_of (spot);
            const int ix = terrain::wrap_index (
              int ((x / micro_w).numerical_value_in (one)) - gx0, micro_nx);
            const int iz = terrain::wrap_index (
              int ((z / micro_d).numerical_value_in (one)) - gz0, micro_nz);
            if (ix >= span_x || iz >= span_z)
              continue;
            const PlayStencil stencil (domain, x, z);
            const auto cover = stencil.sample<map::forest_cover> (generated);
            // Judge a tended plot by its coarse slope, not the aspect of
            // one refined triangle. A gardener can improve dry soil, but
            // cannot drain a bog or plant straight into exposed rock.
            const auto plot = mov::mesh_triangle (
              surface, spot, nullptr, &generated.road_surface ());
            const auto& n = direction_value (plot.normal);
            constexpr auto orchard_limit = 135.0f * u::m;
            if (plot.height - generated.params ().water_level > orchard_limit ||
                n[1] < 0.96f || n[2] < -0.20f ||
                cover > 0.65f * map::forest_cover[one] ||
                stencil.sample<map::surface_moisture> (generated) >
                  0.70f * map::surface_moisture[one] ||
                stencil.sample<map::sphagnum_abundance> (generated) >
                  0.12f * map::sphagnum_abundance[one] ||
                stencil.sample<map::bedrock_exposure> (generated) >
                  0.35f * map::bedrock_exposure[one] ||
                stencil.sample<map::trail_influence> (generated) >
                  0.45f * map::trail_influence[one] ||
                !stream_roots_dry (surface, water, x, z))
              continue;
            for (int j = iz; j < span_z; j += micro_nz)
              for (int i = ix; i < span_x; i += micro_nx) {
                auto& slot = grid[j * span_x + i];
                slot.count = 1;
                slot.items[0] = { .tree = { .x = x,
                                            .z = z,
                                            .cover = cover,
                                            .origin = woodland::Origin::orchard,
                                            .identity = lattice_hash (
                                              tree_id, 0, ctx.seed) },
                                  .id = tree_id };
              }
          }
        }
      }
    }

    for (int gz = gz0; gz < gz0 + span_z; ++gz) {
      const auto wgz =
        static_cast<std::uint32_t> (terrain::wrap_index (gz, int (micro_nz)));
      for (int gx = gx0; gx < gx0 + span_x; ++gx) {
        const auto wgx =
          static_cast<std::uint32_t> (terrain::wrap_index (gx, int (micro_nx)));
        CellSlot& slot =
          grid[static_cast<std::size_t> (gz - gz0) * span_x + (gx - gx0)];
        if (slot.count)
          continue;
        for (std::uint32_t k = 0; k < 2; ++k) {
          const std::uint32_t identity =
            lattice_hash (wgx, wgz, ctx.seed ^ (k * 0x9e3779b9u));
          const proportion_t plant_draw = woodland::draw (identity, 2);
          if (plant_draw.numerical_value_in (one) >
              woodland::proposal_scale_max.numerical_value_in (one))
            continue;
          const meters_t x =
            (static_cast<float> (wgx) + hash_lane (identity, 0)) * micro_w;
          const meters_t z =
            (static_cast<float> (wgz) + hash_lane (identity, 1)) * micro_d;
          const PlayStencil stencil (domain, x, z);
          const proportion_t substrate = woodland::soil_suitability (
            stencil.sample<map::bedrock_exposure> (generated),
            stencil.sample<map::alvar_abundance> (generated),
            sample_coarse_normal (surface, x, z));
          const auto candidate = woodland::recruit (
            x,
            z,
            identity,
            plant_draw,
            substrate,
            groves,
            [&]<typename Field> (Field) {
              return stencil.sample<Field {}> (generated);
            },
            [&] { return stream_roots_dry (surface, water, x, z); });
          if (candidate) {
            const std::uint32_t tree_id = (wgz * micro_nx + wgx) * 2u + k + 1u;
            slot.items[slot.count++] = { *candidate, tree_id };
          }
        }
      }
    }

    const auto owns_point = [&] (meters_t x, meters_t z) {
      const auto axis_tile = [] (meters_t coord, meters_t period, int count) {
        if (count <= 1)
          return 0;
        const float w = terrain::wrap_coordinate (meters_value (coord),
                                                  meters_value (period));
        return std::min (count - 1,
                         int (w / meters_value (period) * float (count)));
      };
      return axis_tile (x, width, tiles_x) == wx_tile &&
             axis_tile (z, depth, tiles_z) == wz_tile;
    };

    const terrain::RoadSurface& roads = generated.road_surface ();
    // Where two carts meet a driver must see round the bend. A track only
    // keeps its own shoulder clear, a walk hardly that. The people who
    // look after a way also cut it back a little farther.
    const auto verge_of = [&roads] (const terrain::RoadSample& road) {
      if (road.tier == terrain::WayTier::Highway)
        return 4.5f * u::m;
      const auto room = terrain::by_width<meters_t> (
        road.half_width, 2.2f * u::m, 0.60f * u::m, 0.25f * u::m);
      if (road.paved || road.bridge)
        return room;
      const auto care = roads.tread_use (road).upkeep.numerical_value_in (one);
      return room * (1.0f + 0.15f * care);
    };
    // One pair of wheels at most: the forest stands right beside them.
    const auto close_set = [] (const terrain::RoadSample& road) {
      return road.found && !road.paved &&
             terrain::single_track (road.half_width) > .5f * proportion[one];
    };
    // A spruce carries live limbs almost to the ground. Grow
    // smaller trees on the cleared shoulder. Let older ones
    // stand a little taller, keeping the same low-branch limit.
    const auto fit_verge = [] (render::ForestInstance& tree, meters_t margin) {
      if (tree.species != ForestForm::Conifer)
        return;
      const meters_t room = 0.78f * (margin + 0.47f * u::m);
      if (tree.crown_radius <= room)
        return;
      tree.height = std::min (
        tree.height, room * (tree.age == ForestAge::Sapling ? 5.26f : 6.40f));
      tree.crown_radius = room;
    };
    // Side light from the road keeps the lower branches alive, so the
    // forest meets it as a wall of leaves instead of a row of poles.
    const auto light_verge = [] (render::ForestInstance& tree,
                                 meters_t margin) {
      const auto deep = band (3.0f * u::m, 10.0f * u::m, margin);
      tree.canopy_cover =
        std::min (tree.canopy_cover.numerical_value_in (one),
                  std::lerp (0.14f, 0.60f, deep.numerical_value_in (one))) *
        proportion[one];
    };

    constexpr std::uint32_t understorey_ids =
      render::ForestInstance::undergrowth;
    constexpr std::uint32_t deadwood_ids = understorey_ids | 0x40000000u;
    const auto append = [&] (render::ForestInstance tree, std::uint32_t id) {
      tree.id = id;
      if (tree.species == render::ForestSpecies::Broadleaf ||
          tree.species == render::ForestSpecies::FellBirch ||
          tree.species == oak_form || tree.species == apple_form)
        tree.autumn = stream_autumn_at (autumn,
                                        x_of (tree.root),
                                        z_of (tree.root),
                                        width,
                                        depth,
                                        y_of (tree.root),
                                        tree.seed);
      out_instances.push_back (tree);
      if (out_trunks && tree.in_canopy ()) {
        mov::Trunk trunk = trunk_of (tree);
        trunk.tree_index = id;
        trunk.species = static_cast<std::uint8_t> (tree.species);
        out_trunks->push_back (trunk);
      }
    };

    // In or beside an actual water body, where the water stands above the
    // coarse ground, once the fine ground is known.
    const auto wet_at = [&] (meters_t x,
                             meters_t z,
                             terrain::SurfaceElevation elevation,
                             bool orchard) {
      constexpr terrain::ElevationChange wet_eps =
        0.02f * terrain::surface_elevation[u::m];
      constexpr terrain::ElevationChange touch_eps =
        0.005f * terrain::surface_elevation[u::m];
      constexpr terrain::ElevationChange fine_wet_eps =
        0.05f * terrain::surface_elevation[u::m];
      constexpr terrain::ElevationChange shore_margin =
        0.40f * terrain::surface_elevation[u::m];
      constexpr meters_t root_check = 4.0f * u::m;
      constexpr meters_t here {};
      constexpr std::array<std::pair<meters_t, meters_t>, 5> probes {
        { { here, here },
          { root_check, here },
          { -root_check, here },
          { here, root_check },
          { here, -root_check } }
      };
      for (const auto& [ox, oz] : probes) {
        const meters_t px = x + ox;
        const meters_t pz = z + oz;
        const terrain::SurfaceElevation coarse_e =
          PlayStencil (domain, px, pz).sample_elevation (surface);
        terrain::SurfaceElevation fine_e = elevation;
        if (ox != here || oz != here)
          fine_e =
            fine
              ? fine->sample_height (plan_position (px, pz)).value_or (coarse_e)
              : coarse_e;
        const position_t ppos = position (Vec3 (
          px.numerical_value_in (u::m), 0.0f, pz.numerical_value_in (u::m)));
        const terrain::SurfaceElevation wlevel =
          water.sample<terrain::surface_elevation> (ppos);
        const bool body_here = wlevel - coarse_e > wet_eps;
        // Dry water texels store the coarse ground, so a hollow in the
        // refined ground is not a pond unless its cell also touches water.
        // Taking every five-centimetre dip for one felled most of the wood.
        // Keep an orchard's whole plot clear of the real thing.
        const bool shore_here = wlevel - coarse_e > touch_eps;
        if (orchard ? body_here
                    : (body_here && wlevel + shore_margin > fine_e) ||
                        (shore_here && wlevel - fine_e > fine_wet_eps))
          return true;
      }
      return false;
    };

    // Kept garden trees occupy clearings, outside wild thinning.
    // Allocate their identities after *all* orchard slots, before tile
    // ownership and felling tests, so a reload cannot renumber neighbours.
    if (ctx.places) {
      for (const auto& kept : ctx.places->plantings) {
        const auto id = ++last_id;
        const auto x = x_of (kept.at), z = z_of (kept.at);
        if (!owns_point (x, z) || felled_ids.contains (id))
          continue;
        const auto patch = mov::mesh_triangle (surface, kept.at, fine, &roads);
        const PlayStencil stencil (domain, x, z);
        auto tree = present ({
          .position = at_height (kept.at, patch.height),
          .normal =
            direction_value (patch.normal) * terrain::terrain_normal[one],
          .cover = .26f * map::forest_cover[one],
          .moisture = stencil.sample<map::surface_moisture> (generated),
          .seed = lattice_hash (id, 0, ctx.seed),
          .form = kept.species,
        });
        tree.height = kept.height;
        tree.crown_radius = kept.crown_radius;
        append (tree, id);
      }
    }

    for (int gz = gz_begin; gz < gz_end; ++gz) {
      for (int gx = gx_begin; gx < gx_end; ++gx) {
        const CellSlot& cell =
          grid[static_cast<std::size_t> (gz - gz0) * span_x + (gx - gx0)];
        for (std::uint8_t ci = 0; ci < cell.count; ++ci) {
          const auto& [c, tree_id] = cell.items[ci];
          const bool orchard = c.origin == woodland::Origin::orchard;
          if (!owns_point (c.x, c.z))
            continue;
          // 1-hop local Matérn-II hard-core thinning: a candidate survives iff
          // no higher-priority candidate within `exclusion` exists in the
          // 3x3 micro-cell neighborhood (exact across tile boundaries).
          bool blocked = false;
          for (int dz = -halo_z; !blocked && dz <= halo_z; ++dz) {
            for (int dx = -halo_x; !blocked && dx <= halo_x; ++dx) {
              const CellSlot& ncell =
                grid[static_cast<std::size_t> (gz + dz - gz0) * span_x +
                     (gx + dx - gx0)];
              for (std::uint8_t ni = 0; ni < ncell.count; ++ni) {
                const auto& [n, other_id] = ncell.items[ni];
                if (other_id == tree_id)
                  continue;
                if (!woodland::precedes (n, c))
                  continue;
                const meters_t ddx =
                  terrain::minimum_image_delta (c.x - n.x, width);
                const meters_t ddz =
                  terrain::minimum_image_delta (c.z - n.z, depth);
                if (ddx * ddx + ddz * ddz < exclusion_sq) {
                  blocked = true;
                  break;
                }
              }
            }
          }
          if (blocked)
            continue;
          if (!felled_ids.empty () && felled_ids.contains (tree_id))
            continue;

          const plan_position_t spot = plan_position (c.x, c.z);
          const terrain::RoadSample road = roads.nearest (spot);
          // A forest track opens a narrower corridor than a country
          // road. Keep the actual deck, shoulder and walking line free.
          // Thin after the spacing test so reclaiming the verge never
          // moves existing trees or changes their network identities.
          meters_t margin = terrain::RoadSurface::reach;
          if (road.found) {
            const meters_t tread = road.half_width + road.shoulder;
            margin = abs (road.across) - tread;
            if (margin < verge_of (road))
              continue;
          }

          // Stand on the rendered triangle. The refined height texels
          // lie between its vertices, sometimes a whole root above them.
          // Keep the worker's snapshot for both height and slope.
          const mov::GroundContact patch = mov::mesh_triangle (
            surface, spot, fine, road.found ? &roads : nullptr);
          const terrain::SurfaceElevation elevation =
            terrain::surface_elevation_point (patch.height);
          const terrain::TerrainNormal normal =
            direction_value (patch.normal) * terrain::terrain_normal[one];
          const position_t pos = at_height (spot, patch.height);
          // Reject sites that turned too steep (sheer canyon cliffs) or sit
          // in/beside an actual water body (where water_level stands above
          // coarse ground) after fine refinement.
          if (normal.numerical_value_in (one)[1] < 0.78f)
            continue;
          if (wet_at (c.x, c.z, elevation, orchard))
            continue;
          if (ctx.places && cleared (*ctx.places, pos))
            continue;

          const PlayStencil stencil (domain, c.x, c.z);
          const map::SurfaceMoisture sampled_moisture =
            c.grove > 0.0f * proportion[one] &&
                c.moisture != 0.0f * map::surface_moisture[one]
              ? c.moisture
              : stencil.sample<map::surface_moisture> (generated);

          ForestSite site;
          site.position = pos;
          site.normal = normal;
          site.cover = c.cover;
          site.moisture = sampled_moisture;
          site.seed = c.identity;
          if (orchard) {
            if (margin < 2.5f * u::m)
              continue;
            site.form = *apple_form;
            site.age = ForestAge::Mature;
            site.size = woodland::size_for_age (site.age, c.identity);
          } else {
            const bool recent_cut =
              close_set (road) && !road.bridge &&
              margin <
                terrain::by_width<meters_t> (
                  road.half_width, 2.10f * u::m, 2.10f * u::m, 0.9f * u::m);
            woodland::mature (site, c, recent_cut);
          }

          // Wild trees need fresh, sunny lowland sites.
          if ((apple_form || oak_form) && site.form == ForestForm::Broadleaf) {
            const auto n = normal.numerical_value_in (one);
            const bool suitable =
              patch.height - generated.params ().water_level < 110.0f * u::m &&
              n[1] > 0.90f && n[2] > -0.15f &&
              sampled_moisture > 0.07f * map::surface_moisture[one] &&
              sampled_moisture < 0.58f * map::surface_moisture[one] &&
              c.bog < 0.04f * map::sphagnum_abundance[one] &&
              stencil.sample<map::bedrock_exposure> (generated) <
                0.20f * map::bedrock_exposure[one];
            if (suitable) {
              const auto grazing =
                stencil.sample<map::grazing_pressure> (generated);
              if (apple_form && wild_apple (c.cover,
                                            grazing,
                                            woodland::draw (c.identity, 32)))
                site.form = *apple_form;
              else if (oak_form && place_oak (c.cover,
                                              grazing,
                                              margin,
                                              woodland::draw (c.identity, 33)))
                site.form = *oak_form;
            }
          }

          render::ForestInstance inst = present (site);
          if (road.found && !orchard) {
            light_verge (inst, margin);
            lean_to_light (inst, road, margin);
            if (close_set (road))
              fit_verge (inst, margin);
          }
          append (inst, tree_id);
        }
      }
    }

    // A log rests on the ground at both ends and may bridge a dip, but
    // never crosses a road, a yard or water.
    const auto storm_laps =
      woodland::grove_laps (width, woodland::Deadwood::storm);
    const auto lay_deadwood = [&] (std::uint32_t wgx, std::uint32_t wgz) {
      const std::uint32_t identity =
        lattice_hash (wgx, wgz, ctx.seed ^ 0x1f83d9abu);
      const meters_t x =
        (static_cast<float> (wgx) + hash_lane (identity, 0)) * micro_w;
      const meters_t z =
        (static_cast<float> (wgz) + hash_lane (identity, 1)) * micro_d;
      if (!owns_point (x, z))
        return;
      const PlayStencil stencil (domain, x, z);
      const proportion_t substrate = woodland::soil_suitability (
        stencil.sample<map::bedrock_exposure> (generated),
        stencil.sample<map::alvar_abundance> (generated),
        sample_coarse_normal (surface, x, z));
      if (woodland::draw (identity, 2) >=
          woodland::Deadwood::population (
            stencil.sample<map::forest_cover> (generated), substrate))
        return;
      const heading_t fall = woodland::Deadwood::fall (
        periodic_noise (
          x / width, z / depth, storm_laps, ctx.seed ^ 0x5be0cd19u),
        identity);
      const proportion_t grown = woodland::draw (identity, 4);
      const meters_t length = lerp (3.2f * u::m, 10.5f * u::m, grown);
      const meters_t girth =
        lerp (0.09f * u::m, 0.17f * u::m, grown) +
        0.05f * u::m * woodland::draw (identity, 5).numerical_value_in (one);
      const float across = cr::cos (radians_value (fall));
      const float down = cr::sin (radians_value (fall));

      // The ground at the root, the middle and the tip.
      std::array<position_t, 3> bed {};
      for (std::size_t i = 0; i < bed.size (); ++i) {
        const meters_t reach = 0.5f * static_cast<float> (i) * length;
        const plan_position_t spot =
          plan_position (x + across * reach, z + down * reach);
        const terrain::RoadSample road = roads.nearest (spot);
        if (road.found && abs (road.across) - road.half_width - road.shoulder <
                            verge_of (road) + 0.9f * u::m)
          return;
        const mov::GroundContact patch = mov::mesh_triangle (
          surface, spot, fine, road.found ? &roads : nullptr);
        bed[i] = at_height (spot, patch.height);
        if (direction_value (patch.normal)[1] < 0.80f ||
            wet_at (x_of (spot),
                    z_of (spot),
                    terrain::surface_elevation_point (patch.height),
                    false) ||
            (ctx.places && cleared (*ctx.places, bed[i])))
          return;
      }
      const meters_t sag =
        y_of (bed[1]) - 0.5f * (y_of (bed[0]) + y_of (bed[2]));
      if (sag > 0.12f * u::m || sag < -0.45f * u::m)
        return;

      const direction_t lift = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const auto raised = [&] (const position_t& at, meters_t by) {
        return at + quantity_cast<isq::position_vector> (along (lift, by));
      };
      const position_t root = raised (bed[0], 0.55f * girth);
      const direction_t axis = direction_of (quantity_cast<isq::displacement> (
        raised (bed[2], 0.25f * girth) - root));
      render::ForestInstance log {
        .root = root,
        .height = length,
        .crown_radius = lerp (0.45f * u::m, 1.0f * u::m, grown),
        .canopy_cover = 0.5f * proportion[one],
        .moisture = stencil.sample<map::surface_moisture> (generated),
        .seed = identity,
        .age = ForestAge::Mature,
      };
      log.fell (axis, girth);
      const std::uint32_t number =
        deadwood_ids | (2u * (wgz * micro_nx + wgx) & 0x3fffffffu);
      append (log, number);
      if (out_trunks)
        for (meters_t at = 0.5f * girth; at < length;
             at += woodland::Deadwood::collider)
          out_trunks->push_back ({
            .root =
              root + quantity_cast<isq::position_vector> (along (axis, at)),
            .axis = axis,
            .height = std::min (woodland::Deadwood::collider, length - at),
            .radius = 0.8f * girth,
          });

      if (woodland::draw (identity, 8) > 0.55f * proportion[one])
        return;
      render::ForestInstance stump = log;
      stump.root = bed[0] - quantity_cast<isq::position_vector> (
                              along (axis, 0.75f * u::m));
      const plan_position_t foot = plan (stump.root);
      const terrain::RoadSample road = roads.nearest (foot);
      stump.root = at_height (
        foot,
        mov::mesh_triangle (surface, foot, fine, road.found ? &roads : nullptr)
          .height);
      stump.height =
        lerp (0.45f * u::m, 1.7f * u::m, woodland::draw (identity, 9));
      stump.crown_radius = 0.16f * u::m;
      stump.seed = identity ^ 0x9e3779b9u;
      stump.fell (lift, 1.12f * girth);
      append (stump, number | 1u);
    };

    // The understorey only yields to the canopy: every tree above has
    // had its say, so nothing planted here can move one. Its stems are
    // thin enough to push through, and carry no collision or trade.
    const auto thicket_laps =
      woodland::grove_laps (width, woodland::Understorey::thicket);
    for (int gz = gz_begin; gz < gz_end; ++gz) {
      const auto wgz =
        static_cast<std::uint32_t> (terrain::wrap_index (gz, int (micro_nz)));
      for (int gx = gx_begin; gx < gx_end; ++gx) {
        const auto wgx =
          static_cast<std::uint32_t> (terrain::wrap_index (gx, int (micro_nx)));
        for (std::uint32_t k = 0; k < woodland::Understorey::proposals; ++k) {
          const std::uint32_t identity =
            lattice_hash (wgx, wgz, ctx.seed ^ ((k + 7u) * 0x9e3779b9u));
          const proportion_t plant_draw = woodland::draw (identity, 2);
          const meters_t x =
            (static_cast<float> (wgx) + hash_lane (identity, 0)) * micro_w;
          const meters_t z =
            (static_cast<float> (wgz) + hash_lane (identity, 1)) * micro_d;
          if (!owns_point (x, z))
            continue;
          const PlayStencil stencil (domain, x, z);
          const auto cover = stencil.sample<map::forest_cover> (generated);
          if (cover < 0.05f * map::forest_cover[one])
            continue;
          const plan_position_t spot = plan_position (x, z);
          const terrain::RoadSample road = roads.nearest (spot);
          meters_t margin = terrain::RoadSurface::reach;
          proportion_t roadside {};
          if (road.found) {
            margin = abs (road.across) - road.half_width - road.shoulder;
            if (margin < verge_of (road))
              continue;
            if (road.kind != terrain::Road::Kind::Footpath)
              roadside = woodland::Understorey::roadside (margin);
          }
          const auto thickets = periodic_noise (
            x / width, z / depth, thicket_laps, ctx.seed ^ 0x3c6ef372u);
          const proportion_t substrate = woodland::soil_suitability (
            stencil.sample<map::bedrock_exposure> (generated),
            stencil.sample<map::alvar_abundance> (generated),
            sample_coarse_normal (surface, x, z));
          if (plant_draw >= woodland::Understorey::population (
                              cover, substrate, roadside, thickets))
            continue;
          bool shaded = false;
          for (int dz = -1; !shaded && dz <= 1; ++dz)
            for (int dx = -1; !shaded && dx <= 1; ++dx) {
              const CellSlot& cell =
                grid[static_cast<std::size_t> (gz + dz - gz0) * span_x +
                     (gx + dx - gx0)];
              for (std::uint8_t i = 0; i < cell.count; ++i) {
                const auto& stem = cell.items[i].tree;
                const meters_t ddx =
                  terrain::minimum_image_delta (x - stem.x, width);
                const meters_t ddz =
                  terrain::minimum_image_delta (z - stem.z, depth);
                shaded |=
                  ddx * ddx + ddz * ddz < woodland::Understorey::stem_room *
                                            woodland::Understorey::stem_room;
              }
            }
          if (shaded || !stream_roots_dry (surface, water, x, z))
            continue;
          const mov::GroundContact patch = mov::mesh_triangle (
            surface, spot, fine, road.found ? &roads : nullptr);
          const terrain::TerrainNormal normal =
            direction_value (patch.normal) * terrain::terrain_normal[one];
          const position_t pos = at_height (spot, patch.height);
          if (normal.numerical_value_in (one)[1] < 0.74f ||
              wet_at (
                x, z, terrain::surface_elevation_point (patch.height), false) ||
              (ctx.places && cleared (*ctx.places, pos)))
            continue;

          render::ForestInstance tree {
            .root = pos,
            .ground_normal = normal,
            .canopy_cover = 0.12f * proportion[one],
            .moisture = stencil.sample<map::surface_moisture> (generated),
            .seed = identity,
            .age = ForestAge::Sapling,
          };
          woodland::sprout (tree.species,
                            tree.height,
                            tree.crown_radius,
                            stencil.sample<map::spruce_abundance> (generated),
                            stencil.sample<map::pine_abundance> (generated),
                            stencil.sample<map::birch_abundance> (generated),
                            roadside,
                            identity);
          tree.lean = chance_lean (tree);
          fit_verge (tree, margin);
          append (
            tree,
            understorey_ids |
              ((wgz * micro_nx + wgx) * woodland::Understorey::proposals + k));
        }

        lay_deadwood (wgx, wgz);
      }
    }
  }

  terrain::FineTerrainSnapshot::HeightRevision
  fine_ground_signature (const terrain::FineTerrainCache::Snapshot* fine,
                         int tiles_x,
                         int tiles_z,
                         int tx,
                         int tz) {
    if (!fine || !fine->has_origin || tiles_x <= 0 || tiles_z <= 0)
      return {};
    // Planners read the ground a few metres round their sites: a tree's
    // root check and normal, a boulder's rim and the slope uphill of it,
    // a mushroom's arc round its tree.
    constexpr meters_t margin = 16.0f * u::m;
    const terrain::TerrainDomain& domain = fine->coarse_domain;
    const meters_t tile_w = domain.period_x () / static_cast<float> (tiles_x);
    const meters_t tile_d = domain.period_z () / static_cast<float> (tiles_z);
    const meters_t x0 = tx * tile_w - margin;
    const meters_t z0 = tz * tile_d - margin;
    const meters_t x1 = (tx + 1) * tile_w + margin;
    const meters_t z1 = (tz + 1) * tile_d + margin;
    return fine->height_revision (plan_position (x0, z0),
                                  plan_position (x1, z1));
  }

  int forest_tile_count (meters_t period) {
    return std::max (
      1,
      static_cast<int> (
        std::ceil ((period / stream_tile_target).numerical_value_in (one))));
  }

  const std::vector<render::ForestInstance>* ForestLandscape::uncut_tile (
    int x, int z, terrain::FineTerrainSnapshot::HeightRevision ground) const {
    // A forest replanned after felling can omit a mushroom's host.
    if (!m_felled_ids.empty ())
      return nullptr;
    return m_tiles.hosts (x, z, ground);
  }

  void ForestLandscape::begin_streaming (render::Renderer& renderer,
                                         const ForestStreamContext& ctx,
                                         const position_t& focus,
                                         mov::TrunkField& trunk_field,
                                         const RasterFiles& files,
                                         render::ContactView contacts) {
    MOPPE_PROFILE_ZONE ("ForestLandscape::begin_streaming");
    m_streaming = true;
    m_ctx = ctx;
    m_tiles.reset ();
    m_felled_ids.clear ();
    m_trunks.clear ();
    m_tree_count = 0;
    m_resident_bytes = 0;

    if (!ctx.generated)
      return;
    const terrain::TerrainDomain& domain = ctx.generated->surface ().domain ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    m_period = spatial_extent_in_metres (
      Vec3 (meters_value (width), 0.0f, meters_value (depth)));
    m_tiles_x = forest_tile_count (width);
    m_tiles_z = forest_tile_count (depth);
    m_stand_files = files;
    m_foliage_stage.reset ();
    m_tiles.reset ({
      .columns = m_tiles_x,
      .rows = m_tiles_z,
      .width = width,
      .depth = depth,
      .visual_load = visual_load_radius,
      .visual_evict = visual_evict_radius,
      .collision_load = physics_load_radius,
      .collision_evict = physics_evict_radius,
      .spawn_collision = spawn_physics_prime_radius,
      .cut_visual = teleport_prime_radius,
      .keep_hosts = true,
      .camera_jump = 288.0f * u::m,
      // A detached camera may have no physics tiles anywhere nearby.
      // Keep its roots even on lighting paths without trunk casters.
      .camera_trunks =
        renderer.needs_trunk_casters () || contacts != render::ContactView::off,
    });
    update_streaming (renderer, focus, focus, trunk_field, true);
    std::cerr << "moppe: streaming forest: primed " << m_tiles.visible ()
              << " tiles (" << m_tree_count << " trees, "
              << m_tiles.collidable () << " physics tiles)\n";
  }

  void ForestLandscape::refresh_stand (render::Renderer& renderer) {
    m_foliage_stage = play_date ().foliage_stage ();
    m_tiles.discard_visuals ();
    GlobalStandRasters stand = synthesize_global_stand (
      *m_ctx.generated, m_ctx.seed, m_ctx.places, m_stand_files);
    // Change the display copy after the cache read. The same stand can
    // be used in every season without recolouring the stored world.
    const bool turning = play_season () == Season::Autumn;
    const auto growth = render::leaf_growth ().numerical_value_in (one);
    for (std::size_t i = 0; i < stand.litter.size (); ++i) {
      auto& warmth = stand.closure_rgba[i * 4 + 3];
      auto& leaves = stand.species_rgba[i * 4 + 2];
      const int birch = stand.species_rgba[i * 4];
      const int canopy = stand.closure_rgba[i * 4];
      if (growth < 1.f)
        stand.closure_rgba[i * 4] =
          std::lround (canopy * (1.f - (1.f - growth) * birch / 255.f));
      leaves = turning ? 150 + leaves * 105 / 255 : 0;
      warmth = turning ? (warmth * 105 + birch * 150) / 255 : 0;
      stand.litter[i] =
        turning ? std::min (255, stand.litter[i] * 2 + birch * canopy / 510)
                : 0;
    }
    m_autumn = stand.autumn;
    m_litter = std::move (stand.litter);
    m_litter_size = stand.litter_size;
    renderer.set_forest_stand ({
      .period = m_period,
      .closure_rgba = stand.closure_rgba,
      .closure_size = stand.closure_size,
      .species_rgba = stand.species_rgba,
      .species_size = stand.species_size,
      .litter = m_litter,
      .litter_size = m_litter_size,
    });
    renderer.begin_forest_tiles (m_period, m_tiles_x, m_tiles_z);
  }

  void ForestLandscape::update_streaming (render::Renderer& renderer,
                                          const position_t& visual_focus,
                                          const position_t& physics_focus,
                                          mov::TrunkField& trunk_field,
                                          bool teleport_cut,
                                          FrameWorkers::Batch* batch) {
    if (!m_streaming || !m_ctx.generated || m_tiles_x <= 0 || m_tiles_z <= 0)
      return;
    if (m_foliage_stage != play_date ().foliage_stage ())
      refresh_stand (renderer);
    const auto fine =
      m_ctx.fine_terrain ? m_ctx.fine_terrain->snapshot () : nullptr;
    m_tiles.update (
      visual_focus,
      physics_focus,
      fine,
      teleport_cut,
      trunk_field,
      batch,
      [this] (
        int x, int z, auto& instances, auto* trunks, const auto* snapshot) {
        plan_forest_tile (m_ctx,
                          m_autumn,
                          m_tiles_x,
                          m_tiles_z,
                          x,
                          z,
                          m_felled_ids,
                          instances,
                          trunks,
                          snapshot);
        const bool turning = play_season () == Season::Autumn;
        for (auto& tree : instances)
          tree.autumn = turning ? .59f * proportion[one] + .41f * tree.autumn
                                : proportion_t {};
      },
      [&] (int x, int z, const auto& instances) {
        renderer.set_forest_tile (x, z, instances);
      },
      [&] (int x, int z) { renderer.evict_forest_tile (x, z); });
    m_tree_count = m_tiles.count ();
    m_resident_bytes = m_tree_count * sizeof (render::ForestInstance);
  }

  void ForestLandscape::mark_felled (std::uint32_t tree_id) {
    if (m_felled_ids.insert (tree_id).second)
      m_tiles.discard_plans ();
  }

  void ForestLandscape::visit_standing (const mov::TrunkField& field,
                                        const position_t& eye,
                                        auto visit) const {
    const auto emit = [&] (const mov::Trunk& tree) {
      if (tree.tree_index != mov::Trunk::no_tree &&
          !m_felled_ids.contains (tree.tree_index))
        visit (tree);
    };
    field.visit (eye, render::TrunkCasters::trunk_reach, emit);
    m_tiles.visit_camera_trunks (eye, emit);
  }

  void ForestLandscape::cast_trunks (render::TrunkCasters& casters,
                                     const mov::TrunkField& field,
                                     const position_t& eye) const {
    visit_standing (field, eye, [&] (const mov::Trunk& tree) {
      casters.trunk (tree.root,
                     tree.axis,
                     tree.height,
                     tree.radius,
                     static_cast<render::ForestSpecies> (tree.species));
    });
  }

  void
  ForestLandscape::root_contacts (std::vector<render::GroundContact>& contacts,
                                  const mov::TrunkField& field,
                                  const position_t& eye) const {
    visit_standing (field, eye, [&] (const mov::Trunk& tree) {
      // Lane seven turns the botanical mesh about its own axis.
      const radians_t turn =
        PI2 * forest_hash (tree.tree_seed, 7u).numerical_value_in (one) *
        u::rad;
      const auto phase = radians_value (turn);
      contacts.push_back ({
        .kind = render::GroundContact::Kind::bark,
        .at = tree.root,
        .radius = tree.radius,
        .along = unit_direction (Vec3 (cr::cos (phase), 0.0f, cr::sin (phase))),
        .tree =
          render::GroundContact::Tree {
            static_cast<render::ForestSpecies> (tree.species), tree.tree_seed },
      });
    });
  }

  std::vector<mov::Trunk> ForestLandscape::gather_trunks (
    const position_t& centre, meters_t reach, TrunkPlans* plans) const {
    std::vector<mov::Trunk> out;
    if (!m_streaming || !m_ctx.generated || m_tiles_x <= 0 || m_tiles_z <= 0)
      return out;
    const meters_t width = extent_value (m_period)[0] * u::m;
    const meters_t depth = extent_value (m_period)[2] * u::m;
    const meters_t tile_w = width / static_cast<float> (m_tiles_x);
    const meters_t tile_d = depth / static_cast<float> (m_tiles_z);
    const plan_position_t at = plan (centre);
    const int x0 = static_cast<int> (
      std::floor (((x_of (at) - reach) / tile_w).numerical_value_in (one)));
    const int x1 = static_cast<int> (
      std::floor (((x_of (at) + reach) / tile_w).numerical_value_in (one)));
    const int z0 = static_cast<int> (
      std::floor (((z_of (at) - reach) / tile_d).numerical_value_in (one)));
    const int z1 = static_cast<int> (
      std::floor (((z_of (at) + reach) / tile_d).numerical_value_in (one)));
    std::vector<render::ForestInstance> scratch_inst;
    std::vector<mov::Trunk> scratch_trunks;
    const auto trunks_of = [&] (int x,
                                int z) -> const std::vector<mov::Trunk>& {
      const auto id =
        (std::uint64_t (std::uint32_t (x)) << 32) | std::uint32_t (z);
      if (plans) {
        const std::lock_guard lock (plans->mutex);
        if (const auto it = plans->tiles.find (id); it != plans->tiles.end ())
          return it->second;
      }
      plan_forest_tile (m_ctx,
                        m_autumn,
                        m_tiles_x,
                        m_tiles_z,
                        x,
                        z,
                        m_felled_ids,
                        scratch_inst,
                        &scratch_trunks);
      if (!plans)
        return scratch_trunks;
      const std::lock_guard lock (plans->mutex);
      return plans->tiles.try_emplace (id, std::move (scratch_trunks))
        .first->second;
    };
    for (int tz = z0; tz <= z1; ++tz) {
      const int wz = terrain::wrap_index (tz, m_tiles_z);
      const meters_t off_z = static_cast<float> (tz - wz) * tile_d;
      for (int tx = x0; tx <= x1; ++tx) {
        const int wx = terrain::wrap_index (tx, m_tiles_x);
        const meters_t off_x = static_cast<float> (tx - wx) * tile_w;
        const auto& trunks = trunks_of (wx, wz);
        const displacement_t shift = displacement (
          Vec3 (meters_value (off_x), 0.0f, meters_value (off_z)));
        for (mov::Trunk tr : trunks) {
          tr.root += quantity_cast<isq::position_vector> (shift);
          out.push_back (tr);
        }
      }
    }
    return out;
  }

  void ForestLandscape::draw (render::Renderer& renderer) const {
    if (m_tree_count || m_streaming)
      renderer.draw_forest ();
    if ((m_tree_count || m_streaming) && play_season () == Season::Autumn)
      renderer.draw_falling_leaves ();
  }
}
