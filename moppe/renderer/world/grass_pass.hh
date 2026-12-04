// Undergrowth pass: sward canopy patches and world-anchored grass blade
// tiles around the camera, compute-culled into indirect draws.
#ifndef MOPPE_RENDERER_WORLD_GRASS_PASS_HH
#define MOPPE_RENDERER_WORLD_GRASS_PASS_HH

#include <moppe/renderer/core/frame_context.hh>
#include <moppe/renderer/world/forest_pass.hh>
#include <moppe/renderer/world/terrain_pass.hh>

#include <cstdint>

namespace moppe::nhal::world {
  // The most grass tiles a window side may hold: 0.6-metre tiles over
  // 2 x 1.7 x the requested reach.
  constexpr std::uint32_t grass_window_side = 512;
  // A grass tile draws 1, 2, 4, 8, 16, or all 32 of its shoots.
  constexpr std::uint32_t grass_classes = 6;
  // The canopy's 16-metre patches over twice its farthest reach.
  constexpr std::uint32_t sward_window_side = 160;

  struct GrassCullJob {
    std::uint32_t tile_groups = 0;
    std::uint32_t sward_groups = 0;
    bool active = false;
  };

  class GrassPass {
  public:
    explicit GrassPass (core::FrameContext& frame);

    void set_sward_texture (render::TexturePtr grain);

    GrassCullJob prepare_cull (const Mat4& view_proj,
                               const render::FrameParams& params,
                               const TerrainPass& terrain,
                               const ForestPass& forest);
    void dispatch_wave0 (const GrassCullJob& job,
                         TerrainPass& terrain,
                         ForestPass& forest,
                         const TerrainWaterInfo& water);
    void dispatch_wave1 (const GrassCullJob& job);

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
                      const TerrainStandInfo& stand,
                      const TerrainWaterInfo& water);

    core::FrameContext& m_frame;

    Pipeline m_blades, m_tiles_pipeline, m_sward, m_sward_cells_pipeline,
      m_sward_patches_pipeline;
    render::TexturePtr m_grain;
    Buffer m_sward_marks, m_sward_patches, m_sward_arguments, m_sward_indices;
    shaders::grass::Grass m_sward_block {};
    Buffer m_tiles, m_arguments, m_indices;
    render::UndergrowthParams m_params {};
    shaders::grass::Grass m_block {};
    bool m_wanted = false, m_culled = false;
  };
}

#endif
