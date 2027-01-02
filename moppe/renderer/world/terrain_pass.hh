// Terrain pass: height and normal textures, material sheets, sastrugi snow
// relief ring, toroidal ground+road material cache, GPU-baked horizon GI,
// chunk strip drawing, road ribbons, and terrain shadow casting.
#ifndef MOPPE_RENDERER_WORLD_TERRAIN_PASS_HH
#define MOPPE_RENDERER_WORLD_TERRAIN_PASS_HH

#include <moppe/renderer/core/indirect_pass.hh>
#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/fine_uploads.hh>
#include <moppe/renderer/world/material_cache.hh>
#include <moppe/renderer/world/near_canopy.hh>
#include <moppe/renderer/world/portal_patches.hh>
#include <moppe/renderer/world/terrain_grid.hh>
#include <moppe/renderer/world/tread_tiles.hh>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  struct LocalStone;
  struct RootField;
  // Terrain and distant canopy sort the same periodic copy front to back.
  struct ChunkBounds {
    meters_t x0, x1, z0, z1;

    ChunkBounds (const render::TerrainParams& t, const render::ChunkDraw& c)
        : x0 ((float (c.x0) * t.scale[0] + c.offset_x) * u::m),
          x1 ((float (c.x0 + c.cells) * t.scale[0] + c.offset_x) * u::m),
          z0 ((float (c.z0) * t.scale[2] + c.offset_z) * u::m),
          z1 ((float (c.z0 + c.cells) * t.scale[2] + c.offset_z) * u::m) {}

    square_meters_t distance_squared (const position_t& eye) const {
      const meters_t dx =
        std::max ({ 0.0f * u::m, x0 - x_of (eye), x_of (eye) - x1 });
      const meters_t dz =
        std::max ({ 0.0f * u::m, z0 - z_of (eye), z_of (eye) - z1 });
      return dx * dx + dz * dz;
    }
  };

  // Stand rasters supplied by ForestPass for terrain shading and GI baking.
  struct TerrainStandInfo {
    Texture closure {};
    Texture litter {};
    std::array<float, 2> inverse_period {};
    Texture live_stand {};
  };

  // Water rasters supplied by WaterPass for terrain shoreline shading.
  struct TerrainWaterInfo {
    Texture levels {};
    Texture shore_surf {};
    Texture still {};
    std::array<float, 2> shore_size {};
    Texture flow {};
    unsigned flow_rows = 0;
  };

  class TerrainPass {
  public:
    TerrainPass (core::FrameContext& frame, core::ShadowPass& shadow);

    void set_terrain (const render::TerrainParams& params,
                      std::span<const terrain::SurfaceElevation> heights,
                      std::span<const terrain::TerrainNormal> normals);

    void set_terrain_layer (render::Renderer::TerrainLayer layer,
                            const render::TexturePixels& pixels);

    void set_roads (const render::Renderer::RoadSetup& setup);

    void set_snow_relief (plan_position_t origin,
                          meters_t span,
                          meters_t depth,
                          int side,
                          std::span<const std::uint8_t> pixels);

    void
    set_fine_terrain_window (const render::Renderer::FineTerrainWindow& window);
    void upload_fine_terrain_tile (
      int slot_x,
      int slot_z,
      int tile_side,
      std::span<const terrain::SurfaceElevation> heights);
    void flush_fine_tiles ();

    void clear_chunks ();
    void mark_gi_dirty ();
    void mark_cache_dirty ();

    void update_gi (Texture canopy_closure);
    // Follows the eye before the frame's uniforms are written. The sweep
    // itself waits for UPDATE_GI, once the frame is open.
    void follow_canopy (NearCanopy* canopy, const position_t& eye);
    core::GroundLight bounce_ground ();
    void update_cache (const TerrainStandInfo& stand,
                       const TerrainWaterInfo& water);

    void draw_terrain (const render::ChunkDraw* chunks,
                       int count,
                       const TerrainStandInfo& stand,
                       const TerrainWaterInfo& water);

    void draw_shadow_cascade (const render::ShadowCascade& cascade,
                              std::size_t index,
                              const Transient& caster_block,
                              const TerrainStandInfo& stand,
                              const TerrainWaterInfo& water);

    static bool use_terrain_cache ();
    bool prepare_ways ();
    void survey_ways (const TerrainStandInfo& stand,
                      const TerrainWaterInfo& water);

    void prepare_contacts (const render::FrameParams& params,
                           std::span<const LocalStone> stones,
                           std::span<const RootField> roots);
    void bind_contacts () const;
    Buffer scatter_grid () const {
      return m_scatter_grid;
    }
    void set_scree (Buffer chips) {
      m_scree_chips = chips;
    }
    void bind_stone_contacts () const;
    void bind_roads (int first = 3);
    void bind_ground_textures (const TerrainStandInfo& stand);

    shaders::terrain::Terrain
    terrain_block (const TerrainStandInfo& stand,
                   const TerrainWaterInfo& water) const;

    core::WorldLighting world_lighting (Texture canopy_closure) const;

    // Where the refined tiles stand and which hold their heights, as the
    // shaders' FINE-WINDOW and FINE-MASK read them.
    struct FineLookup {
      std::array<float, 4> window;
      std::array<float, 4> mask;
    };
    FineLookup fine_lookup () const;

    bool have () const {
      return m_have;
    }
    const render::TerrainParams& params () const {
      return m_params;
    }
    bool near_ways () const {
      return !m_pages.empty ();
    }
    Texture heights () const {
      return m_heights;
    }
    Texture fine_heights () const {
      return m_fine_heights ? m_fine_heights : m_heights;
    }
    Texture normals () const {
      return m_normals;
    }
    Texture detail () const {
      return m_detail;
    }
    Texture landscape () const {
      return m_landscape;
    }
    Texture ground () const {
      return m_ground;
    }
    Texture plants () const {
      return m_plants;
    }
    Texture more_plants () const {
      return m_more_plants;
    }
    Texture scars () const {
      return m_scars;
    }
    Texture bedrock () const {
      return m_bedrock;
    }
    const std::vector<render::ChunkDraw>& chunks () const {
      return m_chunks;
    }
    struct OrderedChunk {
      square_meters_t distance_squared;
      std::uint32_t index;
    };
    void draw_canopy_grid (std::span<const OrderedChunk> order) const;
    Buffer patch_indices (int lod) const {
      return m_strips[water_grid (lod).strip ()].indices;
    }
    std::uint32_t patch_index_count (int lod) const {
      return m_strips[water_grid (lod).strip ()].count;
    }

  private:
    void mark_fine_tile_dirty (int slot_x, int slot_z);
    void ensure_terrain_cache ();
    void ensure_terrain_gi ();
    void bind_ground (const TerrainStandInfo& stand,
                      const TerrainWaterInfo& water);
    void bind_ground_cached (const TerrainStandInfo& stand,
                             const TerrainWaterInfo& water);
    shaders::terrain::Cache terrain_cache_block () const;
    void draw_chunks (const auto& chunks) const;
    void draw_tread_tiles (bool field);
    void draw_road_ribbons (const TerrainStandInfo& stand,
                            const TerrainWaterInfo& water);

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    Pipeline m_draw, m_draw_far, m_ribbon, m_cache_bake, m_gi_bake,
      m_shadow_pipeline, m_fine_blit;
    Pipeline m_portal, m_portal_far;
    Pipeline m_tread, m_tread_field, m_tread_loose, m_tread_caster;
    Pipeline m_survey, m_field_survey;
    PortalPatches m_portal_patches;
    render::TerrainParams m_params {};
    bool m_have = false;
    Texture m_heights, m_normals, m_detail, m_fine_heights;
    bool m_fine_initialized = false;
    render::Renderer::FineTerrainWindow m_fine_window {};
    std::vector<PendingFineTile> m_pending_fine_tiles;
    // Periodic 1024x1024 GPU-baked terrain + porous-canopy GI:
    // sky_gi: RG bent normal xz (signed byte), B total sky visibility
    // (terrain + canopy), A bare-earth sky visibility; horizon_a/b: 8
    // bare-earth azimuth horizon sines (0..315 deg).
    Pipeline m_bounce;
    Texture m_ground_light;
    Texture m_sky_gi, m_horizon_a, m_horizon_b;
    bool m_gi_dirty = false;
    std::uint64_t m_gi_revision = 0, m_near_revision = 0;
    // The world's sky map with the near canopy's below it, and the
    // foliage it is swept from. Frames in flight keep theirs.
    Pipeline m_near_bake;
    Texture m_near_sky;
    std::array<Texture, 4> m_foliage {};
    std::size_t m_foliage_turn = 0;
    NearCanopy* m_near_canopy = nullptr;
    bool m_near_dirty = false;
    void bake_near_canopy ();
    // Four-attachment world-space dry ground and road material cache:
    // [0] RGBA8 albedo+rough, [1] RGBA8 dry slope+snow/flute,
    // [2] RGBA8 macro normal+compaction/puddle, [3] RGBA8 grain+canopy.
    std::array<Texture, 4> m_cache_atlas {};
    MaterialCache m_cache;
    // Ring of snow-relief textures (frames_in_flight + 1) so CPU updates
    // never overwrite shared memory while the GPU still samples an earlier
    // frame's shifted snow window.
    std::vector<Texture> m_snow;
    std::uint32_t m_snow_slot = 0;
    std::uint32_t m_snow_side = 0;
    std::array<float, 4> m_snow_window {};
    Texture m_landscape, m_ground, m_plants, m_more_plants, m_scars, m_bedrock;
    struct Strip {
      Buffer indices;
      std::uint32_t count = 0;
    };
    std::array<Strip, std::bit_width (unsigned (chunk_cells))> m_strips {};
    std::vector<render::ChunkDraw> m_chunks;
    render::Renderer::RoadSetup m_road_setup {};
    Transient m_contacts {}, m_empty_scree {};
    std::uint32_t m_tyre_index = 0;
    Buffer m_scatter_grid, m_scree_chips;
    Buffer m_road_rows, m_road_index, m_no_roads;
    // The segments' rows and bucket index on the CPU too, to gather only
    // those near the camera for the instanced road-ribbon draws.
    std::vector<std::array<float, 4>> m_road_segments;
    std::vector<std::uint32_t> m_road_buckets;
    std::vector<std::uint32_t> m_deck_segments;
    std::vector<std::uint32_t> m_ribbon_seen;
    std::uint32_t m_ribbon_stamp = 0;
    struct RibbonGrid {
      int rows, columns;
      std::vector<std::array<float, 4>> instances {};
      Buffer indices {};
      std::uint32_t index_count = 0;
    };
    // A trail tread is much narrower than a carriageway. Keep the six
    // bank intervals on each side, and identical end rows across all
    // trails so a change of longitudinal resolution cannot split a join.
    std::array<RibbonGrid, 6> m_ribbons {
      { { 33, 53 }, { 17, 53 }, { 9, 53 }, { 33, 29 }, { 17, 29 }, { 9, 29 } }
    };
    bool m_loose_tread = false;
    meters_t m_tread_radius {};

    TreadTiles m_tread_tiles;
    std::vector<TreadTiles::TileWords> m_pages;
    std::array<Strip, TreadTiles::levels> m_tile_mesh {};
    std::array<Transient, TreadTiles::levels> m_tiles {}, m_floor_tiles {};
    meters_t m_floor_radius {};
    plan_displacement_t m_floor_offset {};
    meters_t m_floor_pitch {};
    Buffer m_nodes;
    unsigned m_widest = 0;
  };
}

#endif
