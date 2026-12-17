// Undergrowth pass: sward canopy patches and world-anchored grass blade
// tiles around the camera, compute-culled into indirect draws.
#ifndef MOPPE_RENDERER_WORLD_GRASS_PASS_HH
#define MOPPE_RENDERER_WORLD_GRASS_PASS_HH

#include <moppe/render/flower_meshes.hh>
#include <moppe/render/shrub_window.hh>
#include <moppe/renderer/core/frame_context.hh>
#include <moppe/renderer/world/forest_pass.hh>
#include <moppe/renderer/world/terrain_pass.hh>

#include <cstdint>

namespace moppe::nhal::world {
  // The most grass tiles a window side may hold: 0.44-metre tiles over
  // 2 x 1.7 x the requested reach.
  constexpr std::uint32_t grass_window_side = 512;
  // Both strip lengths use the same seven shoot counts (1 to 64).
  // Rosettes and flowering shoots retain the full cutout mesh.
  constexpr std::uint32_t grass_classes = 7;
  constexpr std::uint32_t grass_opaque = 2 * grass_classes;
  constexpr std::uint32_t grass_total_buckets = grass_opaque + 2;
  static_assert (grass_total_buckets * 5 == 80); // grass-tiles-compute
  constexpr std::uint32_t grass_fern_fans = 3;
  // Max live tiles whose material & wind payload is cached in m_tile_data
  // (5 vec4s = 80 bytes per visible tile).
  constexpr std::uint32_t grass_max_live_tiles = 131072;
  // The canopy's 16-metre patches over twice its farthest reach.
  constexpr std::uint32_t sward_window_side = 160;
  // A listed sward patch's words: its cell, then the ground under its 5x5
  // vertices (grass.lisp's sward-patch-words).
  constexpr std::uint32_t sward_patch_words = 27;
  // Flower heads remain identifiable after individual petals merge.
  // Leave one cell around the maximum 60 m radius for window rounding.
  constexpr std::uint32_t flower_window_side = 192;
  constexpr std::uint32_t flower_species_max_instances = 8192;
  constexpr std::uint32_t crown_max_instances = 32768;

  struct GrassCullJob {
    std::uint32_t tile_groups = 0;
    std::uint32_t sward_groups = 0;
    std::uint32_t flower_groups = 0;
    std::uint32_t bank_groups = 0;
    std::uint32_t shrub_groups = 0;
    bool active = false;
  };

  class GrassPass {
  public:
    explicit GrassPass (core::FrameContext& frame);

    void draw_shrub_shadows (const Transient& caster);
    void invalidate_habitat () {
      m_shrub_window.invalidate ();
    }

    GrassCullJob prepare_cull (const Mat4& view_proj,
                               const render::FrameParams& params,
                               const TerrainPass& terrain,
                               const ForestPass& forest);
    void dispatch_wave0 (const GrassCullJob& job,
                         TerrainPass& terrain,
                         ForestPass& forest,
                         const TerrainWaterInfo& water);
    void dispatch_wave1 (const GrassCullJob& job,
                         TerrainPass& terrain,
                         ForestPass& forest,
                         const TerrainWaterInfo& water);

    void draw_undergrowth (const render::UndergrowthParams& params,
                           TerrainPass& terrain,
                           const TerrainStandInfo& stand,
                           const TerrainWaterInfo& water);

  private:
    void draw_sward (TerrainPass& terrain,
                     const TerrainStandInfo& stand,
                     const TerrainWaterInfo& water);
    void draw_blades (const render::UndergrowthParams& params,
                      TerrainPass& terrain,
                      const TerrainStandInfo& stand);
    void draw_flowers (const render::UndergrowthParams& params,
                       TerrainPass& terrain,
                       const TerrainStandInfo& stand);

    core::FrameContext& m_frame;

    Pipeline m_blades, m_cutouts, m_tiles_pipeline, m_sward,
      m_sward_cells_pipeline, m_sward_patches_pipeline, m_flower_cull_pipeline,
      m_bank_pipeline, m_flowers;
    Pipeline m_seed_pipeline, m_shrub_pipeline, m_shrub_shadow;
    Buffer m_shrub_sites;
    render::ShrubWindow m_shrub_window;
    shaders::grass::Grass m_shrub_block {};
    Buffer m_sward_marks, m_sward_patches, m_sward_arguments, m_sward_indices;
    shaders::grass::Grass m_sward_block {};
    Buffer m_tiles, m_tile_data, m_arguments, m_indices;
    Buffer m_flower_instances, m_flower_arguments, m_flower_vertices,
      m_flower_indices;
    std::array<render::FlowerMeshSlice, render::botanical_slice_count>
      m_flower_slices {};
    shaders::grass::Grass m_flower_block {}, m_bank_block {};
    render::UndergrowthParams m_params {};
    shaders::grass::Grass m_block {};
    bool m_wanted = false, m_culled = false;
  };
}

#endif
