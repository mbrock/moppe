#include <moppe/game/generated_world.hh>
#include <moppe/game/mushrooms.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <span>

namespace moppe::game {
  namespace {
    std::uint64_t packed_tile_key (int x, int z) {
      return (static_cast<std::uint64_t> (static_cast<std::uint32_t> (x))
              << 32) |
             static_cast<std::uint32_t> (z);
    }

    constexpr radians_t mushroom_tau = 6.2831853f * u::rad;
    // Mushrooms are drawn larger than life, so a child walking through the
    // woods spots them over the moss and the long grass as an eager
    // forager would.
    constexpr scale_factor_t storybook_scale = 2.8f * scale_factor[one];
    // The share of trees with a group of mushrooms around them, and how
    // much likelier one is near the trailhead: a good autumn, so that a
    // walk from it finds some.
    constexpr probability_t host_odds = 0.09f * probability[one];
    constexpr scale_factor_t trailhead_bonus = 5.0f * scale_factor[one];
    constexpr meters_t trailhead_reach = 350.0f * u::m;
    // Nor in the trailhead's own clearing, though they come up close by.
    constexpr proportion_t mushroom_home_base_clearing =
      0.35f * proportion[one];
    // No mushroom grows in the tread a rider follows.
    constexpr proportion_t mushroom_trail_tread = 0.5f * proportion[one];
    // The tiles the ground's mushrooms are meshed in, the distance they are
    // drawn to, and the distance past which a tile's mesh is let go.
    constexpr meters_t tile_metres = 16.0f * u::m;
    constexpr meters_t draw_reach = 95.0f * u::m;
    constexpr meters_t keep_reach = 150.0f * u::m;
    // No mushroom stands closer than this to a tree's axis.
    constexpr meters_t trunk_clearance = 1.1f * u::m;
    constexpr meters_t trunk_cell_metres = 4.0f * u::m;
    // A walker reaches this far, horizontally, to pick.
    constexpr meters_t pick_reach = 2.0f * u::m;

    struct MushroomFrame;

    // What each kind is (mushroom_kinds, after the drawing below).
    struct MushroomKindRow {
      // What a walker calls it, singular and plural.
      const char* name;
      const char* plural;
      // Fly agaric is admired, not picked.
      bool edible;
      // Its ordinary height at scale one.
      meters_t height;
      // How many a group holds: `least`, and up to `more` again as the
      // group's draw rises.
      int least;
      float more;
      void (*draw) (render::DrawList&, const MushroomFrame&, std::uint32_t);
    };
    const MushroomKindRow& row (MushroomKind kind);

    // A point of a mushroom's profile: its distance from the axis and
    // height, in units of the mushroom's height, and the colour there.
    struct ProfilePoint {
      ProfilePoint (float r, float h, DisplayColor c)
          : radius (r * scale_factor[one]), height (h * scale_factor[one]),
            colour (c) {}
      scale_factor_t radius;
      // Below zero, the stem's foot under the ground.
      scale_factor_t height;
      DisplayColor colour;
    };

    // The body's frame: where the stem meets the ground, its axis, and two
    // directions across it.
    struct MushroomFrame {
      position_t base;
      direction_t up;
      direction_t east;
      direction_t north;
      meters_t height;
      doneness_t cooked;
    };

    // A colour as the pan leaves it: browned, then charred.
    DisplayColor seared (const DisplayColor& raw, doneness_t doneness) {
      const DisplayColor brown (0.46f, 0.27f, 0.11f);
      const DisplayColor char_black (0.06f, 0.05f, 0.045f);
      const float cooked = doneness.numerical_value_in (one);
      if (cooked <= 0.0f)
        return raw;
      if (cooked <= 1.0f)
        return mix_display (raw, brown, 0.72f * cooked * blend_weight[one]);
      return mix_display (mix_display (raw, brown, 0.72f * blend_weight[one]),
                          char_black,
                          std::min (1.0f, cooked - 1.0f) * blend_weight[one]);
    }

    MushroomFrame mushroom_frame (const MushroomSite& site,
                                  const position_t& at) {
      const Vec3 tilt (libm::cos (site.lean_toward) * libm::sin (site.lean),
                       libm::cos (site.lean),
                       libm::sin (site.lean_toward) * libm::sin (site.lean));
      const Vec3 up = normalized (tilt);
      const Vec3 across (libm::cos (site.yaw), 0.0f, libm::sin (site.yaw));
      const Vec3 north = normalized (cross (across, up));
      const Vec3 east = cross (up, north);
      return { .base = at,
               .up = unit_direction (up),
               .east = unit_direction (east),
               .north = unit_direction (north),
               .height = quantity_cast<isq::length> (
                 row (site.kind).height * site.scale * storybook_scale),
               .cooked = site.cooked };
    }

    // The outward normal of a profile segment, in (radius, height).
    std::array<float, 2> segment_normal (const ProfilePoint& a,
                                         const ProfilePoint& b) {
      const scale_factor_t dr = b.radius - a.radius;
      const scale_factor_t dh = b.height - a.height;
      const scale_factor_t l =
        std::max (libm::hypot (dr, dh), 1e-6f * scale_factor[one]);
      return { (dh / l).numerical_value_in (one),
               (-dr / l).numerical_value_in (one) };
    }

    // Sweeps `profile` around the frame's axis. `wobble` gives each
    // point's radius a factor by angle, for a wavy rim.
    template <typename Wobble>
    void revolve (render::DrawList& list,
                  const MushroomFrame& frame,
                  std::span<const ProfilePoint> profile,
                  int sides,
                  Wobble wobble) {
      const std::size_t count = profile.size ();
      std::vector<std::array<float, 2>> normals (count);
      for (std::size_t i = 0; i < count; ++i) {
        std::array<float, 2> n { 0, 0 };
        if (i > 0) {
          const auto s = segment_normal (profile[i - 1], profile[i]);
          n[0] += s[0];
          n[1] += s[1];
        }
        if (i + 1 < count) {
          const auto s = segment_normal (profile[i], profile[i + 1]);
          n[0] += s[0];
          n[1] += s[1];
        }
        normals[i] = n;
      }
      // The vertices are written in the frame's metres.
      const Vec3& base = position_value (frame.base);
      const Vec3& up = direction_value (frame.up);
      const Vec3& east = direction_value (frame.east);
      const Vec3& north = direction_value (frame.north);
      const float height = meters_value (frame.height);
      const auto point = [&] (std::size_t i, int side) {
        const radians_t angle =
          mushroom_tau * static_cast<float> (side) / static_cast<float> (sides);
        const Vec3 way = east * libm::cos (angle) + north * libm::sin (angle);
        const float r =
          (profile[i].radius * wobble (i, angle)).numerical_value_in (one);
        return base + way * (r * height) +
               up * (profile[i].height.numerical_value_in (one) * height);
      };
      const auto normal = [&] (std::size_t i, int side) {
        const radians_t angle =
          mushroom_tau * static_cast<float> (side) / static_cast<float> (sides);
        const Vec3 way = east * libm::cos (angle) + north * libm::sin (angle);
        const Vec3 n = way * normals[i][0] + up * normals[i][1];
        return length2 (n) > 1e-8f ? normalized (n) : up;
      };
      const auto emit = [&] (std::size_t i, int side) {
        list.color (seared (profile[i].colour, frame.cooked));
        list.normal (normal (i, side));
        list.vertex (point (i, side));
      };
      for (std::size_t i = 0; i + 1 < count; ++i)
        for (int side = 0; side < sides; ++side) {
          const int next = side + 1;
          emit (i, side);
          emit (i + 1, side);
          emit (i + 1, next);
          emit (i, side);
          emit (i + 1, next);
          emit (i, next);
        }
    }

