// The forest: its trees' records and the stand's rasters splatted from
// them, the cull that sorts the trees into their classes' indirect draws
// for the camera and the sun, the trunks and crowns drawn from those, and
// the leaves drifting down where the crowns have turned.

#include <moppe/environment.hh>
#include <moppe/nhal/shader_units.hh>
#include <moppe/parallel.hh>
#include <moppe/render/crown_atlas.hh>
#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/render/tree_voxels.hh>
#include <moppe/renderer/world/forest_pass.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace moppe::nhal::world {
  namespace {
    // Append a spare argument for reservations after the draw list.
    // The camera uses its first word for cross-fade partners, the
    // stand uses one word per ring. Neither is issued as a draw.
    constexpr auto camera_arg_slots =
      2 * forest_classes + forest_shadow_classes + 1;
    constexpr auto stand_arg_slots = stand_brick_rings + 1;
    static_assert (sizeof (DrawIndexedIndirectArgs) ==
                   5 * sizeof (std::uint32_t));
    static_assert (stand_brick_rings <= 5);

    enum class ForestBrickMode : std::uint8_t {
      off = 0,     // Default, folded boughs and reduced crowns
      far = 1,     // Voxel trees in tiers 1 and 0
      mid_far = 2, // Fine 8x16x8 bricks for tier 2 + coarse for tiers 0 & 1
      only = 3,    // Voxel trees even at the camera
    };

    ForestBrickMode forest_brick_mode () {
      const char* env = moppe::environment ("MOPPE_FOREST_BRICKS");
      if (!env || !*env)
        return ForestBrickMode::off;
      if (std::strcmp (env, "0") == 0 || std::strcmp (env, "off") == 0)
        return ForestBrickMode::off;
      if (std::strcmp (env, "far") == 0 || std::strcmp (env, "1") == 0 ||
          std::strcmp (env, "on") == 0)
        return ForestBrickMode::far;
      if (std::strcmp (env, "fine") == 0 || std::strcmp (env, "mid") == 0)
        return ForestBrickMode::mid_far;
      if (std::strcmp (env, "only") == 0 || std::strcmp (env, "all") == 0)
        return ForestBrickMode::only;
      return ForestBrickMode::off;
    }

    bool tier_uses_bricks (ForestBrickMode mode, std::uint32_t dt) {
      switch (mode) {
      case ForestBrickMode::off:
        return false;
      case ForestBrickMode::far:
        return dt <= 1u;
      case ForestBrickMode::mid_far:
        return dt <= 2u;
      case ForestBrickMode::only:
        return true;
      }
      return false;
    }

    bool tier_uses_fine_bricks (std::uint32_t dt) {
      return dt >= 2u;
    }

    enum class StandBrickMode : std::uint8_t {
      off = 0,  // Legacy far_canopy ray-marcher + far_canopy_macro
      on = 1,   // Overlapping crowns with 4x4x4 occupancy, then macro
      only = 2, // Skip far_canopy_macro for debugging
    };

    StandBrickMode stand_brick_mode () {
      const char* env = moppe::environment ("MOPPE_STAND_BRICKS");
      if (!env || !*env)
        return StandBrickMode::on;
      if (std::strcmp (env, "0") == 0 || std::strcmp (env, "off") == 0)
        return StandBrickMode::off;
      if (std::strcmp (env, "only") == 0 || std::strcmp (env, "debug") == 0)
        return StandBrickMode::only;
      return StandBrickMode::on;
    }
  }

  ForestPass::ForestPass (core::FrameContext& frame, core::ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();
    const RenderPipelineDesc caster = core::shadow_caster ();

    RenderPipelineDesc forest = scene;
    forest.program = &shaders::forest::program;
    forest.vertex = s.forest[0];
    forest.fragment = s.forest[1];
    forest.cull = Cull::none;
    forest.label = "forest cards";
    m_draw = device.create_render_pipeline (forest);

    RenderPipelineDesc forest_wood = scene;
    forest_wood.program = &shaders::forest_wood::program;
    forest_wood.vertex = s.forest_wood[0];
    forest_wood.fragment = s.forest_wood[1];
    forest_wood.label = "forest wood";
    m_draw_wood = device.create_render_pipeline (forest_wood);

    RenderPipelineDesc forest_opaque = scene;
    forest_opaque.program = &shaders::forest_opaque::program;
    forest_opaque.vertex = s.forest_opaque[0];
    forest_opaque.fragment = s.forest_opaque[1];
    forest_opaque.label = "forest boughs";
    forest_opaque.cull = Cull::none;
    m_draw_opaque = device.create_render_pipeline (forest_opaque);

    RenderPipelineDesc forest_handoff = scene;
    forest_handoff.program = &shaders::forest_handoff::program;
    forest_handoff.vertex = s.forest_handoff[0];
    forest_handoff.fragment = s.forest_handoff[1];
    forest_handoff.cull = Cull::none;
    forest_handoff.label = "forest handoff";
    m_draw_handoff = device.create_render_pipeline (forest_handoff);

    if (forest_brick_mode () != ForestBrickMode::off) {
      RenderPipelineDesc bricks = scene;
      bricks.program = &shaders::forest_bricks::program;
      bricks.vertex = s.forest_bricks[0];
      bricks.fragment = s.forest_bricks[1];
      bricks.cull = Cull::back;
      bricks.label = "forest voxel bricks";
      m_draw_bricks = device.create_render_pipeline (bricks);
    }

    {
      // One prism for an individual tree, then one quad per column
      // in the distant stand. Both draws address vertices from zero.
      std::array<std::uint16_t, brick_prism_indices + stand_crown_indices>
        indices { 0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5, 0, 5, 6, 0, 6, 1 };
      auto out = indices.begin () + brick_prism_indices;
      for (int i = 0; i < 16; ++i) {
        for (const int k : { 0, 1, 2, 2, 1, 3 })
          *out++ = std::uint16_t (i * 4 + k);
      }
      m_brick_indices = device.create_buffer (
        { .size = sizeof indices, .label = "forest bricks" },
        std::as_bytes (std::span (indices)));
    }

    RenderPipelineDesc root_ao = scene;
    root_ao.program = &shaders::forest_root_ao::program;
    root_ao.vertex = s.forest_root_ao[0];
    root_ao.fragment = s.forest_root_ao[1];
    root_ao.cull = Cull::none;
    root_ao.depth_write = false;
    root_ao.blend[0] = Blend::alpha;
    root_ao.label = "forest root ao";
    m_root_ao = device.create_render_pipeline (root_ao);

    {
      // 4x4 quads (5x5 vertices = 96 indices) conforming to ground height
      // under each hero and mid-range tree for soft root-collar contact AO.
      std::array<std::uint16_t, root_ao_indices> grid {};
      std::size_t out = 0;
      for (std::uint16_t gz = 0; gz < 4; ++gz) {
        for (std::uint16_t gx = 0; gx < 4; ++gx) {
          const std::uint16_t a = gz * 5 + gx;
          const std::uint16_t b = a + 1;
          const std::uint16_t c = a + 5;
          const std::uint16_t d = c + 1;
          grid[out++] = a;
          grid[out++] = c;
          grid[out++] = b;
          grid[out++] = b;
          grid[out++] = c;
          grid[out++] = d;
        }
      }
      m_root_ao_indices = device.create_buffer (
        { .size = sizeof grid, .label = "forest root ao grid" },
        std::as_bytes (std::span (grid)));
    }

    m_cull = device.create_compute_pipeline (
      { &shaders::forest_cull::program, s.forest_cull, "forest culling" });

    RenderPipelineDesc tree_caster = caster;
    tree_caster.program = &shaders::forest_shadow::program;
    tree_caster.vertex = s.forest_shadow[0];
    tree_caster.cull = Cull::none;
    tree_caster.label = "forest shadow";
    m_shadow_pipeline = device.create_render_pipeline (tree_caster);

    RenderPipelineDesc far_tree_caster = caster;
    far_tree_caster.program = &shaders::forest_far_shadow::program;
    far_tree_caster.vertex = s.forest_far_shadow[0];
    far_tree_caster.cull = Cull::none;
    far_tree_caster.label = "far forest shadow";
    m_far_shadow = device.create_render_pipeline (far_tree_caster);

    {
      // The far casters' double cone: six faces up to the top (vertex 0)
      // and six down to the base (1) from the ring (2 to 7).
      std::array<std::uint16_t, far_tree_indices> cone {};
      for (std::uint16_t side = 0; side < 6; ++side) {
        const std::uint16_t a = 2 + side, b = 2 + (side + 1) % 6;
        const std::array<std::uint16_t, 6> faces { 0, a, b, 1, b, a };
        std::copy (faces.begin (), faces.end (), cone.begin () + 6 * side);
      }
      m_far_indices = device.create_buffer (
        { .size = sizeof cone, .label = "far tree shadow cone" },
        std::as_bytes (std::span (cone)));
    }

    RenderPipelineDesc leaves = scene;
    leaves.program = &shaders::leaves::program;
    leaves.vertex = s.leaves[0];
    leaves.fragment = s.leaves[1];
    leaves.cull = Cull::none;
    leaves.label = "falling leaves";
    m_leaves = device.create_render_pipeline (leaves);

    RenderPipelineDesc canopy = scene;
    canopy.program = &shaders::far_canopy::program;
    canopy.vertex = s.far_canopy[0];
    canopy.fragment = s.far_canopy[1];
    canopy.topology = Topology::triangle_strip;
    canopy.label = "far canopy";
    m_canopy = device.create_render_pipeline (canopy);

    RenderPipelineDesc canopy_macro = canopy;
    canopy_macro.program = &shaders::far_canopy_macro::program;
    canopy_macro.vertex = s.far_canopy_macro[0];
    canopy_macro.fragment = s.far_canopy_macro[1];
    canopy_macro.label = "far canopy macro";
    m_canopy_macro = device.create_render_pipeline (canopy_macro);

    m_stand_cull =
      device.create_compute_pipeline ({ &shaders::stand_brick_cull::program,
                                        s.stand_brick_cull,
                                        "stand brick culling" });

    RenderPipelineDesc stand_bricks = scene;
    stand_bricks.program = &shaders::stand_bricks::program;
    stand_bricks.vertex = s.stand_bricks[0];
    stand_bricks.fragment = s.stand_bricks[1];
    stand_bricks.cull = Cull::none;
    stand_bricks.label = "stand voxel bricks";
    m_draw_stand_bricks = device.create_render_pipeline (stand_bricks);

    m_stand_bricks =
      device.create_buffer ({ .size = std::size_t (max_stand_bricks) * 64u,
                              .usage = buffer_storage_write,
                              .label = "stand voxel bricks" });
    m_stand_arguments = device.create_buffer (
      { .size = stand_arg_slots * sizeof (DrawIndexedIndirectArgs),
        .usage = buffer_storage_write | buffer_indirect,
        .label = "stand brick draws" });

    ensure_crown_atlas ();
    ensure_foliage_atlas ();
  }

  void ForestPass::ensure_foliage_atlas () {
    if (m_foliage_atlas && m_foliage_normal)
      return;
    Device& device = m_frame.device ();
    const render::FoliageAtlas atlas = render::build_foliage_atlas ();
    const std::uint32_t mips = std::uint32_t (atlas.albedo_mips.size ());
    m_foliage_atlas = device.create_texture ({ atlas.size,
                                               atlas.size,
                                               Format::rgba8_unorm,
                                               usage_sampled,
                                               1,
                                               "foliage spray atlas",
                                               mips });
    m_foliage_normal = device.create_texture ({ atlas.size,
                                                atlas.size,
                                                Format::rgba8_unorm,
                                                usage_sampled,
                                                1,
                                                "foliage spray normals",
                                                mips });
    std::uint32_t side = atlas.size;
    for (std::uint32_t lvl = 0; lvl < mips; ++lvl) {
      device.write_texture (m_foliage_atlas,
                            std::as_bytes (std::span (atlas.albedo_mips[lvl])),
                            side * 4u,
                            lvl);
      device.write_texture (m_foliage_normal,
                            std::as_bytes (std::span (atlas.normal_mips[lvl])),
                            side * 4u,
                            lvl);
      side = std::max (1u, side >> 1u);
    }
  }

  void ForestPass::ensure_crown_atlas () {
    if (m_crown_tile_a && m_crown_tile_b)
      return;
    Device& device = m_frame.device ();
    constexpr std::uint32_t side = 256;
    constexpr float tile_m = 128.0f;
    constexpr float inv_side = 1.0f / float (side);
    constexpr float texel_m = tile_m * inv_side; // 0.5 m per texel
    constexpr float max_h_norm = 1.45f;

    // Deterministic splitmix32 PRNG for a bit-identical periodic 128 m forest
    // tile (~400 organic Matern-II hard-core trees, ranked in blue-noise order
    // so thinning at any stand density preserves even natural spacing).
    std::uint32_t rng_state = 0x51a7c0deu;
    auto next_u32 = [&] () {
      std::uint32_t z = (rng_state += 0x9e3779b9u);
      z = (z ^ (z >> 16)) * 0x85ebca6bu;
      z = (z ^ (z >> 13)) * 0xc2b2ae35u;
      return z ^ (z >> 16);
    };
    auto next_f = [&] () {
      return float (next_u32 () & 0x00ffffffu) * (1.0f / 16777216.0f);
    };
    auto wrap_delta = [] (float d) {
      if (d > 0.5f * tile_m)
        d -= tile_m;
      if (d < -0.5f * tile_m)
        d += tile_m;
      return d;
    };

    struct TileTree {
      float x = 0.0f;
      float z = 0.0f;
      float h_scale = 1.0f;
      float r_spruce = 3.8f;
      float r_birch = 4.5f;
      float phase = 0.0f;
      float lobes = 4.0f;
      float exist_rank = 0.0f;
      float seed = 0.0f;
    };

    std::vector<TileTree> trees;
    trees.reserve (460);
    constexpr float min_sep = 3.45f;
    constexpr float min_sep2 = min_sep * min_sep;
    for (int attempt = 0; attempt < 9000 && trees.size () < 440; ++attempt) {
      const float x = next_f () * tile_m;
      const float z = next_f () * tile_m;
      bool ok = true;
      for (const TileTree& t : trees) {
        const float dx = wrap_delta (x - t.x);
        const float dz = wrap_delta (z - t.z);
        if (dx * dx + dz * dz < min_sep2) {
          ok = false;
          break;
        }
      }
      if (!ok)
        continue;
      const float age_u = next_f ();
      const float h_scale = 0.68f + 0.72f * std::pow (age_u, 1.15f);
      const float r_scale = 0.78f + 0.36f * std::sqrt (age_u);
      trees.push_back ({
        .x = x,
        .z = z,
        .h_scale = h_scale,
        .r_spruce = 4.55f * r_scale,
        .r_birch = 5.45f * r_scale,
        .phase = next_f () * 6.2831853f,
        .lobes = float (3 + int (next_u32 () % 3u)),
        .exist_rank = 0.0f,
        .seed = (float (trees.size () % 251u) + 0.5f) / 251.0f,
      });
    }

    // Furthest-point blue-noise ranking so low-density woodlands keep an
    // evenly distributed subset of surviving trees with zero clumping.
    const std::size_t n_trees = trees.size ();
    std::vector<float> min_d2 (n_trees, 1e12f);
    std::vector<bool> picked (n_trees, false);
    std::vector<TileTree> ordered;
    ordered.reserve (n_trees);
    std::size_t cur = 0;
    for (std::size_t rank = 0; rank < n_trees; ++rank) {
      picked[cur] = true;
      TileTree chosen = trees[cur];
      chosen.exist_rank = (float (rank) + 0.5f) / float (n_trees);
      chosen.seed = next_f ();
      ordered.push_back (chosen);
      std::size_t best = 0;
      float best_d2 = -1.0f;
      for (std::size_t i = 0; i < n_trees; ++i) {
        if (picked[i])
          continue;
        const float dx = wrap_delta (trees[i].x - chosen.x);
        const float dz = wrap_delta (trees[i].z - chosen.z);
        const float d2 = dx * dx + dz * dz;
        if (d2 < min_d2[i])
          min_d2[i] = d2;
        if (min_d2[i] > best_d2) {
          best_d2 = min_d2[i];
          best = i;
        }
      }
      cur = best;
    }

    // Rasterize periodic 256x256 crown heightfields (spruce spire + billowing
    // multi-lobed birch dome), blue-noise rank, and per-tree identity seed.
    constexpr std::size_t texels = std::size_t (side) * side;
    std::vector<float> h_spruce (texels, 0.0f);
    std::vector<float> h_birch (texels, 0.0f);
    std::vector<float> h_blend (texels, 0.0f);
    std::vector<float> exist_map (texels, 1.0f);
    std::vector<float> seed_map (texels, 0.0f);

    for (const TileTree& t : ordered) {
      const float r_max = std::max (t.r_spruce, t.r_birch) * 1.24f;
      const int reach = int (std::ceil (r_max / texel_m)) + 1;
      const int cx = int (std::floor (t.x / texel_m));
      const int cz = int (std::floor (t.z / texel_m));
      for (int oz = -reach; oz <= reach; ++oz) {
        const int wz = ((cz + oz) % int (side) + int (side)) % int (side);
        const float pz = (float (wz) + 0.5f) * texel_m;
        const float dz = wrap_delta (pz - t.z);
        const std::size_t row = std::size_t (wz) * side;
        for (int ox = -reach; ox <= reach; ++ox) {
          const int wx = ((cx + ox) % int (side) + int (side)) % int (side);
          const float px = (float (wx) + 0.5f) * texel_m;
          const float dx = wrap_delta (px - t.x);
          const float r = std::hypot (dx, dz);
          if (r > r_max)
            continue;
          const float ang = std::atan2 (dz, dx);
          const float lobe_s = 1.0f +
                               0.13f * std::cos (t.lobes * ang + t.phase) +
                               0.07f * std::sin (7.0f * ang - 2.0f * t.phase);
          const float lobe_b = 1.0f +
                               0.16f * std::cos (t.lobes * ang + t.phase) +
                               0.08f * std::cos (5.0f * ang + 1.3f * t.phase);
          const float rs = r / (t.r_spruce * lobe_s);
          const float rb = r / (t.r_birch * lobe_b);
          float hs = 0.0f;
          if (rs < 1.0f) {
            const float u = 1.0f - rs;
            const float whorl =
              0.065f * std::sin (u * 23.0f + t.phase) * u * (1.0f - u);
            hs = t.h_scale * std::max (0.0f, std::pow (u, 0.82f) + whorl);
          }
          float hb = 0.0f;
          if (rb < 1.0f) {
            const float dome = std::sqrt (std::max (0.0f, 1.0f - rb * rb));
            const float puff =
              0.11f * std::cos (3.0f * ang + t.phase) * rb * dome +
              0.07f * std::sin (5.0f * rb + 2.0f * ang - t.phase);
            // Smooth billowing rolloff down to the shaded canopy gap (no hard
            // cylindrical side cliff that stretches into vertical streaks).
            const float shoulder =
              0.14f * std::pow (dome, 0.45f) + 0.86f * dome;
            hb = t.h_scale * std::clamp (shoulder + puff, 0.0f, 1.45f);
          }
          const float hm = 0.5f * (hs + hb);
          if (hm <= 0.001f)
            continue;
          const std::size_t idx = row + std::size_t (wx);
          // Earlier (lower exist_rank) trees keep intact silhouettes in sparse
          // stands; taller emergent trees rise cleanly through dense canopy.
          const bool empty = h_blend[idx] <= 0.001f;
          const bool dominates = hm > h_blend[idx] + 0.14f;
          if (empty || dominates) {
            h_spruce[idx] = std::max (h_spruce[idx], hs);
            h_birch[idx] = std::max (h_birch[idx], hb);
            h_blend[idx] = std::max (h_blend[idx], hm);
            exist_map[idx] = t.exist_rank;
            seed_map[idx] = t.seed;
          } else {
            h_spruce[idx] = std::max (h_spruce[idx], hs);
            h_birch[idx] = std::max (h_birch[idx], hb);
          }
        }
      }
    }

    // Bake 3D outward crown normals and 8-azimuth periodic canopy horizon AO
    // directly from the heightfield so every crown crevice carries true
    // multi-tree ambient occlusion at zero runtime ALU cost.
    std::vector<std::uint8_t> tile_a (texels * 4, 0);
    std::vector<std::uint8_t> tile_b (texels * 4, 0);
    auto pack = [] (float v) {
      return std::uint8_t (std::lround (255.0f * std::clamp (v, 0.0f, 1.0f)));
    };
    constexpr std::array<std::array<float, 2>, 8> dirs { {
      { 1.0f, 0.0f },
      { 0.70710678f, 0.70710678f },
      { 0.0f, 1.0f },
      { -0.70710678f, 0.70710678f },
      { -1.0f, 0.0f },
      { -0.70710678f, -0.70710678f },
      { 0.0f, -1.0f },
      { 0.70710678f, -0.70710678f },
    } };
    constexpr float ref_height_m = 22.0f;
    parallel_for (side, 8, [&] (std::size_t z_begin, std::size_t z_end) {
      auto at_h = [&] (int x, int z) {
        const std::size_t wx =
          std::size_t (((x % int (side)) + int (side)) % int (side));
        const std::size_t wz =
          std::size_t (((z % int (side)) + int (side)) % int (side));
        return h_blend[wz * side + wx];
      };
      for (std::size_t z = z_begin; z < z_end; ++z) {
        for (std::uint32_t x = 0; x < side; ++x) {
          const std::size_t idx = z * side + x;
          const float h0 = h_blend[idx];
          // Central-difference 3D outward crown normal so sunlit crown flanks
          // separate cleanly from shaded inter-crown troughs.
          const float dhdx =
            (at_h (int (x) + 1, int (z)) - at_h (int (x) - 1, int (z))) *
            (0.68f * ref_height_m / (2.0f * texel_m));
          const float dhdz =
            (at_h (int (x), int (z) + 1) - at_h (int (x), int (z) - 1)) *
            (0.68f * ref_height_m / (2.0f * texel_m));
          const float inv_len =
            1.0f / std::sqrt (dhdx * dhdx + dhdz * dhdz + 1.0f);
          const float nx = -dhdx * inv_len;
          const float nz = -dhdz * inv_len;

          // 8-azimuth horizon AO across neighbouring crowns (1..12 m reach)
          // for deep, velvety inter-crown shadow pockets.
          float sky_vis = 0.0f;
          for (const auto& [dx, dz] : dirs) {
            float max_sin = 0.0f;
            for (int step = 1; step <= 7; ++step) {
              const float dist_tex = float (step) * 3.0f;
              const int sx = int (std::lround (float (x) + dx * dist_tex));
              const int sz = int (std::lround (float (z) + dz * dist_tex));
              const float dh = (at_h (sx, sz) - h0) * ref_height_m;
              if (dh > 0.0f) {
                const float dist_m = dist_tex * texel_m;
                const float s = dh / std::hypot (dh, dist_m);
                if (s > max_sin)
                  max_sin = s;
              }
            }
            sky_vis += 1.0f - max_sin * max_sin;
          }
          const float ao =
            std::clamp (0.18f + 0.82f * (sky_vis * 0.125f), 0.18f, 1.0f);

          // 3x3 smoothed height in tile_b.a for meso/macro continuity.
          float h_sm = 0.0f;
          for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx)
              h_sm += at_h (int (x) + dx, int (z) + dz);
          h_sm /= 9.0f;

          tile_a[idx * 4 + 0] = pack (h_spruce[idx] / max_h_norm);
          tile_a[idx * 4 + 1] = pack (h_birch[idx] / max_h_norm);
          tile_a[idx * 4 + 2] = pack (exist_map[idx]);
          tile_a[idx * 4 + 3] = pack (seed_map[idx]);

          tile_b[idx * 4 + 0] = pack (0.5f + 0.5f * nx);
          tile_b[idx * 4 + 1] = pack (0.5f + 0.5f * nz);
          tile_b[idx * 4 + 2] = pack (ao);
          tile_b[idx * 4 + 3] = pack (h_sm / max_h_norm);
        }
      }
    });

    std::uint32_t mips = 1;
    for (std::uint32_t s = side; s > 1; s >>= 1)
      ++mips;
    m_crown_tile_a = device.create_texture ({ side,
                                              side,
                                              Format::rgba8_unorm,
                                              usage_sampled,
                                              1,
                                              "canopy crown heights",
                                              mips });
    m_crown_tile_b = device.create_texture ({ side,
                                              side,
                                              Format::rgba8_unorm,
                                              usage_sampled,
                                              1,
                                              "canopy crown normals",
                                              mips });
    device.write_texture (
      m_crown_tile_a, std::as_bytes (std::span (tile_a)), side * 4, 0);
    device.write_texture (
      m_crown_tile_b, std::as_bytes (std::span (tile_b)), side * 4, 0);

    std::uint32_t cur_w = side;
    std::vector<std::uint8_t> a_cur = std::move (tile_a);
    std::vector<std::uint8_t> b_cur = std::move (tile_b);
    for (std::uint32_t lvl = 1; lvl < mips; ++lvl) {
      const std::uint32_t nw = std::max (1u, cur_w >> 1);
      std::vector<std::uint8_t> a_next (std::size_t (nw) * nw * 4);
      std::vector<std::uint8_t> b_next (std::size_t (nw) * nw * 4);
      for (std::uint32_t z = 0; z < nw; ++z) {
        const std::uint32_t z0 = z * 2;
        const std::uint32_t z1 = std::min (cur_w - 1, z0 + 1);
        for (std::uint32_t x = 0; x < nw; ++x) {
          const std::uint32_t x0 = x * 2;
          const std::uint32_t x1 = std::min (cur_w - 1, x0 + 1);
          const std::array<std::size_t, 4> k {
            (std::size_t (z0) * cur_w + x0) * 4,
            (std::size_t (z0) * cur_w + x1) * 4,
            (std::size_t (z1) * cur_w + x0) * 4,
            (std::size_t (z1) * cur_w + x1) * 4,
          };
          const std::size_t dst = (std::size_t (z) * nw + x) * 4;
          for (std::size_t c = 0; c < 4; ++c) {
            const unsigned sa = a_cur[k[0] + c] + a_cur[k[1] + c] +
                                a_cur[k[2] + c] + a_cur[k[3] + c];
            const unsigned sb = b_cur[k[0] + c] + b_cur[k[1] + c] +
                                b_cur[k[2] + c] + b_cur[k[3] + c];
            a_next[dst + c] = std::uint8_t ((sa + 2u) >> 2);
            b_next[dst + c] = std::uint8_t ((sb + 2u) >> 2);
          }
          // Preserve tallest silhouette envelope across mid mips so receding
          // stand tops keep serrated spruce/birch silhouettes, and min-pool
          // exist_rank (channel 2) so sparse woodland trees are never erased
          // by empty gaps as mip level increases.
          const std::uint8_t max_r =
            std::max ({ a_cur[k[0]], a_cur[k[1]], a_cur[k[2]], a_cur[k[3]] });
          const std::uint8_t max_g = std::max ({ a_cur[k[0] + 1],
                                                 a_cur[k[1] + 1],
                                                 a_cur[k[2] + 1],
                                                 a_cur[k[3] + 1] });
          const std::uint8_t min_z = std::min ({ a_cur[k[0] + 2],
                                                 a_cur[k[1] + 2],
                                                 a_cur[k[2] + 2],
                                                 a_cur[k[3] + 2] });
          const unsigned env_w = lvl <= 3 ? 5u : 4u;
          const unsigned avg_w = 8u - env_w;
          a_next[dst + 0] = std::uint8_t ((unsigned (a_next[dst + 0]) * avg_w +
                                           unsigned (max_r) * env_w + 4u) >>
                                          3);
          a_next[dst + 1] = std::uint8_t ((unsigned (a_next[dst + 1]) * avg_w +
                                           unsigned (max_g) * env_w + 4u) >>
                                          3);
          a_next[dst + 2] = std::uint8_t (
            (unsigned (a_next[dst + 2]) + unsigned (min_z) * 3u + 2u) >> 2);
        }
      }
      device.write_texture (
        m_crown_tile_a, std::as_bytes (std::span (a_next)), nw * 4, lvl);
      device.write_texture (
        m_crown_tile_b, std::as_bytes (std::span (b_next)), nw * 4, lvl);
      a_cur = std::move (a_next);
      b_cur = std::move (b_next);
      cur_w = nw;
    }
  }

  void ForestPass::destroy_forest_buffers () {
    Device& device = m_frame.device ();
    for (Buffer* b : { &m_records,
                       &m_classified,
                       &m_candidates,
                       &m_visible,
                       &m_arguments,
                       &m_shadow_candidates[0],
                       &m_shadow_visible[0],
                       &m_shadow_arguments[0],
                       &m_shadow_candidates[1],
                       &m_shadow_visible[1],
                       &m_shadow_arguments[1] })
      if (*b)
        device.destroy (*b), *b = {};
    m_count = 0;
    m_capacity = {};
    m_scratch_capacity = 0;
    m_slot_of_instance.clear ();
    m_slot_of_tree_id.clear ();
    m_pending_removals.clear ();
    m_pending_uploads.clear ();
    m_tile_allocations.clear ();
    m_free_blocks.clear ();
    m_retired_blocks.clear ();
    m_pool_blocks = 0;
    m_pool_full_logged = false;
  }

  void ForestPass::ensure_draw_resources () {
    Device& device = m_frame.device ();
    if (!m_candidates)
      m_candidates = device.create_buffer ({ .size = 4 * forest_classes,
                                             .usage = buffer_storage_write,
                                             .label = "forest class starts" });
    if (!m_arguments)
      m_arguments = device.create_buffer (
        { .size = camera_arg_slots * sizeof (DrawIndexedIndirectArgs),
          .usage = buffer_storage_write | buffer_indirect,
          .label = "forest draws" });
    for (std::size_t cascade = 0; cascade < 2; ++cascade) {
      if (!m_shadow_candidates[cascade])
        m_shadow_candidates[cascade] =
          device.create_buffer ({ .size = 4 * forest_classes,
                                  .usage = buffer_storage_write,
                                  .label = "shadow tree class starts" });
      if (!m_shadow_arguments[cascade])
        m_shadow_arguments[cascade] = device.create_buffer (
          { .size = forest_classes * sizeof (DrawIndexedIndirectArgs),
            .usage = buffer_storage_write | buffer_indirect,
            .label = "shadow tree draws" });
    }
    if (!m_indices) {
      static_assert (forest_species == render::forest_species_count);
      const render::TreeArchetypeLibrary lib =
        render::build_tree_archetypes (forest_variants, forest_tiers);
      for (std::uint32_t s = 0; s < forest_shadow_classes; ++s) {
        for (std::uint32_t dt = 0; dt < forest_draw_tiers; ++dt) {
          const std::uint32_t c = s * forest_draw_tiers + dt;
          const auto& sl = dt < 2    ? lib.crowns[s]
                           : dt == 2 ? lib.boughs[s]
                                     : lib.slices[(s + 1) * forest_tiers - 1];
          m_class_first[c] = sl.first_index;
          if (dt == 3) {
            m_class_count[c] = sl.wood_index_count;
            m_hero_card_first[s] = sl.first_index + sl.wood_index_count;
            m_hero_card_count[s] = sl.index_count - sl.wood_index_count;
          } else {
            m_class_count[c] = sl.index_count;
          }
        }
      }
      m_vertices = device.create_buffer (
        { .size = lib.vertices.size () * sizeof (render::TreeArchetypeVertex),
          .label = "forest archetypes" },
        std::as_bytes (std::span (lib.vertices)));
      m_indices = device.create_buffer (
        { .size = lib.indices.size () * sizeof (std::uint32_t),
          .label = "forest topology" },
        std::as_bytes (std::span (lib.indices)));

      const auto crowns = render::build_crown_atlas (lib);
      m_crown_profiles =
        device.create_texture ({ crowns.size,
                                 crowns.size,
                                 Format::rgba8_unorm,
                                 usage_sampled,
                                 1,
                                 "stand crown profiles",
                                 std::uint32_t (crowns.mips.size ()) });
      for (std::uint32_t i = 0; i < crowns.mips.size (); ++i)
        device.write_texture (m_crown_profiles,
                              std::as_bytes (std::span (crowns.mips[i])),
                              4u * (crowns.size >> i),
                              i);

      // Individual voxel trees are an opt-in comparison. Avoid the
      // second foliage bake, voxelization and uploads in ordinary play.
      if (!m_draw_bricks)
        return;

      const render::FoliageAtlas atlas = render::build_foliage_atlas ();
      const render::TreeVoxelLibrary vox =
        render::build_tree_voxel_bricks (lib, atlas);
      for (std::uint32_t s = 0; s < forest_shadow_classes; ++s) {
        const auto& sl = vox.slices[s];
        m_brick_coarse_tree[s] = sl.coarse_tree_index;
        m_brick_fine_tree[s] = sl.fine_tree_index;
      }
      m_brick_headers = device.create_buffer (
        { .size = vox.headers.size () * sizeof (render::TreeVoxelBrickHeader),
          .label = "forest voxel headers" },
        std::as_bytes (std::span (vox.headers)));
      m_brick_cells = device.create_buffer (
        { .size = vox.cells.size () * sizeof (render::TreeVoxelCell),
          .label = "forest voxel cells" },
        std::as_bytes (std::span (vox.cells)));
      m_brick_tree_headers =
        device.create_buffer ({ .size = vox.tree_headers.size () *
                                        sizeof (render::TreeVoxelTreeHeader),
                                .label = "forest voxel tree headers" },
                              std::as_bytes (std::span (vox.tree_headers)));
      m_brick_map = device.create_buffer (
        { .size = vox.brick_map.size () * sizeof (std::uint32_t),
          .label = "forest voxel brick map" },
        std::as_bytes (std::span (vox.brick_map)));
    }
  }

  float ForestPass::sample_stand_closure (const Vec3& root,
                                          float fallback) const {
    if (m_closure_r.empty () || m_closure_size == 0 ||
        m_stand_inverse_period[0] <= 0.0f || m_stand_inverse_period[1] <= 0.0f)
      return fallback;
    const float size = float (m_closure_size);
    float gx = root[0] * m_stand_inverse_period[0] * size - 0.5f;
    float gz = root[2] * m_stand_inverse_period[1] * size - 0.5f;
    gx -= std::floor (gx / size) * size;
    gz -= std::floor (gz / size) * size;
    const auto x0 = std::uint32_t (gx) % m_closure_size;
    const auto z0 = std::uint32_t (gz) % m_closure_size;
    const std::uint32_t x1 = (x0 + 1) % m_closure_size;
    const std::uint32_t z1 = (z0 + 1) % m_closure_size;
    const float fx = gx - std::floor (gx);
    const float fz = gz - std::floor (gz);
    const auto at = [&] (std::uint32_t x, std::uint32_t z) {
      return float (m_closure_r[std::size_t (z) * m_closure_size + x]) / 255.0f;
    };
    const float a = at (x0, z0) * (1.0f - fx) + at (x1, z0) * fx;
    const float b = at (x0, z1) * (1.0f - fx) + at (x1, z1) * fx;
    return a * (1.0f - fz) + b * fz;
  }

  void ForestPass::upload_stand_textures (
    std::uint32_t size,
    std::span<const std::uint8_t> closure_rgba,
    std::span<const std::uint8_t> species_rgba) {
    Device& device = m_frame.device ();
    for (Texture* t : { &m_closure, &m_canopy_species })
      if (*t)
        device.destroy (*t), *t = {};
    m_stand_max_grid.fill (0);
    m_has_far_canopy = false;
    const std::size_t expected = std::size_t (size) * size * 4;
    if (size == 0 || closure_rgba.size () != expected)
      return;

    std::vector<std::uint8_t> species_buf;
    std::span<const std::uint8_t> species = species_rgba;
    if (species.size () != expected) {
      // Fallback when a legacy fixture supplies only closure_rgba.
      species_buf.resize (expected, 0);
      for (std::size_t i = 0; i < std::size_t (size) * size; ++i) {
        const std::uint8_t h = closure_rgba[i * 4 + 1];
        const std::uint8_t d = closure_rgba[i * 4 + 2];
        const std::uint8_t w = closure_rgba[i * 4 + 3];
        species_buf[i * 4 + 0] = w;
        species_buf[i * 4 + 1] = 0;
        species_buf[i * 4 + 2] = w > 0 ? 220 : 0;
        species_buf[i * 4 + 3] =
          d > 4 ? std::uint8_t (std::min<unsigned> (255u, (h * 3u) / 2u)) : 0;
      }
      species = species_buf;
    }

    // Build full mip chains for both textures: closure uses standard averages
    // (density-weighted for height), while canopy_species density-weights RGB
    // and MAX-pools alpha so coarse terrain chunks conservatively enclose
    // every tall crown without clipping.
    std::uint32_t mip_levels = 1;
    for (std::uint32_t s = size; s > 1; s >>= 1)
      ++mip_levels;

    m_closure = device.create_texture ({ size,
                                         size,
                                         Format::rgba8_unorm,
                                         usage_sampled,
                                         1,
                                         "canopy closure",
                                         mip_levels });
    m_canopy_species = device.create_texture ({ size,
                                                size,
                                                Format::rgba8_unorm,
                                                usage_sampled,
                                                1,
                                                "canopy species",
                                                mip_levels });

    std::vector<std::uint8_t> c_cur (closure_rgba.begin (),
                                     closure_rgba.end ());
    std::vector<std::uint8_t> s_cur (species.begin (), species.end ());
    device.write_texture (
      m_closure, std::as_bytes (std::span (c_cur)), size * 4, 0);
    device.write_texture (
      m_canopy_species, std::as_bytes (std::span (s_cur)), size * 4, 0);

    // Populate 64x64 conservative chunk mask from mip 0 species peak height.
    for (std::uint32_t z = 0; z < size; ++z) {
      const std::uint32_t gz = (z * stand_grid_side) / size;
      const std::size_t row = std::size_t (z) * size;
      for (std::uint32_t x = 0; x < size; ++x) {
        const std::uint8_t peak = s_cur[(row + x) * 4 + 3];
        if (!peak)
          continue;
        const std::uint32_t gx = (x * stand_grid_side) / size;
        std::uint8_t& cell = m_stand_max_grid[gz * stand_grid_side + gx];
        if (peak > cell)
          cell = peak;
        m_has_far_canopy = true;
      }
    }

    std::uint32_t cur_w = size;
    for (std::uint32_t level = 1; level < mip_levels; ++level) {
      const std::uint32_t next_w = std::max (1u, cur_w >> 1);
      std::vector<std::uint8_t> c_next (std::size_t (next_w) * next_w * 4);
      std::vector<std::uint8_t> s_next (std::size_t (next_w) * next_w * 4);
      for (std::uint32_t z = 0; z < next_w; ++z) {
        const std::uint32_t z0 = std::min (cur_w - 1, z * 2);
        const std::uint32_t z1 = std::min (cur_w - 1, z0 + 1);
        for (std::uint32_t x = 0; x < next_w; ++x) {
          const std::uint32_t x0 = std::min (cur_w - 1, x * 2);
          const std::uint32_t x1 = std::min (cur_w - 1, x0 + 1);
          const std::array<std::size_t, 4> idx {
            (std::size_t (z0) * cur_w + x0) * 4,
            (std::size_t (z0) * cur_w + x1) * 4,
            (std::size_t (z1) * cur_w + x0) * 4,
            (std::size_t (z1) * cur_w + x1) * 4,
          };
          unsigned c_r = 0, c_b = 0, c_a = 0, c_g_sum = 0, c_g_w = 0;
          unsigned s_r_w = 0, s_g_w = 0, s_b_w = 0, s_w = 0;
          unsigned s_r_u = 0, s_g_u = 0, s_b_u = 0;
          std::uint8_t peak_max = 0;
          for (const std::size_t k : idx) {
            const unsigned d = c_cur[k + 2];
            c_r += c_cur[k + 0];
            c_b += d;
            c_a += c_cur[k + 3];
            c_g_sum += c_cur[k + 1] * d;
            c_g_w += d;
            s_r_w += s_cur[k + 0] * d;
            s_g_w += s_cur[k + 1] * d;
            s_b_w += s_cur[k + 2] * d;
            s_w += d;
            s_r_u += s_cur[k + 0];
            s_g_u += s_cur[k + 1];
            s_b_u += s_cur[k + 2];
            if (s_cur[k + 3] > peak_max)
              peak_max = s_cur[k + 3];
          }
          const std::size_t dst = (std::size_t (z) * next_w + x) * 4;
          c_next[dst + 0] = std::uint8_t ((c_r + 2u) >> 2);
          c_next[dst + 1] =
            std::uint8_t (c_g_w > 0 ? (c_g_sum + c_g_w / 2u) / c_g_w : 0u);
          c_next[dst + 2] = std::uint8_t ((c_b + 2u) >> 2);
          c_next[dst + 3] = std::uint8_t ((c_a + 2u) >> 2);
          if (s_w > 0) {
            s_next[dst + 0] = std::uint8_t ((s_r_w + s_w / 2u) / s_w);
            s_next[dst + 1] = std::uint8_t ((s_g_w + s_w / 2u) / s_w);
            s_next[dst + 2] = std::uint8_t ((s_b_w + s_w / 2u) / s_w);
          } else {
            s_next[dst + 0] = std::uint8_t ((s_r_u + 2u) >> 2);
            s_next[dst + 1] = std::uint8_t ((s_g_u + 2u) >> 2);
            s_next[dst + 2] = std::uint8_t ((s_b_u + 2u) >> 2);
          }
          s_next[dst + 3] = peak_max;
        }
      }
      device.write_texture (
        m_closure, std::as_bytes (std::span (c_next)), next_w * 4, level);
      device.write_texture (m_canopy_species,
                            std::as_bytes (std::span (s_next)),
                            next_w * 4,
                            level);
      c_cur = std::move (c_next);
      s_cur = std::move (s_next);
      cur_w = next_w;
    }
  }

  bool ForestPass::set_stand (const render::ForestStandSetup& setup) {
    Device& device = m_frame.device ();
    for (Texture* t : { &m_closure, &m_canopy_species, &m_litter })
      if (*t)
        device.destroy (*t), *t = {};
    m_closure_r.clear ();
    m_closure_size = 0;
    m_stand_max_grid.fill (0);
    m_has_far_canopy = false;
    m_stand_inverse_period = { 0, 0 };
    const Vec3 period = extent_value (setup.period);
    if (period[0] <= 0.0f || period[2] <= 0.0f)
      return true;
    if (setup.closure_size &&
        setup.closure_rgba.size () ==
          std::size_t (setup.closure_size) * setup.closure_size * 4) {
      const std::span<const std::uint8_t> sp =
        setup.species_size == setup.closure_size
          ? setup.species_rgba
          : std::span<const std::uint8_t> {};
      upload_stand_textures (setup.closure_size, setup.closure_rgba, sp);
      const std::size_t count =
        std::size_t (setup.closure_size) * setup.closure_size;
      m_closure_r.resize (count);
      for (std::size_t i = 0; i < count; ++i)
        m_closure_r[i] = setup.closure_rgba[i * 4];
      m_closure_size = setup.closure_size;
    }
    if (setup.litter_size &&
        setup.litter.size () ==
          std::size_t (setup.litter_size) * setup.litter_size) {
      m_litter = device.create_texture ({ setup.litter_size,
                                          setup.litter_size,
                                          Format::r8_unorm,
                                          usage_sampled,
                                          1,
                                          "fallen leaves" });
      device.write_texture (m_litter, std::as_bytes (setup.litter));
    }
    m_stand_inverse_period = { 1.0f / period[0], 1.0f / period[2] };
    return true;
  }

  void ForestPass::begin_forest_tiles (spatial_extent_t period,
                                       int tiles_x,
                                       int tiles_z) {
    Device& device = m_frame.device ();
    destroy_forest_buffers ();
    m_streaming = true;
    m_first_upload = true;
    const Vec3 p = extent_value (period);
    m_grid.init_streaming (p, tiles_x, tiles_z);
    if (p[0] <= 0.0f || p[2] <= 0.0f)
      return;
    // Fixed upper bound: 8192 blocks * 64 trees * 64 B = 32 MiB VRAM across
    // any world extent (10 km, 40 km, 100 km+). Small test worlds size down.
    constexpr std::uint32_t max_pool_blocks = 8192u;
    const double area_km2 = (double (p[0]) * double (p[2])) / 1e6;
    const auto estimated =
      std::uint32_t (std::ceil (std::max (1.0, area_km2) * 400.0));
    m_pool_blocks = std::clamp (estimated, 256u, max_pool_blocks);
    m_records =
      device.create_buffer ({ .size = std::uint64_t (m_pool_blocks) * 64u * 64u,
                              .label = "forest records pool" });
    m_free_blocks.resize (m_pool_blocks);
    for (std::uint32_t i = 0; i < m_pool_blocks; ++i)
      m_free_blocks[i] = m_pool_blocks - 1u - i;
    ensure_draw_resources ();
  }

  void ForestPass::set_forest_tile (
    int tx, int tz, std::span<const render::ForestInstance> instances) {
    if (!m_streaming || !m_records)
      return;
    const auto& dims = m_grid.dimensions ();
    if (dims[0] <= 0 || dims[1] <= 0)
      return;
    const int wx = terrain::wrap_index (tx, dims[0]);
    const int wz = terrain::wrap_index (tz, dims[1]);
    // Terrain refinement can replace a live tile. Only fade in new
    // ground, and leave the initial view fully populated.
    const bool fade_in = !m_first_upload && !m_grid.loaded (wx, wz);
    evict_forest_tile (wx, wz);
    if (instances.empty ()) {
      m_grid.set_tile (
        wx, wz, {}, 0, 0, 0, 0, 0, fade_in ? m_frame_serial + 1 : 0);
      return;
    }
    const std::uint32_t count = std::uint32_t (instances.size ());
    const std::uint32_t blocks_needed = (count + 63u) / 64u;
    if (m_free_blocks.size () < blocks_needed) {
      if (!m_pool_full_logged) {
        m_pool_full_logged = true;
        std::fprintf (stderr,
                      "moppe: forest pool full (%u blocks); deferring tile\n",
                      m_pool_blocks);
      }
      return;
    }
    PendingTileUpload upload;
    upload.key = tile_key (wx, wz);
    upload.fade_in = fade_in;
    upload.tx = wx;
    upload.tz = wz;
    upload.count = count;
    upload.low = std::numeric_limits<float>::max ();
    upload.high = -upload.low;
    upload.blocks.resize (blocks_needed);
    for (std::uint32_t b = 0; b < blocks_needed; ++b) {
      upload.blocks[b] = m_free_blocks.back ();
      m_free_blocks.pop_back ();
    }
    upload.tree_ids.resize (count);
    upload.rows.resize (std::size_t (count) * 4u);
    auto bits = [] (std::uint32_t u) { return std::bit_cast<float> (u); };
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto& tree = instances[i];
      const Vec3 root = position_value (tree.root);
      const Vec3 up = tree.ground_normal.numerical_value_in (mp_units::one);
      const float height = meters_value (tree.height);
      const float crown = meters_value (tree.crown_radius);
      const float cover = tree.canopy_cover.numerical_value_in (mp_units::one);
      const float stand = sample_stand_closure (root, cover);
      const float centre = root[1] + 0.52f * height;
      upload.low = std::min (upload.low, centre);
      upload.high = std::max (upload.high, centre);
      upload.bound = std::max (upload.bound, 0.55f * height + 1.4f * crown);
      upload.crown = std::max (upload.crown, crown);
      const std::uint32_t id = tree.id ? tree.id : tree.seed;
      upload.tree_ids[i] = id;
      std::array<float, 4>* dst = upload.rows.data () + std::size_t (i) * 4u;
      dst[0] = { root[0], root[1], root[2], height };
      dst[1] = { up[0], up[1], up[2], crown };
      dst[2] = { cover,
                 tree.moisture.numerical_value_in (mp_units::one),
                 stand,
                 tree.autumn.numerical_value_in (mp_units::one) };
      dst[3] = { bits (tree.seed),
                 bits (std::uint32_t (tree.species)),
                 bits (std::uint32_t (tree.age)),
                 bits (id) };
    }
    m_pending_uploads.push_back (std::move (upload));
  }

  void ForestPass::evict_forest_tile (int tx, int tz) {
    if (!m_streaming)
      return;
    const auto& dims = m_grid.dimensions ();
    if (dims[0] <= 0 || dims[1] <= 0)
      return;
    const int wx = terrain::wrap_index (tx, dims[0]);
    const int wz = terrain::wrap_index (tz, dims[1]);
    const std::uint64_t key = tile_key (wx, wz);
    for (auto it = m_pending_uploads.begin (); it != m_pending_uploads.end ();
         ++it) {
      if (it->key == key) {
        for (const std::uint32_t block : it->blocks)
          m_free_blocks.push_back (block);
        m_pending_uploads.erase (it);
        break;
      }
    }
    const auto alloc = m_tile_allocations.find (key);
    if (alloc == m_tile_allocations.end ()) {
      m_grid.evict_tile (wx, wz);
      return;
    }
    for (const std::uint32_t id : alloc->second.tree_ids)
      m_slot_of_tree_id.erase (id);
    if (!m_pending_removals.empty ()) {
      const auto& evicted_blocks = alloc->second.blocks;
      std::erase_if (m_pending_removals, [&] (std::uint32_t slot) {
        const std::uint32_t blk = slot / 64u;
        return std::ranges::find (evicted_blocks, blk) != evicted_blocks.end ();
      });
    }
    // Keep retired blocks untouched until every in-flight frame finishes.
    const std::uint64_t ready = m_frame_serial + 4u;
    for (const std::uint32_t block : alloc->second.blocks)
      m_retired_blocks.push_back ({ ready, block });
    m_tile_allocations.erase (alloc);
    m_grid.evict_tile (wx, wz);
    m_count = m_grid.resident_tree_count ();
  }

  bool ForestPass::begin_frame () {
    ++m_frame_serial;
    while (!m_retired_blocks.empty () &&
           m_retired_blocks.front ().ready_frame <= m_frame_serial) {
      m_free_blocks.push_back (m_retired_blocks.front ().block);
      m_retired_blocks.pop_front ();
    }
    bool uploaded = false;
    if (m_streaming && m_records && !m_pending_uploads.empty ()) {
      Device& device = m_frame.device ();
      // Cap transient arena usage well inside the 16 MiB per-frame arena.
      constexpr std::size_t max_bytes_per_frame = 8u << 20;
      std::size_t bytes_sent = 0;
      while (!m_pending_uploads.empty ()) {
        const std::size_t tile_bytes =
          m_pending_uploads.front ().rows.size () * 16u;
        if (bytes_sent > 0 && bytes_sent + tile_bytes > max_bytes_per_frame)
          break;
        PendingTileUpload upload = std::move (m_pending_uploads.front ());
        m_pending_uploads.pop_front ();
        bytes_sent += tile_bytes;

        m_upload_ranges.clear ();
        m_upload_ranges.reserve (upload.blocks.size ());
        std::uint32_t offset = 0;
        std::size_t b = 0;
        while (b < upload.blocks.size ()) {
          const std::uint32_t run_start_block = upload.blocks[b];
          const std::uint32_t run_first_tree = offset;
          std::uint32_t run_trees = 0;
          while (b < upload.blocks.size ()) {
            const std::uint32_t blk = upload.blocks[b];
            const std::uint32_t n = std::min (64u, upload.count - offset);
            m_upload_ranges.push_back ({ blk * 64u, n });
            for (std::uint32_t k = 0; k < n; ++k)
              m_slot_of_tree_id[upload.tree_ids[offset + k]] = blk * 64u + k;
            offset += n;
            run_trees += n;
            ++b;
            // Coalesce consecutive full blocks into one copy_to_buffer call.
            if (n < 64u || b >= upload.blocks.size () ||
                upload.blocks[b] != blk + 1u)
              break;
          }
          const std::span<const std::array<float, 4>> slice (
            upload.rows.data () + std::size_t (run_first_tree) * 4u,
            std::size_t (run_trees) * 4u);
          device.copy_to_buffer (m_records,
                                 std::uint64_t (run_start_block) * 64u * 64u,
                                 device.upload (slice),
                                 Stage::compute);
        }
        m_grid.set_tile (upload.tx,
                         upload.tz,
                         m_upload_ranges,
                         upload.count,
                         upload.low,
                         upload.high,
                         upload.bound,
                         upload.crown,
                         upload.fade_in ? m_frame_serial : 0);
        m_tile_allocations[upload.key] = { std::move (upload.blocks),
                                           std::move (upload.tree_ids) };
        uploaded = true;
      }
      m_count = m_grid.resident_tree_count ();
    }
    m_first_upload = false;
    detail::ForestGrid::Coverage coverage;
    if (m_streaming && m_has_far_canopy &&
        stand_brick_mode () != StandBrickMode::off &&
        !moppe::environment ("MOPPE_NO_FAR_CANOPY"))
      coverage = m_grid.update_coverage (m_frame.scene_eye (), m_frame_serial);
    else
      coverage.fill (1.0f);
    m_tile_coverage =
      m_frame.device ().upload (std::span<const float> (coverage));
    return uploaded;
  }

  bool
  ForestPass::set_forest (const render::ForestSetup& setup,
                          std::span<const render::ForestInstance> instances) {
    Device& device = m_frame.device ();
    destroy_forest_buffers ();
    m_streaming = false;
    m_closure_r.clear ();
    m_closure_size = 0;
    m_count = std::uint32_t (instances.size ());
    const Vec3 forest_period = extent_value (setup.period);
    bool stand_updated = false;
    const std::vector<float> closure =
      spread_stand (setup, instances, forest_period, stand_updated);
    const auto order = m_grid.build (instances, forest_period);
    if (instances.empty ())
      return stand_updated;
    m_slot_of_instance.resize (instances.size ());
    // Four rows a tree. The stand closure that decides where a crown starts
    // is read from the splatted canopy over 24 metres.
    std::vector<std::array<float, 4>> rows (instances.size () * 4);
    parallel_for (
      order.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        auto bits = [] (std::uint32_t u) { return std::bit_cast<float> (u); };
        for (std::size_t slot = begin; slot < end; ++slot) {
          const std::uint32_t original = order[slot];
          m_slot_of_instance[original] = std::uint32_t (slot);
          const auto& tree = instances[original];
          const Vec3 root = position_value (tree.root);
          const Vec3 up = tree.ground_normal.numerical_value_in (mp_units::one);
          const float cover =
            tree.canopy_cover.numerical_value_in (mp_units::one);
          std::array<float, 4>* dst = rows.data () + slot * 4;
          dst[0] = {
            root[0], root[1], root[2], tree.height.numerical_value_in (u::m)
          };
          dst[1] = {
            up[0], up[1], up[2], tree.crown_radius.numerical_value_in (u::m)
          };
          dst[2] = { cover,
                     tree.moisture.numerical_value_in (mp_units::one),
                     closure.empty () ? cover : closure[original],
                     tree.autumn.numerical_value_in (mp_units::one) };
          dst[3] = { bits (tree.seed),
                     bits (std::uint32_t (tree.species)),
                     bits (std::uint32_t (tree.age)),
                     bits (original) };
        }
      });
    m_records = device.create_buffer (
      { .size = rows.size () * 16, .label = "forest records" },
      std::as_bytes (std::span (rows)));
    ensure_draw_resources ();
    return stand_updated;
  }

  bool ForestPass::remove_forest_tree (std::uint32_t tree_id) {
    if (m_streaming) {
      bool removed = false;
      const auto found = m_slot_of_tree_id.find (tree_id);
      if (found != m_slot_of_tree_id.end ()) {
        m_pending_removals.push_back (found->second);
        m_slot_of_tree_id.erase (found);
        removed = true;
      }
      for (PendingTileUpload& upload : m_pending_uploads) {
        for (std::uint32_t i = 0; i < upload.tree_ids.size (); ++i) {
          if (upload.tree_ids[i] == tree_id) {
            std::array<float, 4>* dst =
              upload.rows.data () + std::size_t (i) * 4u;
            dst[0] = { 0.0f, -100000.0f, 0.0f, 0.0f };
            dst[1] = { 0.0f, 1.0f, 0.0f, 0.0f };
            dst[2] = { 0.0f, 0.0f, 0.0f, 0.0f };
            dst[3] = { 0.0f, 0.0f, 0.0f, 0.0f };
            removed = true;
          }
        }
      }
      return removed;
    }
    if (tree_id >= m_slot_of_instance.size ())
      return false;
    m_pending_removals.push_back (m_slot_of_instance[tree_id]);
    return true;
  }

  std::vector<float>
  ForestPass::spread_stand (const render::ForestSetup& setup,
                            std::span<const render::ForestInstance> instances,
                            const Vec3& period,
                            bool& stand_updated) {
    Device& device = m_frame.device ();
    for (Texture* t : { &m_closure, &m_canopy_species, &m_litter })
      if (*t)
        device.destroy (*t), *t = {};
    m_stand_max_grid.fill (0);
    m_has_far_canopy = false;
    m_stand_inverse_period = { 0, 0 };
    if (instances.empty () || period[0] <= 0.0f || period[2] <= 0.0f)
      return {};
    const std::uint32_t size = std::uint32_t (std::clamp (
      std::ceil (std::max (period[0], period[2]) / 3.0f), 256.0f, 1024.0f));
    const float step_x = period[0] / float (size);
    const float step_z = period[2] / float (size);
    const auto wrap = [&] (int v) {
      v %= int (size);
      return v < 0 ? v + int (size) : v;
    };
    std::vector<float> depth (std::size_t (size) * size, 0.0f);
    std::vector<float> opt_depth (depth.size (), 0.0f);
    std::vector<float> height_sum (depth.size (), 0.0f);
    std::vector<float> warmth_sum (depth.size (), 0.0f);
    std::vector<float> broadleaf_sum (depth.size (), 0.0f);
    std::vector<float> pine_sum (depth.size (), 0.0f);
    std::vector<float> peak_height (depth.size (), 0.0f);
    const float max_step = std::max (step_x, step_z);
    const float min_step = std::min (step_x, step_z);
    const auto splat_tree = [&] (const render::ForestInstance& tree,
                                 int row_begin,
                                 int row_end) {
      const Vec3 root = position_value (tree.root);
      const float radius = tree.crown_radius.numerical_value_in (u::m);
      const float height = tree.height.numerical_value_in (u::m);
      float species_opacity = 0.68f;
      float top_share = 0.90f;
      float warmth = 0.0f;
      float is_broadleaf = 0.0f;
      float is_pine = 0.0f;
      switch (tree.species) {
      case render::ForestSpecies::Conifer:
        species_opacity = 0.92f;
        top_share = 0.86f;
        break;
      case render::ForestSpecies::Broadleaf:
        species_opacity = 0.68f;
        top_share = 0.90f;
        warmth = tree.autumn.numerical_value_in (one);
        is_broadleaf = 1.0f;
        break;
      case render::ForestSpecies::Pine:
        species_opacity = 0.52f;
        top_share = 0.92f;
        is_pine = 1.0f;
        break;
      case render::ForestSpecies::FellBirch:
        species_opacity = 0.45f;
        top_share = 0.82f;
        warmth = tree.autumn.numerical_value_in (one);
        is_broadleaf = 1.0f;
        break;
      case render::ForestSpecies::Snag:
        species_opacity = 0.06f;
        top_share = 0.0f;
        break;
      }
      const float crown_top = height * top_share;
      const float sigma = std::max (0.49f * radius, 0.45f * max_step);
      const int reach = std::max (1, int (std::ceil (2.4f * sigma / min_step)));
      const int cx = int (std::floor (root[0] / step_x));
      const int cz = int (std::floor (root[2] / step_z));
      const int span = 2 * reach + 1;
      const float inv_2sigma2 = -0.5f / (sigma * sigma);
      constexpr int stack_cap = 32;
      float wx_stack[stack_cap], wz_stack[stack_cap];
      int xi_stack[stack_cap], zi_stack[stack_cap];
      std::vector<float> wx_heap, wz_heap;
      std::vector<int> xi_heap, zi_heap;
      float* wx = wx_stack;
      float* wz = wz_stack;
      int* xi = xi_stack;
      int* zi = zi_stack;
      if (span > stack_cap) {
        wx_heap.resize (std::size_t (span));
        wz_heap.resize (std::size_t (span));
        xi_heap.resize (std::size_t (span));
        zi_heap.resize (std::size_t (span));
        wx = wx_heap.data ();
        wz = wz_heap.data ();
        xi = xi_heap.data ();
        zi = zi_heap.data ();
      }
      float sum_x = 0.0f;
      for (int k = 0; k < span; ++k) {
        const int x = wrap (cx - reach + k);
        xi[k] = x;
        const float dx = terrain::minimum_image_delta (
          (x + 0.5f) * step_x - root[0], period[0]);
        const float w = std::exp (dx * dx * inv_2sigma2);
        wx[k] = w;
        sum_x += w;
      }
      float sum_z = 0.0f;
      for (int k = 0; k < span; ++k) {
        const int z = wrap (cz - reach + k);
        zi[k] = z;
        const float dz = terrain::minimum_image_delta (
          (z + 0.5f) * step_z - root[2], period[2]);
        const float w = std::exp (dz * dz * inv_2sigma2);
        wz[k] = w;
        sum_z += w;
      }
      const float scale = 0.70f * 3.14159265f * radius * radius /
                          (step_x * step_z * std::max (sum_x * sum_z, 0.0001f));
      for (int kz = 0; kz < span; ++kz) {
        const int z = zi[kz];
        if (z < row_begin || z >= row_end)
          continue;
        const float row_scale = scale * wz[kz];
        const std::size_t row = std::size_t (z) * size;
        for (int kx = 0; kx < span; ++kx) {
          const std::size_t idx = row + std::size_t (xi[kx]);
          const float area_w = row_scale * wx[kx];
          const float opt_w = area_w * species_opacity;
          depth[idx] += area_w;
          opt_depth[idx] += opt_w;
          height_sum[idx] += opt_w * crown_top;
          warmth_sum[idx] += opt_w * warmth;
          broadleaf_sum[idx] += opt_w * is_broadleaf;
          pine_sum[idx] += opt_w * is_pine;
          if (crown_top > peak_height[idx])
            peak_height[idx] = crown_top;
        }
      }
    };

    const std::size_t bands = std::min (
      parallel_width (), std::max<std::size_t> (1, std::size_t (size) / 16));
    if (bands <= 1 || instances.size () < 4096) {
      for (const render::ForestInstance& tree : instances)
        splat_tree (tree, 0, int (size));
    } else {
      const auto band_of = [&] (int z) {
        return ((std::size_t (z) + 1) * bands - 1) / size;
      };
      std::vector<std::vector<std::vector<std::uint32_t>>> bins (
        bands, std::vector<std::vector<std::uint32_t>> (bands));
      parallel_for (bands, 1, [&] (std::size_t p_begin, std::size_t p_end) {
        for (std::size_t part = p_begin; part < p_end; ++part) {
          const std::size_t i_begin = instances.size () * part / bands;
          const std::size_t i_end = instances.size () * (part + 1) / bands;
          auto& local = bins[part];
          const std::size_t expected = (i_end - i_begin) / bands + 16;
          for (auto& bin : local)
            bin.reserve (expected);
          for (std::size_t i = i_begin; i < i_end; ++i) {
            const render::ForestInstance& tree = instances[i];
            const Vec3 root = position_value (tree.root);
            const float radius = tree.crown_radius.numerical_value_in (u::m);
            const float sigma = std::max (0.49f * radius, 0.45f * max_step);
            const int reach =
              std::max (1, int (std::ceil (2.4f * sigma / min_step)));
            const auto id = std::uint32_t (i);
            if (2 * reach + 1 >= int (size)) {
              for (std::size_t b = 0; b < bands; ++b)
                local[b].push_back (id);
              continue;
            }
            const int cz = int (std::floor (root[2] / step_z));
            const int z0 = wrap (cz - reach);
            const int z1 = wrap (cz + reach);
            const std::size_t b0 = band_of (z0);
            const std::size_t b1 = band_of (z1);
            if (z0 <= z1) {
              for (std::size_t b = b0; b <= b1; ++b)
                local[b].push_back (id);
            } else if (b0 <= b1) {
              for (std::size_t b = 0; b < bands; ++b)
                local[b].push_back (id);
            } else {
              for (std::size_t b = b0; b < bands; ++b)
                local[b].push_back (id);
              for (std::size_t b = 0; b <= b1; ++b)
                local[b].push_back (id);
            }
          }
        }
      });
      parallel_for (bands, 1, [&] (std::size_t b_begin, std::size_t b_end) {
        for (std::size_t b = b_begin; b < b_end; ++b) {
          const int row_begin = int (std::size_t (size) * b / bands);
          const int row_end = int (std::size_t (size) * (b + 1) / bands);
          for (std::size_t part = 0; part < bands; ++part)
            for (std::uint32_t id : bins[part][b])
              splat_tree (instances[id], row_begin, row_end);
        }
      });
    }

    std::vector<float> closure (depth.size ());
    parallel_for (
      depth.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i)
          closure[i] = 1.0f - std::exp (-depth[i]);
      });

    // Each tree's stand: the mean closure over 24 metres around it.
    std::vector<float> stands (instances.size ());
    const int reach_x = std::max (1, int (std::ceil (12.0f / step_x)));
    const int reach_z = std::max (1, int (std::ceil (12.0f / step_z)));
    const int samples = (2 * reach_x + 1) * (2 * reach_z + 1);
    parallel_for (
      instances.size (), 8192, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const Vec3 root = position_value (instances[i].root);
          const int cx = int (std::floor (root[0] / step_x));
          const int cz = int (std::floor (root[2] / step_z));
          float sum = 0;
          for (int z = cz - reach_z; z <= cz + reach_z; ++z) {
            const std::size_t row = std::size_t (wrap (z)) * size;
            for (int x = cx - reach_x; x <= cx + reach_x; ++x)
              sum += closure[row + std::size_t (wrap (x))];
          }
          stands[i] = sum / float (samples);
        }
      });

    // The ground reads a stand, not one tree: blur the closure over a few
    // texels, as Metal reads it from a coarser mip.
    std::vector<float> blurred = closure;
    std::vector<float> temp (blurred.size ());
    for (int pass = 0; pass < 2; ++pass) {
      parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t z = begin; z < end; ++z) {
          const float* src = blurred.data () + z * size;
          float* dst = temp.data () + z * size;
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
          const float* s0 = temp.data () + zp * size;
          const float* s1 = temp.data () + z * size;
          const float* s2 = temp.data () + zn * size;
          float* dst = blurred.data () + z * size;
          for (std::uint32_t x = 0; x < size; ++x)
            dst[x] = (s0[x] + s1[x] + s2[x]) / 3.0f;
        }
      });
    }
    // RGBA8 canopy sheet: R blurred stand closure, G crown-top height
    // (0..48 m), B species-weighted optical density, A autumn warmth.
    constexpr float max_canopy_height = 48.0f;
    std::vector<std::uint8_t> bytes (blurred.size () * 4);
    std::vector<std::uint8_t> species_bytes (blurred.size () * 4);
    auto pack = [] (float v) {
      return std::uint8_t (std::lround (255.0f * std::clamp (v, 0.0f, 1.0f)));
    };
    parallel_for (
      blurred.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const float od = opt_depth[i];
          const float h =
            od > 1e-4f ? (height_sum[i] / od) / max_canopy_height : 0.0f;
          const float dens = 1.0f - std::exp (-od);
          const float warm = od > 1e-4f ? warmth_sum[i] / od : 0.0f;
          const float b_share = od > 1e-4f ? broadleaf_sum[i] / od : 0.0f;
          const float p_share = od > 1e-4f ? pine_sum[i] / od : 0.0f;
          const float aut =
            broadleaf_sum[i] > 1e-4f ? warmth_sum[i] / broadleaf_sum[i] : 0.0f;
          const float pk =
            od > 0.015f
              ? std::max (peak_height[i], h * max_canopy_height * 1.4f) /
                  max_canopy_height
              : 0.0f;
          bytes[i * 4 + 0] = pack (blurred[i]);
          bytes[i * 4 + 1] = pack (h);
          bytes[i * 4 + 2] = pack (dens);
          bytes[i * 4 + 3] = pack (warm);
          species_bytes[i * 4 + 0] = pack (b_share);
          species_bytes[i * 4 + 1] = pack (p_share);
          species_bytes[i * 4 + 2] = pack (aut);
          species_bytes[i * 4 + 3] = pack (pk);
        }
      });
    upload_stand_textures (size, bytes, species_bytes);
    if (setup.litter_size && !setup.litter.empty ()) {
      m_litter = device.create_texture ({ setup.litter_size,
                                          setup.litter_size,
                                          Format::r8_unorm,
                                          usage_sampled,
                                          1,
                                          "fallen leaves" });
      device.write_texture (m_litter, std::as_bytes (setup.litter));
    }
    m_stand_inverse_period = { 1.0f / period[0], 1.0f / period[2] };
    stand_updated = true;
    return stands;
  }

  void ForestPass::bind_stand () {
    Device& device = m_frame.device ();
    device.set_texture (9, m_closure ? m_closure : m_frame.clear ());
    device.set_texture (10, m_litter ? m_litter : m_frame.black ());
  }

  TerrainStandInfo ForestPass::stand_info () const {
    return { m_closure, m_litter, m_stand_inverse_period };
  }

  std::array<float, 4> ForestPass::stand_field () const {
    return { m_closure ? 1.0f : 0.0f,
             m_stand_inverse_period[0],
             m_stand_inverse_period[1],
             0 };
  }

  void ForestPass::log_cull_lanes () const {
    if (moppe::environment ("MOPPE_MEMORY_REPORT"))
      std::fprintf (
        stderr,
        "moppe: forest cull lanes: trees=%u camera=%zu near=%zu far=%zu\n",
        m_count,
        m_lanes[0],
        m_lanes[1],
        m_lanes[2]);
  }

  ForestCullJob ForestPass::prepare_cull (const Mat4& view,
                                          const Vec3& eye,
                                          float height,
                                          bool shadow,
                                          std::size_t cascade) {
    ForestCullJob job {};
    if (!m_count || !m_records || (shadow && cascade >= m_shadow_block.size ()))
      return job;
    Device& device = m_frame.device ();
    if (!m_pending_removals.empty () && m_records) {
      const std::array<float, 16> buried {
        0.0f, -100000.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f,       0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
      };
      for (const std::uint32_t slot : m_pending_removals)
        device.copy_to_buffer (m_records,
                               static_cast<std::uint64_t> (slot) * 64u,
                               device.upload (std::span<const float> (buried)),
                               Stage::compute);
      m_pending_removals.clear ();
    }
    shaders::forest_cull::Forest forest {};
    forest.view = core::matrix (view);
    forest.set_eye (position (eye));
    // The far cascade is reusable after the camera turns, so only
    // clip the near cascade against the current receiver footprint.
    if (shadow && cascade == render::LocalShadowParams::near) {
      const auto edges = detail::forest_receiver_planes (
        m_frame.scene_view_proj_rel (), view, eye - m_frame.scene_eye ());
      forest.edge_a = edges[0];
      forest.edge_b = edges[1];
    }
    const auto& period = m_grid.period ();
    const auto tiles = m_grid.tile_scale ();
    forest.set_world (
      plan_extent (period[0] * u::m, period[1] * u::m), tiles[0], tiles[1]);
    forest.cull = { core::row_length (view, 0),
                    core::row_length (view, 1),
                    core::row_length (view, 3),
                    height };
    const auto& vu = m_frame.frame_values ().view_up;
    const Vec3 view_up (vu[0], vu[1], vu[2]);
    const float pixel =
      shadow ? 0.0f
             : (2.0f * moppe::length (view_up)) / std::max (height, 1.0f);
    forest.mode = { shadow ? 1.0f + float (cascade) : 0.0f, 0, pixel, 0 };
    Transient& block = shadow ? m_shadow_block[cascade] : m_block;
    block = device.allocate (sizeof forest);
    if (!block.data)
      return job;
    std::memcpy (block.data, &forest, sizeof forest);

    const ForestBrickMode brick_mode = forest_brick_mode ();
    std::array<DrawIndexedIndirectArgs, camera_arg_slots> reset {};
    for (std::uint32_t c = 0; c < forest_classes; ++c) {
      if (shadow) {
        if (c >= forest_shadow_classes)
          break;
        if (cascade == render::LocalShadowParams::far)
          reset[c] = { far_tree_indices, 0, 0, 0, 0 };
        else {
          const auto mid = c * forest_draw_tiers + 2;
          reset[c] = { m_class_count[mid], 0, m_class_first[mid], 0, 0 };
        }
        continue;
      }
      if (m_brick_tree_headers &&
          tier_uses_bricks (brick_mode, c % forest_draw_tiers))
        reset[c] = { brick_prism_indices, 0, 0, 0, 0 };
      else
        reset[c] = { m_class_count[c], 0, m_class_first[c], 0, 0 };
      reset[forest_classes + c] = { root_ao_indices, 0, 0, 0, 0 };
    }
    for (std::uint32_t s = 0; s < forest_shadow_classes; ++s)
      reset[2 * forest_classes + s] = {
        m_hero_card_count[s], 0, m_hero_card_first[s], 0, 0
      };
    const Buffer arguments = shadow ? m_shadow_arguments[cascade] : m_arguments;
    constexpr Stage cull_wait = Stage::vertex | Stage::compute | Stage::copy;
    const std::size_t reset_count = shadow ? forest_classes : camera_arg_slots;
    device.copy_to_buffer (
      arguments,
      0,
      device.upload (
        std::span<const DrawIndexedIndirectArgs> (reset.data (), reset_count)),
      cull_wait);

    // Match the end of far-forest-handoff, including the floor on
    // low-resolution screens. The grid already adds tile radii.
    const float far_cap =
      shadow || !m_canopy_species
        ? 0.0f
        : std::clamp ((4.2f / 4.4f) * forest.cull[1] * height, 550.0f, 1020.0f);
    m_grid.visible_blocks (view,
                           eye,
                           height,
                           shadow,
                           m_cull_blocks,
                           moppe::environment ("MOPPE_FOREST_ALL_TILES"),
                           far_cap);
    const std::size_t v = shadow ? cascade + 1 : 0;
    m_lanes[v] = 64 * m_cull_blocks.size ();
    // Reserve room for partners only in the camera view. Both
    // shadow cascades always issue at most one instance per lane.
    const auto partners = shadow ? 0u : (m_lanes[v] >> 2u);
    const std::size_t vis_lanes = m_lanes[v] + partners;
    const std::size_t capacity =
      std::max<std::size_t> (4096, ((vis_lanes + 4095) / 4096) * 4096);
    auto reserve = [&] (Buffer& buffer,
                        std::size_t& allocated,
                        std::size_t stride,
                        const char* label) {
      if (capacity <= allocated)
        return;
      if (buffer)
        device.destroy (buffer);
      allocated = capacity;
      buffer = device.create_buffer ({ .size = capacity * stride,
                                       .usage = buffer_storage_write,
                                       .label = label });
    };
    const Buffer candidates =
      shadow ? m_shadow_candidates[cascade] : m_candidates;
    Buffer& visible = shadow ? m_shadow_visible[cascade] : m_visible;
    // Six vec4s (96 bytes) per compacted visible tree instance.
    reserve (visible, m_capacity[v], 96, "visible trees");
    if (m_cull_blocks.empty ())
      return job;
    // Two uint ranks per lane (primary + optional cross-fade partner).
    reserve (m_classified, m_scratch_capacity, 8, "tree classification");
    // One instance per lane always fits. Extra instances may only
    // consume the rest of the physical buffer, even for a view full
    // of trees at exactly the transition distance.
    forest.mode[3] = float (m_capacity[v] - m_lanes[v]);
    job.forest = forest;
    job.ranges = device.upload (
      std::span<const std::array<std::uint32_t, 2>> (m_cull_blocks));
    job.candidates = candidates;
    job.visible = visible;
    job.arguments = arguments;
    job.groups = std::uint32_t (m_cull_blocks.size ());
    job.active = true;
    return job;
  }

  void ForestPass::dispatch_cull_pass (const ForestCullJob& job, int pass) {
    Device& device = m_frame.device ();
    shaders::forest_cull::Forest forest = job.forest;
    forest.mode[1] = float (pass);
    device.set_pipeline (m_cull);
    device.set_uniforms (1, forest);
    device.set_buffer (2, m_records);
    device.set_buffer (3, job.candidates);
    device.set_buffer (4, job.arguments);
    device.set_buffer (5, job.ranges);
    device.set_buffer (6, m_classified);
    device.set_buffer (7, job.visible);
    device.set_uniforms (8,
                         m_frame.hzb_block<shaders::forest_cull::HzbInfo> (
                           job.forest.mode[0] < 0.5f));
    device.set_buffer (9, m_frame.hzb_pyramid ());
    device.set_buffer (10, m_tile_coverage);
    device.dispatch (pass == 1 ? 1 : job.groups);
  }

  StandCullJob ForestPass::prepare_stand_cull (const Mat4& view,
                                               const Vec3& eye,
                                               float height) {
    StandCullJob job {};
    m_stand_active = false;
    if (stand_brick_mode () == StandBrickMode::off || !m_has_far_canopy ||
        !m_closure || !m_canopy_species || !m_stand_cull || !m_stand_bricks ||
        !m_stand_arguments || moppe::environment ("MOPPE_NO_FAR_CANOPY"))
      return job;

    Device& device = m_frame.device ();
    std::array<DrawIndexedIndirectArgs, stand_arg_slots> reset {};
    for (std::size_t i = 0; i < stand_brick_rings; ++i)
      reset[i] = { stand_crown_indices, 0, brick_prism_indices, 0, 0 };
    constexpr Stage cull_wait = Stage::vertex | Stage::compute | Stage::copy;
    device.copy_to_buffer (
      m_stand_arguments,
      0,
      device.upload (std::span<const DrawIndexedIndirectArgs> (reset)),
      cull_wait);

    const auto& vu = m_frame.frame_values ().view_up;
    const float vu_len = std::max (
      std::sqrt (vu[0] * vu[0] + vu[1] * vu[1] + vu[2] * vu[2]), 1e-4f);
    const float focal_scale = std::max (height, 1.0f) / vu_len;

    // Parent-aligned even integer cell origins for each 256x256 ring so every
    // 2x2 child block maps cleanly to its parent in the next octave.
    auto ring_origin = [] (float coord, float span) {
      return std::floor (coord / (2.0f * span)) * 2.0f - 128.0f;
    };

    shaders::stand_brick_cull::Stand stand {};
    stand.view = core::matrix (view);
    stand.eye = { eye[0], eye[1], eye[2], focal_scale };
    stand.cull = { core::row_length (view, 0),
                   core::row_length (view, 1),
                   float (max_stand_bricks),
                   1.0f };
    stand.origins = { ring_origin (eye[0], 16.0f),
                      ring_origin (eye[2], 16.0f),
                      ring_origin (eye[0], 32.0f),
                      ring_origin (eye[2], 32.0f) };
    const auto tiles = m_grid.tile_scale ();
    stand.origins_hi = { ring_origin (eye[0], 64.0f),
                         ring_origin (eye[2], 64.0f),
                         tiles[0],
                         tiles[1] };

    job.stand = stand;
    job.active = true;
    m_stand_active = true;
    return job;
  }

  void ForestPass::dispatch_stand_cull (const StandCullJob& job,
                                        const TerrainPass& terrain,
                                        const TerrainWaterInfo& water) {
    if (!job.active || !terrain.have ())
      return;
    Device& device = m_frame.device ();
    const TerrainStandInfo stand_tex = stand_info ();
    const auto terrain_uniforms = terrain.terrain_block (stand_tex, water);
    device.set_pipeline (m_stand_cull);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_uniforms);
    device.set_uniforms (2, job.stand);
    device.set_uniforms (
      3, m_frame.hzb_block<shaders::stand_brick_cull::HzbInfo> (true));
    device.set_buffer (4, m_stand_bricks);
    device.set_buffer (5, m_stand_arguments);
    device.set_buffer (6, m_frame.hzb_pyramid ());
    device.set_buffer (7, m_tile_coverage);
    device.set_texture (0, terrain.heights ());
    device.set_texture (1, terrain.normals ());
    device.set_texture (
      2, terrain.ground () ? terrain.ground () : m_frame.clear ());
    device.set_texture (
      3, terrain.landscape () ? terrain.landscape () : m_frame.clear ());
    device.set_texture (7, m_canopy_species);
    device.set_texture (9, m_closure);
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    device.dispatch (32, 32, 3);
  }

  void ForestPass::draw_forest (const TerrainPass& terrain,
                                const TerrainWaterInfo& water) {
    if (!m_count || !m_visible || !m_block.data || !m_indices || !m_arguments)
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    // Tier 3 splits wood from botanical cutouts. Tier 2 normally
    // uses two-sided folded boughs. Tiers 1 and 0 share the same
    // reduced crown, with a dissolve into the stand in 0.
    auto bind_forest_common = [&] () {
      device.set_buffer (0, m_frame.frame_block ());
      device.set_buffer (1, m_block);
      device.set_buffer (3, m_visible);
      device.set_buffer (4, m_candidates);
      device.set_buffer (5, m_vertices);
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      m_frame.bind_world_gi (10, 11, 12, 9);
    };
    auto draw_tier = [&] (int t) {
      for (std::uint32_t s = 0; s < forest_shadow_classes; ++s) {
        const std::uint32_t c = s * forest_draw_tiers + std::uint32_t (t);
        shaders::forest::Draw draw {};
        draw.class_ = { float (c), t == 2 ? 1.0f : 0.0f, 0, 0 };
        device.set_uniforms (2, draw);
        device.draw_indexed_indirect (m_indices,
                                      IndexType::uint32,
                                      m_arguments,
                                      c * sizeof (DrawIndexedIndirectArgs));
      }
    };
    const ForestBrickMode brick_mode = forest_brick_mode ();
    const bool have_bricks = bool (m_draw_bricks) && bool (m_brick_indices) &&
                             bool (m_brick_headers) && bool (m_brick_cells) &&
                             bool (m_brick_tree_headers) && bool (m_brick_map);
    auto bind_bricks_common = [&] () {
      device.set_buffer (0, m_frame.frame_block ());
      device.set_buffer (3, m_visible);
      device.set_buffer (4, m_candidates);
      device.set_buffer (5, m_brick_headers);
      device.set_buffer (6, m_brick_cells);
      device.set_buffer (7, m_brick_tree_headers);
      device.set_buffer (8, m_brick_map);
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      m_frame.bind_world_gi (10, 11, 12, 9);
    };
    auto draw_brick_tier = [&] (int t, float handoff_flag) {
      const bool fine = tier_uses_fine_bricks (std::uint32_t (t));
      for (std::uint32_t s = 0; s < forest_shadow_classes; ++s) {
        const std::uint32_t tree_idx =
          fine ? m_brick_fine_tree[s] : m_brick_coarse_tree[s];
        const std::uint32_t c = s * forest_draw_tiers + std::uint32_t (t);
        shaders::forest_bricks::Draw draw {};
        draw.brick_draw = { float (c), float (tree_idx), handoff_flag, 0 };
        device.set_uniforms (2, draw);
        device.draw_indexed_indirect (m_brick_indices,
                                      IndexType::uint16,
                                      m_arguments,
                                      c * sizeof (DrawIndexedIndirectArgs));
      }
    };

    // Solid wood first, then the cutouts and the progressively
    // smaller crowns behind them, in front-to-back order.
    if (!(have_bricks && tier_uses_bricks (brick_mode, 3u))) {
      m_frame.split_scene_pass ("forest: tier 3 wood");
      device.set_pipeline (m_draw_wood);
      bind_forest_common ();
      draw_tier (3);
    }
    if (have_bricks && tier_uses_bricks (brick_mode, 3u)) {
      m_frame.split_scene_pass ("forest: tier 3 bricks");
      device.set_pipeline (m_draw_bricks);
      bind_bricks_common ();
      draw_brick_tier (3, 0.0f);
    } else {
      // Draw hero botanical foliage spray cards in their own lean card-only
      // pass (no bark/moss/3D-noise code, normal map fetched after discard).
      m_frame.split_scene_pass ("forest: tier 3 cards");
      device.set_pipeline (m_draw);
      bind_forest_common ();
      device.set_texture (6, m_foliage_atlas);
      device.set_texture (7, m_foliage_normal);
      for (std::uint32_t s = 0; s < forest_shadow_classes; ++s) {
        if (m_hero_card_count[s] == 0)
          continue;
        const std::uint32_t c = s * forest_draw_tiers + 3u;
        shaders::forest::Draw draw {};
        draw.class_ = { float (c), 0, 0, 0 };
        device.set_uniforms (2, draw);
        device.draw_indexed_indirect (m_indices,
                                      IndexType::uint32,
                                      m_arguments,
                                      (2 * forest_classes + s) *
                                        sizeof (DrawIndexedIndirectArgs));
      }
    }
    if (have_bricks && tier_uses_bricks (brick_mode, 2u)) {
      m_frame.split_scene_pass ("forest: tier 2 bricks");
      device.set_pipeline (m_draw_bricks);
      bind_bricks_common ();
      draw_brick_tier (2, 0.0f);
    } else {
      m_frame.split_scene_pass ("forest: tier 2 boughs");
      device.set_pipeline (m_draw_opaque);
      bind_forest_common ();
      device.set_texture (6, m_foliage_atlas);
      draw_tier (2);
    }
    if (have_bricks && tier_uses_bricks (brick_mode, 1u)) {
      m_frame.split_scene_pass ("forest: tier 1 bricks");
      device.set_pipeline (m_draw_bricks);
      bind_bricks_common ();
      draw_brick_tier (1, 0.0f);
    } else {
      m_frame.split_scene_pass ("forest: tier 1 crowns");
      device.set_pipeline (m_draw_opaque);
      bind_forest_common ();
      device.set_texture (6, m_foliage_atlas);
      draw_tier (1);
    }
    if (have_bricks && tier_uses_bricks (brick_mode, 0u)) {
      m_frame.split_scene_pass ("forest: tier 0 bricks");
      device.set_pipeline (m_draw_bricks);
      bind_bricks_common ();
      draw_brick_tier (0, 1.0f);
    } else {
      m_frame.split_scene_pass ("forest: tier 0 handoff");
      device.set_pipeline (m_draw_handoff);
      bind_forest_common ();
      draw_tier (0);
    }

    // Terrain-conforming root-collar contact AO & mossy humus grounding skirt
    // beneath near (tier 3) and mid-range (tier 2) trees, drawn after trunks
    // and boulders write depth and before undergrowth grows out of the soil.
    if (terrain.have () && m_root_ao && m_root_ao_indices) {
      m_frame.split_scene_pass ("forest: root ao");
      const shaders::terrain::Terrain tb =
        terrain.terrain_block (stand_info (), water);
      device.set_pipeline (m_root_ao);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, tb);
      device.set_buffer (3, m_visible);
      device.set_buffer (4, m_candidates);
      device.set_texture (0, terrain.heights ());
      device.set_texture (2, terrain.fine_heights ());
      for (int t : { 3, 2 }) {
        for (std::uint32_t s = 0; s < forest_shadow_classes; ++s) {
          const std::uint32_t c = s * forest_draw_tiers + std::uint32_t (t);
          shaders::forest_root_ao::Draw draw {};
          draw.class_ = { float (c), 0, 0, 0 };
          device.set_uniforms (2, draw);
          device.draw_indexed_indirect (m_root_ao_indices,
                                        IndexType::uint16,
                                        m_arguments,
                                        (forest_classes + c) *
                                          sizeof (DrawIndexedIndirectArgs));
        }
      }
    }
  }

  void ForestPass::draw_far_canopy (const TerrainPass& terrain,
                                    const TerrainWaterInfo& water) {
    if (!m_has_far_canopy || !m_closure || !m_canopy_species ||
        !terrain.have () || terrain.chunks ().empty () ||
        m_frame.scene_closed () || moppe::environment ("MOPPE_NO_FAR_CANOPY"))
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    const TerrainStandInfo stand = stand_info ();
    const auto& t = terrain.params ();
    if (t.width <= 0 || t.height <= 0)
      return;
    const Vec3 eye = m_frame.scene_eye ();
    const auto& vu = m_frame.frame_values ().view_up;
    const float vu_len = std::max (
      std::sqrt (vu[0] * vu[0] + vu[1] * vu[1] + vu[2] * vu[2]), 1e-4f);
    const float focal_scale = float (m_frame.scene_height ()) / vu_len;
    const StandBrickMode stand_mode = stand_brick_mode ();
    const bool use_stand_bricks =
      stand_mode != StandBrickMode::off && m_stand_active &&
      bool (m_draw_stand_bricks) && bool (m_stand_bricks) &&
      bool (m_stand_arguments) && bool (m_brick_indices) &&
      bool (m_crown_profiles);
    const auto terrain_uniforms = terrain.terrain_block (stand, water);

    if (use_stand_bricks) {
      m_frame.split_scene_pass ("far canopy: stand bricks");
      device.set_pipeline (m_draw_stand_bricks);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, terrain_uniforms);
      device.set_buffer (4, m_stand_bricks);
      device.set_texture (6, m_crown_profiles);
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      device.set_texture (9, m_closure);
      m_frame.bind_world_gi (10, 11, 12);
      // Draw strictly front-to-back (L1 16 m -> L2 32 m -> L3 64 m) so Apple
      // TBDR early-Z rejects occluded far ridges behind nearer forest stands.
      constexpr std::array<std::array<float, 2>, stand_brick_rings> slices {
        std::array<float, 2> { 0.0f, 24576.0f },
        std::array<float, 2> { 24576.0f, 24576.0f },
        std::array<float, 2> { 49152.0f, 16384.0f },
      };
      for (std::uint32_t r = 0; r < stand_brick_rings; ++r) {
        shaders::stand_bricks::Draw draw {};
        draw.ring_info = { slices[r][0], slices[r][1], 0.0f, 0.0f };
        device.set_uniforms (2, draw);
        device.draw_indexed_indirect (m_brick_indices,
                                      IndexType::uint16,
                                      m_stand_arguments,
                                      r * sizeof (DrawIndexedIndirectArgs));
      }
      if (stand_mode == StandBrickMode::only)
        return;
    }

    // Match far-forest-handoff: below this 3D distance w_far is strictly 0.
    const float handoff_start =
      std::clamp ((4.2f / 8.6f) * focal_scale, 338.0f, 660.0f);
    const float near_skip = std::max (0.0f, handoff_start - 64.0f);
    const float near_skip2 = near_skip * near_skip;
    const float max_dy =
      std::max (std::abs (eye[1] - t.sea_level),
                std::abs (eye[1] - (t.sea_level + t.land_relief + 64.0f)));
    const bool check_near = near_skip > 0.0f && max_dy < near_skip;
    const float horiz_skip2 =
      check_near ? std::max (0.0f, near_skip2 - max_dy * max_dy) : 0.0f;
    // Legacy mode hands off to FAR-CANOPY-MACRO at px-m = 3.0 m; Stand Bricks
    // mode hands off across [0.84 * r_out .. r_out] (L3 outer dissolve).
    const float macro_start = 1.5f * focal_scale + 40.0f;
    const float macro_start2 = macro_start * macro_start;
    const float stand_r_out = std::clamp (5.3f * focal_scale, 1870.0f, 7600.0f);
    const float stand_macro_min = std::max (0.0f, 0.84f * stand_r_out - 64.0f);
    const float stand_macro_min2 = stand_macro_min * stand_macro_min;

    auto chunk_has_forest = [&] (const render::ChunkDraw& c) {
      const int gx0 = int ((std::uint32_t (c.x0) * stand_grid_side) /
                           std::uint32_t (t.width));
      const int gx1 = int (((std::uint32_t (c.x0) + c.cells) * stand_grid_side +
                            std::uint32_t (t.width) - 1u) /
                           std::uint32_t (t.width));
      const int gz0 = int ((std::uint32_t (c.z0) * stand_grid_side) /
                           std::uint32_t (t.height));
      const int gz1 = int (((std::uint32_t (c.z0) + c.cells) * stand_grid_side +
                            std::uint32_t (t.height) - 1u) /
                           std::uint32_t (t.height));
      for (int gz = gz0 - 1; gz <= gz1; ++gz) {
        const std::uint32_t wz =
          std::uint32_t (terrain::wrap_index (gz, int (stand_grid_side)));
        const std::size_t row = std::size_t (wz) * stand_grid_side;
        for (int gx = gx0 - 1; gx <= gx1; ++gx) {
          const std::uint32_t wx =
            std::uint32_t (terrain::wrap_index (gx, int (stand_grid_side)));
          if (m_stand_max_grid[row + wx] > 0)
            return true;
        }
      }
      return false;
    };

    const auto& chunks = terrain.chunks ();
    m_canopy_order.clear ();
    m_canopy_macro_order.clear ();
    m_canopy_order.reserve (chunks.size ());
    m_canopy_macro_order.reserve (chunks.size ());
    for (std::uint32_t i = 0; i < std::uint32_t (chunks.size ()); ++i) {
      const render::ChunkDraw& c = chunks[i];
      if (!chunk_has_forest (c))
        continue;
      const float x0 = float (c.x0) * t.scale[0] + c.offset_x;
      const float x1 = float (c.x0 + c.cells) * t.scale[0] + c.offset_x;
      const float z0 = float (c.z0) * t.scale[2] + c.offset_z;
      const float z1 = float (c.z0 + c.cells) * t.scale[2] + c.offset_z;
      const float max_dx =
        std::max (std::abs (x0 - eye[0]), std::abs (x1 - eye[0]));
      const float max_dz =
        std::max (std::abs (z0 - eye[2]), std::abs (z1 - eye[2]));
      const float near_dx = std::max ({ 0.0f, x0 - eye[0], eye[0] - x1 });
      const float near_dz = std::max ({ 0.0f, z0 - eye[2], eye[2] - z1 });
      const float near_d2 = near_dx * near_dx + near_dz * near_dz;
      if (use_stand_bricks) {
        if (max_dx * max_dx + max_dz * max_dz + max_dy * max_dy >=
            stand_macro_min2)
          m_canopy_macro_order.emplace_back (near_d2, i);
        continue;
      }
      if (check_near && max_dx * max_dx + max_dz * max_dz < horiz_skip2)
        continue;
      if (near_d2 >= macro_start2)
        m_canopy_macro_order.emplace_back (near_d2, i);
      else
        m_canopy_order.emplace_back (near_d2, i);
    }
    if (m_canopy_order.empty () && m_canopy_macro_order.empty ())
      return;
    // Draw chunks strictly front-to-back within each tier so hardware early-Z
    // rejects occluded distant hillsides behind nearer forested ridges.
    auto by_near = [] (const auto& a, const auto& b) {
      return a.first < b.first;
    };
    std::ranges::sort (m_canopy_order, by_near);
    std::ranges::sort (m_canopy_macro_order, by_near);

    static_assert (sizeof (shaders::terrain::Terrain) ==
                   sizeof (shaders::far_canopy::Terrain));
    static_assert (sizeof (shaders::far_canopy::Chunk) ==
                   sizeof (shaders::far_canopy_macro::Chunk));
    const float macro_handoff_flag = use_stand_bricks ? 1.0f : 0.0f;
    auto emit_chunks = [&] (const auto& list, float handoff_flag) {
      for (const auto& [dist2, idx] : list) {
        (void)dist2;
        const render::ChunkDraw& c = chunks[idx];
        // Ground and canopy must morph on the same triangles: a coarser
        // shell can pass below the ground and reveal entire strips at once.
        const int lod = std::clamp (int (c.lod), 0, lod_count - 1);
        const bool patch = c.cells == render::terrain_patch_cells;
        shaders::far_canopy::Chunk chunk {};
        chunk.placement = { float (c.x0),
                            float (c.z0),
                            lod_step[lod],
                            float (patch ? patch_verts (lod)
                                         : lod_verts[lod]) };
        chunk.morph = { c.morph_start,
                        c.morph_end,
                        lod_step[std::min (lod + 1, lod_count - 1)],
                        handoff_flag };
        chunk.offset = { c.offset_x, 0, c.offset_z, 0 };
        device.set_uniforms (2, chunk);
        device.draw_indexed (patch ? terrain.patch_indices (lod)
                                   : terrain.chunk_indices (lod),
                             IndexType::uint32,
                             patch ? terrain.patch_index_count (lod)
                                   : terrain.chunk_index_count (lod));
      }
    };

    if (!m_canopy_order.empty ()) {
      device.set_pipeline (m_canopy);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, terrain_uniforms);
      device.set_texture (0, terrain.heights ());
      device.set_texture (1, terrain.normals ());
      device.set_texture (
        2, terrain.ground () ? terrain.ground () : m_frame.clear ());
      device.set_texture (
        3, terrain.landscape () ? terrain.landscape () : m_frame.clear ());
      device.set_texture (5, m_crown_tile_a);
      device.set_texture (6, m_crown_tile_b);
      device.set_texture (7, m_canopy_species);
      device.set_texture (4, terrain.fine_heights ());
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      device.set_texture (9, m_closure);
      m_frame.bind_world_gi (10, 11, 12);
      device.set_texture (14, water.levels ? water.levels : m_frame.black ());
      emit_chunks (m_canopy_order, 0.0f);
    }
    if (!m_canopy_macro_order.empty ()) {
      if (use_stand_bricks)
        m_frame.split_scene_pass ("far canopy: macro");
      device.set_pipeline (m_canopy_macro);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, terrain_uniforms);
      device.set_texture (0, terrain.heights ());
      device.set_texture (1, terrain.normals ());
      device.set_texture (
        2, terrain.ground () ? terrain.ground () : m_frame.clear ());
      device.set_texture (
        3, terrain.landscape () ? terrain.landscape () : m_frame.clear ());
      device.set_texture (6, m_crown_tile_b);
      device.set_texture (7, m_canopy_species);
      device.set_texture (4, terrain.fine_heights ());
      device.set_texture (9, m_closure);
      m_frame.bind_world_gi (10, 11, 12);
      emit_chunks (m_canopy_macro_order, macro_handoff_flag);
    }
  }

  void ForestPass::draw_shadow_cascade (std::size_t index,
                                        const Transient& caster_block) {
    if (!m_count || index >= m_shadow_visible.size () ||
        !m_shadow_visible[index] || !m_shadow_block[index].data ||
        !m_shadow_arguments[index])
      return;
    Device& device = m_frame.device ();
    const bool far = index == render::LocalShadowParams::far;
    device.set_pipeline (far ? m_far_shadow : m_shadow_pipeline);
    device.set_buffer (0, caster_block);
    device.set_buffer (1, m_shadow_block[index]);
    device.set_buffer (3, m_shadow_visible[index]);
    device.set_buffer (4, m_shadow_candidates[index]);
    if (!far)
      device.set_buffer (5, m_vertices);
    for (std::uint32_t cls = 0; cls < forest_shadow_classes; ++cls) {
      shaders::forest_shadow::Draw draw {};
      draw.class_ = { float (cls), 0, 0, 0 };
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (far ? m_far_indices : m_indices,
                                    far ? IndexType::uint16 : IndexType::uint32,
                                    m_shadow_arguments[index],
                                    cls * sizeof (DrawIndexedIndirectArgs));
    }
  }

  void ForestPass::draw_falling_leaves (const TerrainPass& terrain) {
    if (!terrain.have () || !m_litter || m_frame.scene_closed ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    constexpr float cell_metres = 1.2f;
    constexpr int side = 64;
    const Vec3 camera = position_value (m_frame.params ().camera_pos);
    const auto& t = terrain.params ();
    if (t.scale[0] <= 0.0f || t.scale[2] <= 0.0f ||
        !std::isfinite (camera[0]) || !std::isfinite (camera[2]))
      return;
    shaders::leaves::Leaves leaves {};
    leaves.window = { std::floor (camera[0] / cell_metres) - side / 2,
                      std::floor (camera[2] / cell_metres) - side / 2,
                      float (side),
                      cell_metres };
    leaves.lattice = {
      1.0f / t.scale[0], 1.0f / t.scale[2], t.scale[1], float (t.width)
    };
    const TerrainPass::FineLookup fine = terrain.fine_lookup ();
    leaves.fine_window = fine.window;
    leaves.fine_mask = fine.mask;
    leaves.stand_field = { 1.0f,
                           m_stand_inverse_period[0],
                           m_stand_inverse_period[1],
                           0.5f * side * cell_metres };
    device.set_pipeline (m_leaves);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, leaves);
    device.set_texture (0, terrain.heights ());
    device.set_texture (2, terrain.fine_heights ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    bind_stand ();
    m_frame.bind_world_gi (11, 12, 13);
    device.draw (6, side * side);
  }
}
