// Boulders pass: glacial boulder records, subdivided icosahedron topology,
// compute visibility culling, scene drawing, and near-cascade shadow casting.
#ifndef MOPPE_RENDERER_WORLD_BOULDERS_PASS_HH
#define MOPPE_RENDERER_WORLD_BOULDERS_PASS_HH

#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/boulder_hull.hh>
#include <moppe/renderer/world/river_rocks.hh>
#include <moppe/renderer/world/terrain_pass.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::world {
  struct RockCullJob {
    Transient uniforms {};
    Transient ranges {}, scree_ranges {};
    Buffer candidates {};
    Buffer arguments {};
    std::uint32_t groups = 0, scree_groups = 0;
    bool shadow = false;
    bool active = false;
  };

  class BouldersPass {
  public:
    BouldersPass (core::FrameContext& frame, core::ShadowPass& shadow);

    void set_boulders (const render::BoulderSetup& setup,
                       std::span<const render::BoulderInstance> instances);

    void
    begin_boulder_tiles (spatial_extent_t period, int tiles_x, int tiles_z);
    void set_boulder_tile (int tx,
                           int tz,
                           std::span<const render::BoulderInstance> instances);
    void evict_boulder_tile (int tx, int tz);
    void begin_frame ();
    std::span<const RiverRocks::RockLanes> river_rocks ();
    void record_ray_casters () const;
    std::span<const LocalStone> stones () const {
      return m_window.stones ();
    }

    RockCullJob prepare_cull (const Mat4& view,
                              const position_t& eye,
                              pixels_t height,
                              const core::ShadowInset* inset = nullptr);
    void dispatch_cull (const RockCullJob& job);

    void dispatch_scree (const RockCullJob& job,
                         TerrainPass& terrain,
                         const TerrainStandInfo& stand,
                         const TerrainWaterInfo& water);

    void draw_boulders (TerrainPass& terrain, const TerrainWaterInfo& water);
    void draw_shadow_cascade (const Transient& caster_block,
                              bool inset,
                              Texture ground);

    bool has_boulders () const {
      return m_count > 0;
    }

  private:
    static std::uint64_t tile_key (int x, int z) {
      return (static_cast<std::uint64_t> (static_cast<std::uint32_t> (x))
              << 32) |
             static_cast<std::uint32_t> (z);
    }

    void destroy_boulder_buffers ();
    void ensure_topology ();
    void allocate_cull_buffers ();
    void upload_tiles ();
    void draw_chips ();
    bool near_tile (std::uint64_t key,
                    const position_t& eye,
                    meters_t reach = 49.f * u::m) const;

    struct TileAllocation {
      std::uint32_t count = 0;
      std::vector<std::uint32_t> blocks;
      std::vector<std::array<std::uint32_t, 2>> ranges;
      std::vector<BoulderSeed> seeds;
    };

    struct PendingTileUpload {
      std::uint64_t key = 0;
      std::uint32_t count = 0;
      std::vector<std::uint32_t> blocks;
      std::vector<std::array<float, 4>> rows;
    };

    struct RetiredBlock {
      std::uint64_t ready_frame = 0;
      std::uint32_t block = 0;
    };

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    Pipeline m_draw, m_shadow_pipeline, m_cull, m_scree, m_fibres;
    Buffer m_records, m_candidates, m_arguments, m_shadow_candidates,
      m_shadow_arguments, m_corners, m_indices;
    Buffer m_chips, m_chip_arguments, m_chip_counts;
    bool m_chips_visible = false;
    std::uint32_t m_count = 0;
    std::uint32_t m_class_capacity = 0;
    plan_extent_t m_period {};
    std::array<int, 2> m_dimensions {};
    Transient m_block, m_shadow_block;
    BoulderWindow m_window;
    RiverRocks m_river;
    std::vector<BoulderSeed> m_static_seeds;
    bool m_streaming = false;
    bool m_pool_full_logged = false;
    std::uint32_t m_pool_blocks = 0;
    std::uint64_t m_frame_serial = 0;
    std::vector<std::uint32_t> m_free_blocks;
    std::deque<RetiredBlock> m_retired_blocks;
    std::unordered_map<std::uint64_t, TileAllocation> m_tile_allocations;
    std::deque<PendingTileUpload> m_pending_uploads;
    std::vector<std::array<std::uint32_t, 2>> m_cull_blocks, m_near_blocks;
  };
}

#endif