    const auto circular = [] (std::size_t, radians_t) {
      return 1.0f * scale_factor[one];
    };

    void draw_chanterelle (render::DrawList& list,
                           const MushroomFrame& frame,
                           std::uint32_t seed) {
      // Egg-yolk gold all over: a stem flaring into a shallow funnel
      // with a wavy, rolled rim, the ridges beneath a little paler.
      const DisplayColor gold (0.96f, 0.66f, 0.12f);
      const DisplayColor pale (0.98f, 0.76f, 0.30f);
      const DisplayColor deep (0.90f, 0.56f, 0.08f);
      const ProfilePoint profile[] = {
        { 0.10f, -0.05f, pale }, { 0.10f, 0.25f, pale }, { 0.15f, 0.52f, pale },
        { 0.30f, 0.80f, pale },  { 0.50f, 0.93f, gold }, { 0.54f, 0.88f, deep },
        { 0.50f, 0.97f, gold },  { 0.30f, 0.99f, gold }, { 0.00f, 0.90f, deep },
      };
      const radians_t phase = mushroom_tau * hash_lane (seed, 11);
      // Waves round the rim.
      const float lobes = 4.0f + std::floor (3.0f * hash_lane (seed, 12));
      revolve (list, frame, profile, 14, [&] (std::size_t i, radians_t angle) {
        return (i >= 3 ? 1.0f + 0.13f * libm::sin (lobes * angle + phase)
                       : 1.0f) *
               scale_factor[one];
      });
    }

    void draw_funnel_chanterelle (render::DrawList& list,
                                  const MushroomFrame& frame,
                                  std::uint32_t seed) {
      // A thin, ochre stem opening into a dark brown trumpet, grey
      // beneath, hollow down the middle.
      const DisplayColor stem (0.80f, 0.64f, 0.30f);
      const DisplayColor under (0.52f, 0.48f, 0.42f);
      const DisplayColor brown (0.26f, 0.18f, 0.11f);
      const ProfilePoint profile[] = {
        { 0.07f, -0.05f, stem }, { 0.07f, 0.55f, stem },
        { 0.17f, 0.80f, under }, { 0.38f, 0.97f, under },
        { 0.42f, 0.96f, brown }, { 0.34f, 0.99f, brown },
        { 0.12f, 0.80f, brown }, { 0.00f, 0.60f, brown },
      };
      const radians_t phase = mushroom_tau * hash_lane (seed, 11);
      revolve (list, frame, profile, 10, [&] (std::size_t i, radians_t angle) {
        return (i >= 3 ? 1.0f + 0.16f * libm::sin (3.0f * angle + phase)
                       : 1.0f) *
               scale_factor[one];
      });
    }

    void draw_porcini (render::DrawList& list,
                       const MushroomFrame& frame,
                       std::uint32_t seed) {
      // A fat, pale club of a stem under a glossy brown bun with a
      // yellowish sponge beneath.
      const float tint = 0.08f * (hash_lane (seed, 11) - 0.5f);
      const DisplayColor stem (0.86f, 0.78f, 0.62f);
      const DisplayColor sponge (0.86f, 0.80f, 0.52f);
      const DisplayColor cap (0.46f + tint, 0.28f + tint, 0.13f);
      const DisplayColor crown (0.40f + tint, 0.23f + tint, 0.10f);
      const ProfilePoint profile[] = {
        { 0.17f, -0.05f, stem },  { 0.24f, 0.18f, stem },
        { 0.22f, 0.42f, stem },   { 0.17f, 0.60f, stem },
        { 0.20f, 0.62f, sponge }, { 0.42f, 0.65f, sponge },
        { 0.46f, 0.71f, cap },    { 0.44f, 0.84f, cap },
        { 0.33f, 0.96f, crown },  { 0.17f, 1.02f, crown },
        { 0.00f, 1.04f, crown },
      };
      revolve (list, frame, profile, 14, circular);
    }

