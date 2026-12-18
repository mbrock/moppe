// Water pass: sea, lakes, and rivers on the terrain grid, opaque scene
// copy beneath translucent water, waterfall curtains, and underwater
// submersion post-processing.
#ifndef MOPPE_RENDERER_WORLD_WATER_PASS_HH
#define MOPPE_RENDERER_WORLD_WATER_PASS_HH

#include <moppe/renderer/core/scene_pass.hh>
#include <moppe/renderer/world/terrain_pass.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace moppe::nhal::world {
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
                     const TerrainStandInfo& stand);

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

    void copy_beneath_water ();
    void collect_water_patches (const TerrainPass& terrain);

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    Pipeline m_draw, m_waterfall, m_scene_copy, m_underwater;
    Texture m_levels, m_flow, m_still, m_shore_surf;
    std::array<float, 2> m_shore_size {};
    std::vector<render::OceanSetup::Mask> m_wet_patches;
    std::vector<Batch> m_batches;
    std::vector<std::array<float, 4>> m_patches;
    Texture m_beneath, m_beneath_depth, m_submerged;
  };
}

#endif
