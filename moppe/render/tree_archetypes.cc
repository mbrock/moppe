#include <moppe/render/tree_archetypes.hh>

#include <moppe/correct_math.hh>
#include <moppe/render/apple.hh>
#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/spray_lod.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace moppe::render {
  namespace {
    inline constexpr radians_t tau = PI2 * u::rad;
    inline constexpr radians_t half_turn = PI * u::rad;
    inline constexpr radians_t golden_angle = 2.39996323f * u::rad;
    inline constexpr proportion_t zero_share = 0.0f * proportion[one];
    inline constexpr proportion_t whole_share = 1.0f * proportion[one];
    inline constexpr scale_factor_t unit_scale = 1.0f * scale_factor[one];

    inline constexpr std::array<ForestSpecies, forest_species_count>
      all_species { ForestSpecies::Broadleaf, ForestSpecies::Conifer,
                    ForestSpecies::Pine,      ForestSpecies::FellBirch,
                    ForestSpecies::Snag,      ForestSpecies::Oak,
                    ForestSpecies::Apple };

    // Typed geometry helpers over Moppe's Vec3 / position_t / displacement_t /
    // direction_t, keeping all transcendental calls on cr:: for bit-identical
    // archetypes on every platform.
    position_t origin_point () {
      return position (Vec3 (0.0f, 0.0f, 0.0f));
    }

    position_t offset_point (const position_t& from,
                             const displacement_t& delta) {
      return from + quantity_cast<isq::position_vector> (delta);
    }

    displacement_t displacement_between (const position_t& from,
                                         const position_t& to) {
      return quantity_cast<isq::displacement> (to - from);
    }

    displacement_t make_displacement (meters_t x, meters_t y, meters_t z) {
      return displacement (
        Vec3 (meters_value (x), meters_value (y), meters_value (z)));
    }

    position_t make_point (meters_t x, meters_t y, meters_t z) {
      return position (
        Vec3 (meters_value (x), meters_value (y), meters_value (z)));
    }

    meters_t height_of (const position_t& p) {
      return position_value (p)[1] * u::m;
    }

    meters_t length_of (const displacement_t& d) {
      return length (displacement_value (d)) * u::m;
    }

    position_t interpolate_point (const position_t& a,
                                  const position_t& b,
                                  blend_weight_t w) {
      const float alpha = w.numerical_value_in (one);
      return offset_point (a, displacement_between (a, b) * alpha);
    }

    template <Quantity Q>
    Q interpolate (Q a, Q b, blend_weight_t w) {
      return a + (b - a) * w.numerical_value_in (one);
    }

    direction_t horizontal_direction (heading_t azimuth) {
      const radians_t angle = azimuth.numerical_value_in (u::rad) * u::rad;
      return unit_direction (Vec3 (cos (angle), 0.0f, sin (angle)));
    }

    direction_t blend_directions (const direction_t& a,
                                  const direction_t& b,
                                  blend_weight_t w) {
      return unit_direction (normalized (linear_vector_interpolate (
        direction_value (a), direction_value (b), w)));
    }

    direction_t safe_direction (const Vec3& v) {
      const float len = length (v);
      return unit_direction (len > 1e-6f ? v * (1.0f / len)
                                         : Vec3 (0.0f, 1.0f, 0.0f));
    }

    proportion_t
    clamp_share (proportion_t p, proportion_t lo, proportion_t hi) {
      return std::clamp (p, lo, hi);
    }

    proportion_t share_of (meters_t value, meters_t span) {
      const float s = std::max (meters_value (span), 0.01f);
      return clamp_share (
        (meters_value (value) / s) * proportion[one], zero_share, whole_share);
    }

    proportion_t share_power (proportion_t p, float exponent) {
      return cr::pow (std::max (p.numerical_value_in (one), 0.0f), exponent) *
             proportion[one];
    }

    // Deterministic splitmix32 PRNG producing typed quantities directly.
    struct Rng {
      std::uint32_t m_state;

      explicit Rng (std::uint32_t seed) : m_state (seed ? seed : 0x9e3779b9u) {}

      std::uint32_t next_u32 () {
        std::uint32_t z = (m_state += 0x9e3779b9u);
        z = (z ^ (z >> 16)) * 0x85ebca6bu;
        z = (z ^ (z >> 13)) * 0xc2b2ae35u;
        return z ^ (z >> 16);
      }

      proportion_t next_share () {
        return (float (next_u32 () & 0x00ffffffu) / 16777216.0f) *
               proportion[one];
      }

      blend_weight_t next_weight () {
        return next_share ().numerical_value_in (one) * blend_weight[one];
      }

      heading_t next_heading () {
        return radians_t (next_share ().numerical_value_in (one) * tau)
                 .numerical_value_in (u::rad) *
               heading[u::rad];
      }

      template <Quantity Q>
      Q range (Q lo, Q hi) {
        return interpolate (lo, hi, next_weight ());
      }
    };

    // -- Storey 1: Intrinsic Organism Blueprint -----------------------------
    //
    // One blueprint represents a single tree variant in real metres,
    // independent of mesh tessellation or LOD tier. Every LOD tier is emitted
    // from this same blueprint, so silhouettes and attachments agree by
    // construction and volumetric canopy AO is computed from real 3-D
    // neighbours.

    struct StemNode {
      position_t pos;
      meters_t radius;
      proportion_t flutter = zero_share;
      proportion_t flare = zero_share;
      meters_t jag = 0.0f * u::m;
      scale_factor_t fin_vertical = unit_scale;
    };

    struct CollarBulge {
      position_t attach;
      direction_t branch_dir;
      meters_t branch_radius;
    };

    struct StemSpec {
      TreePart part = TreePart::trunk;
      RadialFrame radial = RadialFrame::trunk_radius;
      std::uint8_t min_tier = 0;
      bool cap_top = false;
      bool is_root = false;
      bool has_collar = false;
      radians_t ring_phase = 0.0f * u::rad;
      scale_factor_t buttress_lobes = 4.0f * scale_factor[one];
      std::uint32_t jag_seed = 0;
      position_t parent_axis_pt = origin_point ();
      direction_t parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      meters_t parent_radius = 0.0f * u::m;
      scale_factor_t collar_flare = 0.88f * scale_factor[one];
      std::vector<CollarBulge> bulges;
      std::vector<StemNode> nodes;
    };

    struct FoliagePuffSpec {
      position_t centre;
      meters_t rx, ry, rz;
      proportion_t droop;
      proportion_t clump_seed;
      proportion_t flutter;
    };

    struct Apple {
      position_t centre;
      meters_t radius;
      proportion_t blush;
    };

    struct SpruceFrondSpec {
      position_t attach;
      heading_t azimuth;
      meters_t length;
      meters_t width;
      meters_t thickness;
      meters_t droop;
      meters_t upturn;
      proportion_t clump_seed;
      proportion_t flutter;
    };

    struct OccluderSphere {
      position_t centre;
      meters_t radius;
      std::size_t owner_tag;
    };

    struct TreeBlueprint {
      ForestSpecies species = ForestSpecies::Broadleaf;
      TreeSpeciesProfile profile;
      meters_t trunk_radius;
      position_t crown_core;
      meters_t crown_y0;
      meters_t crown_y1;
      std::vector<StemSpec> stems;
      std::vector<FoliagePuffSpec> puffs;
      std::vector<Apple> apples;
      std::vector<SpruceFrondSpec> fronds;
      std::vector<OccluderSphere> occluders;
      std::array<std::size_t, 3> puff_counts {};
      std::array<scale_factor_t, 3> puff_boosts { unit_scale,
                                                  unit_scale,
                                                  unit_scale };
      std::array<std::size_t, 3> frond_counts {};
      std::array<scale_factor_t, 3> frond_width_boosts { unit_scale,
                                                         unit_scale,
                                                         unit_scale };
      std::array<scale_factor_t, 3> frond_thick_boosts { unit_scale,
                                                         unit_scale,
                                                         unit_scale };
    };

    // Deep fins join the bole, then spread half buried in the humus.
    // The instance shader fits this skirt to the local ground plane.
    void add_root_buttresses (TreeBlueprint& bp,
                              Rng& rng,
                              const position_t& root_origin,
                              meters_t r0,
                              int count,
                              scale_factor_t spread_scale) {
      const heading_t phase = rng.next_heading ();
      const meters_t spread = r0 * spread_scale.numerical_value_in (one);
      for (int i = 0; i < count; ++i) {
        const heading_t az =
          phase +
          quantity_cast<heading> (tau * (float (i) / float (count)) +
                                  rng.range (-0.24f * u::rad, 0.24f * u::rad));
        const direction_t dir = horizontal_direction (az);
        const direction_t side = safe_direction (
          Vec3 (-direction_value (dir)[2], 0.0f, direction_value (dir)[0]));
        const meters_t len =
          spread *
          rng.range (0.78f * scale_factor[one], 1.26f * scale_factor[one])
            .numerical_value_in (one);
        const meters_t start_y =
          r0 * rng.range (4.0f * scale_factor[one], 6.2f * scale_factor[one])
                 .numerical_value_in (one);
        const meters_t wiggle =
          len *
          rng.range (-0.22f * scale_factor[one], 0.22f * scale_factor[one])
            .numerical_value_in (one);

        const position_t p0 = offset_point (
          root_origin,
          along (dir, r0 * 0.16f) +
            make_displacement (0.0f * u::m, start_y, 0.0f * u::m));
        const position_t p1 = offset_point (
          root_origin,
          along (dir, r0 * 1.18f) +
            make_displacement (0.0f * u::m, start_y * 0.35f, 0.0f * u::m));
        const position_t p2 = offset_point (
          root_origin,
          along (dir, len * 0.36f) + along (side, wiggle * 0.35f) +
            make_displacement (0.0f * u::m, r0 * 0.39f, 0.0f * u::m));
        const position_t p3 = offset_point (
          root_origin,
          along (dir, len * 0.66f) + along (side, wiggle * 0.85f) +
            make_displacement (0.0f * u::m, r0 * 0.035f, 0.0f * u::m));
        const position_t p4 = offset_point (
          root_origin,
          along (dir, len * 0.89f) + along (side, wiggle * 0.55f) +
            make_displacement (0.0f * u::m, -r0 * 0.45f, 0.0f * u::m));
        const position_t p5 = offset_point (
          root_origin,
          along (dir, len * 1.08f) + along (side, wiggle * 0.25f) +
            make_displacement (0.0f * u::m, -r0 * 1.90f, 0.0f * u::m));

        StemSpec spur {};
        spur.part = TreePart::trunk;
        spur.radial = RadialFrame::trunk_radius;
        spur.min_tier = 2;
        spur.cap_top = true;
        spur.is_root = true;
        spur.has_collar = true;
        spur.parent_axis_pt = root_origin;
        spur.parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        spur.parent_radius = r0;
        spur.collar_flare = 0.52f * scale_factor[one];
        spur.ring_phase = rng.range (0.0f * u::rad, tau);
        spur.nodes = {
          { p0,
            r0 * 0.64f,
            zero_share,
            zero_share,
            0.0f * u::m,
            1.72f * scale_factor[one] },
          { p1,
            r0 * 0.54f,
            zero_share,
            zero_share,
            0.0f * u::m,
            1.56f * scale_factor[one] },
          { p2,
            r0 * 0.40f,
            zero_share,
            zero_share,
            0.0f * u::m,
            1.30f * scale_factor[one] },
          { p3,
            r0 * 0.27f,
            zero_share,
            zero_share,
            0.0f * u::m,
            0.98f * scale_factor[one] },
          { p4,
            r0 * 0.16f,
            zero_share,
            zero_share,
            0.0f * u::m,
            0.84f * scale_factor[one] },
          { p5,
            r0 * 0.08f,
            zero_share,
            zero_share,
            0.0f * u::m,
            0.80f * scale_factor[one] },
        };
        bp.stems.push_back (std::move (spur));

        // Forked secondary surface rootlet off the 3 stoutest buttress spurs.
        if (i < 3) {
          const scale_factor_t fork_sign =
            ((i & 1) == 0 ? 1.0f : -1.0f) * scale_factor[one];
          const heading_t sub_az =
            az +
            quantity_cast<heading> (fork_sign.numerical_value_in (one) *
                                    rng.range (0.48f * u::rad, 0.82f * u::rad));
          const direction_t sub_dir = horizontal_direction (sub_az);
          const meters_t sub_len = len * 0.48f;
          StemSpec rootlet {};
          rootlet.part = TreePart::trunk;
          rootlet.radial = RadialFrame::trunk_radius;
          rootlet.min_tier = 2;
          rootlet.cap_top = true;
          rootlet.is_root = true;
          rootlet.has_collar = true;
          rootlet.parent_axis_pt = p2;
          rootlet.parent_axis_dir = dir;
          rootlet.parent_radius = r0 * 0.38f;
          rootlet.collar_flare = 0.65f * scale_factor[one];
          rootlet.nodes = {
            { p2,
              r0 * 0.25f,
              zero_share,
              zero_share,
              0.0f * u::m,
              1.12f * scale_factor[one] },
            { offset_point (
                p2,
                along (sub_dir, sub_len * 0.55f) +
                  make_displacement (0.0f * u::m, -r0 * 0.25f, 0.0f * u::m)),
              r0 * 0.15f,
              zero_share,
              zero_share,
              0.0f * u::m,
              0.92f * scale_factor[one] },
            { offset_point (
                p2,
                along (sub_dir, sub_len) +
                  make_displacement (0.0f * u::m, -r0 * 1.55f, 0.0f * u::m)),
              r0 * 0.065f,
              zero_share,
              zero_share,
              0.0f * u::m,
              0.82f * scale_factor[one] },
          };
          bp.stems.push_back (std::move (rootlet));
        }
      }
    }

    void populate_occluders (TreeBlueprint& bp) {
      bp.occluders.clear ();
      bp.occluders.reserve (bp.puffs.size () + bp.fronds.size () * 2);
      for (std::size_t i = 0; i < bp.puffs.size (); ++i) {
        const FoliagePuffSpec& pf = bp.puffs[i];
        const meters_t mean_r = (pf.rx + pf.ry + pf.rz) * (1.0f / 3.0f);
        bp.occluders.push_back ({ pf.centre, mean_r, i });
      }
      const std::size_t frond_tag_base = bp.puffs.size ();
      for (std::size_t i = 0; i < bp.fronds.size (); ++i) {
        const SpruceFrondSpec& fr = bp.fronds[i];
        const direction_t dir = horizontal_direction (fr.azimuth);
        for (const float frac : { 0.38f, 0.72f }) {
          const meters_t dip =
            -fr.droop * sin (cr::pow (frac, 0.82f) * half_turn);
          const meters_t lift = fr.upturn * cr::pow (frac, 2.3f);
          const position_t p = offset_point (
            fr.attach,
            along (dir, fr.length * frac) +
              make_displacement (0.0f * u::m, dip + lift, 0.0f * u::m));
          // The two needle fans overlap and pass light between
          // shoots. Their opaque equivalent occupies less of the sky.
          const meters_t r = fr.width * 0.52f + fr.thickness * 0.41f;
          bp.occluders.push_back ({ p, r, frond_tag_base + i });
        }
      }
    }

    // Real 3-D volumetric canopy ambient occlusion from all neighbouring
    // foliage volumes in the blueprint: solid-angle hemisphere blockage
    // weighted toward overhead sky, converted via Beer-Lambert attenuation.
    proportion_t volumetric_ao (const position_t& sample,
                                const direction_t& outward,
                                const TreeBlueprint& bp,
                                std::size_t owner_tag,
                                bool is_foliage) {
      const Vec3 n = direction_value (outward);
      magnitude_t optical_depth = 0.0f * one;
      for (const OccluderSphere& occ : bp.occluders) {
        if (occ.owner_tag == owner_tag)
          continue;
        const displacement_t delta = displacement_between (sample, occ.centre);
        const meters_t dist = length_of (delta);
        if (dist < 0.01f * u::m)
          continue;
        const direction_t to_occ = direction_of (delta);
        const proportion_t hemi =
          clamp_share (dot (direction_value (to_occ), n) * proportion[one],
                       zero_share,
                       whole_share);
        const proportion_t sky_bias = clamp_share (
          (0.42f + 0.58f * direction_value (to_occ)[1]) * proportion[one],
          zero_share,
          whole_share);
        const auto r2 = occ.radius * occ.radius;
        const magnitude_t solid =
          std::min (r2 / (dist * dist + 0.35f * r2), 1.4f * one);
        optical_depth += solid *
                         (0.35f + 0.65f * hemi.numerical_value_in (one)) *
                         sky_bias.numerical_value_in (one);
      }

      const proportion_t crown_h =
        share_of (height_of (sample) - bp.crown_y0, bp.crown_y1 - bp.crown_y0);
      const proportion_t sky_exposure =
        interpolate (0.78f * proportion[one],
                     whole_share,
                     crown_h.numerical_value_in (one) * blend_weight[one]);
      const scale_factor_t upward_cue =
        (0.88f + 0.14f * std::max (n[1], -0.6f)) * scale_factor[one];
      const magnitude_t extinction = (is_foliage ? 0.21f : 0.14f) * one;
      const proportion_t transmitted =
        cr::exp (-scalar_value (extinction * optical_depth)) * proportion[one];
      const proportion_t raw_ao = (transmitted.numerical_value_in (one) *
                                   sky_exposure.numerical_value_in (one) *
                                   upward_cue.numerical_value_in (one)) *
                                  proportion[one];
      return clamp_share (raw_ao, 0.36f * proportion[one], whole_share);
    }

    // -- Species Blueprint Planners -----------------------------------------

    TreeBlueprint plan_birch (std::uint32_t variant) {
      Rng rng (0x1001u + variant * 7919u);
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::Broadleaf);
      const meters_t H = bp.profile.reference_height;
      const meters_t R = bp.profile.reference_crown_radius;
      const meters_t r0 =
        H * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      bp.trunk_radius = r0;
      bp.crown_y0 =
        H * rng.range (0.38f * proportion[one], 0.46f * proportion[one])
              .numerical_value_in (one);
      bp.crown_y1 = H;
      bp.crown_core = make_point (
        0.0f * u::m,
        interpolate (bp.crown_y0, bp.crown_y1, 0.48f * blend_weight[one]),
        0.0f * u::m);

      const heading_t curve_dir = rng.next_heading ();
      const direction_t curve_vec = horizontal_direction (curve_dir);
      const meters_t curve_amp =
        r0 * rng.range (0.45f * scale_factor[one], 1.15f * scale_factor[one])
               .numerical_value_in (one);
      auto trunk_at = [&] (proportion_t t) -> position_t {
        const float tf = t.numerical_value_in (one);
        const meters_t sway = curve_amp * (sin (tf * 1.15f * half_turn) * tf);
        const meters_t y =
          interpolate (-0.025f * H, 0.84f * H, tf * blend_weight[one]);
        return offset_point (make_point (0.0f * u::m, y, 0.0f * u::m),
                             along (curve_vec, sway));
      };

      StemSpec trunk {};
      trunk.part = TreePart::trunk;
      trunk.radial = RadialFrame::trunk_radius;
      trunk.min_tier = 0;
      trunk.cap_top = true;
      trunk.ring_phase = rng.range (0.0f * u::rad, tau);
      trunk.buttress_lobes =
        rng.range (4.0f * scale_factor[one], 6.0f * scale_factor[one]);
      trunk.jag_seed = 0x101u + variant;
      static constexpr std::array<proportion_t, 8> birch_trunk_ts {
        0.0f * proportion[one],  0.06f * proportion[one],
        0.16f * proportion[one], 0.30f * proportion[one],
        0.46f * proportion[one], 0.64f * proportion[one],
        0.82f * proportion[one], 1.0f * proportion[one]
      };
      for (int i = 0; i < 8; ++i) {
        const proportion_t t = birch_trunk_ts[i];
        const scale_factor_t taper =
          i == 0 ? 2.05f * scale_factor[one]
                 : (i == 1 ? 1.24f * scale_factor[one]
                           : interpolate (
                               1.04f * scale_factor[one],
                               0.14f * scale_factor[one],
                               share_power (t, 0.84f).numerical_value_in (one) *
                                 blend_weight[one]));
        const proportion_t flare =
          i == 0 ? 0.44f * proportion[one]
                 : (i == 1 ? 0.16f * proportion[one] : zero_share);
        trunk.nodes.push_back (
          { trunk_at (t),
            r0 * taper.numerical_value_in (one),
            (t.numerical_value_in (one) * t.numerical_value_in (one) * 0.25f) *
              proportion[one],
            flare,
            0.0f * u::m });
      }
      bp.stems.push_back (std::move (trunk));
      add_root_buttresses (bp,
                           rng,
                           make_point (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                           r0,
                           5,
                           7.4f * scale_factor[one]);

      // Upper Scots-pine crown fork: a strong ascending reddish-barked leader
      // forks organically out of the trunk around 64% H with a collar bulge.
      {
        const proportion_t fork_t = 0.64f * proportion[one];
        const position_t split = trunk_at (fork_t);
        const heading_t fork_az = rng.next_heading ();
        const direction_t fdir = horizontal_direction (fork_az);
        const meters_t spread = R * 0.44f;
        const position_t l1 = offset_point (
          split,
          along (fdir, spread * 0.42f) +
            make_displacement (0.0f * u::m, H * 0.14f, 0.0f * u::m));
        const position_t l2 = offset_point (
          split,
          along (fdir, spread * 0.85f) +
            make_displacement (0.0f * u::m, H * 0.25f, 0.0f * u::m));
        const position_t l3 = offset_point (
          split,
          along (fdir, spread * 1.05f) +
            make_displacement (0.0f * u::m, H * 0.34f, 0.0f * u::m));
        StemSpec leader {};
        leader.part = TreePart::trunk;
        leader.radial = RadialFrame::crown_radius;
        leader.min_tier = 2;
        leader.cap_top = true;
        leader.has_collar = true;
        leader.parent_axis_pt = split;
        leader.parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        leader.parent_radius = r0 * 0.44f;
        leader.collar_flare = 0.72f * scale_factor[one];
        leader.ring_phase = rng.range (0.0f * u::rad, tau);
        leader.nodes = {
          { split, r0 * 0.34f, 0.12f * proportion[one] },
          { l1, r0 * 0.23f, 0.18f * proportion[one] },
          { l2, r0 * 0.14f, 0.26f * proportion[one] },
          { l3, r0 * 0.06f, 0.34f * proportion[one] },
        };
        bp.stems[0].bulges.push_back ({ split, fdir, r0 * 0.34f });
        bp.stems.push_back (std::move (leader));
      }

      struct SubCrown {
        position_t tip;
        meters_t radius;
        heading_t azimuth;
        proportion_t seed;
      };
      constexpr int limb_count = 7;
      std::vector<SubCrown> limbs;
      const heading_t base_az = rng.next_heading ();

      // Apex tuft anchors the top of the crown in all LODs.
      bp.puffs.push_back ({ make_point (0.0f * u::m, H * 0.90f, 0.0f * u::m),
                            R * 0.34f,
                            H * 0.105f,
                            R * 0.32f,
                            0.38f * proportion[one],
                            rng.next_share (),
                            0.92f * proportion[one] });

      for (int i = 0; i < limb_count; ++i) {
        const proportion_t frac =
          (float (i) / float (limb_count - 1)) * proportion[one];
        const blend_weight_t w_frac =
          frac.numerical_value_in (one) * blend_weight[one];
        const heading_t az =
          base_az +
          quantity_cast<heading> (float (i) * golden_angle +
                                  rng.range (-0.28f * u::rad, 0.28f * u::rad));
        const direction_t dir = horizontal_direction (az);
        const proportion_t attach_t = interpolate (
          0.44f * proportion[one], 0.84f * proportion[one], w_frac);
        const position_t attach = trunk_at (attach_t);
        const float env = cr::pow (
          sin ((0.14f + 0.78f * frac.numerical_value_in (one)) * half_turn),
          0.7f);
        const meters_t reach =
          R * (env *
               rng.range (0.44f * scale_factor[one], 0.84f * scale_factor[one])
                 .numerical_value_in (one));
        const meters_t rise_m =
          H * interpolate (0.12f * proportion[one],
                           0.24f * proportion[one],
                           (1.0f - 0.4f * frac.numerical_value_in (one)) *
                             blend_weight[one])
                .numerical_value_in (one);
        const position_t tip = make_point (
          position_value (attach)[0] * u::m + direction_value (dir)[0] * reach,
          std::min (height_of (attach) + rise_m, H * 0.94f),
          position_value (attach)[2] * u::m + direction_value (dir)[2] * reach);
        const meters_t sub_r =
          R *
          interpolate (0.34f * proportion[one], 0.24f * proportion[one], w_frac)
            .numerical_value_in (one) *
          rng.range (0.88f * scale_factor[one], 1.16f * scale_factor[one])
            .numerical_value_in (one);
        const proportion_t seed = rng.next_share ();
        limbs.push_back ({ tip, sub_r, az, seed });

        StemSpec branch {};
        branch.part = TreePart::branch;
        branch.radial = RadialFrame::crown_radius;
        branch.min_tier = 1;
        branch.has_collar = true;
        branch.parent_axis_pt = attach;
        branch.parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const meters_t trunk_r_here =
          r0 *
          interpolate (1.04f * scale_factor[one],
                       0.14f * scale_factor[one],
                       share_power (attach_t, 0.84f).numerical_value_in (one) *
                         blend_weight[one])
            .numerical_value_in (one);
        branch.parent_radius = trunk_r_here;
        branch.collar_flare = 0.92f * scale_factor[one];
        branch.ring_phase = rng.range (0.0f * u::rad, tau);
        const position_t root_anchor =
          make_point (position_value (attach)[0] * 0.25f * u::m,
                      height_of (attach),
                      position_value (attach)[2] * 0.25f * u::m);
        const position_t mid1 = offset_point (
          interpolate_point (attach, tip, 0.36f * blend_weight[one]),
          along (dir, reach * 0.05f) +
            make_displacement (0.0f * u::m, rise_m * 0.14f, 0.0f * u::m));
        const position_t mid2 = offset_point (
          interpolate_point (attach, tip, 0.70f * blend_weight[one]),
          along (dir, reach * 0.08f) +
            make_displacement (0.0f * u::m, rise_m * 0.10f, 0.0f * u::m));
        const position_t end = offset_point (
          interpolate_point (attach, tip, 0.96f * blend_weight[one]),
          make_displacement (0.0f * u::m, -rise_m * 0.06f, 0.0f * u::m));
        const meters_t limb_r0 = r0 * interpolate (0.44f * scale_factor[one],
                                                   0.26f * scale_factor[one],
                                                   w_frac)
                                        .numerical_value_in (one);
        branch.nodes = {
          { root_anchor, limb_r0, 0.12f * proportion[one] },
          { mid1,
            r0 * interpolate (
                   0.30f * scale_factor[one], 0.18f * scale_factor[one], w_frac)
                   .numerical_value_in (one),
            0.20f * proportion[one] },
          { mid2,
            r0 * interpolate (
                   0.18f * scale_factor[one], 0.11f * scale_factor[one], w_frac)
                   .numerical_value_in (one),
            0.28f * proportion[one] },
          { end, r0 * 0.065f, 0.38f * proportion[one] },
        };
        bp.stems[0].bulges.push_back ({ attach, dir, limb_r0 });
        bp.stems.push_back (std::move (branch));

        // Secondary forked birch twig with smooth spliced collar.
        const heading_t fork_az =
          az +
          quantity_cast<heading> (((i & 1) == 0 ? 1.0f : -1.0f) *
                                  rng.range (0.48f * u::rad, 0.85f * u::rad));
        const direction_t fork_dir = horizontal_direction (fork_az);
        const meters_t fork_len =
          reach *
          rng.range (0.42f * scale_factor[one], 0.65f * scale_factor[one])
            .numerical_value_in (one);
        const position_t fork_mid = offset_point (
          mid1,
          along (fork_dir, fork_len * 0.55f) +
            make_displacement (0.0f * u::m, rise_m * 0.22f, 0.0f * u::m));
        const position_t fork_tip = offset_point (
          mid1,
          along (fork_dir, fork_len) +
            make_displacement (0.0f * u::m, rise_m * 0.06f, 0.0f * u::m));
        StemSpec twig {};
        twig.part = TreePart::branch;
        twig.radial = RadialFrame::crown_radius;
        twig.min_tier = 2;
        twig.has_collar = true;
        twig.parent_axis_pt = mid1;
        twig.parent_axis_dir =
          direction_of (displacement_between (root_anchor, mid2));
        twig.parent_radius = limb_r0 * 0.65f;
        twig.collar_flare = 0.72f * scale_factor[one];
        twig.ring_phase = rng.range (0.0f * u::rad, tau);
        twig.nodes = {
          { mid1, r0 * 0.17f, 0.22f * proportion[one] },
          { fork_mid, r0 * 0.10f, 0.32f * proportion[one] },
          { fork_tip, r0 * 0.045f, 0.44f * proportion[one] },
        };
        bp.stems.push_back (std::move (twig));

        bp.puffs.push_back (
          { tip,
            sub_r,
            sub_r *
              rng.range (0.98f * scale_factor[one], 1.30f * scale_factor[one])
                .numerical_value_in (one),
            sub_r *
              rng.range (0.84f * scale_factor[one], 1.12f * scale_factor[one])
                .numerical_value_in (one),
            0.40f * proportion[one],
            seed,
            interpolate (
              0.45f * proportion[one], 0.95f * proportion[one], w_frac) });
      }

      // Five layered weeping satellite rounds enrich mid and hero tiers.
      for (int round = 0; round < 5; ++round) {
        for (const SubCrown& sc : limbs) {
          const heading_t sub_az =
            sc.azimuth + quantity_cast<heading> (
                           float (round) * 1.32f * u::rad +
                           rng.range (-0.28f * u::rad, 0.28f * u::rad));
          const direction_t dir = horizontal_direction (sub_az);
          const meters_t out =
            sc.radius *
            rng.range (0.44f * scale_factor[one], 1.06f * scale_factor[one])
              .numerical_value_in (one);
          const meters_t dy =
            sc.radius * (round >= 3 ? rng.range (-0.86f * scale_factor[one],
                                                 -0.12f * scale_factor[one])
                                    : rng.range (-0.24f * scale_factor[one],
                                                 0.54f * scale_factor[one]))
                          .numerical_value_in (one);
          const position_t p =
            offset_point (make_point (position_value (sc.tip)[0] * u::m,
                                      std::clamp (height_of (sc.tip) + dy,
                                                  bp.crown_y0 * 0.90f,
                                                  H * 0.98f),
                                      position_value (sc.tip)[2] * u::m),
                          along (dir, out));
          const meters_t rad =
            sc.radius * (round >= 3 ? rng.range (0.36f * scale_factor[one],
                                                 0.56f * scale_factor[one])
                                    : rng.range (0.44f * scale_factor[one],
                                                 0.66f * scale_factor[one]))
                          .numerical_value_in (one);
          const proportion_t dist_share = share_of (
            length_of (displacement_between (bp.crown_core, p)), R * 1.15f);
          const proportion_t seed = clamp_share (
            (sc.seed.numerical_value_in (one) +
             rng.range (-0.18f * scale_factor[one], 0.18f * scale_factor[one])
               .numerical_value_in (one)) *
              proportion[one],
            zero_share,
            whole_share);
          bp.puffs.push_back (
            { p,
              rad,
              rad *
                rng.range (0.90f * scale_factor[one], 1.28f * scale_factor[one])
                  .numerical_value_in (one),
              rad *
                rng.range (0.80f * scale_factor[one], 1.14f * scale_factor[one])
                  .numerical_value_in (one),
              0.42f * proportion[one],
              seed,
              interpolate (0.55f * proportion[one],
                           whole_share,
                           dist_share.numerical_value_in (one) *
                             blend_weight[one]) });
        }
      }

      bp.puff_counts = { 6, 15, bp.puffs.size () };
      bp.puff_boosts = { 1.54f * scale_factor[one],
                         1.18f * scale_factor[one],
                         0.88f * scale_factor[one] };
      populate_occluders (bp);
      return bp;
    }

    TreeBlueprint plan_spruce (std::uint32_t variant) {
      Rng rng (0x2002u + variant * 6133u);
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::Conifer);
      const meters_t H = bp.profile.reference_height;
      const meters_t R = bp.profile.reference_crown_radius;
      const meters_t r0 =
        H * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      bp.trunk_radius = r0;
      bp.crown_y0 =
        H * rng.range (0.09f * proportion[one], 0.14f * proportion[one])
              .numerical_value_in (one);
      bp.crown_y1 = H;
      bp.crown_core = make_point (0.0f * u::m, H * 0.45f, 0.0f * u::m);

      StemSpec trunk {};
      trunk.part = TreePart::trunk;
      trunk.radial = RadialFrame::trunk_radius;
      trunk.min_tier = 0;
      trunk.cap_top = true;
      trunk.ring_phase = rng.range (0.0f * u::rad, tau);
      trunk.buttress_lobes =
        rng.range (4.0f * scale_factor[one], 6.0f * scale_factor[one]);
      trunk.jag_seed = 0x202u + variant;
      static constexpr std::array<proportion_t, 8> spruce_trunk_ts {
        0.0f * proportion[one],  0.06f * proportion[one],
        0.16f * proportion[one], 0.30f * proportion[one],
        0.48f * proportion[one], 0.66f * proportion[one],
        0.84f * proportion[one], 1.0f * proportion[one]
      };
      for (int i = 0; i < 8; ++i) {
        const proportion_t t = spruce_trunk_ts[i];
        const scale_factor_t taper =
          i == 0 ? 2.15f * scale_factor[one]
                 : (i == 1 ? 1.28f * scale_factor[one]
                           : interpolate (
                               1.04f * scale_factor[one],
                               0.08f * scale_factor[one],
                               share_power (t, 0.90f).numerical_value_in (one) *
                                 blend_weight[one]));
        const proportion_t flare =
          i == 0 ? 0.50f * proportion[one]
                 : (i == 1 ? 0.22f * proportion[one] : zero_share);
        trunk.nodes.push_back (
          { make_point (
              0.0f * u::m,
              interpolate (-0.025f * H,
                           0.95f * H,
                           t.numerical_value_in (one) * blend_weight[one]),
              0.0f * u::m),
            r0 * taper.numerical_value_in (one),
            (t.numerical_value_in (one) * t.numerical_value_in (one) * 0.18f) *
              proportion[one],
            flare,
            0.0f * u::m });
      }
      bp.stems.push_back (std::move (trunk));
      // Six wide shallow Nordic spruce root buttresses gripping the moss floor.
      add_root_buttresses (bp,
                           rng,
                           make_point (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                           r0,
                           6,
                           8.6f * scale_factor[one]);

      // Spiral whorls ordered by spoke round so coarsest LODs sketch
      // the full spruce spire symmetrically before filling interior spokes.
      // Distribute 67 primary boughs along the full length of the
      // stem. Old whorls hold five survivors. New growth carries three.
      constexpr int whorls = 17;
      const heading_t base_az = rng.next_heading ();
      std::vector<SpruceFrondSpec> sub_fronds;
      sub_fronds.reserve (16);
      int woody_branches = 0;
      for (int round = 0; round < 5; ++round) {
        for (int wh = 0; wh < whorls; ++wh) {
          const int max_spokes = wh >= 11 ? 3 : (wh >= 5 ? 4 : 5);
          if (round >= max_spokes)
            continue;
          const proportion_t wf =
            (float (wh) / float (whorls - 1)) * proportion[one];
          const blend_weight_t w_wf =
            wf.numerical_value_in (one) * blend_weight[one];
          const meters_t y = interpolate (bp.crown_y0, H * 0.932f, w_wf) +
                             rng.range (-0.017f * H, 0.017f * H);
          // Offset successive rings by a fraction of a spoke so the
          // shoots grow into the light between older branches.
          const radians_t step = tau / float (max_spokes);
          const heading_t az =
            base_az + quantity_cast<heading> (
                        step * (float (wh) * 1.43f + float (round)) +
                        rng.range (-0.28f * u::rad, 0.28f * u::rad));
          const float spire =
            (1.16f - 0.95f * cr::pow (wf.numerical_value_in (one), 1.24f)) *
            (wh == 0 ? 0.88f : (wh == 1 ? 1.05f : 1.0f));
          const meters_t len =
            R * spire *
            rng.range (0.74f * scale_factor[one], 1.22f * scale_factor[one])
              .numerical_value_in (one);
          const meters_t width =
            len *
            interpolate (
              0.32f * scale_factor[one], 0.49f * scale_factor[one], w_wf)
              .numerical_value_in (one) *
            rng.range (0.86f * scale_factor[one], 1.15f * scale_factor[one])
              .numerical_value_in (one);
          const meters_t thickness =
            interpolate (0.68f * u::m, 0.38f * u::m, w_wf) *
            (meters_value (H) / 24.0f) *
            rng.range (0.85f * scale_factor[one], 1.15f * scale_factor[one])
              .numerical_value_in (one);
          // Heavy old boughs can finish below their collars. New shoots
          // reach up through the light, with less sag at each whorl.
          const proportion_t seed = rng.next_share ();
          const meters_t growth = len * seed.numerical_value_in (one);
          const meters_t rise = len * wf.numerical_value_in (one);
          const meters_t droop = 0.36f * len - 0.16f * growth - 0.13f * rise;
          const meters_t upturn = 0.34f * rise + 0.31f * growth - 0.35f * len;
          const proportion_t flut = interpolate (
            0.30f * proportion[one], 0.85f * proportion[one], w_wf);
          const position_t attach = make_point (0.0f * u::m, y, 0.0f * u::m);
          bp.fronds.push_back (
            { attach, az, len, width, thickness, droop, upturn, seed, flut });

          // Woody lower bough stems with smooth trunk-collar splicing peek
          // beneath the lowest drooping whorls.
          if (wh < 4 && round < 4 && woody_branches < 14) {
            ++woody_branches;
            const direction_t dir = horizontal_direction (az);
            const position_t mid = offset_point (
              attach,
              along (dir, len * 0.42f) +
                make_displacement (0.0f * u::m, -droop * 0.56f, 0.0f * u::m));
            const position_t tip = offset_point (
              attach,
              along (dir, len * 0.72f) +
                make_displacement (0.0f * u::m, -droop * 0.68f, 0.0f * u::m));
            StemSpec limb {};
            limb.part = TreePart::branch;
            limb.radial = RadialFrame::crown_radius;
            limb.min_tier = 2;
            limb.has_collar = true;
            limb.parent_axis_pt = attach;
            limb.parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
            limb.parent_radius = r0 * 0.78f;
            limb.collar_flare = 0.84f * scale_factor[one];
            limb.ring_phase = rng.range (0.0f * u::rad, tau);
            limb.nodes = {
              { attach, r0 * 0.26f, 0.08f * proportion[one] },
              { mid, r0 * 0.15f, 0.18f * proportion[one] },
              { tip, r0 * 0.06f, 0.28f * proportion[one] },
            };
            bp.stems[0].bulges.push_back ({ attach, dir, r0 * 0.26f });
            bp.stems.push_back (std::move (limb));
          }

          // Lateral weeping sub-shoots branch off lower and mid hero boughs.
          if (wh < 8 && round < 2) {
            const bool right_side = ((wh + round) & 1) == 0;
            const direction_t dir = horizontal_direction (az);
            const position_t sub_attach = offset_point (
              attach,
              along (dir, len * 0.44f) +
                make_displacement (0.0f * u::m, -droop * 0.42f, 0.0f * u::m));
            const radians_t side_turn =
              (right_side ? 1.0f : -1.0f) *
              rng.range (0.48f * u::rad, 0.72f * u::rad);
            const heading_t sub_az = az + quantity_cast<heading> (side_turn);
            const proportion_t sub_seed = clamp_share (
              (seed.numerical_value_in (one) + (right_side ? 0.08f : -0.08f)) *
                proportion[one],
              zero_share,
              whole_share);
            sub_fronds.push_back ({ sub_attach,
                                    sub_az,
                                    len * 0.52f,
                                    width * 0.72f,
                                    thickness * 0.76f,
                                    droop * 0.58f,
                                    upturn * 0.52f,
                                    sub_seed,
                                    flut });
          }
        }
      }

      const std::size_t main_frond_count = bp.fronds.size ();
      for (const SpruceFrondSpec& sf : sub_fronds)
        bp.fronds.push_back (sf);

      // Three stacked narrow feathery leader tufts form a crisp spruce spire.
      bp.puffs.push_back ({ make_point (0.0f * u::m, H * 0.865f, 0.0f * u::m),
                            R * 0.30f,
                            H * 0.080f,
                            R * 0.30f,
                            0.20f * proportion[one],
                            rng.next_share (),
                            0.84f * proportion[one] });
      bp.puffs.push_back ({ make_point (0.0f * u::m, H * 0.928f, 0.0f * u::m),
                            R * 0.172f,
                            H * 0.064f,
                            R * 0.172f,
                            0.14f * proportion[one],
                            rng.next_share (),
                            0.90f * proportion[one] });
      bp.puffs.push_back ({ make_point (0.0f * u::m, H * 0.970f, 0.0f * u::m),
                            R * 0.081f,
                            H * 0.037f,
                            R * 0.081f,
                            0.08f * proportion[one],
                            rng.next_share (),
                            0.96f * proportion[one] });

      bp.puff_counts = { 1, 2, bp.puffs.size () };
      bp.puff_boosts = { 1.28f * scale_factor[one],
                         1.06f * scale_factor[one],
                         unit_scale };
      bp.frond_counts = { whorls,
                          std::min (std::size_t (2 * whorls), main_frond_count),
                          bp.fronds.size () };
      bp.frond_width_boosts = { 1.72f * scale_factor[one],
                                1.24f * scale_factor[one],
                                unit_scale };
      bp.frond_thick_boosts = { 1.48f * scale_factor[one],
                                1.18f * scale_factor[one],
                                unit_scale };
      populate_occluders (bp);
      return bp;
    }

    TreeBlueprint plan_pine (std::uint32_t variant) {
      Rng rng (0x3003u + variant * 8291u);
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::Pine);
      const meters_t H = bp.profile.reference_height;
      const meters_t R = bp.profile.reference_crown_radius;
      const meters_t r0 =
        H * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      bp.trunk_radius = r0;
      bp.crown_y0 =
        H * rng.range (0.54f * proportion[one], 0.62f * proportion[one])
              .numerical_value_in (one);
      bp.crown_y1 = H;
      bp.crown_core = make_point (
        0.0f * u::m,
        interpolate (bp.crown_y0, bp.crown_y1, 0.42f * blend_weight[one]),
        0.0f * u::m);

      const heading_t curve_dir = rng.next_heading ();
      const direction_t curve_vec = horizontal_direction (curve_dir);
      const meters_t curve_amp =
        r0 * rng.range (0.65f * scale_factor[one], 1.50f * scale_factor[one])
               .numerical_value_in (one);
      auto trunk_at = [&] (proportion_t t) -> position_t {
        const float tf = t.numerical_value_in (one);
        const meters_t sway = curve_amp * (sin (tf * 0.95f * half_turn) * tf);
        const meters_t y =
          interpolate (-0.025f * H, 0.82f * H, tf * blend_weight[one]);
        return offset_point (make_point (0.0f * u::m, y, 0.0f * u::m),
                             along (curve_vec, sway));
      };

      StemSpec trunk {};
      trunk.part = TreePart::trunk;
      trunk.radial = RadialFrame::trunk_radius;
      trunk.min_tier = 0;
      trunk.cap_top = true;
      trunk.ring_phase = rng.range (0.0f * u::rad, tau);
      trunk.buttress_lobes =
        rng.range (4.0f * scale_factor[one], 6.0f * scale_factor[one]);
      trunk.jag_seed = 0x303u + variant;
      static constexpr std::array<proportion_t, 8> pine_trunk_ts {
        0.0f * proportion[one],  0.06f * proportion[one],
        0.16f * proportion[one], 0.30f * proportion[one],
        0.46f * proportion[one], 0.64f * proportion[one],
        0.82f * proportion[one], 1.0f * proportion[one]
      };
      for (int i = 0; i < 8; ++i) {
        const proportion_t t = pine_trunk_ts[i];
        const scale_factor_t taper =
          i == 0 ? 1.98f * scale_factor[one]
                 : (i == 1 ? 1.24f * scale_factor[one]
                           : interpolate (
                               1.05f * scale_factor[one],
                               0.28f * scale_factor[one],
                               share_power (t, 0.82f).numerical_value_in (one) *
                                 blend_weight[one]));
        const proportion_t flare =
          i == 0 ? 0.40f * proportion[one]
                 : (i == 1 ? 0.16f * proportion[one] : zero_share);
        trunk.nodes.push_back (
          { trunk_at (t),
            r0 * taper.numerical_value_in (one),
            (t.numerical_value_in (one) * t.numerical_value_in (one) * 0.24f) *
              proportion[one],
            flare,
            0.0f * u::m });
      }
      bp.stems.push_back (std::move (trunk));
      add_root_buttresses (bp,
                           rng,
                           make_point (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                           r0,
                           5,
                           7.4f * scale_factor[one]);

      // Upper Scots-pine crown fork: a strong ascending reddish-barked leader
      // forks organically out of the trunk around 64% H with a collar bulge.
      {
        const proportion_t fork_t = 0.64f * proportion[one];
        const position_t split = trunk_at (fork_t);
        const heading_t fork_az = rng.next_heading ();
        const direction_t fdir = horizontal_direction (fork_az);
        const meters_t spread = R * 0.44f;
        const position_t l1 = offset_point (
          split,
          along (fdir, spread * 0.42f) +
            make_displacement (0.0f * u::m, H * 0.14f, 0.0f * u::m));
        const position_t l2 = offset_point (
          split,
          along (fdir, spread * 0.85f) +
            make_displacement (0.0f * u::m, H * 0.25f, 0.0f * u::m));
        const position_t l3 = offset_point (
          split,
          along (fdir, spread * 1.05f) +
            make_displacement (0.0f * u::m, H * 0.34f, 0.0f * u::m));
        StemSpec leader {};
        leader.part = TreePart::trunk;
        leader.radial = RadialFrame::crown_radius;
        leader.min_tier = 2;
        leader.cap_top = true;
        leader.has_collar = true;
        leader.parent_axis_pt = split;
        leader.parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        leader.parent_radius = r0 * 0.44f;
        leader.collar_flare = 0.72f * scale_factor[one];
        leader.ring_phase = rng.range (0.0f * u::rad, tau);
        leader.nodes = {
          { split, r0 * 0.34f, 0.12f * proportion[one] },
          { l1, r0 * 0.23f, 0.18f * proportion[one] },
          { l2, r0 * 0.14f, 0.26f * proportion[one] },
          { l3, r0 * 0.06f, 0.34f * proportion[one] },
        };
        bp.stems[0].bulges.push_back ({ split, fdir, r0 * 0.34f });
        bp.stems.push_back (std::move (leader));
      }

      // Broad billowing crown-top cloud cushion.
      bp.puffs.push_back ({ make_point (rng.range (-0.12f * R, 0.12f * R),
                                        H * 0.91f,
                                        rng.range (-0.12f * R, 0.12f * R)),
                            R * 0.48f,
                            R * 0.25f,
                            R * 0.44f,
                            0.06f * proportion[one],
                            rng.next_share (),
                            0.82f * proportion[one] });

      struct LimbInfo {
        position_t tip;
        heading_t azimuth;
        meters_t pad_radius;
        proportion_t seed;
      };
      constexpr int limb_count = 6;
      std::vector<LimbInfo> limbs;
      const heading_t base_az = rng.next_heading ();
      for (int i = 0; i < limb_count; ++i) {
        const proportion_t frac =
          (float (i) / float (limb_count - 1)) * proportion[one];
        const blend_weight_t w_frac =
          frac.numerical_value_in (one) * blend_weight[one];
        const heading_t az =
          base_az +
          quantity_cast<heading> (float (i) * golden_angle +
                                  rng.range (-0.30f * u::rad, 0.30f * u::rad));
        const direction_t dir = horizontal_direction (az);
        const proportion_t attach_t = interpolate (
          0.66f * proportion[one], 0.96f * proportion[one], w_frac);
        const position_t attach = trunk_at (attach_t);
        const meters_t reach =
          R * rng.range (0.58f * scale_factor[one], 0.94f * scale_factor[one])
                .numerical_value_in (one);
        const meters_t lift =
          H * rng.range (0.06f * proportion[one], 0.16f * proportion[one])
                .numerical_value_in (one);
        const position_t elbow =
          offset_point (attach,
                        along (dir, reach * 0.48f) +
                          make_displacement (
                            0.0f * u::m,
                            lift * 0.30f - rng.range (0.0f * u::m, 0.025f * H),
                            0.0f * u::m));
        const position_t tip = offset_point (
          make_point (position_value (attach)[0] * u::m,
                      std::min (height_of (attach) + lift, H * 0.93f),
                      position_value (attach)[2] * u::m),
          along (dir, reach));
        const meters_t pad_r =
          R * rng.range (0.34f * scale_factor[one], 0.46f * scale_factor[one])
                .numerical_value_in (one);
        const proportion_t seed = rng.next_share ();
        limbs.push_back ({ tip, az, pad_r, seed });

        StemSpec branch {};
        branch.part = TreePart::branch;
        branch.radial = RadialFrame::crown_radius;
        branch.min_tier = 1;
        branch.has_collar = true;
        branch.parent_axis_pt = attach;
        branch.parent_axis_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const meters_t trunk_r_here =
          r0 *
          interpolate (1.05f * scale_factor[one],
                       0.28f * scale_factor[one],
                       share_power (attach_t, 0.82f).numerical_value_in (one) *
                         blend_weight[one])
            .numerical_value_in (one);
        branch.parent_radius = trunk_r_here;
        branch.collar_flare = 0.98f * scale_factor[one];
        branch.ring_phase = rng.range (0.0f * u::rad, tau);
        const position_t root_anchor =
          make_point (position_value (attach)[0] * 0.20f * u::m,
                      height_of (attach),
                      position_value (attach)[2] * 0.20f * u::m);
        const position_t knee2 = offset_point (
          interpolate_point (elbow, tip, 0.55f * blend_weight[one]),
          make_displacement (0.0f * u::m, lift * 0.14f, 0.0f * u::m));
        const meters_t limb_r0 = r0 * interpolate (0.52f * scale_factor[one],
                                                   0.34f * scale_factor[one],
                                                   w_frac)
                                        .numerical_value_in (one);
        branch.nodes = {
          { root_anchor, limb_r0, 0.16f * proportion[one] },
          { elbow,
            r0 * interpolate (
                   0.34f * scale_factor[one], 0.21f * scale_factor[one], w_frac)
                   .numerical_value_in (one),
            0.24f * proportion[one] },
          { knee2,
            r0 * interpolate (
                   0.22f * scale_factor[one], 0.14f * scale_factor[one], w_frac)
                   .numerical_value_in (one),
            0.30f * proportion[one] },
          { interpolate_point (elbow, tip, 0.90f * blend_weight[one]),
            r0 * 0.10f,
            0.36f * proportion[one] },
        };
        bp.stems[0].bulges.push_back ({ attach, dir, limb_r0 });
        bp.stems.push_back (std::move (branch));

        // Forked Scots pine sub-bough with smooth collared splice.
        const heading_t fork_az =
          az +
          quantity_cast<heading> (((i & 1) == 0 ? 1.0f : -1.0f) *
                                  rng.range (0.45f * u::rad, 0.80f * u::rad));
        const direction_t fork_dir = horizontal_direction (fork_az);
        const meters_t fork_len =
          reach *
          rng.range (0.38f * scale_factor[one], 0.58f * scale_factor[one])
            .numerical_value_in (one);
        const position_t fork_mid = offset_point (
          elbow,
          along (fork_dir, fork_len * 0.52f) +
            make_displacement (0.0f * u::m, lift * 0.18f, 0.0f * u::m));
        const position_t fork_tip = offset_point (
          elbow,
          along (fork_dir, fork_len) +
            make_displacement (0.0f * u::m, lift * 0.34f, 0.0f * u::m));
        StemSpec sub_bough {};
        sub_bough.part = TreePart::branch;
        sub_bough.radial = RadialFrame::crown_radius;
        sub_bough.min_tier = 2;
        sub_bough.has_collar = true;
        sub_bough.parent_axis_pt = elbow;
        sub_bough.parent_axis_dir =
          direction_of (displacement_between (root_anchor, knee2));
        sub_bough.parent_radius = limb_r0 * 0.64f;
        sub_bough.collar_flare = 0.78f * scale_factor[one];
        sub_bough.ring_phase = rng.range (0.0f * u::rad, tau);
        sub_bough.nodes = {
          { elbow, r0 * 0.22f, 0.24f * proportion[one] },
          { fork_mid, r0 * 0.14f, 0.30f * proportion[one] },
          { fork_tip, r0 * 0.075f, 0.38f * proportion[one] },
        };
        bp.stems.push_back (std::move (sub_bough));

        bp.puffs.push_back (
          { offset_point (
              tip, make_displacement (0.0f * u::m, pad_r * 0.22f, 0.0f * u::m)),
            pad_r,
            pad_r *
              rng.range (0.48f * scale_factor[one], 0.62f * scale_factor[one])
                .numerical_value_in (one),
            pad_r *
              rng.range (0.86f * scale_factor[one], 1.12f * scale_factor[one])
                .numerical_value_in (one),
            0.06f * proportion[one],
            seed,
            interpolate (
              0.55f * proportion[one], 0.90f * proportion[one], w_frac) });
      }

      // Five billowing cloud rounds perched around and atop each bough.
      for (int round = 0; round < 5; ++round) {
        for (const LimbInfo& li : limbs) {
          const heading_t sub_az =
            li.azimuth + quantity_cast<heading> (
                           float (round) * 1.28f * u::rad +
                           rng.range (-0.28f * u::rad, 0.28f * u::rad));
          const direction_t dir = horizontal_direction (sub_az);
          const meters_t out =
            li.pad_radius * (round >= 3 ? rng.range (0.15f * scale_factor[one],
                                                     0.55f * scale_factor[one])
                                        : rng.range (0.36f * scale_factor[one],
                                                     0.84f * scale_factor[one]))
                              .numerical_value_in (one);
          const meters_t dy =
            li.pad_radius * (round >= 3 ? rng.range (0.16f * scale_factor[one],
                                                     0.44f * scale_factor[one])
                                        : rng.range (-0.10f * scale_factor[one],
                                                     0.32f * scale_factor[one]))
                              .numerical_value_in (one);
          const position_t p = offset_point (
            make_point (
              position_value (li.tip)[0] * u::m,
              std::clamp (height_of (li.tip) + dy, bp.crown_y0, H * 0.99f),
              position_value (li.tip)[2] * u::m),
            along (dir, out));
          const meters_t rad =
            li.pad_radius * (round >= 3 ? rng.range (0.38f * scale_factor[one],
                                                     0.58f * scale_factor[one])
                                        : rng.range (0.46f * scale_factor[one],
                                                     0.70f * scale_factor[one]))
                              .numerical_value_in (one);
          const proportion_t h_share =
            share_of (height_of (p) - bp.crown_y0, bp.crown_y1 - bp.crown_y0);
          const proportion_t seed = clamp_share (
            (li.seed.numerical_value_in (one) +
             rng.range (-0.15f * scale_factor[one], 0.15f * scale_factor[one])
               .numerical_value_in (one)) *
              proportion[one],
            zero_share,
            whole_share);
          bp.puffs.push_back (
            { p,
              rad,
              rad *
                rng.range (0.46f * scale_factor[one], 0.62f * scale_factor[one])
                  .numerical_value_in (one),
              rad *
                rng.range (0.84f * scale_factor[one], 1.12f * scale_factor[one])
                  .numerical_value_in (one),
              0.06f * proportion[one],
              seed,
              interpolate (0.50f * proportion[one],
                           0.92f * proportion[one],
                           h_share.numerical_value_in (one) *
                             blend_weight[one]) });
        }
      }

      bp.puff_counts = { 6, 14, bp.puffs.size () };
      bp.puff_boosts = { 1.54f * scale_factor[one],
                         1.18f * scale_factor[one],
                         0.88f * scale_factor[one] };
      populate_occluders (bp);
      return bp;
    }

    TreeBlueprint plan_fell_birch (std::uint32_t variant) {
      Rng rng (0x4004u + variant * 5381u);
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::FellBirch);
      const meters_t H = bp.profile.reference_height;
      const meters_t R = bp.profile.reference_crown_radius;
      const meters_t r0 =
        H * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      bp.trunk_radius = r0;
      bp.crown_y0 = H * 0.24f;
      bp.crown_y1 = H;
      bp.crown_core = make_point (0.0f * u::m, H * 0.52f, 0.0f * u::m);

      constexpr int stem_count = 5;
      const heading_t base_az = rng.next_heading ();
      struct StemInfo {
        position_t top, twig_tip;
        heading_t kink_az;
        proportion_t seed;
      };
      std::vector<StemInfo> stems;

      for (int i = 0; i < stem_count; ++i) {
        const heading_t az =
          base_az +
          quantity_cast<heading> (float (i) * golden_angle +
                                  rng.range (-0.30f * u::rad, 0.30f * u::rad));
        const direction_t dir = horizontal_direction (az);
        const meters_t reach =
          R * rng.range (0.56f * scale_factor[one], 0.96f * scale_factor[one])
                .numerical_value_in (one);
        const meters_t top_y =
          H * rng.range (0.64f * proportion[one], 0.96f * proportion[one])
                .numerical_value_in (one);
        const position_t p0 =
          offset_point (make_point (0.0f * u::m, -0.03f * H, 0.0f * u::m),
                        along (dir, r0 * 0.8f));
        const position_t p1 = offset_point (
          make_point (
            0.0f * u::m,
            H * rng.range (0.08f * proportion[one], 0.16f * proportion[one])
                  .numerical_value_in (one),
            0.0f * u::m),
          along (dir, reach * 0.34f));
        const heading_t kink_az =
          az +
          quantity_cast<heading> (rng.range (-0.42f * u::rad, 0.42f * u::rad));
        const direction_t kink_dir = horizontal_direction (kink_az);
        const position_t knee = offset_point (
          make_point (
            0.0f * u::m,
            H * rng.range (0.20f * proportion[one], 0.34f * proportion[one])
                  .numerical_value_in (one),
            0.0f * u::m),
          along (dir, reach * 0.62f));
        const position_t p3 = offset_point (
          make_point (
            position_value (knee)[0] * u::m,
            interpolate (height_of (knee), top_y, 0.56f * blend_weight[one]),
            position_value (knee)[2] * u::m),
          along (kink_dir, reach * 0.26f));
        const position_t top =
          offset_point (make_point (position_value (knee)[0] * u::m,
                                    top_y,
                                    position_value (knee)[2] * u::m),
                        along (kink_dir, reach * 0.42f));

        const float side_sign =
          rng.next_share () > 0.5f * proportion[one] ? 1.0f : -1.0f;
        const heading_t tw_az =
          kink_az + quantity_cast<heading> (
                      side_sign * rng.range (0.50f * u::rad, 0.90f * u::rad));
        const direction_t tw_dir = horizontal_direction (tw_az);
        const position_t tw_start =
          interpolate_point (knee, p3, 0.55f * blend_weight[one]);
        const position_t tw_tip = offset_point (
          make_point (
            position_value (tw_start)[0] * u::m,
            std::clamp (
              height_of (tw_start) +
                H * rng.range (0.18f * proportion[one], 0.34f * proportion[one])
                      .numerical_value_in (one),
              H * 0.38f,
              H * 0.92f),
            position_value (tw_start)[2] * u::m),
          along (
            tw_dir,
            R * rng.range (0.28f * scale_factor[one], 0.46f * scale_factor[one])
                  .numerical_value_in (one)));

        const proportion_t seed = rng.next_share ();
        stems.push_back ({ top, tw_tip, kink_az, seed });

        const meters_t girth =
          r0 * rng.range (0.85f * scale_factor[one], 1.18f * scale_factor[one])
                 .numerical_value_in (one);
        StemSpec main_stem {};
        main_stem.part = TreePart::trunk;
        main_stem.radial = RadialFrame::crown_radius;
        main_stem.min_tier = i < 3 ? 0 : (i < 4 ? 1 : 2);
        main_stem.ring_phase = rng.range (0.0f * u::rad, tau);
        main_stem.buttress_lobes = 3.5f * scale_factor[one];
        main_stem.nodes = {
          { p0, girth * 1.45f, zero_share, 0.25f * proportion[one] },
          { p1, girth * 0.96f, 0.05f * proportion[one] },
          { knee, girth * 0.78f, 0.14f * proportion[one] },
          { p3, girth * 0.46f, 0.28f * proportion[one] },
          { top, girth * 0.20f, 0.42f * proportion[one] },
        };
        bp.stems.push_back (std::move (main_stem));

        StemSpec twig {};
        twig.part = TreePart::branch;
        twig.radial = RadialFrame::crown_radius;
        twig.min_tier = 2;
        twig.ring_phase = rng.range (0.0f * u::rad, tau);
        twig.nodes = {
          { tw_start, girth * 0.38f, 0.20f * proportion[one] },
          { offset_point (
              interpolate_point (tw_start, tw_tip, 0.55f * blend_weight[one]),
              make_displacement (0.0f * u::m, H * 0.04f, 0.0f * u::m)),
            girth * 0.22f,
            0.34f * proportion[one] },
          { tw_tip, girth * 0.10f, 0.46f * proportion[one] },
        };
        bp.stems.push_back (std::move (twig));

        const meters_t tr =
          R * rng.range (0.26f * scale_factor[one], 0.35f * scale_factor[one])
                .numerical_value_in (one);
        bp.puffs.push_back (
          { top,
            tr,
            tr *
              rng.range (0.72f * scale_factor[one], 0.95f * scale_factor[one])
                .numerical_value_in (one),
            tr *
              rng.range (0.85f * scale_factor[one], 1.12f * scale_factor[one])
                .numerical_value_in (one),
            0.22f * proportion[one],
            seed,
            0.80f * proportion[one] });
      }

      for (const StemInfo& st : stems) {
        const meters_t tr =
          R * rng.range (0.22f * scale_factor[one], 0.30f * scale_factor[one])
                .numerical_value_in (one);
        const proportion_t seed = clamp_share (
          (st.seed.numerical_value_in (one) +
           rng.range (-0.15f * scale_factor[one], 0.15f * scale_factor[one])
             .numerical_value_in (one)) *
            proportion[one],
          zero_share,
          whole_share);
        bp.puffs.push_back (
          { st.twig_tip,
            tr,
            tr *
              rng.range (0.72f * scale_factor[one], 0.95f * scale_factor[one])
                .numerical_value_in (one),
            tr *
              rng.range (0.85f * scale_factor[one], 1.12f * scale_factor[one])
                .numerical_value_in (one),
            0.22f * proportion[one],
            seed,
            0.85f * proportion[one] });
      }

      for (int round = 0; round < 2; ++round) {
        for (const StemInfo& st : stems) {
          const heading_t sub_az =
            st.kink_az + quantity_cast<heading> (
                           (round == 0 ? 0.70f : -0.70f) * u::rad +
                           rng.range (-0.30f * u::rad, 0.30f * u::rad));
          const direction_t dir = horizontal_direction (sub_az);
          const position_t base_p = round == 0 ? st.top : st.twig_tip;
          const position_t p = offset_point (
            make_point (position_value (base_p)[0] * u::m,
                        std::clamp (height_of (base_p) +
                                      rng.range (-0.10f * H, 0.12f * H),
                                    bp.crown_y0,
                                    H * 0.98f),
                        position_value (base_p)[2] * u::m),
            along (
              dir,
              R *
                rng.range (0.14f * scale_factor[one], 0.28f * scale_factor[one])
                  .numerical_value_in (one)));
          const meters_t tr =
            R * rng.range (0.18f * scale_factor[one], 0.25f * scale_factor[one])
                  .numerical_value_in (one);
          const proportion_t seed = clamp_share (
            (st.seed.numerical_value_in (one) +
             rng.range (-0.20f * scale_factor[one], 0.20f * scale_factor[one])
               .numerical_value_in (one)) *
              proportion[one],
            zero_share,
            whole_share);
          bp.puffs.push_back (
            { p,
              tr,
              tr *
                rng.range (0.70f * scale_factor[one], 0.92f * scale_factor[one])
                  .numerical_value_in (one),
              tr *
                rng.range (0.84f * scale_factor[one], 1.12f * scale_factor[one])
                  .numerical_value_in (one),
              0.22f * proportion[one],
              seed,
              0.92f * proportion[one] });
        }
      }

      bp.puff_counts = { 5, 11, bp.puffs.size () };
      bp.puff_boosts = { 1.50f * scale_factor[one],
                         1.24f * scale_factor[one],
                         unit_scale };
      populate_occluders (bp);
      return bp;
    }

    TreeBlueprint plan_oak (std::uint32_t variant) {
      Rng rng (0x6b21u + variant * 6221u);
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::Oak);
      const auto h = bp.profile.reference_height;
      const auto spread = bp.profile.reference_crown_radius;
      const auto r = h * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      const auto up = unit_direction (Vec3 (0, 1, 0));
      const auto lean = horizontal_direction (rng.next_heading ());
      const auto at = [&] (meters_t rise, meters_t drift) {
        return offset_point (origin_point (),
                             along (up, rise) + along (lean, drift));
      };
      bp.trunk_radius = r;
      bp.crown_y0 = h * bp.profile.crown_base_ratio.numerical_value_in (one);
      bp.crown_y1 = h;
      bp.crown_core = at (0.63f * h, r);

      // The bole loses its leader early. Heavy scaffold limbs take over
      // in successive forks above a short, deeply fluted root flare.
      StemSpec bole {};
      bole.buttress_lobes = 6.0f * scale_factor[one];
      bole.ring_phase = rng.range (0.0f * u::rad, tau);
      bole.nodes = {
        { at (-0.05f * h, 0 * r),
          1.42f * r,
          zero_share,
          0.39f * proportion[one] },
        { at (0.01f * h, 0 * r),
          1.24f * r,
          zero_share,
          0.43f * proportion[one] },
        { at (0.07f * h, 0.08f * r), r, zero_share, 0.13f * proportion[one] },
        { at (0.17f * h, 0.39f * r), 0.92f * r },
        { at (0.24f * h, 0.18f * r), 0.94f * r },
        { at (0.33f * h, -0.35f * r), 0.72f * r },
        { at (0.43f * h, 0.28f * r), 0.57f * r },
        { at (0.54f * h, 0.69f * r), 0.37f * r },
        { at (0.65f * h, 0.30f * r), 0.21f * r },
      };
      bp.stems.push_back (std::move (bole));
      add_root_buttresses (bp, rng, origin_point (), r, 7, 4.6f * unit_scale);

      const auto phase = rng.next_heading ();
      std::vector<FoliagePuffSpec> inner, outer;
      constexpr int limbs = 13;
      for (int i = 0; i < limbs; ++i) {
        const auto az = phase + quantity_cast<heading> (
                                  golden_angle * float (i) +
                                  rng.range (-0.19f * u::rad, 0.19f * u::rad));
        const auto out = horizontal_direction (az);
        const auto side =
          horizontal_direction (az + quantity_cast<heading> (half_turn * 0.5f));
        const auto& joint = bp.stems.front ().nodes[4 + i / 3];
        const auto base = joint.pos;
        const auto size =
          joint.radius * rng.range (0.58f * unit_scale, 0.76f * unit_scale)
                           .numerical_value_in (one);
        const auto level = float (i) / (limbs - 1) * proportion[one];
        const auto reach =
          spread *
          cos (share_power (level, 2.4f).numerical_value_in (one) * 1.42f *
               u::rad) *
          rng.range (0.71f * unit_scale, 0.94f * unit_scale)
            .numerical_value_in (one);
        const auto rise = h * (0.36f + 0.52f * level.numerical_value_in (one)) -
                          height_of (base) +
                          rng.range (-0.055f * h, 0.055f * h);
        const auto kink = rng.range (-0.23f * spread, 0.23f * spread);
        const auto point = [&] (meters_t run, meters_t lift, meters_t turn) {
          return offset_point (
            base, along (out, run) + along (up, lift) + along (side, turn));
        };
        const auto elbow = point (reach * 0.36f, rise * 0.48f, kink);
        const auto wrist = point (reach * 0.74f, rise * 0.61f, -kink * 0.35f);
        const auto tip = point (reach, rise, kink * 0.44f);
        StemSpec limb {};
        limb.part = TreePart::branch;
        limb.radial = RadialFrame::crown_radius;
        limb.has_collar = true;
        limb.parent_axis_pt = base;
        limb.parent_axis_dir = up;
        limb.parent_radius = joint.radius;
        limb.ring_phase = rng.range (0.0f * u::rad, tau);
        limb.nodes = {
          { base, size },
          { elbow, 0.80f * size },
          { point (reach * 0.56f, rise * 0.52f, kink * 0.23f), 0.63f * size },
          { wrist, 0.46f * size, 0.07f * proportion[one] },
          { tip, 0.16f * size, 0.19f * proportion[one] },
        };
        bp.stems.front ().bulges.push_back ({ base, out, size });
        bp.stems.push_back (std::move (limb));

        // Each limb holds its own uneven dome. Keep the principal tips
        // first so even the coarsest mesh spans the whole crown.
        const auto tuft = rng.range (0.21f * spread, 0.28f * spread);
        const auto colour = rng.next_share ();
        bp.puffs.push_back ({ tip,
                              tuft,
                              tuft * 0.86f,
                              tuft,
                              0.12f * proportion[one],
                              colour,
                              0.54f * proportion[one] });
        for (int j = 0; j < 5; ++j) {
          const auto start = j < 2 ? elbow : wrist;
          const auto lateral =
            (j % 2 ? -1.0f : 1.0f) * rng.range (0.58f * tuft, 1.23f * tuft);
          const auto run = rng.range (0.12f * tuft, tuft);
          const auto lift =
            j == 4 ? -0.36f * tuft : rng.range (0.38f * tuft, 1.53f * tuft);
          const auto end = offset_point (
            start, along (side, lateral) + along (out, run) + along (up, lift));
          const auto bend = offset_point (
            interpolate_point (start, end, 0.51f * blend_weight[one]),
            along (out, rng.range (-0.3f * tuft, 0.3f * tuft)));
          StemSpec fork {};
          fork.part = TreePart::branch;
          fork.radial = RadialFrame::crown_radius;
          fork.min_tier = j < 2 ? 1 : 2;
          fork.nodes = { { start, size * 0.34f },
                         { bend, size * 0.21f, 0.12f * proportion[one] },
                         { end, size * 0.07f, 0.29f * proportion[one] } };
          bp.stems.push_back (std::move (fork));
          const auto width = rng.range (0.52f * tuft, 0.88f * tuft);
          auto& shoots = j < 2 ? inner : outer;
          shoots.push_back ({ end,
                              width,
                              width * 0.82f,
                              width,
                              0.17f * proportion[one],
                              (colour + rng.next_share ()) * 0.5f,
                              0.72f * proportion[one] });
        }
      }
      bp.puffs.insert (bp.puffs.end (), inner.begin (), inner.end ());
      bp.puffs.insert (bp.puffs.end (), outer.begin (), outer.end ());
      bp.puff_counts = { limbs, limbs + inner.size (), bp.puffs.size () };
      bp.puff_boosts = { 1.46f * unit_scale, 1.14f * unit_scale, unit_scale };
      populate_occluders (bp);
      return bp;
    }

    TreeBlueprint plan_apple (std::uint32_t variant) {
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::Apple);
      const auto h = bp.profile.reference_height;
      const auto r = h * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      bp.trunk_radius = r;
      bp.crown_y0 = h * bp.profile.crown_base_ratio.numerical_value_in (one);
      bp.crown_y1 = h;
      bp.crown_core = make_point (0.0f * u::m, h * 0.66f, 0.0f * u::m);
      const auto season = apple_season ();
      Rng rng (0xa991eu + variant * 7919u);
      Rng tips (0xb10du + variant * 103u);
      const auto up = unit_direction (Vec3 (0, 1, 0));
      auto grow =
        [&] (position_t from, heading_t az, meters_t run, meters_t rise) {
          return offset_point (
            from, along (horizontal_direction (az), run) + along (up, rise));
        };

      // A swollen graft, then a double bend into the old pruning head.
      const auto lean = rng.next_heading ();
      const auto root = origin_point ();
      const auto head = grow (root, lean, r * 0.54f, h * 0.29f);
      StemSpec bole {};
      bole.cap_top = true;
      bole.nodes = { { grow (root, lean, 0.0f * u::m, -r), r * 1.48f },
                     { root, r * 1.35f, zero_share, 0.36f * proportion[one] },
                     { grow (root, lean, -r * 0.23f, r * 1.6f), r },
                     { grow (root, lean, -r * 0.18f, r * 2.2f), r * 1.14f },
                     { grow (root, lean, r * 0.71f, h * 0.19f), r * 0.88f },
                     { head, r * 1.09f },
                     { offset_point (head, along (up, r * 0.72f)),
                       r * 0.67f } };
      bp.stems.push_back (std::move (bole));
      add_root_buttresses (bp, rng, root, r, 5, 3.8f * scale_factor[one]);

      // The low scaffold opens like a goblet. Each arm carries a high
      // renewal shoot and two laterals bowed down by old crops.
      const int arms = 4 + int (variant % 3);
      for (int i = 0; i < arms; ++i) {
        const auto az = lean + quantity_cast<heading> (
                                 tau * i / arms +
                                 rng.range (-0.21f * u::rad, 0.21f * u::rad));
        const auto twist =
          rng.range (-0.72f * heading[u::rad], 0.72f * heading[u::rad]);
        const auto run = rng.range (0.51f * u::m, 0.84f * u::m);
        const auto elbow =
          grow (head, az, run, rng.range (0.23f * u::m, 0.70f * u::m));
        const auto fork = grow (elbow,
                                az + twist,
                                0.54f * u::m,
                                rng.range (0.17f * u::m, 0.58f * u::m));
        StemSpec arm {};
        arm.part = TreePart::branch;
        arm.radial = RadialFrame::crown_radius;
        arm.has_collar = true;
        arm.parent_axis_pt = head;
        arm.parent_radius = r;
        arm.nodes = { { head, r * 0.66f },
                      { grow (head, az - twist, r * 1.6f, r), r * 0.54f },
                      { elbow, r * 0.42f },
                      { fork, r * 0.31f } };
        bp.stems.push_back (std::move (arm));
        for (int j : { 0, -1, 1 }) {
          const bool upright = j == 0;
          const auto start = upright ? elbow : fork;
          const auto way = az + (0.78f * j) * heading[u::rad];
          const auto knee = grow (start,
                                  way,
                                  upright ? 0.22f * u::m : 0.61f * u::m,
                                  upright ? 0.89f * u::m : 0.39f * u::m);
          const auto rise =
            upright ? rng.range (h * (i == 0 ? 0.87f : 0.76f), h * 0.91f) -
                        height_of (knee)
                    : rng.range (-0.42f * u::m, 0.37f * u::m);
          const auto tip = grow (knee, way + twist, 0.49f * u::m, rise);
          const auto bend =
            grow (interpolate_point (knee, tip, 0.48f * blend_weight[one]),
                  way + 1.57f * heading[u::rad],
                  tips.range (-0.14f * u::m, 0.14f * u::m),
                  0.06f * u::m);
          StemSpec shoot {};
          shoot.part = TreePart::branch;
          shoot.radial = RadialFrame::crown_radius;
          shoot.min_tier = j == -1 ? 1 : 0;
          shoot.nodes = { { start, r * 0.27f },
                          { knee, r * 0.16f },
                          { bend, r * 0.11f },
                          { tip, r * 0.055f, 0.32f * proportion[one] } };
          bp.stems.push_back (std::move (shoot));
          for (int k : { -1, 0, 1 }) {
            const auto base = k == 0 ? tip : k < 0 ? bend : knee;
            const auto spur = way + (1.27f * k) * heading[u::rad];
            const auto reach = rng.range (0.25f * u::m, 0.54f * u::m);
            const auto end =
              grow (base, spur, reach, rng.range (-0.12f * u::m, 0.41f * u::m));
            const auto hook = grow (end,
                                    spur,
                                    0.12f * u::m,
                                    tips.range (-0.25f * u::m, -0.13f * u::m));
            StemSpec twig {};
            twig.part = TreePart::branch;
            twig.radial = RadialFrame::crown_radius;
            twig.min_tier = 2;
            twig.nodes = { { base, 0.013f * u::m },
                           { end, 0.007f * u::m },
                           { hook, 0.003f * u::m, 0.36f * proportion[one] } };
            bp.stems.push_back (std::move (twig));
            // A new shoot turns back into the light above the fruit spur.
            const auto turn =
              tips.range (-1.5f * heading[u::rad], 1.5f * heading[u::rad]);
            const auto bud = grow (end,
                                   spur + turn,
                                   0.17f * u::m,
                                   tips.range (0.05f * u::m, 0.27f * u::m));
            StemSpec growth {};
            growth.part = TreePart::branch;
            growth.radial = RadialFrame::crown_radius;
            growth.min_tier = 2;
            growth.nodes = { { end, 0.008f * u::m },
                             { bud, 0.005f * u::m },
                             { grow (
                                 bud, spur - turn, 0.08f * u::m, 0.13f * u::m),
                               0.002f * u::m,
                               0.54f * proportion[one] } };
            bp.stems.push_back (std::move (growth));
            const auto seed = rng.next_share ();
            const auto size = rng.range (0.41f * u::m, 0.63f * u::m);
            if (season != AppleSeason::Winter)
              bp.puffs.push_back ({ end,
                                    size,
                                    size * 0.77f,
                                    size,
                                    0.21f * proportion[one],
                                    seed,
                                    0.75f * proportion[one] });
            const bool green = season == AppleSeason::Summer;
            if (green || season == AppleSeason::Autumn) {
              const auto radius =
                (green ? 0.032f : 0.053f) * u::m *
                (0.83f + 0.33f * seed.numerical_value_in (one));
              bp.apples.push_back (
                { offset_point (hook, along (up, -radius * 0.76f)),
                  radius,
                  green ? zero_share : seed });
            }
          }
        }
      }
      bp.puff_counts.fill (bp.puffs.size ());
      populate_occluders (bp);
      return bp;
    }

    TreeBlueprint plan_snag (std::uint32_t variant) {
      Rng rng (0x5005u + variant * 4421u);
      TreeBlueprint bp {};
      bp.profile = tree_species_profile (ForestSpecies::Snag);
      const meters_t H = bp.profile.reference_height;
      const meters_t R = bp.profile.reference_crown_radius;
      const meters_t r0 =
        H * bp.profile.trunk_radius_ratio.numerical_value_in (one);
      bp.trunk_radius = r0;
      bp.crown_y0 = H * 0.30f;
      bp.crown_y1 = H;
      bp.crown_core = make_point (0.0f * u::m, H * 0.50f, 0.0f * u::m);

      const heading_t curve_dir = rng.next_heading ();
      const direction_t curve_vec = horizontal_direction (curve_dir);
      const meters_t curve_amp =
        r0 * rng.range (0.55f * scale_factor[one], 1.35f * scale_factor[one])
               .numerical_value_in (one);
      auto trunk_at = [&] (proportion_t t) -> position_t {
        const float tf = t.numerical_value_in (one);
        const meters_t sway = curve_amp * (sin (tf * 0.85f * half_turn) * tf);
        const meters_t y =
          interpolate (-0.025f * H, 0.96f * H, tf * blend_weight[one]);
        return offset_point (make_point (0.0f * u::m, y, 0.0f * u::m),
                             along (curve_vec, sway));
      };

      StemSpec trunk {};
      trunk.part = TreePart::trunk;
      trunk.radial = RadialFrame::trunk_radius;
      trunk.min_tier = 0;
      trunk.cap_top = true;
      trunk.ring_phase = rng.range (0.0f * u::rad, tau);
      trunk.buttress_lobes =
        rng.range (3.5f * scale_factor[one], 5.5f * scale_factor[one]);
      trunk.jag_seed = 0x505u + variant;
      for (int i = 0; i < 6; ++i) {
        const proportion_t t = (float (i) / 5.0f) * proportion[one];
        const float tf = t.numerical_value_in (one);
        const scale_factor_t taper =
          i == 0
            ? 1.85f * scale_factor[one]
            : interpolate (1.04f * scale_factor[one],
                           0.36f * scale_factor[one],
                           share_power (t, 0.80f).numerical_value_in (one) *
                             blend_weight[one]);
        trunk.nodes.push_back ({ trunk_at (t),
                                 r0 * taper.numerical_value_in (one),
                                 (tf * tf * 0.14f) * proportion[one],
                                 i == 0 ? 0.40f * proportion[one] : zero_share,
                                 i == 5 ? H * 0.045f : 0.0f * u::m });
      }
      bp.stems.push_back (std::move (trunk));
      add_root_buttresses (bp,
                           rng,
                           make_point (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                           r0,
                           5,
                           7.8f * scale_factor[one]);

      constexpr int stub_count = 7;
      const heading_t base_az = rng.next_heading ();
      for (int i = 0; i < stub_count; ++i) {
        const proportion_t frac =
          (float (i) / float (stub_count - 1)) * proportion[one];
        const heading_t az =
          base_az +
          quantity_cast<heading> (float (i) * golden_angle +
                                  rng.range (-0.35f * u::rad, 0.35f * u::rad));
        const direction_t dir = horizontal_direction (az);
        const position_t attach = trunk_at (
          interpolate (0.36f * proportion[one],
                       0.88f * proportion[one],
                       frac.numerical_value_in (one) * blend_weight[one]));
        const meters_t reach =
          R * rng.range (0.36f * scale_factor[one], 0.78f * scale_factor[one])
                .numerical_value_in (one);
        const meters_t lift = rng.range (-0.03f * H, 0.09f * H);
        const position_t mid = offset_point (
          attach,
          along (dir, reach * 0.55f) +
            make_displacement (0.0f * u::m, lift * 0.45f, 0.0f * u::m));
        const position_t tip =
          offset_point (attach,
                        along (dir, reach) +
                          make_displacement (0.0f * u::m, lift, 0.0f * u::m));
        StemSpec stub {};
        stub.part = TreePart::branch;
        stub.radial = RadialFrame::crown_radius;
        stub.min_tier = i < 3 ? 0 : (i < 5 ? 1 : 2);
        stub.cap_top = true;
        stub.ring_phase = rng.range (0.0f * u::rad, tau);
        stub.jag_seed = 0x600u + variant * 17u + std::uint32_t (i);
        stub.nodes = {
          { make_point (position_value (attach)[0] * 0.25f * u::m,
                        height_of (attach),
                        position_value (attach)[2] * 0.25f * u::m),
            r0 *
              rng.range (0.30f * scale_factor[one], 0.44f * scale_factor[one])
                .numerical_value_in (one),
            0.08f * proportion[one] },
          { mid,
            r0 *
              rng.range (0.18f * scale_factor[one], 0.26f * scale_factor[one])
                .numerical_value_in (one),
            0.14f * proportion[one] },
          { tip, r0 * 0.09f, 0.20f * proportion[one], zero_share, r0 * 0.5f },
        };
        bp.stems.push_back (std::move (stub));
      }
      return bp;
    }

    TreeBlueprint plan_species (ForestSpecies species, std::uint32_t variant) {
      TreeBlueprint bp {};
      switch (species) {
      case ForestSpecies::Broadleaf:
        bp = plan_birch (variant);
        break;
      case ForestSpecies::Conifer:
        bp = plan_spruce (variant);
        break;
      case ForestSpecies::Pine:
        bp = plan_pine (variant);
        break;
      case ForestSpecies::FellBirch:
        bp = plan_fell_birch (variant);
        break;
      case ForestSpecies::Snag:
        bp = plan_snag (variant);
        break;
      case ForestSpecies::Oak:
        bp = plan_oak (variant);
        break;
      case ForestSpecies::Apple:
        bp = plan_apple (variant);
        break;
      default:
        throw std::invalid_argument ("render: unknown ForestSpecies");
      }
      bp.species = species;
      return bp;
    }

    // -- Storey 2: Multi-LOD Mesh Emitter -----------------------------------
    //
    // Converts one TreeBlueprint into a single LOD tier with verified outward
    // CCW winding, and packs typed values into TreeArchetypeVertex once at
    // the storage boundary.

    struct MeshEmitter {
      TreeArchetypeLibrary& lib;
      const TreeBlueprint& bp;
      std::vector<position_t> positions;
      std::vector<std::uint32_t> boughs;
      std::vector<std::uint32_t> crowns;
      // Sprays to a side of the atlas these cards are cut from.
      std::uint32_t tiles = foliage_grid;

      // Collapse only sprays on one bough. All the surviving vertices
      // retain the close mesh's colour, exposure and normal. The absolute
      // cross product components give twice the area seen along each axis.
      void fold_sprays (std::size_t first) {
        const auto tips = std::span (boughs).subspan (first);
        const auto point = [&] (std::uint32_t i) { return positions[i]; };
        ProjectedArea target {};
        for (std::size_t i = 0; i < tips.size (); i += 3) {
          const auto projected = spray_area (
            point (tips[i]), point (tips[i + 1]), point (tips[i + 2]));
          for (int axis = 0; axis < 3; ++axis)
            target[axis] += projected[axis];
        }
        fold_spray<2> (tips, point, target, crowns);
      }

      std::uint32_t emit (const position_t& p,
                          const direction_t& normal,
                          proportion_t ao,
                          float u,
                          proportion_t v,
                          proportion_t flutter,
                          TreePart part,
                          RadialFrame radial) {
        const std::size_t idx = lib.vertices.size ();
        const meters_t r_div = radial == RadialFrame::trunk_radius
                                 ? bp.trunk_radius
                                 : bp.profile.reference_crown_radius;
        const Vec3 pm = position_value (p);
        const Vec3 nv = direction_value (normal);
        const float r_m = meters_value (r_div);
        const float h_m = meters_value (bp.profile.reference_height);
        TreeArchetypeVertex vert {};
        vert.pos_scale = { pm[0] / r_m,
                           pm[1] / h_m,
                           pm[2] / r_m,
                           radial == RadialFrame::trunk_radius ? 0.0f : 1.0f };
        vert.norm_ao = { nv[0], nv[1], nv[2], ao.numerical_value_in (one) };
        vert.uv_meta = { u,
                         v.numerical_value_in (one),
                         flutter.numerical_value_in (one),
                         float (part) };
        lib.vertices.push_back (vert);
        positions.push_back (p);
        return std::uint32_t (idx);
      }

      void tri (std::uint32_t a,
                std::uint32_t b,
                std::uint32_t c,
                const displacement_t& outward) {
        const Vec3 pa = position_value (positions[a]);
        const Vec3 pb = position_value (positions[b]);
        const Vec3 pc = position_value (positions[c]);
        const Vec3 g = cross (pb - pa, pc - pa);
        if (dot (g, g) < 1e-12f)
          return;
        if (dot (g, displacement_value (outward)) < 0.0f)
          std::swap (b, c);
        lib.indices.push_back (a);
        lib.indices.push_back (b);
        lib.indices.push_back (c);
      }

      displacement_t centroid_offset (std::uint32_t a,
                                      std::uint32_t b,
                                      std::uint32_t c,
                                      const position_t& ref) const {
        const Vec3 avg =
          (position_value (positions[a]) + position_value (positions[b]) +
           position_value (positions[c])) *
          (1.0f / 3.0f);
        return displacement (avg - position_value (ref));
      }

      void emit_stem (const StemSpec& stem, int detail) {
        if (stem.nodes.size () < 2)
          return;

        // Catmull-Rom cubic spline node evaluation so hero roots, trunks, and
        // curved branches flow smoothly with zero polygonal elbows.
        auto spline_node = [&] (std::size_t idx, blend_weight_t w) -> StemNode {
          const std::size_t last = stem.nodes.size () - 1u;
          const StemNode& p0 = stem.nodes[idx > 0u ? idx - 1u : 0u];
          const StemNode& p1 = stem.nodes[idx];
          const StemNode& p2 = stem.nodes[idx + 1u];
          const StemNode& p3 = stem.nodes[idx + 2u <= last ? idx + 2u : last];
          const blend_weight_t t2 =
            (w.numerical_value_in (one) * w.numerical_value_in (one)) *
            blend_weight[one];
          const blend_weight_t t3 =
            (t2.numerical_value_in (one) * w.numerical_value_in (one)) *
            blend_weight[one];
          const Vec3 v0 = position_value (p0.pos);
          const Vec3 v1 = position_value (p1.pos);
          const Vec3 v2 = position_value (p2.pos);
          const Vec3 v3 = position_value (p3.pos);
          const Vec3 pos_v =
            (v1 * 2.0f + (v2 - v0) * w.numerical_value_in (one) +
             (v0 * 2.0f - v1 * 5.0f + v2 * 4.0f - v3) *
               t2.numerical_value_in (one) +
             (v1 * 3.0f - v0 - v2 * 3.0f + v3) * t3.numerical_value_in (one)) *
            0.5f;
          return {
            make_point (pos_v[0] * u::m, pos_v[1] * u::m, pos_v[2] * u::m),
            interpolate (p1.radius, p2.radius, w),
            interpolate (p1.flutter, p2.flutter, w),
            interpolate (p1.flare, p2.flare, w),
            interpolate (p1.jag, p2.jag, w),
            interpolate (p1.fin_vertical, p2.fin_vertical, w),
          };
        };

        // Subdivide hero trunks, roots, and collared branch crotches smoothly;
        // decimate cleanly for coarser LODs while keeping root & tip.
        std::vector<StemNode> nodes;
        if (detail == 2) {
          nodes.reserve (stem.nodes.size () * 2u + 3u);
          for (std::size_t i = 0; i + 1 < stem.nodes.size (); ++i) {
            nodes.push_back (stem.nodes[i]);
            if (stem.is_root) {
              // Smooth cubic root arches gripping the forest floor.
              nodes.push_back (spline_node (i, 0.50f * blend_weight[one]));
            } else if (i == 0 && stem.has_collar) {
              // Anatomical collar fillet rings at the branch crotch.
              nodes.push_back (spline_node (i, 0.22f * blend_weight[one]));
              nodes.push_back (spline_node (i, 0.55f * blend_weight[one]));
            } else if (stem.part == TreePart::trunk && i < 3u) {
              // Smooth root-flare & lower-trunk rings for sculptural valleys.
              nodes.push_back (spline_node (i, 0.50f * blend_weight[one]));
            } else if (stem.has_collar && i < 2u) {
              nodes.push_back (spline_node (i, 0.50f * blend_weight[one]));
            }
          }
          nodes.push_back (stem.nodes.back ());
        } else if (stem.nodes.size () <= 3) {
          nodes = stem.nodes;
        } else if (detail == 1) {
          nodes.push_back (stem.nodes.front ());
          for (std::size_t i = 1; i + 1 < stem.nodes.size (); i += 2)
            nodes.push_back (stem.nodes[i]);
          nodes.push_back (stem.nodes.back ());
        } else {
          nodes.push_back (stem.nodes.front ());
          nodes.push_back (stem.nodes[stem.nodes.size () / 2]);
          nodes.push_back (stem.nodes.back ());
        }

        const int sides =
          detail == 2
            ? (stem.is_root
                 ? 7
                 : (stem.part == TreePart::trunk ? (stem.has_collar ? 9 : 12)
                                                 : (stem.has_collar ? 7 : 5)))
            : (stem.part == TreePart::trunk ? (detail == 1 ? 5 : 4) : 3);
        const int n = int (nodes.size ());
        std::vector<std::uint32_t> rings;
        rings.reserve (std::size_t (n) * sides);

        direction_t tangent =
          direction_of (displacement_between (nodes[0].pos, nodes[1].pos));
        const Vec3 ref_axis = std::abs (direction_value (tangent)[1]) < 0.92f
                                ? Vec3 (0.0f, 1.0f, 0.0f)
                                : Vec3 (1.0f, 0.0f, 0.0f);
        direction_t u_axis =
          safe_direction (cross (direction_value (tangent), ref_axis));
        direction_t v_axis = safe_direction (
          cross (direction_value (tangent), direction_value (u_axis)));

        Rng jag_rng (stem.jag_seed);
        std::vector<scale_factor_t> jag_jitter (sides, unit_scale);
        for (int s = 0; s < sides; ++s)
          jag_jitter[s] =
            jag_rng.range (-1.0f * scale_factor[one], 1.0f * scale_factor[one]);

        const meters_t r_norm = stem.radial == RadialFrame::trunk_radius
                                  ? bp.trunk_radius
                                  : bp.profile.reference_crown_radius;
        const meters_t base_r = std::max (nodes.front ().radius, 0.02f * u::m);
        meters_t arc_along = 0.0f * u::m;
        const direction_t up_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        for (int i = 0; i < n; ++i) {
          if (i > 0) {
            arc_along =
              arc_along +
              length_of (displacement_between (nodes[i - 1].pos, nodes[i].pos));
            const displacement_t seg =
              i + 1 < n
                ? displacement_between (nodes[i - 1].pos, nodes[i + 1].pos)
                : displacement_between (nodes[i - 1].pos, nodes[i].pos);
            tangent = direction_of (seg);
            const Vec3 t_vec = direction_value (tangent);
            u_axis =
              safe_direction (direction_value (u_axis) -
                              t_vec * dot (direction_value (u_axis), t_vec));
            v_axis = safe_direction (cross (t_vec, direction_value (u_axis)));
          }
          const StemNode& nd = nodes[i];
          // Anatomical branch-collar decay along the first ~2.2 radii.
          const scale_factor_t collar_env =
            (detail == 2 && stem.has_collar)
              ? cr::exp (-(meters_value (arc_along) /
                           std::max (meters_value (base_r) * 1.45f, 0.03f))) *
                  scale_factor[one]
              : 0.0f * scale_factor[one];
          for (int s = 0; s < sides; ++s) {
            const radians_t ang =
              stem.ring_phase + tau * (float (s) / float (sides));
            const direction_t radial =
              safe_direction (direction_value (u_axis) * cos (ang) +
                              direction_value (v_axis) * sin (ang));
            meters_t r = nd.radius;
            if (nd.flare > zero_share) {
              const radians_t lobe_ang =
                ang * stem.buttress_lobes.numerical_value_in (one) +
                0.7f * u::rad;
              const scale_factor_t raw_wave =
                (0.5f + 0.5f * cos (lobe_ang)) * scale_factor[one];
              const scale_factor_t flute =
                cr::pow (raw_wave.numerical_value_in (one),
                         detail == 2 ? 1.45f : 1.0f) *
                scale_factor[one];
              r = r * (1.0f + nd.flare.numerical_value_in (one) *
                                flute.numerical_value_in (one));
            }
            // Subtle organic bark collar shoulder swelling on parent trunks
            // wherever primary branches emerge.
            if (detail == 2 && !stem.bulges.empty ()) {
              for (const CollarBulge& b : stem.bulges) {
                const meters_t dy = height_of (nd.pos) - height_of (b.attach);
                const meters_t span =
                  std::max (b.branch_radius * 2.6f, 0.14f * u::m);
                const scale_factor_t yr =
                  (meters_value (dy) / meters_value (span)) * scale_factor[one];
                if (std::abs (yr.numerical_value_in (one)) > 2.4f)
                  continue;
                const scale_factor_t align =
                  std::max (0.0f,
                            dot (direction_value (radial),
                                 direction_value (b.branch_dir))) *
                  scale_factor[one];
                if (align > 0.01f * scale_factor[one]) {
                  const scale_factor_t g =
                    cr::exp (-yr.numerical_value_in (one) *
                             yr.numerical_value_in (one)) *
                    cr::pow (align.numerical_value_in (one), 2.0f) *
                    scale_factor[one];
                  r =
                    r + b.branch_radius * (0.34f * g.numerical_value_in (one));
                }
              }
            }

            // Anatomical branch-collar saddle flare + vertical bark ridge lip.
            displacement_t offset_v = along (radial, r);
            if (detail == 2 && stem.is_root && nd.fin_vertical != unit_scale) {
              const scale_factor_t up_dot =
                dot (direction_value (radial), direction_value (up_dir)) *
                scale_factor[one];
              if (up_dot > 0.0f * scale_factor[one]) {
                const scale_factor_t fin_extra =
                  (nd.fin_vertical.numerical_value_in (one) - 1.0f) *
                  up_dot.numerical_value_in (one) *
                  up_dot.numerical_value_in (one) * scale_factor[one];
                offset_v =
                  offset_v +
                  along (up_dir, r * fin_extra.numerical_value_in (one));
              }
            }
            if (collar_env > 0.01f * scale_factor[one]) {
              const scale_factor_t pa_dot =
                dot (direction_value (radial),
                     direction_value (stem.parent_axis_dir)) *
                scale_factor[one];
              // Asymmetric collar: stronger lower shoulder & upper bark ridge.
              const scale_factor_t ridge_bias =
                (1.0f + 0.55f * std::abs (pa_dot.numerical_value_in (one)) +
                 (pa_dot < 0.0f * scale_factor[one] ? 0.24f : 0.10f)) *
                scale_factor[one];
              const scale_factor_t flare_s =
                (stem.collar_flare.numerical_value_in (one) *
                 collar_env.numerical_value_in (one) *
                 ridge_bias.numerical_value_in (one)) *
                scale_factor[one];
              offset_v = offset_v +
                         along (radial, r * flare_s.numerical_value_in (one)) +
                         along (stem.parent_axis_dir,
                                r * (0.42f * flare_s.numerical_value_in (one) *
                                     pa_dot.numerical_value_in (one)));
            }

            position_t p = offset_point (nd.pos, offset_v);
            if (nd.jag > 0.0f * u::m)
              p = offset_point (
                p,
                along (tangent,
                       nd.jag * jag_jitter[s].numerical_value_in (one)));

            // Blend collar normals smoothly into the parent trunk normal so
            // lighting flows seamlessly across the spliced crotch.
            direction_t out_n = radial;
            if (collar_env > 0.02f * scale_factor[one]) {
              const displacement_t from_parent =
                displacement_between (stem.parent_axis_pt, p);
              const Vec3 fp = displacement_value (from_parent);
              const Vec3 pd = direction_value (stem.parent_axis_dir);
              const Vec3 perp = fp - pd * dot (fp, pd);
              if (dot (perp, perp) > 1e-6f) {
                const direction_t parent_n = safe_direction (perp);
                const blend_weight_t nw =
                  std::clamp (
                    0.72f * collar_env.numerical_value_in (one), 0.0f, 0.78f) *
                  blend_weight[one];
                out_n = blend_directions (radial, parent_n, nw);
              }
            }

            const float bark_u =
              radians_value (ang) * (meters_value (nd.radius) /
                                     std::max (meters_value (r_norm), 1e-4f));
            const proportion_t bark_v =
              share_of (height_of (p), bp.profile.reference_height);
            const proportion_t ao =
              volumetric_ao (p, out_n, bp, std::size_t (-1), false);
            rings.push_back (emit (p,
                                   out_n,
                                   ao,
                                   bark_u,
                                   bark_v,
                                   nd.flutter,
                                   stem.part,
                                   stem.radial));
          }
        }

        for (int i = 0; i + 1 < n; ++i) {
          const position_t mid = interpolate_point (
            nodes[i].pos, nodes[i + 1].pos, 0.5f * blend_weight[one]);
          for (int s = 0; s < sides; ++s) {
            const int sn = (s + 1) % sides;
            const std::uint32_t a = rings[i * sides + s];
            const std::uint32_t b = rings[i * sides + sn];
            const std::uint32_t c = rings[(i + 1) * sides + s];
            const std::uint32_t d = rings[(i + 1) * sides + sn];
            tri (a, c, b, centroid_offset (a, c, b, mid));
            tri (b, c, d, centroid_offset (b, c, d, mid));
          }
        }

        if (stem.cap_top) {
          const StemNode& last = nodes.back ();
          const position_t tip_pos =
            offset_point (last.pos, along (tangent, last.radius * 0.8f));
          const proportion_t tip_v =
            share_of (height_of (tip_pos), bp.profile.reference_height);
          const proportion_t tip_ao =
            volumetric_ao (tip_pos, tangent, bp, std::size_t (-1), false);
          const std::uint32_t tip = emit (tip_pos,
                                          tangent,
                                          tip_ao,
                                          0.0f,
                                          tip_v,
                                          last.flutter,
                                          stem.part,
                                          stem.radial);
          const int base = (n - 1) * sides;
          const displacement_t cap_out = along (tangent, 1.0f * u::m);
          for (int s = 0; s < sides; ++s) {
            const int sn = (s + 1) % sides;
            tri (rings[base + s], tip, rings[base + sn], cap_out);
          }
        }
      }

      void emit_puff (const FoliagePuffSpec& pf,
                      std::size_t puff_index,
                      scale_factor_t area_boost,
                      int detail) {
        const float boost = area_boost.numerical_value_in (one);
        const meters_t rx = pf.rx * boost;
        const meters_t ry = pf.ry * (1.0f + (boost - 1.0f) * 0.82f);
        const meters_t rz = pf.rz * boost;

        auto frac = [] (float x) { return x - std::floor (x); };
        const float cs = pf.clump_seed.numerical_value_in (one);
        const radians_t p1 = frac (cs * 3.17f + 0.13f) * tau;
        const radians_t p2 = frac (cs * 7.31f + 0.41f) * tau;
        const radians_t yaw = frac (cs * 13.73f + 0.29f) * tau;
        const radians_t pitch = ((frac (cs * 5.91f) - 0.5f) * 0.45f) * u::rad;
        const float cy = cos (yaw), sy = sin (yaw);
        const float cp = cos (pitch), sp = sin (pitch);

        auto displace_unit = [&] (const Vec3& u) -> displacement_t {
          const Vec3 r1 (u[0], u[1] * cp - u[2] * sp, u[1] * sp + u[2] * cp);
          const Vec3 d (
            r1[0] * cy - r1[2] * sy, r1[1], r1[0] * sy + r1[2] * cy);
          const radians_t ang = cr::atan2 (d[2], d[0]) * u::rad;
          const float bump =
            1.0f + 0.16f * sin (3.0f * ang + p1) +
            0.12f * cos (2.0f * d[1] * half_turn + p2) +
            0.09f * sin (5.0f * ang + (d[1] * 3.2f) * u::rad + p1) +
            0.055f * cos (7.0f * ang - (d[1] * 4.5f) * u::rad + p2);
          const meters_t y_scale =
            d[1] < 0.0f
              ? ry * (1.0f + pf.droop.numerical_value_in (one) * 0.38f)
              : ry;
          return make_displacement (
            rx * (d[0] * bump), y_scale * (d[1] * bump), rz * (d[2] * bump));
        };

        auto emit_unit = [&] (const Vec3& u) {
          const displacement_t off = displace_unit (u);
          const position_t p = offset_point (pf.centre, off);
          const Vec3 ov = displacement_value (off);
          const direction_t local_n =
            safe_direction (Vec3 (ov[0] / std::max (meters_value (rx), 0.05f),
                                  ov[1] / std::max (meters_value (ry), 0.05f),
                                  ov[2] / std::max (meters_value (rz), 0.05f)));
          const direction_t env_n =
            direction_of (displacement_between (bp.crown_core, p));
          const direction_t n =
            blend_directions (local_n, env_n, 0.54f * blend_weight[one]);
          const proportion_t crown_h =
            share_of (height_of (p) - bp.crown_y0, bp.crown_y1 - bp.crown_y0);
          const proportion_t ao = volumetric_ao (p, n, bp, puff_index, true);
          return emit (p,
                       n,
                       ao,
                       cs,
                       crown_h,
                       pf.flutter,
                       TreePart::foliage,
                       RadialFrame::crown_radius);
        };

        if (detail == 0) {
          static const std::array<Vec3, 6> oct_v {
            Vec3 (0, 1, 0), Vec3 (0, -1, 0), Vec3 (1, 0, 0),
            Vec3 (0, 0, 1), Vec3 (-1, 0, 0), Vec3 (0, 0, -1),
          };
          static constexpr int oct_f[8][3] {
            { 0, 3, 2 }, { 0, 4, 3 }, { 0, 5, 4 }, { 0, 2, 5 },
            { 1, 2, 3 }, { 1, 3, 4 }, { 1, 4, 5 }, { 1, 5, 2 },
          };
          std::array<std::uint32_t, 6> v {};
          for (std::size_t i = 0; i < 6; ++i)
            v[i] = emit_unit (oct_v[i]);
          for (const auto& f : oct_f)
            tri (v[f[0]],
                 v[f[1]],
                 v[f[2]],
                 centroid_offset (v[f[0]], v[f[1]], v[f[2]], pf.centre));
          return;
        }

        // Regular icosahedron (12 vertices, 20 balanced triangles).
        constexpr float phi = 1.61803398875f;
        const float a = 1.0f / std::sqrt (1.0f + phi * phi);
        const float b = phi * a;
        const std::array<Vec3, 12> ico_v {
          Vec3 (-a, b, 0), Vec3 (a, b, 0), Vec3 (-a, -b, 0), Vec3 (a, -b, 0),
          Vec3 (0, -a, b), Vec3 (0, a, b), Vec3 (0, -a, -b), Vec3 (0, a, -b),
          Vec3 (b, 0, -a), Vec3 (b, 0, a), Vec3 (-b, 0, -a), Vec3 (-b, 0, a),
        };
        static constexpr int ico_f[20][3] {
          { 0, 11, 5 },  { 0, 5, 1 },  { 0, 1, 7 },  { 0, 7, 10 },
          { 0, 10, 11 }, { 1, 5, 9 },  { 5, 11, 4 }, { 11, 10, 2 },
          { 10, 7, 6 },  { 7, 1, 8 },  { 3, 9, 4 },  { 3, 4, 2 },
          { 3, 2, 6 },   { 3, 6, 8 },  { 3, 8, 9 },  { 4, 9, 5 },
          { 2, 4, 11 },  { 6, 2, 10 }, { 8, 6, 7 },  { 9, 8, 1 },
        };

        if (detail == 1) {
          std::array<std::uint32_t, 12> v {};
          for (std::size_t i = 0; i < 12; ++i)
            v[i] = emit_unit (ico_v[i]);
          for (const auto& f : ico_f)
            tri (v[f[0]],
                 v[f[1]],
                 v[f[2]],
                 centroid_offset (v[f[0]], v[f[1]], v[f[2]], pf.centre));
          return;
        }

        // Hero tier: 1-level subdivided icosahedron (42 vertices, 80 faces)
        // with area-weighted organic lobe normals blended with the crown dome.
        std::array<direction_t, 42> sub_u {};
        for (std::size_t i = 0; i < 12; ++i)
          sub_u[i] = safe_direction (ico_v[i]);
        std::array<std::uint16_t, 144> edge_mid {};
        edge_mid.fill (0xffffu);
        std::size_t vert_count = 12;
        auto midpoint = [&] (int i0, int i1) -> int {
          const int lo = std::min (i0, i1);
          const int hi = std::max (i0, i1);
          const std::size_t key = std::size_t (lo) * 12u + std::size_t (hi);
          if (edge_mid[key] != 0xffffu)
            return int (edge_mid[key]);
          const int idx = int (vert_count++);
          sub_u[idx] = safe_direction (direction_value (sub_u[lo]) +
                                       direction_value (sub_u[hi]));
          edge_mid[key] = std::uint16_t (idx);
          return idx;
        };

        std::array<std::array<int, 3>, 80> sub_f {};
        std::size_t face_count = 0;
        for (const auto& f : ico_f) {
          const int m01 = midpoint (f[0], f[1]);
          const int m12 = midpoint (f[1], f[2]);
          const int m20 = midpoint (f[2], f[0]);
          sub_f[face_count++] = { f[0], m01, m20 };
          sub_f[face_count++] = { f[1], m12, m01 };
          sub_f[face_count++] = { f[2], m20, m12 };
          sub_f[face_count++] = { m01, m12, m20 };
        }

        std::array<position_t, 42> pts {};
        std::array<displacement_t, 42> accum_n {};
        for (std::size_t i = 0; i < vert_count; ++i) {
          pts[i] = offset_point (pf.centre,
                                 displace_unit (direction_value (sub_u[i])));
          accum_n[i] =
            make_displacement (0.0f * u::m, 0.0f * u::m, 0.0f * u::m);
        }
        for (std::size_t fi = 0; fi < face_count; ++fi) {
          const auto& f = sub_f[fi];
          const displacement_t ab = displacement_between (pts[f[0]], pts[f[1]]);
          const displacement_t ac = displacement_between (pts[f[0]], pts[f[2]]);
          displacement_t g = displacement (
            cross (displacement_value (ab), displacement_value (ac)));
          const displacement_t cent =
            (displacement_between (pf.centre, pts[f[0]]) +
             displacement_between (pf.centre, pts[f[1]]) +
             displacement_between (pf.centre, pts[f[2]])) *
            (1.0f / 3.0f);
          if (dot (displacement_value (g), displacement_value (cent)) < 0.0f)
            g = g * -1.0f;
          accum_n[f[0]] = accum_n[f[0]] + g;
          accum_n[f[1]] = accum_n[f[1]] + g;
          accum_n[f[2]] = accum_n[f[2]] + g;
        }

        std::array<std::uint32_t, 42> v {};
        for (std::size_t i = 0; i < vert_count; ++i) {
          const direction_t local_n =
            safe_direction (displacement_value (accum_n[i]));
          const direction_t env_n =
            direction_of (displacement_between (bp.crown_core, pts[i]));
          const direction_t n =
            blend_directions (local_n, env_n, 0.46f * blend_weight[one]);
          const proportion_t crown_h = share_of (
            height_of (pts[i]) - bp.crown_y0, bp.crown_y1 - bp.crown_y0);
          const proportion_t ao =
            volumetric_ao (pts[i], n, bp, puff_index, true);
          v[i] = emit (pts[i],
                       n,
                       ao,
                       cs,
                       crown_h,
                       pf.flutter,
                       TreePart::foliage,
                       RadialFrame::crown_radius);
        }
        for (std::size_t fi = 0; fi < face_count; ++fi) {
          const auto& f = sub_f[fi];
          tri (v[f[0]],
               v[f[1]],
               v[f[2]],
               centroid_offset (v[f[0]], v[f[1]], v[f[2]], pf.centre));
        }
      }

      void emit_spruce_frond (const SpruceFrondSpec& fr,
                              std::size_t owner_tag,
                              scale_factor_t width_boost,
                              scale_factor_t thick_boost,
                              int stations,
                              bool rich_section) {
        const direction_t dir = horizontal_direction (fr.azimuth);
        const Vec3 dv = direction_value (dir);
        const direction_t side = unit_direction (Vec3 (-dv[2], 0.0f, dv[0]));
        const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const meters_t width = fr.width * width_boost.numerical_value_in (one);
        const meters_t thickness =
          fr.thickness * thick_boost.numerical_value_in (one);

        auto spine = [&] (proportion_t t) -> position_t {
          const meters_t dip =
            -fr.droop *
            sin (share_power (t, 0.82f).numerical_value_in (one) * half_turn);
          const meters_t lift =
            fr.upturn * share_power (t, 2.3f).numerical_value_in (one);
          return offset_point (
            fr.attach,
            along (dir, fr.length * t.numerical_value_in (one)) +
              along (up, dip + lift));
        };

        auto emit_v =
          [&] (const position_t& p, const direction_t& n, proportion_t t) {
            const proportion_t crown_h =
              share_of (height_of (p) - bp.crown_y0, bp.crown_y1 - bp.crown_y0);
            const proportion_t ao = volumetric_ao (p, n, bp, owner_tag, true);
            const proportion_t flut =
              (fr.flutter.numerical_value_in (one) *
               (0.25f + 0.75f * t.numerical_value_in (one))) *
              proportion[one];
            return emit (p,
                         n,
                         ao,
                         fr.clump_seed.numerical_value_in (one),
                         crown_h,
                         flut,
                         TreePart::foliage,
                         RadialFrame::crown_radius);
          };

        const std::uint32_t root_v =
          emit_v (spine (zero_share), unit_direction (dv * -1.0f), zero_share);
        const Vec3 sv = direction_value (side);
        const Vec3 uv = direction_value (up);
        const radians_t seed_phase =
          fr.clump_seed.numerical_value_in (one) * tau;

        if (rich_section) {
          std::vector<std::array<std::uint32_t, 6>> rings;
          rings.reserve (stations);
          for (int s = 1; s <= stations; ++s) {
            const proportion_t t =
              (float (s) / float (stations + 1)) * proportion[one];
            const position_t c = spine (t);
            const proportion_t env =
              sin (share_power (t, 0.66f).numerical_value_in (one) *
                   half_turn) *
              proportion[one];
            const scale_factor_t r_ser =
              (1.0f + 0.22f * sin (float (s) * 2.55f * u::rad + seed_phase)) *
              scale_factor[one];
            const scale_factor_t l_ser =
              (1.0f + 0.22f * sin (float (s) * 2.55f * u::rad + seed_phase +
                                   1.7f * u::rad)) *
              scale_factor[one];
            const scale_factor_t ridge =
              (0.78f + 0.16f * cos (float (s) * 2.1f * u::rad + seed_phase)) *
              scale_factor[one];
            const meters_t w_base =
              width * (0.34f + 0.78f * env.numerical_value_in (one));
            const meters_t w_r = w_base * r_ser.numerical_value_in (one);
            const meters_t w_l = w_base * l_ser.numerical_value_in (one);
            const meters_t th =
              thickness * (0.42f + 0.64f * env.numerical_value_in (one));
            const meters_t curtain =
              fr.droop * (0.16f * env.numerical_value_in (one));

            rings.push_back (
              { emit_v (offset_point (
                          c, along (up, th * ridge.numerical_value_in (one))),
                        safe_direction (uv * 0.88f + dv * 0.42f),
                        t),
                emit_v (offset_point (c,
                                      along (side, w_r * 0.60f) +
                                        along (up, th * 0.24f)),
                        safe_direction (sv * 0.54f + uv * 0.70f + dv * 0.36f),
                        t),
                emit_v (offset_point (c,
                                      along (side, w_r) +
                                        along (up, -th * 0.34f - curtain)),
                        safe_direction (sv * 0.86f + uv * 0.12f + dv * 0.32f),
                        t),
                emit_v (offset_point (c, along (up, -th * 0.64f)),
                        safe_direction (uv * -0.88f + dv * 0.28f),
                        t),
                emit_v (offset_point (c,
                                      along (side, -w_l) +
                                        along (up, -th * 0.34f - curtain)),
                        safe_direction (sv * -0.86f + uv * 0.12f + dv * 0.32f),
                        t),
                emit_v (offset_point (c,
                                      along (side, -w_l * 0.60f) +
                                        along (up, th * 0.24f)),
                        safe_direction (sv * -0.54f + uv * 0.70f + dv * 0.36f),
                        t) });
          }

          const std::uint32_t tip_v =
            emit_v (spine (whole_share),
                    safe_direction (dv * 0.75f + Vec3 (0.0f, 0.66f, 0.0f)),
                    whole_share);

          const position_t c0 =
            spine ((0.5f / float (stations + 1)) * proportion[one]);
          for (int k = 0; k < 6; ++k) {
            const int kn = (k + 1) % 6;
            tri (root_v,
                 rings[0][kn],
                 rings[0][k],
                 centroid_offset (root_v, rings[0][kn], rings[0][k], c0));
          }
          for (int s = 0; s + 1 < stations; ++s) {
            const position_t cm = spine (
              ((float (s) + 1.5f) / float (stations + 1)) * proportion[one]);
            for (int k = 0; k < 6; ++k) {
              const int kn = (k + 1) % 6;
              const std::uint32_t a = rings[s][k], b = rings[s][kn];
              const std::uint32_t c = rings[s + 1][k], d = rings[s + 1][kn];
              tri (a, b, c, centroid_offset (a, b, c, cm));
              tri (b, d, c, centroid_offset (b, d, c, cm));
            }
          }
          const auto& last = rings.back ();
          const position_t ce =
            spine (((float (stations) + 0.5f) / float (stations + 1)) *
                   proportion[one]);
          for (int k = 0; k < 6; ++k) {
            const int kn = (k + 1) % 6;
            tri (last[k],
                 last[kn],
                 tip_v,
                 centroid_offset (last[k], last[kn], tip_v, ce));
          }
          return;
        }

        std::vector<std::array<std::uint32_t, 4>> rings;
        rings.reserve (stations);
        for (int s = 1; s <= stations; ++s) {
          const proportion_t t =
            (float (s) / float (stations + 1)) * proportion[one];
          const position_t c = spine (t);
          const proportion_t env =
            sin (share_power (t, 0.68f).numerical_value_in (one) * half_turn) *
            proportion[one];
          const scale_factor_t scallop =
            (1.0f + 0.18f * sin (float (s) * 2.4f * u::rad + seed_phase)) *
            scale_factor[one];
          const meters_t w =
            width * ((0.35f + 0.78f * env.numerical_value_in (one)) *
                     scallop.numerical_value_in (one));
          const meters_t th =
            thickness * (0.45f + 0.65f * env.numerical_value_in (one));

          rings.push_back (
            { emit_v (offset_point (c, along (up, th * 0.85f)),
                      safe_direction (uv * 0.85f + dv * 0.45f),
                      t),
              emit_v (
                offset_point (c, along (side, w) + along (up, -th * 0.18f)),
                safe_direction (sv * 0.72f + uv * 0.48f + dv * 0.35f),
                t),
              emit_v (offset_point (c, along (up, -th * 0.65f)),
                      safe_direction (uv * -0.82f + dv * 0.35f),
                      t),
              emit_v (
                offset_point (c, along (side, -w) + along (up, -th * 0.18f)),
                safe_direction (sv * -0.72f + uv * 0.48f + dv * 0.35f),
                t) });
        }

        const std::uint16_t tip_v =
          emit_v (spine (whole_share),
                  safe_direction (dv * 0.75f + Vec3 (0.0f, 0.66f, 0.0f)),
                  whole_share);

        const position_t c0 =
          spine ((0.5f / float (stations + 1)) * proportion[one]);
        for (int k = 0; k < 4; ++k) {
          const int kn = (k + 1) % 4;
          tri (root_v,
               rings[0][kn],
               rings[0][k],
               centroid_offset (root_v, rings[0][kn], rings[0][k], c0));
        }

        for (int s = 0; s + 1 < stations; ++s) {
          const position_t cm = spine (
            ((float (s) + 1.5f) / float (stations + 1)) * proportion[one]);
          for (int k = 0; k < 4; ++k) {
            const int kn = (k + 1) % 4;
            const std::uint32_t a = rings[s][k], b = rings[s][kn];
            const std::uint32_t c = rings[s + 1][k], d = rings[s + 1][kn];
            tri (a, b, c, centroid_offset (a, b, c, cm));
            tri (b, d, c, centroid_offset (b, d, c, cm));
          }
        }

        const auto& last = rings.back ();
        const position_t ce = spine (
          ((float (stations) + 0.5f) / float (stations + 1)) * proportion[one]);
        for (int k = 0; k < 4; ++k) {
          const int kn = (k + 1) % 4;
          tri (last[k],
               last[kn],
               tip_v,
               centroid_offset (last[k], last[kn], tip_v, ce));
        }
      }

      std::uint32_t emit_card_vertex (const position_t& p,
                                      const direction_t& normal,
                                      proportion_t ao,
                                      proportion_t clump_seed,
                                      proportion_t atlas_u,
                                      proportion_t atlas_v,
                                      proportion_t flutter) {
        const std::size_t idx = lib.vertices.size ();
        const Vec3 pm = position_value (p);
        const Vec3 nv = direction_value (normal);
        const float r_m = meters_value (bp.profile.reference_crown_radius);
        const float h_m = meters_value (bp.profile.reference_height);
        TreeArchetypeVertex vert {};
        // Encode clump_seed in pos_scale.w as [1.0 .. 2.0] so radial_frame
        // stays >= 0.5 (crown_radius) while uv_meta.xy carries exact atlas UV.
        vert.pos_scale = { pm[0] / r_m,
                           pm[1] / h_m,
                           pm[2] / r_m,
                           1.0f + clump_seed.numerical_value_in (one) };
        vert.norm_ao = { nv[0], nv[1], nv[2], ao.numerical_value_in (one) };
        vert.uv_meta = { atlas_u.numerical_value_in (one),
                         atlas_v.numerical_value_in (one),
                         flutter.numerical_value_in (one),
                         float (TreePart::foliage_card) };
        lib.vertices.push_back (vert);
        positions.push_back (p);
        return std::uint32_t (idx);
      }

      // Emits one 6-vertex, 4-triangle gently V-cupped and arched botanical
      // foliage spray card so it retains 3D volume from every viewing angle.
      void emit_curved_card (const position_t& base,
                             const direction_t& along_dir,
                             const direction_t& across_dir,
                             const direction_t& cup_dir,
                             meters_t width,
                             meters_t length,
                             meters_t camber,
                             meters_t droop,
                             std::uint32_t tile_x,
                             std::uint32_t tile_y,
                             bool flip_u,
                             proportion_t clump_seed,
                             proportion_t flutter,
                             std::size_t owner_tag,
                             blend_weight_t env_weight,
                             proportion_t exposure = whole_share) {
        const proportion_t inset =
          (2.0f / float (foliage_tile * foliage_grid)) * proportion[one];
        const proportion_t u0_raw =
          (float (tile_x) / float (tiles)) * proportion[one] + inset;
        const proportion_t u1_raw =
          (float (tile_x + 1u) / float (tiles)) * proportion[one] - inset;
        const proportion_t u0 = flip_u ? u1_raw : u0_raw;
        const proportion_t u1 = flip_u ? u0_raw : u1_raw;
        const proportion_t um = (u0 + u1) * 0.5f;
        const proportion_t v0 =
          (float (tile_y) / float (tiles)) * proportion[one] + inset;
        const proportion_t v1 =
          (float (tile_y + 1u) / float (tiles)) * proportion[one] - inset;

        const direction_t up_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const meters_t half_w = width * 0.5f;
        const auto make_v = [&] (scale_factor_t s,
                                 proportion_t t,
                                 proportion_t au,
                                 proportion_t av) {
          const float sf = s.numerical_value_in (one);
          const float tf = t.numerical_value_in (one);
          const meters_t arch = camber * (1.0f - 2.0f * std::abs (sf)) +
                                camber * 0.45f * sin ((tf * PI) * u::rad);
          const meters_t sag = -droop * (tf * tf);
          const position_t p = offset_point (
            base,
            along (along_dir, length * tf) + along (across_dir, half_w * sf) +
              along (cup_dir, arch) +
              make_displacement (0.0f * u::m, sag, 0.0f * u::m));
          const displacement_t env_disp =
            displacement_between (bp.crown_core, p) +
            along (up_dir, bp.profile.reference_crown_radius * 0.20f);
          const direction_t env_n = direction_of (env_disp);
          const direction_t wing_n = safe_direction (
            direction_value (cup_dir) +
            direction_value (across_dir) * (sf * 0.36f) +
            direction_value (along_dir) * ((tf - 0.35f) * 0.24f));
          const direction_t n = blend_directions (wing_n, env_n, env_weight);
          const proportion_t ao =
            std::max (0.34f * proportion[one],
                      volumetric_ao (p, n, bp, owner_tag, true) *
                        exposure.numerical_value_in (one));
          const proportion_t flut =
            (flutter.numerical_value_in (one) * (0.45f + 0.55f * tf)) *
            proportion[one];
          return emit_card_vertex (p, n, ao, clump_seed, au, av, flut);
        };

        const std::uint32_t b0 =
          make_v (-1.0f * scale_factor[one], 0.03f * proportion[one], u0, v0);
        const std::uint32_t b1 =
          make_v (0.0f * scale_factor[one], zero_share, um, v0);
        const std::uint32_t b2 =
          make_v (unit_scale, 0.03f * proportion[one], u1, v0);
        const std::uint32_t t0 =
          make_v (-1.0f * scale_factor[one], 0.96f * proportion[one], u0, v1);
        const std::uint32_t t1 =
          make_v (0.0f * scale_factor[one], whole_share, um, v1);
        const std::uint32_t t2 =
          make_v (unit_scale, 0.96f * proportion[one], u1, v1);

        const displacement_t out = along (cup_dir, 1.0f * u::m);
        tri (b0, b1, t0, out);
        tri (b1, t1, t0, out);
        tri (b1, b2, t1, out);
        tri (b2, t2, t1, out);

        // Preserve the leader and the outer tips. A triangle from
        // midrib to wing covers a quarter of the curved spray. Lower
        // in the crown pair up the wings, doubling the area of each
        // survivor. The sun sees the same silhouette as the camera.
        const bool spire =
          bp.species == ForestSpecies::Conifer && owner_tag < bp.puffs.size ();
        if (spire || owner_tag % 3 == 0) {
          boughs.insert (boughs.end (), { b1, t1, flip_u ? b0 : t2 });
        } else if (flip_u) {
          if (clump_seed < 0.5f * proportion[one])
            boughs.insert (boughs.end (), { b0, b2, t1 });
          else
            boughs.insert (boughs.end (), { b1, t0, t2 });
        }
      }

      // Replaces hero-tier broadleaf / pine / fell-birch / spruce-leader puff
      // spheres with layered intersecting botanical leaf/needle-cluster sprays.
      void emit_puff_cards (const FoliagePuffSpec& pf,
                            std::size_t puff_index,
                            scale_factor_t area_boost) {
        const float boost = area_boost.numerical_value_in (one);
        const meters_t rx = pf.rx * boost;
        const meters_t ry = pf.ry * boost;
        const meters_t rz = pf.rz * boost;
        const std::uint32_t tile_y =
          tiles == foliage_grid ? foliage_atlas_row (bp.species) : 0u;
        const bool is_pine = bp.species == ForestSpecies::Pine;
        const bool is_spruce = bp.species == ForestSpecies::Conifer;
        const bool is_fell = bp.species == ForestSpecies::FellBirch;

        const std::uint32_t seed_u =
          0x91a3u ^ std::uint32_t (puff_index * 2654435761u) ^
          std::uint32_t (pf.clump_seed.numerical_value_in (one) * 65535.0f) *
            40503u;
        Rng rng (seed_u);

        const int cards =
          is_spruce ? 4 : (is_fell ? 5 : (puff_index < 8u ? 6 : 4));
        const displacement_t out_disp =
          displacement_between (bp.crown_core, pf.centre);
        const heading_t base_az =
          (std::hypot (displacement_value (out_disp)[0],
                       displacement_value (out_disp)[2]) > 0.05f
             ? cr::atan2 (displacement_value (out_disp)[2],
                          displacement_value (out_disp)[0])
             : radians_value (rng.range (0.0f * u::rad, tau))) *
          heading[u::rad];

        for (int k = 0; k < cards; ++k) {
          const heading_t az =
            base_az + quantity_cast<heading> (
                        tau * (float (k) / float (cards)) +
                        rng.range (-0.34f * u::rad, 0.34f * u::rad));
          const direction_t horiz = horizontal_direction (az);
          const direction_t side0 = safe_direction (Vec3 (
            -direction_value (horiz)[2], 0.0f, direction_value (horiz)[0]));
          const direction_t up_dir = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));

          radians_t pitch = 0.0f * u::rad;
          if (is_spruce) {
            // Pointed upright spire sprays for the spruce leader crown.
            pitch = rng.range (1.44f * u::rad, 1.56f * u::rad);
          } else if (is_pine) {
            // A level outer branch with the new growth reaching up.
            pitch = (k % 2 == 0) ? rng.range (0.53f * u::rad, 1.20f * u::rad)
                                 : rng.range (-0.14f * u::rad, 0.40f * u::rad);
          } else if (bp.species == ForestSpecies::Oak) {
            pitch = rng.range (-0.28f * u::rad, 1.18f * u::rad);
          } else if (is_fell) {
            pitch = rng.range (-0.20f * u::rad, 0.85f * u::rad);
          } else {
            // Silver birch: graceful fan of upward, outward, and weeping
            // sprays.
            pitch = (k % 3 == 0) ? rng.range (0.45f * u::rad, 0.98f * u::rad)
                                 : rng.range (-0.42f * u::rad, 0.42f * u::rad);
          }
          const scale_factor_t cp = cos (pitch) * scale_factor[one];
          const scale_factor_t sp = sin (pitch) * scale_factor[one];
          const direction_t along_dir = safe_direction (
            direction_value (horiz) * cp.numerical_value_in (one) +
            direction_value (up_dir) * sp.numerical_value_in (one));
          const direction_t cup0 = safe_direction (
            cross (direction_value (along_dir), direction_value (side0)));
          const radians_t roll =
            is_pine ? rng.range (-0.77f * u::rad, 0.77f * u::rad)
                    : rng.range (-0.95f * u::rad, 0.95f * u::rad);
          const scale_factor_t cr_r = cos (roll) * scale_factor[one];
          const scale_factor_t sr_r = sin (roll) * scale_factor[one];
          const direction_t across_dir = safe_direction (
            direction_value (side0) * cr_r.numerical_value_in (one) +
            direction_value (cup0) * sr_r.numerical_value_in (one));
          const direction_t cup_dir = safe_direction (
            direction_value (cup0) * cr_r.numerical_value_in (one) -
            direction_value (side0) * sr_r.numerical_value_in (one));

          const meters_t mean_xz = (rx + rz) * 0.5f;
          const meters_t card_len =
            (is_spruce ? ry * 1.81f
                       : (is_pine ? mean_xz * 1.92f : (mean_xz + ry) * 1.02f)) *
            rng.range (0.86f * scale_factor[one], 1.18f * scale_factor[one])
              .numerical_value_in (one);
          const meters_t card_wid =
            (is_spruce ? mean_xz * 2.10f
                       : (is_pine ? mean_xz * 1.86f : mean_xz * 1.98f)) *
            rng.range (0.86f * scale_factor[one], 1.16f * scale_factor[one])
              .numerical_value_in (one);
          const meters_t jitter_r = mean_xz * 0.28f;
          const meters_t jitter_y = ry * (is_spruce ? 0.09f : 0.28f);
          // Centre the upright sprays on their whorls. Extending
          // them as far as a birch fan piles all three tips together.
          const meters_t back = card_len * (is_spruce ? 0.50f : 0.26f);
          const position_t base = offset_point (
            pf.centre,
            along (along_dir, -back) +
              along (horiz, rng.range (-jitter_r, jitter_r)) +
              make_displacement (
                0.0f * u::m, rng.range (-jitter_y, jitter_y), 0.0f * u::m));

          const meters_t camber = card_wid * (is_pine ? 0.11f : 0.15f);
          const meters_t droop =
            is_pine
              ? card_len * 0.05f
              : (is_spruce
                   ? 0.0f * u::m
                   : card_len *
                       (0.10f + 0.26f * pf.droop.numerical_value_in (one)));
          const proportion_t seed_var = clamp_share (
            (pf.clump_seed.numerical_value_in (one) +
             rng.range (-0.09f * scale_factor[one], 0.09f * scale_factor[one])
               .numerical_value_in (one)) *
              proportion[one],
            zero_share,
            whole_share);
          const std::uint32_t tile_x =
            std::uint32_t ((puff_index + std::size_t (k)) % tiles);
          const bool flip_u = (((puff_index ^ std::size_t (k)) & 1u) != 0u);
          emit_curved_card (base,
                            along_dir,
                            across_dir,
                            cup_dir,
                            card_wid,
                            card_len,
                            camber,
                            droop,
                            tile_x,
                            tile_y,
                            flip_u,
                            seed_var,
                            pf.flutter,
                            puff_index,
                            (is_pine ? 0.72f : 0.68f) * blend_weight[one]);
        }
      }

      // Replaces hero-tier solid spruce frond tubes with 3 layered sweeping
      // comb-like botanical spruce bough cards (1 arched upper fan following
      // the exact droop+upturn spine + 2 angled drooping side curtain sprays).
      void emit_spruce_frond_cards (const SpruceFrondSpec& fr,
                                    std::size_t frond_index,
                                    std::size_t owner_tag,
                                    scale_factor_t width_boost) {
        const direction_t dir = horizontal_direction (fr.azimuth);
        const direction_t side = unit_direction (
          Vec3 (-direction_value (dir)[2], 0.0f, direction_value (dir)[0]));
        const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const meters_t width =
          fr.width * width_boost.numerical_value_in (one) * 2.42f;
        const std::uint32_t tile_y = foliage_atlas_row (ForestSpecies::Conifer);
        constexpr proportion_t inset =
          (2.0f / (foliage_tile * foliage_grid)) * proportion[one];

        auto spine = [&] (proportion_t t) -> position_t {
          const proportion_t tc = clamp_share (t, zero_share, whole_share);
          const meters_t dip =
            -fr.droop *
            sin (share_power (tc, 0.82f).numerical_value_in (one) * half_turn);
          const meters_t lift =
            fr.upturn * share_power (tc, 2.3f).numerical_value_in (one);
          return offset_point (
            fr.attach,
            along (dir, fr.length * t.numerical_value_in (one)) +
              along (up, dip + lift));
        };

        auto emit_spruce_v = [&] (const position_t& p,
                                  const direction_t& local_n,
                                  proportion_t t,
                                  proportion_t au,
                                  proportion_t av,
                                  proportion_t seed_v) {
          const displacement_t env_disp =
            displacement_between (bp.crown_core, p) +
            along (up, bp.profile.reference_crown_radius * 0.28f);
          const direction_t env_n = direction_of (env_disp);
          const direction_t n =
            blend_directions (local_n, env_n, 0.48f * blend_weight[one]);
          const proportion_t ao = volumetric_ao (p, n, bp, owner_tag, true);
          const proportion_t flut =
            (fr.flutter.numerical_value_in (one) *
             (0.25f + 0.75f * t.numerical_value_in (one))) *
            proportion[one];
          // New outer needles are paler. Fold that gradient into
          // the clump tint shared by the card and the reduced tiers.
          const proportion_t tint =
            clamp_share (0.62f * seed_v + 0.55f * t, zero_share, whole_share);
          return emit_card_vertex (p, n, ao, tint, au, av, flut);
        };

        // 1. Main sweeping 3x3 arched spruce bough pad following the exact
        // droop-and-upturn spine (9 vertices, 8 triangles).
        {
          const std::uint32_t tx = std::uint32_t (frond_index % foliage_grid);
          const bool flip = (frond_index & 1u) != 0u;
          const proportion_t u0_raw =
            (float (tx) / foliage_grid) * proportion[one] + inset;
          const proportion_t u1_raw =
            (float (tx + 1u) / foliage_grid) * proportion[one] - inset;
          const proportion_t u0 = flip ? u1_raw : u0_raw;
          const proportion_t u1 = flip ? u0_raw : u1_raw;
          const proportion_t um = (u0 + u1) * 0.5f;
          const proportion_t v0 =
            (float (tile_y) / foliage_grid) * proportion[one] + inset;
          const proportion_t v1 =
            (float (tile_y + 1u) / foliage_grid) * proportion[one] - inset;
          const proportion_t vm = (v0 + v1) * 0.5f;

          const std::array<proportion_t, 3> ts {
            0.04f * proportion[one],
            0.52f * proportion[one],
            1.04f * proportion[one],
          };
          const std::array<proportion_t, 3> vs { v0, vm, v1 };
          const std::array<scale_factor_t, 3> w_env {
            0.78f * scale_factor[one],
            1.12f * scale_factor[one],
            0.88f * scale_factor[one],
          };
          std::array<std::array<std::uint32_t, 3>, 3> grid {};
          for (int r = 0; r < 3; ++r) {
            const position_t c = spine (ts[r]);
            const meters_t hw =
              width * 0.52f * w_env[r].numerical_value_in (one);
            const meters_t arch = fr.thickness * (0.42f + 0.22f * (r == 1));
            const meters_t edge_dip = -fr.thickness * 0.30f;
            grid[r][0] = emit_spruce_v (
              offset_point (c, along (side, -hw) + along (up, edge_dip)),
              safe_direction (direction_value (side) * -0.52f +
                              direction_value (up) * 0.78f +
                              direction_value (dir) * 0.34f),
              ts[r],
              u0,
              vs[r],
              fr.clump_seed);
            grid[r][1] =
              emit_spruce_v (offset_point (c, along (up, arch)),
                             safe_direction (direction_value (up) * 0.88f +
                                             direction_value (dir) * 0.44f),
                             ts[r],
                             um,
                             vs[r],
                             fr.clump_seed);
            grid[r][2] = emit_spruce_v (
              offset_point (c, along (side, hw) + along (up, edge_dip)),
              safe_direction (direction_value (side) * 0.52f +
                              direction_value (up) * 0.78f +
                              direction_value (dir) * 0.34f),
              ts[r],
              u1,
              vs[r],
              fr.clump_seed);
          }
          const displacement_t up_out = along (up, 1.0f * u::m);
          for (int r = 0; r < 2; ++r) {
            for (int col = 0; col < 2; ++col) {
              const std::uint32_t a = grid[r][col];
              const std::uint32_t b = grid[r][col + 1];
              const std::uint32_t c = grid[r + 1][col];
              const std::uint32_t d = grid[r + 1][col + 1];
              tri (a, b, c, up_out);
              tri (b, d, c, up_out);
            }
          }
          // A single tapered fan on the arched pad, accompanied by
          // the hanging wing retained by emit_curved_card.
          const int end = frond_index % 2 == 0 ? 2 : 0;
          boughs.insert (boughs.end (),
                         { grid[end][1], grid[1][0], grid[1][2] });
        }

        // 2 & 3. Two angled drooping side curtain sprays giving full vertical
        // thickness and ragged hanging shoots from side and low angles.
        // The two hanging fans reach different stations along the bough.
        // Leave the very tips of the upward-curving leader exposed.
        const position_t start = spine (0.09f * proportion[one]);
        for (int wing = 0; wing < 2; ++wing) {
          const proportion_t size =
            wing == 0 ? fr.clump_seed : whole_share - fr.clump_seed;
          const position_t end =
            spine (0.70f * proportion[one] + size * 0.285f);
          const displacement_t span = displacement_between (start, end);
          const meters_t seg_len = length_of (span);
          if (seg_len < 0.08f * u::m)
            continue;
          const direction_t along_d = direction_of (span);
          const direction_t cup_base = safe_direction (
            cross (direction_value (along_d), direction_value (side)));
          const scale_factor_t sign =
            (wing == 0 ? 1.0f : -1.0f) * scale_factor[one];
          const radians_t roll =
            (sign.numerical_value_in (one) * 0.96f) * u::rad;
          const scale_factor_t cr_r = cos (roll) * scale_factor[one];
          const scale_factor_t sr_r = sin (roll) * scale_factor[one];
          const direction_t across_d = safe_direction (
            direction_value (side) * cr_r.numerical_value_in (one) +
            direction_value (cup_base) * sr_r.numerical_value_in (one));
          const direction_t cup_d = safe_direction (
            direction_value (cup_base) * cr_r.numerical_value_in (one) -
            direction_value (side) * sr_r.numerical_value_in (one));
          const position_t wing_base = offset_point (
            start,
            along (side, width * (0.14f * sign.numerical_value_in (one))) +
              along (up, -fr.thickness * 0.16f));
          const std::uint32_t tx = std::uint32_t (
            (frond_index + std::size_t (wing + 1)) % foliage_grid);
          const proportion_t seed_w =
            clamp_share ((fr.clump_seed.numerical_value_in (one) +
                          sign.numerical_value_in (one) * 0.05f) *
                           proportion[one],
                         zero_share,
                         whole_share);
          emit_curved_card (wing_base,
                            along_d,
                            across_d,
                            cup_d,
                            width * 0.87f,
                            seg_len * 1.04f,
                            fr.thickness * 0.28f,
                            fr.droop * 0.53f,
                            tx,
                            tile_y,
                            wing == 1,
                            seed_w,
                            fr.flutter,
                            owner_tag,
                            0.60f * blend_weight[one]);
        }
      }

      position_t bough_spine (const SpruceFrondSpec& fr, proportion_t t) {
        const auto f = std::clamp (t.numerical_value_in (one), 0.0f, 1.0f);
        const meters_t dip = -fr.droop * sin (cr::pow (f, 0.82f) * half_turn);
        const meters_t lift = fr.upturn * cr::pow (f, 2.3f);
        return offset_point (
          fr.attach,
          along (horizontal_direction (fr.azimuth),
                 fr.length * t.numerical_value_in (one)) +
            make_displacement (0.0f * u::m, dip + lift, 0.0f * u::m));
      }

      // The bare axis of a bough, as thick as a wrist at the trunk of an
      // old tree and a pencil at the tip.
      void emit_bough_axis (const SpruceFrondSpec& fr) {
        StemSpec axis {};
        axis.part = TreePart::branch;
        axis.radial = RadialFrame::crown_radius;
        const bool on_trunk =
          length_of (make_displacement (position_value (fr.attach)[0] * u::m,
                                        0.0f * u::m,
                                        position_value (fr.attach)[2] * u::m)) <
          0.01f * u::m;
        axis.has_collar =
          on_trunk && height_of (fr.attach) < 0.34f * bp.crown_y1;
        axis.parent_axis_pt = fr.attach;
        axis.parent_radius = bp.trunk_radius * 0.78f;
        axis.collar_flare = 0.84f * scale_factor[one];
        axis.ring_phase = fr.clump_seed.numerical_value_in (one) * tau;
        const meters_t base = 0.004f * u::m + fr.length * 0.0125f;
        for (const auto t : { 0.0f, 0.16f, 0.36f, 0.58f, 0.80f, 0.97f })
          axis.nodes.push_back ({ bough_spine (fr, t * proportion[one]),
                                  base * (1.0f - 0.86f * t),
                                  fr.flutter * (0.10f + 0.80f * t) });
        emit_stem (axis, 2);
      }

      // A side shoot every couple of hand widths, alternating left and
      // right and shortening to the tip, each with its own needles. Older
      // twigs hang in a curtain below, in the shade of the rest.
      void emit_close_bough (const SpruceFrondSpec& fr,
                             std::size_t frond_index,
                             std::size_t owner_tag) {
        const auto up = Vec3 (0.0f, 1.0f, 0.0f);
        const auto ahead = direction_value (horizontal_direction (fr.azimuth));
        const auto side = Vec3 (-ahead[2], 0.0f, ahead[0]);
        const auto age = 1.0f - fr.clump_seed.numerical_value_in (one);
        Rng rng (0x5b1du ^ std::uint32_t (frond_index * 2654435761u) ^
                 std::uint32_t (age * 65535.0f) * 40503u);
        const auto vary = [&] (auto lo, auto hi) {
          return rng.range (lo * scale_factor[one], hi * scale_factor[one])
            .numerical_value_in (one);
        };
        const auto heading_at = [&] (proportion_t t) {
          return direction_value (direction_of (displacement_between (
            bough_spine (fr, t - 0.05f * proportion[one]),
            bough_spine (fr, t + 0.05f * proportion[one]))));
        };
        const auto spray = [&] (const position_t& base,
                                const auto& out,
                                const auto& across,
                                meters_t length,
                                scale_factor_t breadth,
                                meters_t droop,
                                proportion_t station,
                                proportion_t exposure,
                                bool comb = false) {
          const auto t = station.numerical_value_in (one);
          const direction_t along_d = safe_direction (out);
          const direction_t across_d =
            safe_direction (across - direction_value (along_d) *
                                       dot (across, direction_value (along_d)));
          auto cup =
            cross (direction_value (across_d), direction_value (along_d));
          if (cup[1] < 0.0f)
            cup = cup * -1.0f;
          const meters_t width = length * breadth.numerical_value_in (one);
          const auto tile = rng.next_u32 () % tiles;
          const auto row = comb ? comb_row : rng.next_u32 () % comb_row;
          emit_curved_card (base,
                            along_d,
                            across_d,
                            safe_direction (cup),
                            width,
                            length,
                            width * 0.13f,
                            droop,
                            tile,
                            row,
                            (rng.next_u32 () & 1u) != 0u,
                            clamp_share ((0.62f * (1.0f - age) + 0.42f * t +
                                          vary (-0.10f, 0.16f)) *
                                           proportion[one],
                                         zero_share,
                                         whole_share),
                            fr.flutter * (0.30f + 0.70f * t),
                            owner_tag,
                            0.42f * blend_weight[one],
                            exposure);
        };

        const int nodes =
          std::clamp (int (meters_value (fr.length) / 0.20f), 4, 14);
        for (int i = 0; i < nodes; ++i) {
          for (const int hand : { -1, 1 }) {
            const auto t = 0.11f + 0.85f *
                                     (float (i) + (hand > 0 ? 0.5f : 0.0f) +
                                      vary (-0.18f, 0.18f)) /
                                     float (nodes);
            const auto taper =
              std::min (1.0f, 0.50f + 2.1f * t) * cr::pow (1.07f - t, 0.62f);
            const meters_t length =
              fr.width * (1.58f * taper * vary (0.76f, 1.16f));
            const radians_t splay =
              (1.02f - 0.40f * t + vary (-0.12f, 0.12f)) * u::rad;
            const auto way = heading_at (t * proportion[one]);
            // Flat sprays would be edge-on to anyone below them. The side
            // twigs of an old bough hang from it and turn a face.
            const auto hang_down = age * (1.0f - 0.72f * t);
            const auto roll = (rng.next_u32 () & 1u ? 1.0f : -1.0f) *
                              vary (0.24f, 0.62f + 0.55f * hang_down);
            const auto out =
              way * cos (splay) + side * (float (hand) * sin (splay)) +
              up *
                (0.20f * t - 0.08f - 0.72f * hang_down + vary (-0.14f, 0.12f));
            const auto across = cross (up, out) + up * roll;
            const position_t base = bough_spine (fr, t * proportion[one]);
            spray (base,
                   out,
                   across,
                   length,
                   0.60f * scale_factor[one],
                   length * (0.10f + 0.26f * age * (1.0f - 0.6f * t)),
                   t * proportion[one],
                   (0.80f + 0.20f * t) * proportion[one]);

            // Combs of older twigs under the axis and under its arms.
            const bool arm = ((i + (hand > 0 ? 1 : 0)) & 1) == 0;
            const auto swing = vary (-0.5f, 0.5f);
            const position_t hook =
              arm ? offset_point (base,
                                  along (safe_direction (out),
                                         length * vary (0.24f, 0.52f)))
                  : base;
            const meters_t hang =
              std::min (0.60f * u::m, fr.length * 0.24f) *
              (vary (0.62f, 1.18f) * (1.0f - 0.45f * t) * (0.70f + 0.5f * age));
            spray (hook,
                   up * -0.90f + way * 0.38f + side * (0.42f * swing),
                   way * 0.80f + side * (swing + 0.3f * float (hand)),
                   hang,
                   0.72f * scale_factor[one],
                   0.0f * u::m,
                   0.6f * t * proportion[one],
                   0.70f * proportion[one],
                   true);
          }
        }
        // The leader carries on in two crossed sprays.
        for (const radians_t roll : { 0.45f * u::rad, -0.95f * u::rad }) {
          const auto way = heading_at (0.95f * proportion[one]);
          spray (bough_spine (fr, 0.90f * proportion[one]),
                 way,
                 side * cos (roll) + up * sin (roll),
                 std::min (0.62f * u::m, fr.length * 0.27f),
                 0.62f * scale_factor[one],
                 0.0f * u::m,
                 whole_share,
                 whole_share);
        }
      }

      // Returns the number of wood indices, like emit_tier.
      std::uint32_t emit_close_spruce () {
        const std::uint32_t start = std::uint32_t (lib.indices.size ());
        for (const StemSpec& stem : bp.stems)
          if (stem.is_root || stem.part == TreePart::trunk)
            emit_stem (stem, 2);
        for (const SpruceFrondSpec& fr : bp.fronds)
          emit_bough_axis (fr);
        const std::uint32_t wood_count =
          std::uint32_t (lib.indices.size ()) - start;
        for (std::size_t i = 0; i < bp.puffs.size (); ++i)
          emit_puff_cards (bp.puffs[i], i, unit_scale);
        for (std::size_t i = 0; i < bp.fronds.size (); ++i)
          emit_close_bough (bp.fronds[i], i, bp.puffs.size () + i);
        return wood_count;
      }

      // A narrow base and broad shoulders around a recessed stalk. The
      // opaque pass lights the skin with smooth normals, without a card.
      void emit_apple (const Apple& fruit) {
        constexpr int sides = 8;
        const auto up = unit_direction (Vec3 (0, 1, 0));
        auto vertex =
          [&] (displacement_t d, direction_t n, proportion_t blush) {
            return emit (offset_point (fruit.centre, d),
                         n,
                         0.92f * proportion[one],
                         blush.numerical_value_in (one),
                         zero_share,
                         0.36f * proportion[one],
                         TreePart::fruit,
                         RadialFrame::crown_radius);
          };
        const auto r = fruit.radius;
        const auto top = vertex (along (up, r * 0.71f), up, fruit.blush);
        const auto bottom = vertex (along (up, -r * 0.84f),
                                    unit_direction (Vec3 (0, -1, 0)),
                                    fruit.blush);
        auto face = [&] (auto a, auto b, auto c) {
          tri (a, b, c, centroid_offset (a, b, c, fruit.centre));
        };
        for (int i = 0; i < sides; ++i) {
          const auto dir =
            horizontal_direction (quantity_cast<heading> (tau * i / sides));
          const auto blush =
            fruit.blush * (0.78f + 0.22f * direction_value (dir)[0]);
          vertex (along (dir, r * 0.63f) + along (up, r * 0.85f),
                  blend_directions (dir, up, 0.64f * blend_weight[one]),
                  blush);
          vertex (along (dir, r) + along (up, r * 0.15f), dir, blush);
          vertex (along (dir, r * 0.71f) - along (up, r * 0.65f),
                  blend_directions (dir,
                                    unit_direction (Vec3 (0, -1, 0)),
                                    0.51f * blend_weight[one]),
                  blush);
        }
        for (int i = 0; i < sides; ++i) {
          const auto shoulder = bottom + 1 + 3 * i;
          const auto next = bottom + 1 + 3 * ((i + 1) % sides);
          face (top, shoulder, next);
          for (int k : { 0, 1 }) {
            face (shoulder + k, next + k, next + k + 1);
            face (shoulder + k, shoulder + k + 1, next + k + 1);
          }
          face (bottom, shoulder + 2, next + 2);
        }
      }

      std::uint32_t emit_tier (int detail) {
        const std::uint32_t start = std::uint32_t (lib.indices.size ());
        for (const StemSpec& stem : bp.stems)
          if (detail >= int (stem.min_tier))
            emit_stem (stem, detail);
        if (detail == 2)
          for (const auto& apple : bp.apples)
            emit_apple (apple);
        const std::uint32_t wood_count =
          std::uint32_t (lib.indices.size ()) - start;

        const std::size_t keep_puffs =
          std::min (bp.puff_counts[detail], bp.puffs.size ());
        for (std::size_t i = 0; i < keep_puffs; ++i) {
          if (detail == 2) {
            const auto start = boughs.size ();
            emit_puff_cards (bp.puffs[i], i, bp.puff_boosts[detail]);
            fold_sprays (start);
          } else
            emit_puff (bp.puffs[i], i, bp.puff_boosts[detail], detail);
        }

        const std::size_t keep_fronds =
          std::min (bp.frond_counts[detail], bp.fronds.size ());
        const int stations = detail == 2 ? 5 : (detail == 1 ? 2 : 1);
        const bool rich_section = (detail == 2);
        for (std::size_t i = 0; i < keep_fronds; ++i) {
          if (detail == 2) {
            const auto start = boughs.size ();
            emit_spruce_frond_cards (bp.fronds[i],
                                     i,
                                     bp.puffs.size () + i,
                                     bp.frond_width_boosts[detail]);
            fold_sprays (start);
          } else
            emit_spruce_frond (bp.fronds[i],
                               bp.puffs.size () + i,
                               bp.frond_width_boosts[detail],
                               bp.frond_thick_boosts[detail],
                               stations,
                               rich_section);
        }
        return wood_count;
      }
    };
  }

  TreeSpeciesProfile tree_species_profile (ForestSpecies species) {
    switch (species) {
    case ForestSpecies::Broadleaf:
      return { 18.0f * u::m,
               3.6f * u::m,
               0.0085f * proportion[one],
               0.44f * proportion[one] };
    case ForestSpecies::Conifer:
      return { 24.0f * u::m,
               3.1f * u::m,
               0.0078f * proportion[one],
               0.11f * proportion[one] };
    case ForestSpecies::Pine:
      return { 20.0f * u::m,
               4.2f * u::m,
               0.0085f * proportion[one],
               0.56f * proportion[one] };
    case ForestSpecies::FellBirch:
      return { 4.8f * u::m,
               2.5f * u::m,
               0.014f * proportion[one],
               0.16f * proportion[one] };
    case ForestSpecies::Snag:
      return { 16.0f * u::m,
               2.2f * u::m,
               0.0078f * proportion[one],
               0.30f * proportion[one] };
    case ForestSpecies::Oak:
      return { 18.0f * u::m,
               8.4f * u::m,
               0.026f * proportion[one],
               0.26f * proportion[one] };
    case ForestSpecies::Apple:
      return { 4.5f * u::m,
               3.0f * u::m,
               0.038f * proportion[one],
               0.31f * proportion[one] };
    }
    throw std::invalid_argument ("render: unknown ForestSpecies");
  }

  TreeArchetypeLibrary build_tree_archetypes (std::uint32_t variants,
                                              std::uint32_t tiers) {
    TreeArchetypeLibrary lib;
    lib.variants = variants;
    lib.tiers = tiers;
    lib.vertices.reserve (170000);
    lib.indices.reserve (560000);
    lib.slices.resize (std::size_t (forest_species_count) * variants * tiers);
    lib.roots.resize (std::size_t (forest_species_count) * variants);

    for (const ForestSpecies species : all_species) {
      for (std::uint32_t v = 0; v < variants; ++v) {
        const TreeBlueprint blueprint = plan_species (species, v);
        auto& root = lib.roots[std::size_t (species) * variants + v];
        root.radius = blueprint.trunk_radius;
        for (const auto& stem : blueprint.stems)
          if (stem.is_root)
            for (std::size_t i = 1; i < stem.nodes.size (); ++i) {
              const auto& a = stem.nodes[i - 1];
              const auto& b = stem.nodes[i];
              root.segments.push_back ({ a.pos, b.pos, a.radius, b.radius });
            }
        for (std::uint32_t t = 0; t < tiers; ++t) {
          const std::size_t cls =
            (std::size_t (species) * variants + v) * tiers + t;
          const std::uint32_t first = std::uint32_t (lib.indices.size ());
          MeshEmitter emitter { lib, blueprint, {}, {}, {} };
          emitter.positions.resize (lib.vertices.size (), origin_point ());
          const int detail = tiers <= 1 ? 2 : int (t * 2u / (tiers - 1u));
          const std::uint32_t wood_count = emitter.emit_tier (detail);
          lib.slices[cls] = { first,
                              std::uint32_t (lib.indices.size ()) - first,
                              wood_count };
          if (t + 1 == tiers) {
            const auto wood = lib.slices[cls - t];
            auto add_slice = [&] (auto& slices, auto& foliage) {
              const auto trunk = lib.indices.begin () + wood.first_index;
              foliage.insert (
                foliage.begin (), trunk, trunk + wood.wood_index_count);
              slices.push_back ({ std::uint32_t (lib.indices.size ()),
                                  std::uint32_t (foliage.size ()),
                                  wood.wood_index_count });
              lib.indices.insert (
                lib.indices.end (), foliage.begin (), foliage.end ());
            };
            add_slice (lib.boughs, emitter.boughs);
            add_slice (lib.crowns, emitter.crowns);
            if (species == ForestSpecies::Conifer) {
              const auto near = std::uint32_t (lib.indices.size ());
              MeshEmitter close { lib, blueprint, {}, {}, {}, shoot_grid };
              close.positions.resize (lib.vertices.size (), origin_point ());
              const auto wood = close.emit_close_spruce ();
              lib.close.push_back (
                { near, std::uint32_t (lib.indices.size ()) - near, wood });
            } else
              lib.close.push_back (lib.slices[cls]);
          }
        }
      }
    }
    return lib;
  }
}