    void draw_fly_agaric (render::DrawList& list,
                          const MushroomFrame& frame,
                          std::uint32_t seed) {
      // White stem rising from a bulb, a skirt below the cap, white gills,
      // and a red cap scattered with white warts.
      const DisplayColor white (0.94f, 0.92f, 0.86f);
      const DisplayColor red (0.86f, 0.10f, 0.05f);
      const DisplayColor orange (0.90f, 0.30f, 0.06f);
      const ProfilePoint profile[] = {
        { 0.13f, -0.04f, white }, { 0.15f, 0.06f, white },
        { 0.09f, 0.15f, white },  { 0.07f, 0.50f, white },
        { 0.075f, 0.64f, white }, { 0.13f, 0.58f, white },
        { 0.08f, 0.68f, white },  { 0.065f, 0.78f, white },
        { 0.10f, 0.79f, white },  { 0.40f, 0.80f, white },
        { 0.43f, 0.84f, orange }, { 0.38f, 0.93f, red },
        { 0.25f, 1.00f, red },    { 0.00f, 1.03f, red },
      };
      revolve (list, frame, profile, 16, circular);

      // The warts: little white flecks lying on the cap.
      const int warts = 10 + static_cast<int> (8.0f * hash_lane (seed, 13));
      // The flecks are written in the frame's metres.
      const Vec3& base = position_value (frame.base);
      const Vec3& up = direction_value (frame.up);
      const Vec3& east = direction_value (frame.east);
      const Vec3& north = direction_value (frame.north);
      const float height = meters_value (frame.height);
      for (int k = 0; k < warts; ++k) {
        const std::uint32_t wart = lattice_hash (seed, 0x77a7u, k);
        const radians_t angle = mushroom_tau * hash_lane (wart, 0);
        // Along the cap from crown to rim, sampled between its profile
        // points.
        const float along = std::sqrt (hash_lane (wart, 1));
        const float r = 0.40f * along;
        const float h = 1.03f - 0.17f * along * along;
        const Vec3 way = east * libm::cos (angle) + north * libm::sin (angle);
        const Vec3 normal =
          normalized (up * (1.0f - 0.6f * along) + way * (0.9f * along));
        const Vec3 centre = base + way * (r * height) + up * (h * height) +
                            normal * (0.006f * height);
        const Vec3 tangent = normalized (cross (normal, way));
        const Vec3 bitangent = cross (tangent, normal);
        const float size = height * (0.025f + 0.025f * hash_lane (wart, 2));
        list.color (white);
        list.normal (normal);
        constexpr int corners = 5;
        for (int c = 0; c < corners; ++c) {
          const radians_t a0 = mushroom_tau * c / corners;
          const radians_t a1 = mushroom_tau * (c + 1) / corners;
          list.vertex (centre + normal * (0.3f * size));
          list.vertex (centre + tangent * (size * libm::cos (a0)) +
                       bitangent * (size * libm::sin (a0)));
          list.vertex (centre + tangent * (size * libm::cos (a1)) +
                       bitangent * (size * libm::sin (a1)));
        }
      }
    }

    // By MushroomKind. Funnel chanterelles come in crowds, porcini
    // alone or in twos.
    constexpr MushroomKindRow mushroom_kinds[] = {
      { "chanterelle",
        "chanterelles",
        true,
        0.11f * u::m,
        3,
        5.0f,
        draw_chanterelle },
      { "funnel chanterelle",
        "funnel chanterelles",
        true,
        0.09f * u::m,
        6,
        8.0f,
        draw_funnel_chanterelle },
      { "porcini", "porcini", true, 0.13f * u::m, 1, 2.6f, draw_porcini },
      { "fly agaric",
        "fly agarics",
        false,
        0.15f * u::m,
        1,
        3.6f,
        draw_fly_agaric },
    };
    static_assert (std::size (mushroom_kinds) == mushroom_kind_count);

    const MushroomKindRow& row (MushroomKind kind) {
      return mushroom_kinds[static_cast<std::size_t> (kind)];
    }

    // Which kind a tree's group is, by the tree.
    // `draw` falls below each kind's threshold by its chance.
    MushroomKind kind_for (ForestForm form, probability_t draw) {
      constexpr auto p = probability[one];
      if (form == ForestForm::Conifer || form == ForestForm::Pine) {
        if (draw < 0.40f * p)
          return MushroomKind::chanterelle;
        if (draw < 0.70f * p)
          return MushroomKind::funnel_chanterelle;
        return MushroomKind::porcini;
      }
      if (draw < 0.45f * p)
        return MushroomKind::fly_agaric;
      if (draw < 0.80f * p)
        return MushroomKind::porcini;
      return MushroomKind::chanterelle;
    }

    // How many mushrooms a group holds: `draw` is how far toward its most.
    int group_size (MushroomKind kind, proportion_t draw) {
      return row (kind).least +
             static_cast<int> (row (kind).more * draw.numerical_value_in (one));
    }
  }

  const char* mushroom_name (MushroomKind kind) {
    return row (kind).name;
  }

  const char* mushroom_plural (MushroomKind kind) {
    return row (kind).plural;
  }

  bool mushroom_edible (MushroomKind kind) {
    return row (kind).edible;
  }

