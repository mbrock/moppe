// Water pass: sea, lakes, and rivers on the terrain grid, opaque scene
// copy beneath translucent water, waterfall curtains, and underwater
// submersion post-processing.
#ifndef MOPPE_RENDERER_WORLD_WATER_PASS_HH
#define MOPPE_RENDERER_WORLD_WATER_PASS_HH

#include <moppe/renderer/core/scene_pass.hh>
#include <moppe/renderer/world/terrain_pass.hh>
#include <moppe/renderer/world/water_bounds.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace moppe::nhal::world {
  class BouldersPass;

  class WaterPass {
  public:
    WaterPass (core::FrameContext& frame, core::ShadowPass& shadow);

    void on_scene_resize ();

    void set_ocean (const render::OceanSetup& setup,
                    const render::TexturePixels& levels);
    void set_water_flow (const render::TexturePixels& flow);
    void set_shore_surf (const render::TexturePixels& surf);

    void draw_ocean (const render::OceanParams& params,
                     const TerrainPass& terrain,
                     const TerrainStandInfo& stand,
                     BouldersPass& boulders);

    void draw_waterfalls (const render::Mesh& mesh,
                          const Mat4& model,
                          core::ScenePass& scene);

    void apply_underwater (const render::UnderwaterParams& params,
                           const TerrainPass& terrain,
                           const TerrainStandInfo& stand,
                           const std::function<void ()>& close_scene);

    TerrainWaterInfo water_info () const;

    // The sea's wave trains at `time` (terrain/sea_waves.hh).
    static shaders::water::Sea sea_block (duration_t time);

  private:
    struct Batch {
      int lod, grid;
      std::size_t first;
    };

    // Matching the cull dispatch and its indirect draws. Direct draws
    // can still handle an exceptional view larger than this working set.
    static constexpr std::size_t patch_capacity = 32768;
    static constexpr std::size_t batch_capacity = 4096;
    static constexpr std::size_t group_size = 64;
    using Lanes = std::array<float, 4>;
    void copy_beneath_water ();
    bool cull_water (const TerrainPass& terrain);
    void collect_water_patches (const TerrainPass& terrain);

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    Pipeline m_cull, m_draw, m_waterfall, m_scene_copy, m_underwater;
    Texture m_levels, m_flow, m_still, m_shore_surf;
    unsigned m_flow_rows = 0;
    std::array<float, 2> m_shore_size {};
    std::vector<render::OceanSetup::Mask> m_wet_patches;
    std::vector<Batch> m_batches;
    std::size_t m_sheet_width = 0, m_sheet_height = 0;
    std::vector<SheetRange> m_ranges;
    std::vector<Lanes> m_patches, m_bounds;
    Buffer m_visible, m_arguments;
    Texture m_beneath, m_beneath_depth, m_submerged;
  };
}

#endif
