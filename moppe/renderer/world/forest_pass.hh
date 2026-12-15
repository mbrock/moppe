// Forest pass: botanical tree archetypes, stand canopy/litter rasters,
// compute visibility culling for camera and sun cascades, tree drawing,
// shadow casting, and falling autumn leaves.
#ifndef MOPPE_RENDERER_WORLD_FOREST_PASS_HH
#define MOPPE_RENDERER_WORLD_FOREST_PASS_HH

#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/forest_grid.hh>
#include <moppe/renderer/world/terrain_pass.hh>

#include <tree_steps.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::world {
  constexpr std::uint32_t forest_species = tree_steps::species;
  constexpr std::uint32_t forest_variants = tree_steps::variants;
  constexpr std::uint32_t forest_tiers = tree_steps::tiers;
  constexpr std::uint32_t forest_draw_tiers = forest_tiers + 1;
  constexpr std::uint32_t forest_shadow_classes =
    forest_species * forest_variants;
  constexpr std::uint32_t forest_classes =
    forest_shadow_classes * forest_draw_tiers;
  static_assert (forest_classes <= 64);
  // Indices of the far cascade's stand-in for a tree: a double cone.
  constexpr std::uint32_t far_tree_indices = 36;
  // Indices of the 5x5 terrain-conforming root-contact AO grounding skirt.
  constexpr std::uint32_t root_ao_indices = 96;
  // Indices per 4x4x4 voxel brick front-3-face prism (6 triangles, 7 vertices).
  constexpr std::uint32_t brick_prism_indices = 18;
  // Two triangles per column in a 4x4 distant stand.
  constexpr std::uint32_t stand_crown_indices = 16 * 6;
  // Maximum active stand records per frame
  // partitioned across 3 front-to-back rings: L1 (24576), L2 (24576), L3
  // (16384).
  constexpr std::uint32_t stand_brick_rings = 3;
  constexpr std::uint32_t max_stand_bricks = 65536;

  struct ForestCullJob {
    shaders::forest_cull::Forest forest {};
    Transient ranges {};
    Buffer candidates {};
    Buffer visible {};
    Buffer arguments {};
    std::uint32_t groups = 0;
    bool active = false;
  };

  struct StandCullJob {
    shaders::stand_brick_cull::Stand stand {};
    bool active = false;
  };

  class ForestPass {
  public:
    ForestPass (core::FrameContext& frame, core::ShadowPass& shadow);

    // Returns true when stand rasters changed and terrain GI/cache should
    // re-bake.
    bool set_forest (const render::ForestSetup& setup,
                     std::span<const render::ForestInstance> instances);

    // Uploads decoupled global stand rasters (closure + litter) once per world.
    bool set_stand (const render::ForestStandSetup& setup);

    // Initializes the fixed-budget GPU block pool for per-tile streaming.
    void begin_forest_tiles (spatial_extent_t period, int tiles_x, int tiles_z);

    // Stages one periodic forest tile into the streaming block pool.
    void set_forest_tile (int tx,
                          int tz,
                          std::span<const render::ForestInstance> instances);

    // Releases a resident or pending forest tile and retires its pool blocks.
    void evict_forest_tile (int tx, int tz);

    // Reclaims retired GPU blocks and flushes staged tile uploads inside the
    // active frame's command buffer. Returns true when any tile upload landed.
    bool begin_frame ();

    // Returns true when an instance slot was queued for removal.
    bool remove_forest_tree (std::uint32_t tree_id);

    ForestCullJob prepare_cull (const Mat4& view,
                                const Vec3& eye,
                                float height,
                                bool shadow,
                                std::size_t cascade = 0);
    void dispatch_cull_pass (const ForestCullJob& job, int pass);

    StandCullJob
    prepare_stand_cull (const Mat4& view, const Vec3& eye, float height);
    void dispatch_stand_cull (const StandCullJob& job,
                              const TerrainPass& terrain,
                              const TerrainWaterInfo& water);

    void draw_forest (const TerrainPass& terrain,
                      const TerrainWaterInfo& water);
    void draw_far_canopy (const TerrainPass& terrain,
                          const TerrainWaterInfo& water);
    void draw_falling_leaves (const TerrainPass& terrain);
    void draw_shadow_cascade (std::size_t index, const Transient& caster_block);

    void bind_stand ();
    TerrainStandInfo stand_info () const;
    std::array<float, 4> stand_field () const;

    bool has_trees () const {
      return m_count > 0;
    }
    Texture closure () const {
      return m_closure;
    }
    void log_cull_lanes () const;

  private:
    static std::uint64_t tile_key (int x, int z) {
      return (static_cast<std::uint64_t> (static_cast<std::uint32_t> (x))
              << 32) |
             static_cast<std::uint32_t> (z);
    }

    void ensure_draw_resources ();
    void ensure_crown_atlas ();
    void ensure_foliage_atlas ();
    void destroy_forest_buffers ();
    float sample_stand_closure (const Vec3& root, float fallback) const;
    void upload_stand_textures (std::uint32_t size,
                                std::span<const std::uint8_t> closure_rgba,
                                std::span<const std::uint8_t> species_rgba);

    std::vector<float>
    spread_stand (const render::ForestSetup& setup,
                  std::span<const render::ForestInstance> instances,
                  const Vec3& period,
                  bool& stand_updated);

    struct TileAllocation {
      std::vector<std::uint32_t> blocks;
      std::vector<std::uint32_t> tree_ids;
    };

    struct PendingTileUpload {
      std::uint64_t key = 0;
      bool fade_in = false;
      int tx = 0;
      int tz = 0;
      std::uint32_t count = 0;
      float low = 0.0f;
      float high = 0.0f;
      float bound = 0.0f;
      float crown = 0.0f;
      std::vector<std::uint32_t> blocks;
      std::vector<std::uint32_t> tree_ids;
      std::vector<std::array<float, 4>> rows;
    };

    struct RetiredBlock {
      std::uint64_t ready_frame = 0;
      std::uint32_t block = 0;
    };

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    detail::ForestGrid m_grid;
    Buffer m_classified;
    std::size_t m_scratch_capacity = 0;
    std::array<std::size_t, 3> m_capacity {}, m_lanes {};

    Pipeline m_draw, m_draw_wood, m_draw_opaque, m_draw_handoff, m_draw_bricks,
      m_root_ao, m_cull, m_shadow_pipeline, m_far_shadow, m_leaves, m_canopy,
      m_canopy_macro, m_stand_cull, m_draw_stand_bricks;
    Buffer m_far_indices, m_root_ao_indices, m_brick_indices;
    Buffer m_records, m_candidates, m_visible, m_arguments, m_vertices,
      m_indices, m_brick_headers, m_brick_cells, m_brick_tree_headers,
      m_brick_map, m_stand_bricks, m_stand_arguments;
    bool m_stand_active = false;
    std::uint32_t m_count = 0;
    std::uint32_t m_class_first[forest_classes] {};
    std::uint32_t m_class_count[forest_classes] {};
    std::uint32_t m_hero_card_first[forest_shadow_classes] {};
    std::uint32_t m_hero_card_count[forest_shadow_classes] {};
    std::uint32_t m_brick_coarse_tree[forest_shadow_classes] {};
    std::uint32_t m_brick_fine_tree[forest_shadow_classes] {};
    Transient m_block;
    Transient m_tile_coverage;
    bool m_first_upload = true;
    std::array<Buffer, 2> m_shadow_candidates, m_shadow_visible,
      m_shadow_arguments;
    std::array<Transient, 2> m_shadow_block;
    Texture m_closure, m_canopy_species, m_litter;
    Texture m_crown_tile_a, m_crown_tile_b, m_crown_profiles;
    Texture m_foliage_atlas, m_foliage_normal;
    std::vector<std::uint8_t> m_closure_r;
    std::uint32_t m_closure_size = 0;
    static constexpr std::uint32_t stand_grid_side = 64;
    std::array<std::uint8_t, stand_grid_side * stand_grid_side>
      m_stand_max_grid {};
    bool m_has_far_canopy = false;
    std::vector<std::pair<float, std::uint32_t>> m_canopy_order,
      m_canopy_macro_order;
    std::array<float, 2> m_stand_inverse_period {};
    std::vector<std::uint32_t> m_slot_of_instance;
    std::unordered_map<std::uint32_t, std::uint32_t> m_slot_of_tree_id;
    std::vector<std::uint32_t> m_pending_removals;
    bool m_streaming = false;
    bool m_pool_full_logged = false;
    std::uint32_t m_pool_blocks = 0;
    std::uint64_t m_frame_serial = 0;
    std::vector<std::uint32_t> m_free_blocks;
    std::deque<RetiredBlock> m_retired_blocks;
    std::unordered_map<std::uint64_t, TileAllocation> m_tile_allocations;
    std::deque<PendingTileUpload> m_pending_uploads;
    std::vector<detail::ForestGrid::Block> m_cull_blocks, m_upload_ranges;
  };
}

#endif