  MushroomPlan plan_mushrooms (const ForestPlan& forest,
                               const map::SurfaceGeometry& surface,
                               const map::SurfaceReadings& readings,
                               const terrain::WaterSheets& water,
                               std::uint32_t seed,
                               meters_t sea_level,
                               const position_t& trailhead) {
    MOPPE_PROFILE_ZONE ("plan_mushrooms");
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (sea_level);
    const Vec3& extent = extent_value (forest.period);
    const plan_extent_t period =
      plan_extent (extent[0] * u::m, extent[2] * u::m);
    // Every trunk, by the cell it stands in, so no mushroom grows through
    // a neighbouring tree.
    const auto cell_key = [] (meters_t x, meters_t z) {
      const float cell = meters_value (trunk_cell_metres);
      return (static_cast<std::uint64_t> (static_cast<std::uint32_t> (
                static_cast<int> (std::floor (meters_value (x) / cell))))
              << 32) |
             static_cast<std::uint32_t> (
               static_cast<int> (std::floor (meters_value (z) / cell)));
    };
    struct TrunkCell {
      std::uint64_t key;
      plan_position_t at;
    };
    const std::size_t site_count = forest.sites.size ();
    spatial::LargeVector<TrunkCell> trunks (site_count);
    const auto trunk_less = [] (const TrunkCell& a, const TrunkCell& b) {
      return a.key < b.key;
    };
    const std::size_t sort_chunks = std::min<std::size_t> (
      parallel_width (), std::max<std::size_t> (1, site_count / 4096));
    parallel_for (
      sort_chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
        for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
          const std::size_t begin = site_count * chunk / sort_chunks;
          const std::size_t end = site_count * (chunk + 1) / sort_chunks;
          for (std::size_t i = begin; i < end; ++i) {
            const plan_position_t at = plan (forest.sites[i].position);
            trunks[i] = { cell_key (x_of (at), z_of (at)), at };
          }
          std::sort (trunks.begin () + static_cast<std::ptrdiff_t> (begin),
                     trunks.begin () + static_cast<std::ptrdiff_t> (end),
                     trunk_less);
        }
      });
    if (sort_chunks > 1) {
      std::vector<std::size_t> runs;
      runs.reserve (sort_chunks + 1);
      for (std::size_t chunk = 0; chunk <= sort_chunks; ++chunk)
        runs.push_back (site_count * chunk / sort_chunks);
      while (runs.size () > 2) {
        const std::size_t pairs = (runs.size () - 1) / 2;
        parallel_for (
          pairs, 1, [&] (std::size_t first_pair, std::size_t last_pair) {
            for (std::size_t pair = first_pair; pair < last_pair; ++pair) {
              const auto first =
                trunks.begin () + static_cast<std::ptrdiff_t> (runs[pair * 2]);
              const auto mid = trunks.begin () +
                               static_cast<std::ptrdiff_t> (runs[pair * 2 + 1]);
              const auto last = trunks.begin () + static_cast<std::ptrdiff_t> (
                                                    runs[pair * 2 + 2]);
              std::inplace_merge (first, mid, last, trunk_less);
            }
          });
        std::vector<std::size_t> next_runs;
        next_runs.reserve ((runs.size () + 1) / 2 + 1);
        for (std::size_t i = 0; i < runs.size (); i += 2)
          next_runs.push_back (runs[i]);
        if (next_runs.back () != runs.back ())
          next_runs.push_back (runs.back ());
        runs = std::move (next_runs);
      }
    }
    const auto clear_of_trunks = [&] (const plan_position_t& spot) {
      const meters_t x = x_of (spot);
      const meters_t z = z_of (spot);
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          const std::uint64_t wanted =
            cell_key (x + dx * trunk_cell_metres, z + dz * trunk_cell_metres);
          auto it =
            std::lower_bound (trunks.begin (),
                              trunks.end (),
                              wanted,
                              [] (const TrunkCell& entry, std::uint64_t key) {
                                return entry.key < key;
                              });
          for (; it != trunks.end () && it->key == wanted; ++it) {
            if (libm::hypot (x_of (it->at) - x, z_of (it->at) - z) <
                trunk_clearance)
              return false;
          }
        }
      return true;
    };

    MushroomPlan plan;
    plan.period = forest.period;
    const std::size_t chunks = std::min<std::size_t> (
      parallel_width (), std::max<std::size_t> (1, site_count / 2048));
    std::vector<std::vector<MushroomSite>> chunk_sites (chunks);
    parallel_for (
      chunks, 1, [&] (std::size_t first_chunk, std::size_t last_chunk) {
        for (std::size_t chunk = first_chunk; chunk < last_chunk; ++chunk) {
          const std::size_t begin = site_count * chunk / chunks;
          const std::size_t end = site_count * (chunk + 1) / chunks;
          auto& local = chunk_sites[chunk];
          for (std::size_t i = begin; i < end; ++i) {
            const ForestSite& tree = forest.sites[i];
            if (tree.age == ForestAge::Sapling)
              continue;
            const std::uint32_t identity =
              lattice_hash (tree.seed, 0x6d75u, seed);
            const plan_position_t at = moppe::plan (tree.position);
            const plan_displacement_t off = at - moppe::plan (trailhead);
            const meters_t from_trailhead =
              libm::hypot (x_of (off), z_of (off));
            const proportion_t far_from_trailhead =
              1.0f * proportion[one] -
              band (0.4f * trailhead_reach, trailhead_reach, from_trailhead);
            const probability_t odds = quantity_cast<probability> (
              host_odds * (1.0f * scale_factor[one] +
                           quantity_cast<scale_factor> (
                             (trailhead_bonus - 1.0f * scale_factor[one]) *
                             far_from_trailhead)));
            if (hash_lane (identity, 0) * probability[one] >= odds)
              continue;

            const MushroomKind kind =
              kind_for (tree.form, hash_lane (identity, 1) * probability[one]);
            const int members =
              group_size (kind, hash_lane (identity, 2) * proportion[one]);
            // An arc around the trunk, as the fungus spreads out under the
            // tree's crown.
            const radians_t middle = mushroom_tau * hash_lane (identity, 3);
            const radians_t spread =
              (0.6f + 1.6f * hash_lane (identity, 4)) * u::rad;
            const meters_t distance =
              (1.3f + 2.2f * hash_lane (identity, 5)) * u::m;
            const scale_factor_t group_scale =
              (0.8f + 0.4f * hash_lane (identity, 6)) * scale_factor[one];
            for (int k = 0; k < members; ++k) {
              const std::uint32_t one_seed = lattice_hash (
                identity, static_cast<std::uint32_t> (k + 1), seed ^ 0x5b0e7u);
              // From one end of the arc, -0.5, to the other, 0.5.
              const float place =
                members > 1 ? static_cast<float> (k) / (members - 1) - 0.5f
                            : 0.0f;
              const radians_t angle =
                middle + spread * place +
                0.25f * (hash_lane (one_seed, 0) - 0.5f) * u::rad;
              const meters_t reach =
                distance + 0.7f * (hash_lane (one_seed, 1) - 0.5f) * u::m;
              const plan_position_t spot = terrain::wrap (
                at + plan_displacement (reach * libm::cos (angle),
                                        reach * libm::sin (angle)),
                period);
              if (!clear_of_trunks (spot))
                continue;
              const position_t where = at_height (spot, 0.0f * u::m);
              const terrain::SurfaceElevation ground =
                spatial::sample<terrain::surface_elevation> (surface, where);
              const terrain::SurfaceElevation level =
                spatial::sample<terrain::surface_elevation> (water, where);
              if (ground < sea || level > ground ||
                  spatial::sample<map::trail_influence> (readings, where) >
                    mushroom_trail_tread ||
                  spatial::sample<map::home_base_influence> (readings, where) >
                    mushroom_home_base_clearing)
                continue;
              MushroomSite site;
              site.kind = kind;
              site.seed = one_seed;
              site.scale =
                group_scale * (0.7f + 0.55f * hash_lane (one_seed, 2));
              site.yaw =
                quantity_cast<heading> (mushroom_tau * hash_lane (one_seed, 3));
              site.lean = 0.18f * hash_lane (one_seed, 4) * inclination[u::rad];
              site.lean_toward =
                quantity_cast<heading> (mushroom_tau * hash_lane (one_seed, 5));
              site.base = terrain::at_elevation (spot, ground - 0.01f * u::m)
                            .point_for (terrain::torus_origin, period);
              local.push_back (site);
            }
          }
        }
      });
    std::size_t total_sites = 0;
    for (const auto& local : chunk_sites)
      total_sites += local.size ();
    plan.sites.reserve (total_sites);
    for (const auto& local : chunk_sites)
      plan.sites.insert (plan.sites.end (), local.begin (), local.end ());
    std::cerr << "moppe: mushrooms: " << plan.sites.size () << " growing"
              << std::endl;
    return plan;
  }

  void draw_mushroom (render::DrawList& list,
                      const MushroomSite& site,
                      const position_t& at) {
    row (site.kind).draw (list, mushroom_frame (site, at), site.seed);
  }

  void draw_mushroom (render::DrawList& list, const MushroomSite& site) {
    draw_mushroom (
      list, site, position (terrain::torus_position_value (site.base)));
  }

  std::uint64_t MushroomPatch::tile_key (int x, int z) const {
    // Tiles are numbered round the torus, so those past the seam are the
    // ones at its other edge.
    if (m_tiles_x > 0)
      x = terrain::wrap_index (x, m_tiles_x);
    if (m_tiles_z > 0)
      z = terrain::wrap_index (z, m_tiles_z);
    return packed_tile_key (x, z);
  }

  int MushroomPatch::tile_x (meters_t x) const {
    return static_cast<int> (
      std::floor (meters_value (x) / meters_value (m_tile_x)));
  }

  int MushroomPatch::tile_z (meters_t z) const {
    return static_cast<int> (
      std::floor (meters_value (z) / meters_value (m_tile_z)));
  }

  MushroomPatch::TileMesh*
  MushroomPatch::mesh_at (const terrain::torus_position_t& at) {
    const terrain::torus_plan_position_t spot = terrain::plan (at);
    const auto found = m_meshes.find (
      tile_key (tile_x (terrain::x_of (spot)), tile_z (terrain::z_of (spot))));
    return found == m_meshes.end () ? nullptr : &found->second;
  }

  bool MushroomPatch::has_site (std::uint32_t index) const noexcept {
    if (!m_streaming)
      return index < m_plan.sites.size ();
    return m_resident_sites.contains (index) || m_picked_sites.contains (index);
  }

  const MushroomSite& MushroomPatch::site (std::uint32_t index) const {
    if (!m_streaming)
      return m_plan.sites[index];
    if (const auto it = m_resident_sites.find (index);
        it != m_resident_sites.end ())
      return it->second;
    if (const auto it = m_picked_sites.find (index);
        it != m_picked_sites.end ())
      return it->second;
    static const MushroomSite fallback {};
    return fallback;
  }

  bool MushroomPatch::is_picked (std::uint32_t index) const {
    if (!m_streaming)
      return index < m_picked.size () && m_picked[index];
    return m_picked_ids.contains (index);
  }

  position_t MushroomPatch::base_near (std::uint32_t index,
                                       const position_t& reference) const {
    const Vec3& period = extent_value (m_plan.period);
    return site (index).base.point_for (
      terrain::world_origin,
      reference,
      plan_extent (period[0] * u::m, period[2] * u::m));
  }

  void MushroomPatch::rebuild (MushroomPlan plan) {
    m_streaming = false;
    m_loaded_forest_tiles.clear ();
    m_resident_sites.clear ();
    m_picked_sites.clear ();
    m_picked_ids.clear ();
    m_plan = std::move (plan);
    m_picked.assign (m_plan.sites.size (), false);
    m_followed.clear ();
    m_meshes.clear ();
    m_tiles.clear ();
    // Tiles of about `tile_metres`, a whole number of them to the world.
    const auto fit = [] (meters_t period, meters_t& size, int& count) {
      count =
        period > 0.0f * u::m
          ? std::max (1,
                      static_cast<int> (std::ceil (meters_value (period) /
                                                   meters_value (tile_metres))))
          : 0;
      size = count > 0 ? period / static_cast<float> (count) : tile_metres;
    };
    const Vec3& period = extent_value (m_plan.period);
    fit (period[0] * u::m, m_tile_x, m_tiles_x);
    fit (period[2] * u::m, m_tile_z, m_tiles_z);
    for (std::uint32_t i = 0; i < m_plan.sites.size (); ++i) {
      const terrain::torus_plan_position_t at =
        terrain::plan (m_plan.sites[i].base);
      m_tiles[tile_key (tile_x (terrain::x_of (at)),
                        tile_z (terrain::z_of (at)))]
        .push_back (i);
    }
  }

  void MushroomPatch::load_forest_tile (int wx, int wz) {
    if (!m_forest_ctx.generated || m_forest_tiles_x <= 0 ||
        m_forest_tiles_z <= 0)
      return;
    const auto fkey = packed_tile_key (wx, wz);
    if (m_loaded_forest_tiles.contains (fkey))
      return;

    const GeneratedWorld& generated = *m_forest_ctx.generated;
    const map::SurfaceGeometry& surface = generated.surface ();
    const terrain::WaterView water = generated.water_view ();
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (m_sea_level);
    const Vec3& extent = extent_value (m_plan.period);
    const plan_extent_t period =
      plan_extent (extent[0] * u::m, extent[2] * u::m);

    static const std::unordered_set<std::uint32_t> empty_felled;
    static const AutumnBand dummy_autumn {};
    std::vector<render::ForestInstance> trees;
    plan_forest_tile (m_forest_ctx,
                      dummy_autumn,
                      m_forest_tiles_x,
                      m_forest_tiles_z,
                      wx,
                      wz,
                      empty_felled,
                      trees);

    const auto clear_of_trunks = [&] (const plan_position_t& spot) {
      for (const render::ForestInstance& tr : trees) {
        const plan_position_t at = moppe::plan (tr.root);
        const meters_t dx = terrain::minimum_image_delta (
          x_of (at) - x_of (spot), extent[0] * u::m);
        const meters_t dz = terrain::minimum_image_delta (
          z_of (at) - z_of (spot), extent[2] * u::m);
        if (dx * dx + dz * dz < trunk_clearance * trunk_clearance)
          return false;
      }
      return true;
    };

    std::vector<std::uint32_t> ids;
    for (const render::ForestInstance& tree : trees) {
      if (tree.age == ForestAge::Sapling)
        continue;
      const std::uint32_t identity =
        lattice_hash (tree.seed, 0x6d75u, m_stream_seed);
      const plan_position_t at = moppe::plan (tree.root);
      const meters_t dx_th = terrain::minimum_image_delta (
        x_of (at) - x_of (moppe::plan (m_trailhead)), extent[0] * u::m);
      const meters_t dz_th = terrain::minimum_image_delta (
        z_of (at) - z_of (moppe::plan (m_trailhead)), extent[2] * u::m);
      const meters_t from_trailhead = libm::hypot (dx_th, dz_th);
      const proportion_t far_from_trailhead =
        1.0f * proportion[one] -
        band (0.4f * trailhead_reach, trailhead_reach, from_trailhead);
      const probability_t odds = quantity_cast<probability> (
        host_odds *
        (1.0f * scale_factor[one] +
         quantity_cast<scale_factor> (
           (trailhead_bonus - 1.0f * scale_factor[one]) * far_from_trailhead)));
      if (hash_lane (identity, 0) * probability[one] >= odds)
        continue;

      const MushroomKind kind =
        kind_for (tree.species, hash_lane (identity, 1) * probability[one]);
      const int members = std::min (
        15, group_size (kind, hash_lane (identity, 2) * proportion[one]));
      const radians_t middle = mushroom_tau * hash_lane (identity, 3);
      const radians_t spread = (0.6f + 1.6f * hash_lane (identity, 4)) * u::rad;
      const meters_t distance = (1.3f + 2.2f * hash_lane (identity, 5)) * u::m;
      const scale_factor_t group_scale =
        (0.8f + 0.4f * hash_lane (identity, 6)) * scale_factor[one];
      for (int k = 0; k < members; ++k) {
        const std::uint32_t one_seed =
          lattice_hash (identity,
                        static_cast<std::uint32_t> (k + 1),
                        m_stream_seed ^ 0x5b0e7u);
        const float place =
          members > 1 ? static_cast<float> (k) / (members - 1) - 0.5f : 0.0f;
        const radians_t angle =
          middle + spread * place +
          0.25f * (hash_lane (one_seed, 0) - 0.5f) * u::rad;
        const meters_t reach =
          distance + 0.7f * (hash_lane (one_seed, 1) - 0.5f) * u::m;
        const plan_position_t spot =
          terrain::wrap (at + plan_displacement (reach * libm::cos (angle),
                                                 reach * libm::sin (angle)),
                         period);
        if (!clear_of_trunks (spot))
          continue;
        const position_t where = at_height (spot, 0.0f * u::m);
        terrain::SurfaceElevation ground =
          spatial::sample<terrain::surface_elevation> (surface, where);
        if (m_forest_ctx.fine_terrain) {
          if (const auto fine_h =
                m_forest_ctx.fine_terrain->sample_height (spot))
            ground = *fine_h;
        }
        const terrain::SurfaceElevation level =
          water.sample<terrain::surface_elevation> (where);
        if (ground < sea || level > ground ||
            generated.reading<map::trail_influence> (where) >
              mushroom_trail_tread ||
            generated.reading<map::home_base_influence> (where) >
              mushroom_home_base_clearing)
          continue;
        std::uint32_t mid =
          (tree.id << 4u) | static_cast<std::uint32_t> (k & 15);
        if (mid == UINT32_MAX)
          mid -= 1u;
        MushroomSite s;
        s.kind = kind;
        s.seed = one_seed;
        s.scale = group_scale * (0.7f + 0.55f * hash_lane (one_seed, 2));
        s.yaw = quantity_cast<heading> (mushroom_tau * hash_lane (one_seed, 3));
        s.lean = 0.18f * hash_lane (one_seed, 4) * inclination[u::rad];
        s.lean_toward =
          quantity_cast<heading> (mushroom_tau * hash_lane (one_seed, 5));
        s.base = terrain::at_elevation (spot, ground - 0.01f * u::m)
                   .point_for (terrain::torus_origin, period);
        m_resident_sites[mid] = s;
        const terrain::torus_plan_position_t tp = terrain::plan (s.base);
        const std::uint64_t mkey =
          tile_key (tile_x (terrain::x_of (tp)), tile_z (terrain::z_of (tp)));
        m_tiles[mkey].push_back (mid);
        if (const auto mesh = m_meshes.find (mkey); mesh != m_meshes.end ())
          mesh->second.dirty = true;
        ids.push_back (mid);
      }
    }
    m_loaded_forest_tiles.emplace (fkey, std::move (ids));
  }

  void MushroomPatch::evict_forest_tile (int wx, int wz) {
    const auto fkey = packed_tile_key (wx, wz);
    const auto it = m_loaded_forest_tiles.find (fkey);
    if (it == m_loaded_forest_tiles.end ())
      return;
    for (const std::uint32_t mid : it->second) {
      if (const auto sit = m_resident_sites.find (mid);
          sit != m_resident_sites.end ()) {
        const terrain::torus_plan_position_t tp =
          terrain::plan (sit->second.base);
        const std::uint64_t mkey =
          tile_key (tile_x (terrain::x_of (tp)), tile_z (terrain::z_of (tp)));
        if (const auto tit = m_tiles.find (mkey); tit != m_tiles.end ()) {
          std::erase (tit->second, mid);
          if (tit->second.empty ())
            m_tiles.erase (tit);
        }
        if (const auto mesh = m_meshes.find (mkey); mesh != m_meshes.end ())
          mesh->second.dirty = true;
        m_resident_sites.erase (sit);
      }
    }
    m_loaded_forest_tiles.erase (it);
  }

  void MushroomPatch::begin_streaming (const ForestStreamContext& forest_ctx,
                                       std::uint32_t seed,
                                       meters_t sea_level,
                                       const position_t& trailhead,
                                       const position_t& focus) {
    MOPPE_PROFILE_ZONE ("MushroomPatch::begin_streaming");
    m_streaming = true;
    m_forest_ctx = forest_ctx;
    m_stream_seed = seed;
    m_sea_level = sea_level;
    m_trailhead = trailhead;
    m_plan = {};
    m_picked.clear ();
    m_followed.clear ();
    m_tiles.clear ();
    m_meshes.clear ();
    m_loaded_forest_tiles.clear ();
    m_resident_sites.clear ();
    m_picked_sites.clear ();
    m_picked_ids.clear ();
    if (!forest_ctx.generated)
      return;
    const terrain::TerrainDomain& domain =
      forest_ctx.generated->surface ().domain ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    m_plan.period = spatial_extent_in_metres (
      Vec3 (meters_value (width), 0.0f, meters_value (depth)));
    const auto fit = [] (meters_t period, meters_t& size, int& count) {
      count =
        period > 0.0f * u::m
          ? std::max (1,
                      static_cast<int> (std::ceil (meters_value (period) /
                                                   meters_value (tile_metres))))
          : 0;
      size = count > 0 ? period / static_cast<float> (count) : tile_metres;
    };
    fit (width, m_tile_x, m_tiles_x);
    fit (depth, m_tile_z, m_tiles_z);
    m_forest_tiles_x =
      std::max (1,
                static_cast<int> (std::ceil (
                  (width / (128.0f * u::m)).numerical_value_in (one))));
    m_forest_tiles_z =
      std::max (1,
                static_cast<int> (std::ceil (
                  (depth / (128.0f * u::m)).numerical_value_in (one))));
    update_streaming (focus, true);
  }

  void MushroomPatch::update_streaming (const position_t& focus, bool prime) {
    if (!m_streaming || !m_forest_ctx.generated || m_forest_tiles_x <= 0 ||
        m_forest_tiles_z <= 0)
      return;
    const meters_t width = extent_value (m_plan.period)[0] * u::m;
    const meters_t depth = extent_value (m_plan.period)[2] * u::m;
    const meters_t tile_w = width / static_cast<float> (m_forest_tiles_x);
    const meters_t tile_d = depth / static_cast<float> (m_forest_tiles_z);
    const plan_position_t at = plan (focus);
    const int cx =
      terrain::wrap_index (static_cast<int> (std::floor (
                             (x_of (at) / tile_w).numerical_value_in (one))),
                           m_forest_tiles_x);
    const int cz =
      terrain::wrap_index (static_cast<int> (std::floor (
                             (z_of (at) / tile_d).numerical_value_in (one))),
                           m_forest_tiles_z);

    constexpr meters_t load_radius = 256.0f * u::m;
    constexpr meters_t evict_radius = 384.0f * u::m;
    const square_meters_t load_r2 = load_radius * load_radius;
    const square_meters_t evict_r2 = evict_radius * evict_radius;
    const auto pdelta = [] (int a, int b, int n) {
      int d = a - b;
      if (d > n / 2)
        d -= n;
      if (d < -n / 2)
        d += n;
      return d;
    };

    std::vector<std::pair<int, int>> to_evict;
    for (const auto& [key, ids] : m_loaded_forest_tiles) {
      const int wx = static_cast<int> (key >> 32);
      const int wz = static_cast<int> (static_cast<std::uint32_t> (key));
      const meters_t dx =
        static_cast<float> (pdelta (wx, cx, m_forest_tiles_x)) * tile_w;
      const meters_t dz =
        static_cast<float> (pdelta (wz, cz, m_forest_tiles_z)) * tile_d;
      if (dx * dx + dz * dz > evict_r2)
        to_evict.emplace_back (wx, wz);
    }
    for (const auto& [wx, wz] : to_evict)
      evict_forest_tile (wx, wz);

    const int rx =
      std::min (m_forest_tiles_x / 2,
                static_cast<int> (
                  std::ceil ((load_radius / tile_w).numerical_value_in (one))));
    const int rz =
      std::min (m_forest_tiles_z / 2,
                static_cast<int> (
                  std::ceil ((load_radius / tile_d).numerical_value_in (one))));
    // Mushroom placement replans every host tree in a tile. On a normal
    // crossing these tiles are still outside picking and drawing range.
    // Bring the nearest missing one in each frame, priming the whole ring
    // only at spawn and on an explicit teleport.
    std::optional<std::pair<int, int>> nearest;
    auto nearest_d2 = load_r2;
    for (int dz = -rz; dz <= rz; ++dz) {
      for (int dx = -rx; dx <= rx; ++dx) {
        const meters_t ox = static_cast<float> (dx) * tile_w;
        const meters_t oz = static_cast<float> (dz) * tile_d;
        const auto d2 = ox * ox + oz * oz;
        if (d2 > nearest_d2)
          continue;
        const int wx = terrain::wrap_index (cx + dx, m_forest_tiles_x);
        const int wz = terrain::wrap_index (cz + dz, m_forest_tiles_z);
        if (m_loaded_forest_tiles.contains (packed_tile_key (wx, wz)))
          continue;
        if (prime) {
          load_forest_tile (wx, wz);
        } else {
          nearest = { wx, wz };
          nearest_d2 = d2;
        }
      }
    }
    if (nearest)
      load_forest_tile (nearest->first, nearest->second);
  }

  std::optional<std::uint32_t>
  MushroomPatch::within_reach (const position_t& feet,
                               const direction_t& heading) const {
    Vec3 facing = direction_value (heading);
    facing[1] = 0.0f;
    facing = length2 (facing) > 1e-6f ? normalized (facing) : Vec3 (0, 0, 1);
    const plan_position_t stand = plan (feet);
    const int tx = tile_x (x_of (stand));
    const int tz = tile_z (z_of (stand));
    std::optional<std::uint32_t> best;
    meters_t best_score = 1e9f * u::m;
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx) {
        const auto found = m_tiles.find (tile_key (tx + dx, tz + dz));
        if (found == m_tiles.end ())
          continue;
        for (const std::uint32_t index : found->second) {
          if (is_picked (index))
            continue;
          const Vec3 offset =
            position_value (base_near (index, feet)) - position_value (feet);
          if (std::abs (offset[1]) > 1.5f)
            continue;
          const meters_t distance =
            libm::hypot (offset[0] * u::m, offset[2] * u::m);
          if (distance > pick_reach)
            continue;
          // The cosine between the facing and the way to it.
          const float ahead =
            distance > 1e-3f * u::m
              ? (offset[0] * facing[0] + offset[2] * facing[2]) /
                  meters_value (distance)
              : 1.0f;
          // Close at hand, or in front of the walker.
          if (ahead < -0.2f && distance > 0.8f * u::m)
            continue;
          const meters_t score = distance - 0.8f * ahead * u::m;
          if (score < best_score) {
            best_score = score;
            best = index;
          }
        }
      }
    return best;
  }

  std::optional<std::uint32_t>
  MushroomPatch::nearest (const position_t& at,
                          meters_t within,
                          std::span<const std::uint32_t> skip) const {
    const plan_position_t from = plan (at);
    const int tx = tile_x (x_of (from));
    const int tz = tile_z (z_of (from));
    const int span_x = static_cast<int> (
      std::ceil (meters_value (within) / meters_value (m_tile_x)));
    const int span_z = static_cast<int> (
      std::ceil (meters_value (within) / meters_value (m_tile_z)));
    std::optional<std::uint32_t> best;
    meters_t best_distance = within;
    for (int dz = -span_z; dz <= span_z; ++dz)
      for (int dx = -span_x; dx <= span_x; ++dx) {
        const auto found = m_tiles.find (tile_key (tx + dx, tz + dz));
        if (found == m_tiles.end ())
          continue;
        for (const std::uint32_t index : found->second) {
          if (is_picked (index) ||
              std::find (skip.begin (), skip.end (), index) != skip.end ())
            continue;
          const plan_displacement_t off = plan (base_near (index, at)) - from;
          const meters_t distance = libm::hypot (x_of (off), z_of (off));
          if (distance < best_distance) {
            best_distance = distance;
            best = index;
          }
        }
      }
    return best;
  }

  std::vector<std::uint32_t> MushroomPatch::within (const position_t& at,
                                                    meters_t within) const {
    const plan_position_t from = plan (at);
    const int tx = tile_x (x_of (from));
    const int tz = tile_z (z_of (from));
    const int span_x = static_cast<int> (
      std::ceil (meters_value (within) / meters_value (m_tile_x)));
    const int span_z = static_cast<int> (
      std::ceil (meters_value (within) / meters_value (m_tile_z)));
    std::vector<std::uint32_t> found;
    for (int dz = -span_z; dz <= span_z; ++dz)
      for (int dx = -span_x; dx <= span_x; ++dx) {
        const auto tile = m_tiles.find (tile_key (tx + dx, tz + dz));
        if (tile == m_tiles.end ())
          continue;
        for (const std::uint32_t index : tile->second) {
          const plan_displacement_t off = plan (base_near (index, at)) - from;
          if (!is_picked (index) &&
              libm::hypot (x_of (off), z_of (off)) <= within)
            found.push_back (index);
        }
      }
    return found;
  }

  void MushroomPatch::take (std::uint32_t index) {
    if (m_streaming) {
      if (!m_picked_ids.insert (index).second)
        return;
      if (const auto it = m_resident_sites.find (index);
          it != m_resident_sites.end ()) {
        m_picked_sites[index] = it->second;
        if (TileMesh* tile = mesh_at (it->second.base))
          tile->dirty = true;
      }
      return;
    }
    if (index >= m_picked.size () || m_picked[index])
      return;
    m_picked[index] = true;
    if (TileMesh* tile = mesh_at (m_plan.sites[index].base))
      tile->dirty = true;
  }

  void MushroomPatch::follow (const Basket& basket) {
    const std::vector<std::uint32_t>& picked = basket.picked;
    if (picked.size () < m_followed.size () ||
        !std::equal (m_followed.begin (), m_followed.end (), picked.begin ())) {
      // Another basket came back, as when a checkpoint is restored:
      // everything grows again first.
      if (m_streaming) {
        for (const std::uint32_t id : m_followed) {
          m_picked_ids.erase (id);
          if (const auto it = m_resident_sites.find (id);
              it != m_resident_sites.end ())
            if (TileMesh* tile = mesh_at (it->second.base))
              tile->dirty = true;
        }
      } else {
        for (std::uint32_t i = 0; i < m_picked.size (); ++i)
          if (m_picked[i]) {
            m_picked[i] = false;
            if (TileMesh* tile = mesh_at (m_plan.sites[i].base))
              tile->dirty = true;
          }
      }
      m_followed.clear ();
    }
    for (std::size_t i = m_followed.size (); i < picked.size (); ++i) {
      const std::uint32_t index = picked[i];
      m_followed.push_back (index);
      if (m_streaming) {
        m_picked_ids.insert (index);
        if (const auto it = m_resident_sites.find (index);
            it != m_resident_sites.end ()) {
          m_picked_sites[index] = it->second;
          if (TileMesh* tile = mesh_at (it->second.base))
            tile->dirty = true;
        }
        continue;
      }
      if (index >= m_picked.size ())
        continue;
      m_picked[index] = true;
      if (TileMesh* tile = mesh_at (m_plan.sites[index].base))
        tile->dirty = true;
    }
  }

  void MushroomPatch::draw (render::Renderer& renderer,
                            const position_t& camera) {
    if (m_tiles.empty ())
      return;
    const plan_position_t eye = plan (camera);
    const int tx = tile_x (x_of (eye));
    const int tz = tile_z (z_of (eye));
    const int span_x = static_cast<int> (
      std::ceil (meters_value (draw_reach) / meters_value (m_tile_x)));
    const int span_z = static_cast<int> (
      std::ceil (meters_value (draw_reach) / meters_value (m_tile_z)));
    const meters_t period_x = extent_value (m_plan.period)[0] * u::m;
    const meters_t period_z = extent_value (m_plan.period)[2] * u::m;
    // How far a tile, by the shortest way round the world, is from the
    // camera.
    const auto tile_distance = [&] (int x, int z) {
      const meters_t cx = (static_cast<float> (x) + 0.5f) * m_tile_x;
      const meters_t cz = (static_cast<float> (z) + 0.5f) * m_tile_z;
      return libm::hypot (
               terrain::minimum_image_delta (cx - x_of (eye), period_x),
               terrain::minimum_image_delta (cz - z_of (eye), period_z)) -
             0.7072f * std::max (m_tile_x, m_tile_z);
    };

    // Let go of meshes long out of sight, visiting only cached tiles.
    std::erase_if (m_meshes, [&] (const auto& entry) {
      const std::uint64_t key = entry.first;
      const int x = static_cast<int> (static_cast<std::uint32_t> (key >> 32));
      const int z = static_cast<int> (static_cast<std::uint32_t> (key));
      return tile_distance (x, z) > keep_reach;
    });

    render::DrawList list;
    for (int dz = -span_z; dz <= span_z; ++dz)
      for (int dx = -span_x; dx <= span_x; ++dx) {
        if (tile_distance (tx + dx, tz + dz) > draw_reach)
          continue;
        const auto found = m_tiles.find (tile_key (tx + dx, tz + dz));
        if (found == m_tiles.end ())
          continue;
        TileMesh& tile = m_meshes[found->first];
        if (tile.dirty) {
          list.clear ();
          render::DrawState solid;
          solid.cull = false;
          list.state (solid);
          list.lit (true);
          list.fogged (true);
          list.begin (render::Prim::Triangles);
          for (const std::uint32_t index : found->second)
            if (!is_picked (index))
              draw_mushroom (list, site (index));
          list.end ();
          tile.mesh = list.empty () ? nullptr : renderer.create_mesh (list);
          tile.dirty = false;
        }
        if (!tile.mesh)
          continue;
        // The tile is built where it lies in the world; past the seam it
        // stands a whole number of laps along.
        const meters_t lap_x =
          m_tiles_x > 0
            ? static_cast<float> (
                (tx + dx - terrain::wrap_index (tx + dx, m_tiles_x)) /
                m_tiles_x) *
                period_x
            : 0.0f * u::m;
        const meters_t lap_z =
          m_tiles_z > 0
            ? static_cast<float> (
                (tz + dz - terrain::wrap_index (tz + dz, m_tiles_z)) /
                m_tiles_z) *
                period_z
            : 0.0f * u::m;
        renderer.draw_mesh (
          *tile.mesh,
          Mat4::translation (
            Vec3 (meters_value (lap_x), 0.0f, meters_value (lap_z))));
      }
  }
}
