#include <moppe/game/generated_world.hh>
#include <moppe/game/mushrooms.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <span>
#include <utility>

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
      MushroomKind kind;
      std::uint32_t seed;
      bool close = false;
      bool growing = false;
    };

    // A colour as the pan leaves it: browned, then charred.
    DisplayColor seared (const DisplayColor& raw, doneness_t cooked) {
      const DisplayColor brown (0.46f, 0.27f, 0.11f);
      const DisplayColor char_black (0.06f, 0.05f, 0.045f);
      if (cooked <= 0.0f * doneness[one])
        return raw;
      if (cooked <= 1.0f * doneness[one])
        return mix_display (raw,
                            brown,
                            0.72f * cooked.numerical_value_in (one) *
                              blend_weight[one]);
      return mix_display (
        mix_display (raw, brown, 0.72f * blend_weight[one]),
        char_black,
        std::min (1.0f, cooked.numerical_value_in (one) - 1.0f) *
          blend_weight[one]);
    }

    using spatial::moved;

    meters_t mushroom_height (const MushroomSite& site) {
      return quantity_cast<isq::length> (row (site.kind).height * site.scale *
                                         storybook_scale);
    }

    MushroomFrame mushroom_frame (const MushroomSite& site,
                                  const position_t& at) {
      const direction_t up = unit_direction (normalized (
        Vec3 (libm::cos (site.lean_toward) * libm::sin (site.lean),
              libm::cos (site.lean),
              libm::sin (site.lean_toward) * libm::sin (site.lean))));
      const direction_t across = unit_direction (
        Vec3 (libm::cos (site.yaw), 0.0f, libm::sin (site.yaw)));
      const auto raw_north = cross (across, up);
      const direction_t fallback_across = unit_direction (
        Vec3 (-libm::sin (site.yaw), 0.0f, libm::cos (site.yaw)));
      const direction_t north = unit_direction (
        length2 (raw_north.numerical_value_in (one)) > 1e-6f
          ? normalized (raw_north.numerical_value_in (one))
          : normalized (cross (fallback_across, up).numerical_value_in (one)));
      const direction_t east =
        unit_direction (cross (direction_value (up), direction_value (north)));
      return { .base = at,
               .up = up,
               .east = east,
               .north = north,
               .height = mushroom_height (site),
               .cooked = site.cooked,
               .kind = site.kind,
               .seed = site.seed };
    }

    // The outward normal of a profile segment, in (radius, height).
    struct ProfileNormal {
      scale_factor_t radial = 0.0f * scale_factor[one];
      scale_factor_t axial = 0.0f * scale_factor[one];
    };

    ProfileNormal segment_normal (const ProfilePoint& a,
                                  const ProfilePoint& b) {
      const scale_factor_t dr = b.radius - a.radius;
      const scale_factor_t dh = b.height - a.height;
      const scale_factor_t l =
        std::max (libm::hypot (dr, dh), 1e-6f * scale_factor[one]);
      return { (dh / l).numerical_value_in (one) * scale_factor[one],
               (-dr / l).numerical_value_in (one) * scale_factor[one] };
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
      constexpr std::size_t max_profile = 16;
      assert (count <= max_profile);
      std::array<ProfileNormal, max_profile> normals {};
      for (std::size_t i = 0; i < count; ++i) {
        ProfileNormal n {};
        if (i > 0) {
          const ProfileNormal s = segment_normal (profile[i - 1], profile[i]);
          n.radial += s.radial;
          n.axial += s.axial;
        }
        if (i + 1 < count) {
          const ProfileNormal s = segment_normal (profile[i], profile[i + 1]);
          n.radial += s.radial;
          n.axial += s.axial;
        }
        normals[i] = n;
      }
      // Only a specimen seen in the pan or the guide gets individual
      // folds. Whole forest tiles keep their small radial meshes.
      constexpr int max_sides = 48;
      if (frame.close)
        sides = max_sides;
      assert (sides <= max_sides);
      const bool fluted = frame.kind == MushroomKind::chanterelle ||
                          frame.kind == MushroomKind::funnel_chanterelle;
      const radians_t phase = mushroom_tau * hash_lane (frame.seed, 4);
      std::array<meters_t, max_sides + 1> curl {};
      std::array<scale_factor_t, max_sides + 1> fleck {};
      std::array<radians_t, max_sides + 1> angles {};
      std::array<direction_t, max_sides + 1> ways {};
      for (int side = 0; side <= sides; ++side) {
        angles[side] =
          mushroom_tau * static_cast<float> (side) / static_cast<float> (sides);
        ways[side] = frame.east * libm::cos (angles[side]) +
                     frame.north * libm::sin (angles[side]);
        const radians_t a = angles[side];
        curl[side] =
          frame.height * (fluted ? .072f : .012f) *
          (libm::sin (3 * a + phase) + .38f * libm::sin (7 * a - phase));
        fleck[side] = (.94f + .07f * libm::cos (5 * a + phase) +
                       .09f * hash_lane (frame.seed, side % sides)) *
                      scale_factor[one];
      }
      std::array<DisplayColor, max_profile> colours {};
      std::array<proportion_t, max_profile> light {};
      std::array<std::array<position_t, max_sides + 1>, max_profile> pts {};
      std::array<std::array<direction_t, max_sides + 1>, max_profile> nrms {};
      for (std::size_t i = 0; i < count; ++i) {
        colours[i] = seared (profile[i].colour, frame.cooked);
        if (frame.growing) {
          // In a radial section the cap hides sky out to the most
          // oblique line from this ring to any higher ring. Its
          // projected solid angle scales with sin² of that angle.
          proportion_t cover {};
          for (const auto& ring : profile) {
            const auto dr = ring.radius - profile[i].radius;
            const auto dh = ring.height - profile[i].height;
            if (dr > scale_factor_t {} && dh > scale_factor_t {})
              cover = std::max (
                cover,
                quantity_cast<proportion> (dr * dr / (dr * dr + dh * dh)));
          }
          const auto clearance = std::clamp (
            4.f * profile[i].height.numerical_value_in (one), 0.f, 1.f);
          light[i] =
            (.23f + .77f * clearance) * (1.f * proportion[one] - .68f * cover);
        }
        const meters_t h =
          quantity_cast<isq::length> (frame.height * profile[i].height);
        const proportion_t edge =
          std::clamp ((profile[i].radius.numerical_value_in (one) - .13f) *
                        2.8f,
                      0.f,
                      1.f) *
          proportion[one];
        const auto axial_part =
          frame.up * normals[i].axial.numerical_value_in (one);
        for (int side = 0; side <= sides; ++side) {
          const meters_t r = quantity_cast<isq::length> (
            frame.height * profile[i].radius * wobble (i, angles[side]));
          const bool spotted = frame.kind == MushroomKind::fly_agaric;
          const meters_t wave =
            spotted ? meters_t {} : curl[side] * edge.numerical_value_in (one);
          const auto lift = along (frame.up, h + wave);
          const auto bend = along (
            frame.east,
            frame.height * (spotted ? 0.f : .042f) *
              libm::sin (3.4f * profile[i].height.numerical_value_in (one) *
                         u::rad));
          pts[i][side] =
            moved (frame.base, along (ways[side], r) + lift + bend);
          const auto raw =
            ways[side] * normals[i].radial.numerical_value_in (one) +
            axial_part;
          const auto& raw_v = raw.numerical_value_ref_in (one);
          nrms[i][side] = length2 (raw_v) > 1e-8f
                            ? unit_direction (normalized (raw_v))
                            : frame.up;
        }
      }
      // The rolled rim lifts and twists. Follow its actual tangents,
      // leaving the axial limit at the centre of the funnel alone.
      if (fluted) {
        for (std::size_t i = 1; i + 1 < count; ++i) {
          for (int j = 0; j < sides; ++j) {
            const auto along = pts[i + 1][j] - pts[i - 1][j];
            const auto round = pts[i][j + 1] - pts[i][j ? j - 1 : sides - 1];
            const auto n = cross (along, round);
            const auto& v = n.numerical_value_ref_in (n.unit);
            if (length2 (v) > 1e-18f)
              nrms[i][j] = unit_direction (normalized (v));
          }
          nrms[i][sides] = nrms[i][0];
        }
      }
      const auto emit = [&] (std::size_t i, int side) {
        const bool gill = side % 2 && fluted && i >= 2 && i <= 4;
        if (frame.growing)
          list.occlusion (light[i]);
        list.color (scale_display (
          colours[i],
          gill ? (frame.close ? .73f : .85f) * fleck[side] : fleck[side]));
        list.normal (nrms[i][side]);
        list.vertex (pts[i][side]);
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

      if (!frame.close || frame.kind == MushroomKind::porcini)
        return;
      // The ridges run out to the curled lip. The skirt of the agaric
      // hangs clear of the gills, which end at its stem.
      const std::size_t first = fluted ? 2 : 8;
      const std::size_t last = fluted ? 4 : 9;
      for (int j = 0; j < sides; j += 2) {
        const auto ridge = [&] (std::size_t i, bool high) {
          const auto normal = nrms[i][j];
          const auto lip = (pts[i][j + 1] - pts[i][j]) * .37f;
          const meters_t raised = frame.height * (fluted ? .023f : .016f);
          const auto tip = moved (pts[i][j], along (normal, raised));
          list.normal (normal);
          list.color (scale_display (
            colours[i], (high ? 1.12f : .79f) * scale_factor[one]));
          list.vertex (high ? tip : pts[i][j] + lip);
        };
        for (auto i = first; i < last; ++i) {
          ridge (i, false);
          ridge (i, true);
          ridge (i + 1, true);
          ridge (i, false);
          ridge (i + 1, true);
          ridge (i + 1, false);
        }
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
      const DisplayColor pale (0.91f, 0.71f, 0.36f);
      const DisplayColor deep (0.90f, 0.56f, 0.08f);
      const ProfilePoint profile[] = {
        { 0.08f, -0.025f, { .62f, .34f, .065f } },
        { 0.095f, 0.22f, { .78f, .56f, .235f } },
        { 0.145f, 0.52f, pale },
        { 0.27f, 0.71f, pale },
        { 0.465f, 0.86f, gold },
        { 0.538f, 0.895f, deep },
        { 0.55f, 0.96f, gold },
        { 0.48f, 1.00f, { 1.f, .78f, .17f } },
        { 0.27f, 0.92f, gold },
        { 0.13f, .84f, deep },
        { 0.00f, 0.78f, { .62f, .31f, .03f } },
      };
      const radians_t phase = mushroom_tau * hash_lane (seed, 11);
      // Waves round the rim.
      const scale_factor_t lobes =
        (4.0f + std::floor (3.0f * hash_lane (seed, 12))) * scale_factor[one];
      // Young fruit bodies still have a tight rim. Keep the stalk and
      // the foraging silhouette independent of the width of the fan.
      const auto opening = .62f + .50f * hash_lane (seed, 8);
      revolve (list, frame, profile, 20, [&] (std::size_t i, radians_t angle) {
        return (i >= 3
                  ? opening *
                      (1.0f + 0.13f * libm::sin (
                                        lobes.numerical_value_in (one) * angle +
                                        phase))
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
        { 0.047f, -.015f, { .48f, .27f, .046f } },
        { .067f, .41f, stem },
        { .084f, .60f, stem },
        { .17f, .78f, under },
        { .35f, .922f, { .68f, .60f, .48f } },
        { .43f, .955f, { .54f, .36f, .18f } },
        { .39f, 1.005f, { .67f, .46f, .29f } },
        { .23f, .94f, { .39f, .24f, .13f } },
        { .074f, .76f, brown },
        { 0.f, .54f, { .13f, .065f, .02f } },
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
      const scale_factor_t tint =
        0.08f * (hash_lane (seed, 11) - 0.5f) * scale_factor[one];
      const DisplayColor stem (0.86f, 0.78f, 0.62f);
      const DisplayColor sponge (0.86f, 0.80f, 0.52f);
      const DisplayColor cap (0.46f + tint.numerical_value_in (one),
                              0.28f + tint.numerical_value_in (one),
                              0.13f);
      const DisplayColor crown (0.40f + tint.numerical_value_in (one),
                                0.23f + tint.numerical_value_in (one),
                                0.10f);
      const ProfilePoint profile[] = {
        { .081f, -.036f, { .42f, .245f, .12f } },
        { .199f, .042f, stem },
        { .226f, .22f, { .93f, .86f, .69f } },
        { .206f, .405f, stem },
        { .157f, .58f, { .67f, .48f, .28f } },
        { .18f, .632f, sponge },
        { .36f, .58f, sponge },
        { .46f, .64f, { .98f, .84f, .55f } },
        { .498f, .692f, { .83f, .52f, .245f } },
        { .497f, .766f, { .61f, .335f, .137f } },
        { .45f, .878f, cap },
        { .329f, .978f, crown },
        { .152f, 1.035f, cap },
        { 0.f, 1.042f, cap },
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
      const int warts = frame.close ? 38 : 17;
      for (int k = 0; k < warts; ++k) {
        const std::uint32_t wart = lattice_hash (seed, 0x77a7u, k);
        const radians_t angle = k * 2.39996f * u::rad +
                                mushroom_tau * hash_lane (seed, 5) +
                                .39f * hash_lane (wart, 0) * u::rad;
        // Along the cap from crown to rim, sampled between its profile
        // points.
        const proportion_t along_cap =
          std::sqrt ((k + .42f) / warts) * proportion[one];
        const meters_t r =
          frame.height * (0.40f * along_cap.numerical_value_in (one));
        const meters_t h = [&] {
          // Trace the rolled profile itself. An analytic dome would
          // bury most of the white flecks inside this flattish cap.
          std::size_t i = 12;
          const auto frac = .4f * along_cap.numerical_value_in (one);
          while (i > 10 && profile[i].radius.numerical_value_in (one) < frac)
            --i;
          const auto& a = profile[i + 1];
          const auto& b = profile[i];
          const proportion_t t =
            ((frac - a.radius.numerical_value_in (one)) /
             (b.radius - a.radius).numerical_value_in (one)) *
            proportion[one];
          return frame.height * std::lerp (a.height.numerical_value_in (one),
                                           b.height.numerical_value_in (one),
                                           t.numerical_value_in (one));
        }();
        const direction_t way =
          frame.east * libm::cos (angle) + frame.north * libm::sin (angle);
        const direction_t normal = unit_direction (normalized (
          direction_value (frame.up) *
            (1.0f - 0.6f * along_cap.numerical_value_in (one)) +
          direction_value (way) * (0.9f * along_cap.numerical_value_in (one))));
        const position_t centre =
          moved (frame.base,
                 along (way, r) + along (frame.up, h) +
                   along (normal, frame.height * 0.003f));
        const direction_t tangent = unit_direction (
          normalized (cross (direction_value (normal), direction_value (way))));
        const direction_t bitangent = unit_direction (
          cross (direction_value (tangent), direction_value (normal)));
        const meters_t size =
          frame.height * (0.018f + 0.025f * hash_lane (wart, 2));
        list.color (white);
        list.normal (normal);
        constexpr int corners = 5;
        for (int c = 0; c < corners; ++c) {
          const radians_t a0 = mushroom_tau * c / corners;
          const radians_t a1 = mushroom_tau * (c + 1) / corners;
          list.vertex (moved (centre, along (normal, 0.3f * size)));
          list.vertex (moved (centre,
                              along (tangent, size * libm::cos (a0)) +
                                along (bitangent, size * libm::sin (a0))));
          list.vertex (moved (centre,
                              along (tangent, size * libm::cos (a1)) +
                                along (bitangent, size * libm::sin (a1))));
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
      const std::size_t i = static_cast<std::size_t> (kind);
      return mushroom_kinds[i < std::size (mushroom_kinds) ? i : 0];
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

  meters_t mushroom_stature (MushroomKind kind) {
    return mushroom_height (MushroomSite { .kind = kind });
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
    const plan_extent_t period =
      plan_extent (extent_value (forest.period)[0] * u::m,
                   extent_value (forest.period)[2] * u::m);
    // Every trunk, by the cell it stands in, so no mushroom grows through
    // a neighbouring tree.
    const auto cell_key = [] (meters_t x, meters_t z) {
      return (static_cast<std::uint64_t> (
                static_cast<std::uint32_t> (static_cast<int> (std::floor (
                  (x / trunk_cell_metres).numerical_value_in (one)))))
              << 32) |
             static_cast<std::uint32_t> (static_cast<int> (
               std::floor ((z / trunk_cell_metres).numerical_value_in (one))));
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
              const scale_factor_t place =
                (members > 1 ? static_cast<float> (k) / (members - 1) - 0.5f
                             : 0.0f) *
                scale_factor[one];
              const radians_t angle =
                middle + spread * place.numerical_value_in (one) +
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
              const auto bank =
                mov::mesh_triangle (surface, spot, nullptr, nullptr);
              site.base = at_height (spot, bank.height - 0.01f * u::m)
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
                      const position_t& at,
                      bool close) {
    list.push ();
    list.translate (at);
    auto frame = mushroom_frame (site, {});
    frame.close = close;
    row (site.kind).draw (list, frame, site.seed);
    list.pop ();
  }

  void draw_mushroom (render::DrawList& list, const MushroomSite& site) {
    list.push ();
    list.translate (position (terrain::torus_position_value (site.base)));
    auto frame = mushroom_frame (site, {});
    frame.growing = true;
    row (site.kind).draw (list, frame, site.seed);
    list.pop ();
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
    return site (index).base.point_for (
      terrain::world_origin,
      reference,
      plan_extent (extent_value (m_plan.period)[0] * u::m,
                   extent_value (m_plan.period)[2] * u::m));
  }

  void MushroomPatch::rebuild (MushroomPlan plan) {
    m_streaming = false;
    m_forest = nullptr;
    m_loaded_forest_tiles.clear ();
    m_settled.reset ();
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
    fit (extent_value (m_plan.period)[0] * u::m, m_tile_x, m_tiles_x);
    fit (extent_value (m_plan.period)[2] * u::m, m_tile_z, m_tiles_z);
    for (std::uint32_t i = 0; i < m_plan.sites.size (); ++i) {
      const terrain::torus_plan_position_t at =
        terrain::plan (m_plan.sites[i].base);
      m_tiles[tile_key (tile_x (terrain::x_of (at)),
                        tile_z (terrain::z_of (at)))]
        .push_back (i);
    }
  }

  void MushroomPatch::load_forest_tile (
    int wx, int wz, const terrain::FineTerrainSnapshot* fine) {
    if (!m_forest_ctx.generated || m_forest_tiles_x <= 0 ||
        m_forest_tiles_z <= 0)
      return;
    const auto fkey = packed_tile_key (wx, wz);
    const auto fine_ground =
      fine_ground_signature (fine, m_forest_tiles_x, m_forest_tiles_z, wx, wz);
    std::unordered_set<std::uint32_t> previous;
    if (const auto loaded = m_loaded_forest_tiles.find (fkey);
        loaded != m_loaded_forest_tiles.end ()) {
      if (loaded->second.fine_ground == fine_ground)
        return;
      // One refined corner of a 128 m forest tile need not invalidate
      // every 16 m mesh. Preserve its unchanged mushrooms by stable id.
      previous.insert (loaded->second.ids.begin (), loaded->second.ids.end ());
    }

    const GeneratedWorld& generated = *m_forest_ctx.generated;
    const map::SurfaceGeometry& surface = generated.surface ();
    const terrain::WaterView water = generated.water_view ();
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (m_sea_level);
    const meters_t period_x = extent_value (m_plan.period)[0] * u::m;
    const meters_t period_z = extent_value (m_plan.period)[2] * u::m;
    const plan_extent_t period = plan_extent (period_x, period_z);

    // The forest already planned these trees for collision. Autumn
    // colouring is the only difference from the standalone planner.
    const auto* cached = m_forest && m_forest->stream_context () == m_forest_ctx
                           ? m_forest->uncut_tile (wx, wz, fine_ground)
                           : nullptr;
    std::vector<render::ForestInstance> scratch;
    if (!cached) {
      MOPPE_PROFILE_ZONE ("Mushrooms: plan missing forest tile");
      plan_forest_tile (m_forest_ctx,
                        {},
                        m_forest_tiles_x,
                        m_forest_tiles_z,
                        wx,
                        wz,
                        {},
                        scratch,
                        nullptr,
                        fine);
    }
    const auto& trees = cached ? *cached : scratch;

    const auto clear_of_trunks = [&] (const plan_position_t& spot) {
      for (const render::ForestInstance& tr : trees) {
        if (!tr.in_canopy ())
          continue;
        const plan_position_t at = moppe::plan (tr.root);
        const meters_t dx =
          terrain::minimum_image_delta (x_of (at) - x_of (spot), period_x);
        const meters_t dz =
          terrain::minimum_image_delta (z_of (at) - z_of (spot), period_z);
        if (dx * dx + dz * dz < trunk_clearance * trunk_clearance)
          return false;
      }
      return true;
    };

    std::vector<std::uint32_t> ids;
    for (const render::ForestInstance& tree : trees) {
      if (tree.age == ForestAge::Sapling || !tree.in_canopy ())
        continue;
      const std::uint32_t identity =
        lattice_hash (tree.seed, 0x6d75u, m_stream_seed);
      const plan_position_t at = moppe::plan (tree.root);
      const meters_t dx_th = terrain::minimum_image_delta (
        x_of (at) - x_of (moppe::plan (m_trailhead)), period_x);
      const meters_t dz_th = terrain::minimum_image_delta (
        z_of (at) - z_of (moppe::plan (m_trailhead)), period_z);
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
        const scale_factor_t place =
          (members > 1 ? static_cast<float> (k) / (members - 1) - 0.5f : 0.0f) *
          scale_factor[one];
        const radians_t angle =
          middle + spread * place.numerical_value_in (one) +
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
        if (fine) {
          if (const auto fine_h = fine->sample_height (spot))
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
        // Paths to buildings are laid after the trail raster was baked.
        const auto tread = generated.road_surface ().nearest (spot);
        if (tread.found && abs (tread.across) <= tread.half_width)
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
        // Eligibility is a habitat query. The stem stands on the
        // graded strip, which may be well below the bilinear sample.
        const auto bank =
          mov::mesh_triangle (surface, spot, fine, &generated.road_surface ());
        s.base = at_height (spot, bank.height - 0.01f * u::m)
                   .point_for (terrain::torus_origin, period);
        ids.push_back (mid);
        if (previous.erase (mid)) {
          if (site (mid) == s)
            continue;
          remove_site (mid);
        }
        m_resident_sites[mid] = s;
        const terrain::torus_plan_position_t tp = terrain::plan (s.base);
        const std::uint64_t mkey =
          tile_key (tile_x (terrain::x_of (tp)), tile_z (terrain::z_of (tp)));
        m_tiles[mkey].push_back (mid);
        if (const auto mesh = m_meshes.find (mkey); mesh != m_meshes.end ())
          mesh->second.sites_changed ();
      }
    }
    for (const auto id : previous)
      remove_site (id);
    m_loaded_forest_tiles[fkey] = { std::move (ids), fine_ground };
  }

  void MushroomPatch::remove_site (std::uint32_t mid) {
    if (const auto sit = m_resident_sites.find (mid);
        sit != m_resident_sites.end ()) {
      const terrain::torus_plan_position_t tp =
        terrain::plan (sit->second.base);
      const std::uint64_t mkey =
        tile_key (tile_x (terrain::x_of (tp)), tile_z (terrain::z_of (tp)));
      if (const auto tit = m_tiles.find (mkey); tit != m_tiles.end ()) {
        std::erase (tit->second, mid);
        if (tit->second.empty ()) {
          m_tiles.erase (tit);
          m_meshes.erase (mkey);
        } else if (const auto mesh = m_meshes.find (mkey);
                   mesh != m_meshes.end ()) {
          mesh->second.sites_changed ();
        }
      }
      m_resident_sites.erase (sit);
    }
  }

  void MushroomPatch::evict_forest_tile (int wx, int wz) {
    const auto fkey = packed_tile_key (wx, wz);
    const auto it = m_loaded_forest_tiles.find (fkey);
    if (it == m_loaded_forest_tiles.end ())
      return;
    for (const std::uint32_t mid : it->second.ids)
      remove_site (mid);
    m_loaded_forest_tiles.erase (it);
  }

  void MushroomPatch::begin_streaming (const ForestStreamContext& forest_ctx,
                                       std::uint32_t seed,
                                       meters_t sea_level,
                                       const position_t& trailhead,
                                       const position_t& focus,
                                       const ForestLandscape* forest) {
    m_forest = forest;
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
    m_settled.reset ();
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
    m_forest_tiles_x = forest_tile_count (width);
    m_forest_tiles_z = forest_tile_count (depth);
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

    const auto fine = m_forest_ctx.fine_terrain
                        ? m_forest_ctx.fine_terrain->snapshot ()
                        : nullptr;
    // The entire window and all per-tile signatures are functions of
    // these three values. A partial ring must resume even at rest.
    const Focus window { cx, cz, fine ? fine->revision : 0 };
    if (m_settled == window)
      return;
    m_settled.reset ();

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
    for (const auto& [key, tile] : m_loaded_forest_tiles) {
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
    // Bring the nearest missing one in each frame, or the nearest planned
    // on ground the fine terrain has since refined or dropped, priming the
    // whole ring only at spawn and on an explicit teleport.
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
        if (const auto loaded =
              m_loaded_forest_tiles.find (packed_tile_key (wx, wz));
            loaded != m_loaded_forest_tiles.end () &&
            loaded->second.fine_ground ==
              fine_ground_signature (
                fine.get (), m_forest_tiles_x, m_forest_tiles_z, wx, wz))
          continue;
        if (prime) {
          load_forest_tile (wx, wz, fine.get ());
        } else {
          nearest = { wx, wz };
          nearest_d2 = d2;
        }
      }
    }
    if (nearest)
      load_forest_tile (nearest->first, nearest->second, fine.get ());
    else
      m_settled = window;
  }

  std::optional<std::uint32_t>
  MushroomPatch::within_reach (const position_t& feet,
                               const direction_t& heading) const {
    if (m_tiles.empty () || !(m_tile_x > 0.0f * u::m) ||
        !(m_tile_z > 0.0f * u::m))
      return std::nullopt;
    const direction_t facing = spatial::level_dir (heading);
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
          const displacement_t offset =
            quantity_cast<isq::displacement> (base_near (index, feet) - feet);
          if (std::abs (meters_value (y_of (offset))) > 1.5f)
            continue;
          const meters_t distance = libm::hypot (x_of (offset), z_of (offset));
          if (distance > pick_reach)
            continue;
          // The cosine between the facing and the way to it.
          const scale_factor_t ahead =
            (distance > 1e-3f * u::m
               ? (meters_value (x_of (offset)) * direction_value (facing)[0] +
                  meters_value (z_of (offset)) * direction_value (facing)[2]) /
                   meters_value (distance)
               : 1.0f) *
            scale_factor[one];
          // Close at hand, or in front of the walker.
          if (ahead < -0.2f * scale_factor[one] && distance > 0.8f * u::m)
            continue;
          // A poisonous cap can warn us, but never hide a pickable
          // neighbour. Keep distance and facing decisive within each group.
          const meters_t score =
            distance - 0.8f * ahead.numerical_value_in (one) * u::m +
            (mushroom_edible (site (index).kind) ? meters_t {}
                                                 : 2 * pick_reach);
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
    if (m_tiles.empty () || !(within > 0.0f * u::m) ||
        !std::isfinite (meters_value (within)) || !(m_tile_x > 0.0f * u::m) ||
        !(m_tile_z > 0.0f * u::m))
      return std::nullopt;
    const plan_position_t from = plan (at);
    const int tx = tile_x (x_of (from));
    const int tz = tile_z (z_of (from));
    const int span_x = static_cast<int> (
      std::ceil ((within / m_tile_x).numerical_value_in (one)));
    const int span_z = static_cast<int> (
      std::ceil ((within / m_tile_z).numerical_value_in (one)));
    const auto span_range = [] (int span, int count) {
      if (count > 0 && 2 * span + 1 >= count)
        return std::pair<int, int> { 0, count - 1 };
      return std::pair<int, int> { -span, span };
    };
    const auto [dx_lo, dx_hi] = span_range (span_x, m_tiles_x);
    const auto [dz_lo, dz_hi] = span_range (span_z, m_tiles_z);
    std::optional<std::uint32_t> best;
    meters_t best_distance = within;
    for (int dz = dz_lo; dz <= dz_hi; ++dz)
      for (int dx = dx_lo; dx <= dx_hi; ++dx) {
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
    if (m_tiles.empty () || !(within > 0.0f * u::m) ||
        !std::isfinite (meters_value (within)) || !(m_tile_x > 0.0f * u::m) ||
        !(m_tile_z > 0.0f * u::m))
      return {};
    const plan_position_t from = plan (at);
    const int tx = tile_x (x_of (from));
    const int tz = tile_z (z_of (from));
    const int span_x = static_cast<int> (
      std::ceil ((within / m_tile_x).numerical_value_in (one)));
    const int span_z = static_cast<int> (
      std::ceil ((within / m_tile_z).numerical_value_in (one)));
    const auto span_range = [] (int span, int count) {
      if (count > 0 && 2 * span + 1 >= count)
        return std::pair<int, int> { 0, count - 1 };
      return std::pair<int, int> { -span, span };
    };
    const auto [dx_lo, dx_hi] = span_range (span_x, m_tiles_x);
    const auto [dz_lo, dz_hi] = span_range (span_z, m_tiles_z);
    std::vector<std::uint32_t> found;
    for (int dz = dz_lo; dz <= dz_hi; ++dz)
      for (int dx = dx_lo; dx <= dx_hi; ++dx) {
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

  void
  MushroomPatch::ground_contacts (std::vector<render::GroundContact>& contacts,
                                  position_t eye) const {
    for (const auto id : within (eye, 25.f * u::m)) {
      const auto& stem = site (id);
      const auto girth = stem.kind == MushroomKind::funnel_chanterelle ? .052f
                         : stem.kind == MushroomKind::porcini          ? .16f
                                                                       : .087f;
      contacts.push_back ({ .kind = render::GroundContact::Kind::stem,
                            .at = base_near (id, eye),
                            .radius = girth * mushroom_height (stem) });
    }
  }

  void MushroomPatch::follow (const Basket& basket) {
    const std::vector<std::uint32_t>& picked = basket.picked;
    if (picked.size () < m_followed.size () ||
        !std::equal (m_followed.begin (), m_followed.end (), picked.begin ())) {
      // Another basket came back, as when a checkpoint is restored:
      // everything grows again first.
      if (m_streaming) {
        for (const std::uint32_t id : m_picked_ids) {
          if (const auto it = m_resident_sites.find (id);
              it != m_resident_sites.end ())
            if (TileMesh* tile = mesh_at (it->second.base))
              tile->dirty = true;
        }
        m_picked_ids.clear ();
        m_picked_sites.clear ();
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
                            const position_t& camera,
                            bool shadows) {
    if (m_tiles.empty () || !(m_tile_x > 0.0f * u::m) ||
        !(m_tile_z > 0.0f * u::m))
      return;
    const plan_position_t eye = plan (camera);
    const int tx = tile_x (x_of (eye));
    const int tz = tile_z (z_of (eye));
    const auto reach = shadows ? 30.f * u::m : draw_reach;
    const int span_x = static_cast<int> (
      std::ceil (meters_value (reach) / meters_value (m_tile_x)));
    const int span_z = static_cast<int> (
      std::ceil (meters_value (reach) / meters_value (m_tile_z)));
    const meters_t period_x = extent_value (m_plan.period)[0] * u::m;
    const meters_t period_z = extent_value (m_plan.period)[2] * u::m;
    const meters_t half_diag = 0.7072f * std::max (m_tile_x, m_tile_z);
    const meters_t draw_limit = reach + half_diag;
    const square_meters_t draw_limit2 = draw_limit * draw_limit;
    const meters_t keep_limit = keep_reach + half_diag;
    const square_meters_t keep_limit2 = keep_limit * keep_limit;
    // Squared distance from the camera to a tile's centre, by the shortest
    // way round the world.
    const auto tile_distance2 = [&] (int x, int z) {
      const meters_t cx = (static_cast<float> (x) + 0.5f) * m_tile_x;
      const meters_t cz = (static_cast<float> (z) + 0.5f) * m_tile_z;
      const meters_t dx =
        terrain::minimum_image_delta (cx - x_of (eye), period_x);
      const meters_t dz =
        terrain::minimum_image_delta (cz - z_of (eye), period_z);
      return dx * dx + dz * dz;
    };

    // Let go of meshes long out of sight, visiting only cached tiles.
    std::erase_if (m_meshes, [&] (const auto& entry) {
      const std::uint64_t key = entry.first;
      const int x = static_cast<int> (static_cast<std::uint32_t> (key >> 32));
      const int z = static_cast<int> (static_cast<std::uint32_t> (key));
      return tile_distance2 (x, z) > keep_limit2;
    });

    const auto draw_tile = [&] (const TileMesh& tile, int x, int z) {
      if (!tile.mesh)
        return;
      // The mesh stands a whole number of laps along past a seam.
      const auto lap = [] (int i, int count, meters_t period) {
        if (count <= 0)
          return 0.0f * u::m;
        const int laps = (i - terrain::wrap_index (i, count)) / count;
        return static_cast<float> (laps) * period;
      };
      const auto dx = lap (x, m_tiles_x, period_x);
      const auto dz = lap (z, m_tiles_z, period_z);
      renderer.draw_mesh (
        *tile.mesh,
        Mat4::translation (Vec3 (meters_value (dx), 0.0f, meters_value (dz))));
    };

    // Priorities follow the current camera even if a teleport interrupts
    // a backlog. Only dirty tiles need queue entries. Never show a stale
    // mesh while it waits: it may include a mushroom just picked.
    struct Pending {
      square_meters_t distance2;
      int x, z;
      TileMesh* tile;
      std::span<const std::uint32_t> ids;
    };
    std::vector<Pending> pending;
    for (int dz = -span_z; dz <= span_z; ++dz)
      for (int dx = -span_x; dx <= span_x; ++dx) {
        const int x = tx + dx, z = tz + dz;
        const auto d2 = tile_distance2 (x, z);
        if (d2 > draw_limit2)
          continue;
        const auto found = m_tiles.find (tile_key (x, z));
        if (found == m_tiles.end ())
          continue;
        TileMesh& tile = m_meshes[found->first];
        // An aircraft can pass straight above a patch well outside its
        // draw range. Bound every stem and cap, including leaning ones,
        // before spending the mesh budget. Height never wraps.
        if (!tile.heights) {
          for (const auto id : found->second) {
            const auto& stem = site (id);
            const auto y = terrain::torus_position_value (stem.base)[1] * u::m;
            const auto radius = 2.0f * mushroom_height (stem);
            if (!tile.heights)
              tile.heights = TileMesh::Heights { y - radius, y + radius };
            else {
              tile.heights->low = std::min (tile.heights->low, y - radius);
              tile.heights->high = std::max (tile.heights->high, y + radius);
            }
          }
        }
        if (!tile.heights || y_of (camera) > tile.heights->high + reach ||
            y_of (camera) < tile.heights->low - reach)
          continue;
        if (tile.dirty)
          pending.push_back ({ d2, x, z, &tile, found->second });
        else
          draw_tile (tile, x, z);
      }
    if (pending.empty ())
      return;

    // Limit both uploads and geometry, finishing a dense tile as one unit.
    // A small torus can draw several copies of a tile from one build.
    std::ranges::sort (pending, {}, &Pending::distance2);
    constexpr std::size_t mesh_budget = 4;
    constexpr std::size_t vertex_budget = 16000;
    std::size_t built = 0, vertices = 0;
    render::DrawList list;
    for (const Pending& job : pending) {
      TileMesh& tile = *job.tile;
      if (tile.dirty) {
        if (built >= mesh_budget || vertices >= vertex_budget)
          continue;
        {
          MOPPE_PROFILE_ZONE ("Mushrooms: record tile");
          list.clear ();
          render::DrawState solid;
          solid.cull = false;
          list.state (solid);
          list.lit (true);
          list.fogged (true);
          list.material (proportion_t {},
                         .74f * proportion[one],
                         proportion_t {},
                         proportion_t {});
          list.begin (render::Prim::Triangles);
          for (const std::uint32_t index : job.ids)
            if (!is_picked (index))
              draw_mushroom (list, site (index));
          list.end ();
        }
        {
          MOPPE_PROFILE_ZONE ("Mushrooms: create mesh");
          tile.mesh = list.empty () ? nullptr : renderer.create_mesh (list);
        }
        tile.dirty = false;
        ++built;
        vertices += list.vertices ().size ();
      }
      draw_tile (tile, job.x, job.z);
    }
  }
}
