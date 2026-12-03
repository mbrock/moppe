#include <moppe/correct_math.hh>
#include <moppe/game/forest.hh>
#include <moppe/render/tree_archetypes.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <span>
#include <vector>

namespace moppe::game {
  namespace {
    using LeafAreaIndex =
      mp_units::quantity<leaf_area_index[mp_units::one], float>;
  }

  // The forest stands at the height of a mature stand -- most conifers 20
  // to 35 metres.
  meters_t tree_height (const ForestSite& site) noexcept {
    const meters_t species = site.form == ForestForm::Conifer ? 15.0f * u::m
                             : site.form == ForestForm::Snag  ? 15.0f * u::m
                             : site.form == ForestForm::Pine  ? 14.0f * u::m
                                                              : 13.4f * u::m;
    // Cover and moisture both favour a taller stand.
    const scale_factor_t vigour =
      (0.82f + 0.30f * site.cover.numerical_value_in (one) +
       0.26f * site.moisture.numerical_value_in (one)) *
      scale_factor[one];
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

    // The trunk of forest_trunks.metal's trunk_tree: nearly vertical with a
    // small lean, girth proportional to height. The collider runs up into
    // the crown, where a rider or walker can no longer reach anyway.
    mov::Trunk trunk_of (const render::ForestInstance& tree) {
      const Vec3 ground = tree.ground_normal.numerical_value_in (one);
      const heading_t turn =
        6.2831853f * forest_hash (tree.seed, 3u).numerical_value_in (one) *
        heading[si::radian];
      // Small enough that the offset across the axis is the angle itself.
      const inclination_t lean =
        0.035f * forest_hash (tree.seed, 4u).numerical_value_in (one) *
        inclination[si::radian];

      const bool conifer = tree.species == render::ForestSpecies::Conifer;
      const bool pine = tree.species == render::ForestSpecies::Pine;
      const bool fell = tree.species == render::ForestSpecies::FellBirch;
      // A snag stands its whole broken height, a spruce's girth.
      const bool snag = tree.species == render::ForestSpecies::Snag;
      const meters_t height = tree.height;
      return {
        .root = tree.root,
        .axis = unit_direction (normalized (
          Vec3 (0.0f, 1.0f, 0.0f) + Vec3 (ground[0], 0.0f, ground[2]) * 0.08f +
          Vec3 (cr::cos (radians_value (turn)),
                0.0f,
                cr::sin (radians_value (turn))) *
            lean.numerical_value_in (si::radian))),
        // A fell birch's main stem: short and stout for its height. Its
        // other stems spring from the same base and are not obstacles.
        .height = (height * (conifer ? 0.9f
                             : snag  ? 0.95f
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
                               : 0.40f,
                       conifer ? 0.20f
                       : pine  ? 0.66f
                       : fell  ? 0.18f
                       : snag  ? 0.40f
                               : 0.60f,
                       band (0.12f * proportion[one],
                             0.42f * proportion[one],
                             tree.canopy_cover)
                         .numerical_value_in (one)) +
            0.08f *
              (forest_hash (tree.seed, 5u).numerical_value_in (one) - 0.5f))),
      };
    }

    render::ForestInstance present (const ForestSite& site) {
      // The forest stands at the height of a mature stand -- most conifers
      // 20 to 35 metres -- with stout spruce cones and broad broadleaf crowns
      // lifted on clear trunks.
      const meters_t height = tree_height (site);
      // A fell birch spreads as wide as it stands tall.
      const scale_factor_t crown_share =
        (site.form == ForestForm::FellBirch ? 0.34f : 0.19f) *
        scale_factor[one];
      return {
        .root = site.position,
        .ground_normal = site.normal,
        .height = height,
        .crown_radius = crown_share.numerical_value_in (one) * height,
        .canopy_cover = site.cover,
        .moisture = site.moisture,
        .seed = site.seed,
        .species = site.form,
        .age = site.age,
      };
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
          local.reserve ((end - begin) * 57 / 100);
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
            case ForestForm::Conifer:
              break;
            }
            // Larger individuals need more room: the forest keeps a stable
            // share of the plan rather than every planted site.
            if ((site.seed * 2654435761u >> 8) % 1000u >= 550u)
              continue;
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

  void ForestLandscape::draw (render::Renderer& renderer) const {
    if (m_tree_count)
      renderer.draw_forest ();
    if (m_tree_count)
      renderer.draw_falling_leaves ();
  }
}
