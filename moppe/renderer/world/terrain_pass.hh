// Terrain pass: height and normal textures, material sheets, sastrugi snow
// relief ring, toroidal ground+road material cache, GPU-baked horizon GI,
// chunk strip drawing, road ribbons, and terrain shadow casting.
#ifndef MOPPE_RENDERER_WORLD_TERRAIN_PASS_HH
#define MOPPE_RENDERER_WORLD_TERRAIN_PASS_HH

#include <moppe/renderer/core/indirect_pass.hh>
#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/material_cache.hh>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // The terrain's chunk levels, as the game's culling chooses them: a step
  // of source samples per rendered cell and vertices per chunk row.
  constexpr int chunk_cells = render::terrain_chunk_cells;
  constexpr int lod_count = int (render::TerrainLod::Count);
  constexpr float lod_step[lod_count] = { 0.25f, 1.0f, 2.0f, 4.0f, 8.0f };
  constexpr int lod_verts[lod_count] = { chunk_cells * 4 + 1,
                                         chunk_cells + 1,
                                         chunk_cells / 2 + 1,
                                         chunk_cells / 4 + 1,
                                         chunk_cells / 8 + 1 };

  inline int patch_verts (int lod) {
    return (lod_verts[lod] - 1) * render::terrain_patch_cells / chunk_cells + 1;
  }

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
  };

  // Water rasters supplied by WaterPass for terrain shoreline shading.
  struct TerrainWaterInfo {
    Texture levels {};
    Texture shore_surf {};
    Texture still {};
    std::array<float, 2> shore_size {};
    Texture flow {};
  };

  class TerrainPass {
  public:
    TerrainPass (core::FrameContext& frame, core::ShadowPass& shadow);

    void set_terrain (const render::TerrainParams& params,
                      std::span<const terrain::SurfaceElevation> heights,
                      std::span<const terrain::TerrainNormal> normals);

    void set_terrain_materials (const render::TexturePixels& landscape,
                                const render::TexturePixels& ground,
                                const render::TexturePixels& plants,
                                const render::TexturePixels& more_plants,
                                const render::TexturePixels& scars,
                                const render::TexturePixels& bedrock);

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
    Buffer chunk_indices (int lod) const {
      return m_chunk_indices[lod];
    }
    std::uint32_t chunk_index_count (int lod) const {
      return m_chunk_index_count[lod];
    }
    Buffer patch_indices (int lod) const {
      return m_patch_indices[lod];
    }
    std::uint32_t patch_index_count (int lod) const {
      return m_patch_index_count[lod];
    }

  private:
    bool use_terrain_cache () const;
    void mark_fine_tile_dirty (int slot_x, int slot_z);
    void ensure_terrain_cache ();
    void ensure_terrain_gi ();
    void bind_ground (const TerrainStandInfo& stand,
                      const TerrainWaterInfo& water);
    void bind_ground_cached (const TerrainStandInfo& stand,
                             const TerrainWaterInfo& water);
    shaders::terrain::Cache terrain_cache_block () const;
    void draw_chunks ();
    void draw_road_ribbons (const TerrainStandInfo& stand,
                            const TerrainWaterInfo& water);

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    Pipeline m_draw, m_draw_far, m_ribbon, m_cache_bake, m_gi_bake,
      m_shadow_pipeline, m_fine_blit;
    render::TerrainParams m_params {};
    bool m_have = false;
    Texture m_heights, m_normals, m_detail, m_fine_heights;
    bool m_fine_initialized = false;
    render::Renderer::FineTerrainWindow m_fine_window {};
    struct PendingFineTile {
      int slot_x = 0;
      int slot_z = 0;
      int tile_side = 0;
      std::vector<float> heights;
    };
    std::vector<PendingFineTile> m_pending_fine_tiles;
    // Periodic 1024x1024 GPU-baked terrain + porous-canopy GI:
    // sky_gi: RG bent normal xz (signed byte), B total sky visibility
    // (terrain + canopy), A bare-earth sky visibility; horizon_a/b: 8
    // bare-earth azimuth horizon sines (0..315 deg).
    Pipeline m_bounce;
    Texture m_ground_light;
    Texture m_sky_gi, m_horizon_a, m_horizon_b;
    bool m_gi_dirty = false;
    // Four-attachment 1024x2560 world-space dry ground+road material cache:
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
    Buffer m_chunk_indices[lod_count], m_patch_indices[lod_count];
    std::uint32_t m_chunk_index_count[lod_count] {};
    std::uint32_t m_patch_index_count[lod_count] {};
    std::vector<render::ChunkDraw> m_chunks;
    std::vector<std::array<float, 4>> m_chunk_origins;
    render::Renderer::RoadSetup m_road_setup {};
    Buffer m_road_rows, m_road_index, m_no_roads;
    // The segments' rows and bucket index on the CPU too, to gather only
    // those near the camera for one instanced road-ribbon draw.
    std::vector<std::array<float, 4>> m_road_segments;
    std::vector<std::uint32_t> m_road_buckets;
    std::vector<std::uint32_t> m_deck_segments;
    std::vector<std::uint32_t> m_ribbon_seen;
    std::uint32_t m_ribbon_stamp = 0;
    std::vector<std::array<float, 4>> m_ribbon_instances;
    Buffer m_ribbon_indices;
    std::uint32_t m_ribbon_index_count = 0;
  };
}

#endif
