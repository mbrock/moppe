// Forest pass: botanical tree archetypes, stand canopy/litter rasters,
// compute visibility culling for camera and sun cascades, tree drawing,
// shadow casting, and falling autumn leaves.
#ifndef MOPPE_RENDERER_WORLD_FOREST_PASS_HH
#define MOPPE_RENDERER_WORLD_FOREST_PASS_HH

#include <moppe/renderer/core/shadow_inset.hh>
#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/forest_grid.hh>
#include <moppe/renderer/world/forest_slots.hh>
#include <moppe/renderer/world/near_canopy.hh>
#include <moppe/renderer/world/root_field.hh>
#include <moppe/renderer/world/terrain_pass.hh>
#include <moppe/shared/play_season.hh>

#include <tree_steps.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::world {
  // A tree has four float4 rows. One workgroup reads a block of trees.
  using TreeRecord = std::array<std::array<float, 4>, 4>;
  static_assert (sizeof (TreeRecord) == 64);

  constexpr std::uint32_t forest_species = tree_steps::species;
  constexpr std::uint32_t forest_variants = tree_steps::variants;
  constexpr std::uint32_t forest_tiers = tree_steps::tiers;
  constexpr std::uint32_t forest_draw_tiers = forest_tiers + 2;
  constexpr std::uint32_t forest_shadow_classes =
    forest_species * forest_variants;
  constexpr std::uint32_t forest_classes =
    forest_shadow_classes * forest_draw_tiers;
  static_assert (forest_shadow_classes <= 64);
  // Indices of the far cascade's stand-in for a tree: a double cone.
  constexpr std::uint32_t far_tree_indices = 36;
  // Indices of the 5x5 terrain-conforming root-contact AO grounding skirt.
  constexpr std::uint32_t root_ao_indices = 96;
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

    std::span<const RootField> root_fields ();

    // Returns true when stand rasters changed and terrain GI/cache should
    // re-bake.
    bool set_forest (const render::ForestSetup& setup,
                     std::span<const render::ForestInstance> instances);

    // Uploads decoupled global stand rasters (closure + litter) once per world.
    bool set_stand (const render::ForestStandSetup& setup);

    // Starts an empty block pool for per-tile streaming.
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
                                const position_t& eye,
                                pixels_t height,
                                bool shadow,
                                std::size_t cascade = 0,
                                const core::ShadowInset& inset = {});
    void dispatch_cull_pass (const ForestCullJob& job, int pass);

    StandCullJob prepare_stand_cull (const Mat4& view, const position_t& eye);
    void dispatch_stand_cull (const StandCullJob& job,
                              const TerrainPass& terrain,
                              const TerrainWaterInfo& water);

    void draw_forest (const TerrainPass& terrain,
                      const TerrainWaterInfo& water);
    void draw_far_canopy (const TerrainPass& terrain,
                          const TerrainWaterInfo& water);
    void draw_falling_leaves (const TerrainPass& terrain);
    void draw_shadow_cascade (std::size_t index,
                              const Transient& caster_block,
                              bool inset);

    void bind_stand ();
    TerrainStandInfo stand_info () const;
    std::array<float, 4> stand_field () const;

    bool has_trees () const {
      return m_count > 0;
    }
    // Null until the prototype is switched on (see near_canopy.hh).
    NearCanopy* near_canopy () {
      return NearCanopy::wanted () && m_streaming ? &m_near_canopy : nullptr;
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
    void build_crown_relief ();
    void ensure_foliage_atlas ();
    void destroy_forest_buffers ();
    proportion_t sample_stand_closure (const position_t& root,
                                       proportion_t fallback) const;
    void upload_stand_textures (std::uint32_t size,
                                std::span<const std::uint8_t> closure_rgba,
                                std::span<const std::uint8_t> species_rgba,
                                std::span<const std::uint8_t> litter,
                                std::uint32_t litter_size);

    std::vector<proportion_t>
    spread_stand (const render::ForestSetup& setup,
                  std::span<const render::ForestInstance> instances,
                  plan_extent_t period,
                  bool& stand_updated);

    using TileAllocation = std::vector<detail::ForestBlock>;

    struct PendingTileUpload {
      std::uint64_t key = 0;
      bool fade_in = false;
      int tx = 0;
      int tz = 0;
      detail::ForestGrid::Bounds bounds;
      TileAllocation blocks;
      std::vector<TreeRecord> records;
    };

    struct RetiredBlock {
      std::uint64_t ready_frame = 0;
      std::uint32_t block = 0;
    };

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;
    const bool m_all_tiles;

    int m_foliage_stage = game::play_date ().foliage_stage ();
    std::vector<render::TreeRoots> m_roots;
    std::vector<RootField> m_root_fields;
    detail::ForestGrid m_grid;
    NearCanopy m_near_canopy;
    Buffer m_classified;
    std::size_t m_scratch_capacity = 0;
    std::array<std::size_t, 3> m_capacity {}, m_lanes {};

    Pipeline m_draw, m_draw_wood, m_draw_opaque, m_draw_handoff, m_root_ao,
      m_cull, m_shadow_pipeline, m_far_shadow, m_leaves, m_canopy_macro,
      m_stand_cull, m_draw_stand_bricks, m_copy_trees;
    Buffer m_far_indices, m_root_ao_indices, m_stand_indices;
    Buffer m_records, m_candidates, m_visible, m_arguments, m_vertices,
      m_indices, m_stand_bricks, m_stand_arguments;
    bool m_stand_active = false;
    std::uint32_t m_count = 0;
    std::uint32_t m_class_first[forest_classes] {};
    std::uint32_t m_class_count[forest_classes] {};
    // The leaf cards of tier 3, then those of the close tier.
    std::uint32_t m_hero_card_first[2 * forest_shadow_classes] {};
    std::uint32_t m_hero_card_count[2 * forest_shadow_classes] {};
    Transient m_block;
    Transient m_tile_coverage;
    bool m_first_upload = true;
    std::array<Buffer, 2> m_shadow_candidates, m_shadow_visible,
      m_shadow_arguments;
    std::array<Transient, 2> m_shadow_block;
    Texture m_closure, m_canopy_species, m_litter, m_live_stand;
    Texture m_crown_relief, m_crown_profiles;
    Texture m_foliage_atlas, m_foliage_normal;
    Texture m_shoot_atlas, m_shoot_normal;
    std::vector<std::uint8_t> m_closure_r;
    std::uint32_t m_closure_size = 0;
    static constexpr std::uint32_t stand_grid_side = 64;
    std::array<std::uint8_t, stand_grid_side * stand_grid_side>
      m_stand_max_grid {};
    bool m_has_far_canopy = false;
    std::vector<TerrainPass::OrderedChunk> m_canopy_macro_order;
    std::array<float, 2> m_stand_inverse_period {};
    std::vector<std::uint32_t> m_slot_of_instance;
    std::vector<std::uint32_t> m_pending_removals;
    bool m_streaming = false;
    std::uint32_t m_next_block = 0;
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
