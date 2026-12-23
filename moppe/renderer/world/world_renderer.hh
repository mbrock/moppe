// Moppe's world renderer over the reusable NHAL core: composes the core
// frame/shadow/scene/post/capture passes with Moppe's terrain, forest,
// boulders, grass, and water passes to implement render::Renderer.
#ifndef MOPPE_RENDERER_WORLD_WORLD_RENDERER_HH
#define MOPPE_RENDERER_WORLD_WORLD_RENDERER_HH

#include <moppe/renderer/core/capture_pass.hh>
#include <moppe/renderer/core/frame_context.hh>
#include <moppe/renderer/core/indirect_pass.hh>
#include <moppe/renderer/core/post_pass.hh>
#include <moppe/renderer/core/scene_pass.hh>
#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/boulders_pass.hh>
#include <moppe/renderer/world/forest_pass.hh>
#include <moppe/renderer/world/grass_pass.hh>
#include <moppe/renderer/world/terrain_pass.hh>
#include <moppe/renderer/world/water_pass.hh>

namespace moppe::site {
  class Genesis;
}

namespace moppe::nhal::world {
  class WorldRenderer final : public SurfaceRenderer,
                              private render::DeformedCaster {
  public:
    WorldRenderer (std::unique_ptr<Device> device,
                   const WorldShaders& shaders,
                   float scale,
                   render::IndirectLight indirect);
    ~WorldRenderer () override;
    void resize_surface (std::uint32_t w, std::uint32_t h) override {
      m_frame.queue ().resize_surface (w, h);
    }
    void set_display_scale (render::DisplayScale density,
                            scale_factor_t native_ratio) override {
      m_frame.set_display_scale (density, native_ratio);
    }
    DisplayLoad display_load () const override {
      return m_frame.display_load ();
    }
    void finish_frames () override {
      m_frame.queue ().finish ();
    }

    // -- resources --------------------------------------------------------

    render::TexturePtr create_texture (const render::TextureDesc& desc,
                                       const void* pixels) override;
    render::MeshPtr create_mesh (const render::DrawList& recorded) override;
    render::MeshPtr
    create_indexed_mesh (const render::IndexedMesh& mesh) override;
    render::GlyphSetPtr
    create_glyph_set (const render::SlugGlyphData& data) override;
    render::WorldTextPtr
    create_world_text (const render::TextList& text) override;

    // -- world setup ------------------------------------------------------

    void set_terrain (const render::TerrainParams& params,
                      std::span<const terrain::SurfaceElevation> heights,
                      std::span<const terrain::TerrainNormal> normals) override;
    void set_ocean (const render::OceanSetup& setup,
                    const render::TexturePixels& levels) override;
    void set_water_flow (const render::TexturePixels& flow) override;
    void set_shore_surf (const render::TexturePixels& surf) override;
    void
    set_forest (const render::ForestSetup& setup,
                std::span<const render::ForestInstance> instances) override;
    void set_forest_stand (const render::ForestStandSetup& setup) override;
    void begin_forest_tiles (spatial_extent_t period,
                             int tiles_x,
                             int tiles_z) override;
    void set_forest_tile (
      int tx,
      int tz,
      std::span<const render::ForestInstance> instances) override;
    void evict_forest_tile (int tx, int tz) override;
    void remove_forest_tree (std::uint32_t tree_id) override;
    void set_roads (const RoadSetup& setup) override;
    void set_snow_relief (plan_position_t origin,
                          meters_t span,
                          meters_t depth,
                          int side,
                          std::span<const std::uint8_t> pixels) override;
    void set_fine_terrain_window (const FineTerrainWindow& window) override;
    void upload_fine_terrain_tile (
      int slot_x,
      int slot_z,
      int tile_side,
      std::span<const terrain::SurfaceElevation> heights) override;
    void
    set_boulders (const render::BoulderSetup& setup,
                  std::span<const render::BoulderInstance> instances) override;
    void begin_boulder_tiles (spatial_extent_t period,
                              int tiles_x,
                              int tiles_z) override;
    void set_boulder_tile (
      int tx,
      int tz,
      std::span<const render::BoulderInstance> instances) override;
    void evict_boulder_tile (int tx, int tz) override;
    void set_terrain_layer (render::Renderer::TerrainLayer layer,
                            const render::TexturePixels& pixels) override;

    // -- frame ------------------------------------------------------------

    void offer_platform_drawable (void* drawable) override;
    bool begin_frame (const render::FrameParams& params) override;
    bool supports_survey () const override {
      return true;
    }
    bool begin_survey_frame (const render::Survey& survey,
                             const render::FrameParams& play) override;

    bool needs_trunk_casters () const override {
      return m_frame.trace_enabled ();
    }
    render::TrunkCasters* begin_shadow_casters () override;
    render::DeformedCaster* deformed_caster (position_t centre) override;
    void end_shadow_casters () override;
    void render_local_shadow (const render::LocalShadowParams& params) override;

    void draw_terrain (const render::ChunkDraw* chunks, int count) override;
    void draw_forest () override;
    void draw_undergrowth () override;
    void draw_boulders () override;
    void draw_sky (const render::SkyParams& params) override;
    void draw_ocean (const render::OceanParams& params) override;
    void draw_falling_leaves () override;
    void draw_waterfalls (const render::Mesh& mesh, const Mat4& model) override;
    void draw_list (const render::DrawList& list,
                    std::uint64_t motion_id) override;
    void draw_world_text (const render::WorldText& text) override;
    void draw_world_labels (const render::TextList& text) override;
    bool in_scene (position_t centre, meters_t radius) const override;
    float scene_focal_pixels () const override;
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t motion_id) override;
    void draw_model_glass () override;
    void draw_mesh (const render::Mesh& mesh,
                    const Mat4& model,
                    std::uint64_t motion_id) override;
    void draw_mesh_at (const render::Mesh& mesh,
                       const render::MeshTransform& model,
                       std::uint64_t motion_id) override;

    void reconstruct_scene () override;
    void light_opaque_scene (const render::OpaqueLighting& params) override;
    void apply_light_shafts (const render::LightShaftParams& params) override;
    void apply_underwater (const render::UnderwaterParams& params) override;
    void
    apply_depth_of_field (const render::DepthOfFieldParams& params) override;
    void apply_motion_blur (float strength) override;
    void draw_hud_text (const render::TextList& text) override;
    void draw_hud_dial (const render::Dial& dial) override;
    void draw_hud_curves (const render::CurveList& curves) override;
    void draw_hud (const render::DrawList& list) override;
    void request_screenshot (const std::string& path,
                             std::string metadata = {}) override;
    void request_frame (
      std::function<void (const render::FramePixels&)> sink) override;
    void end_frame () override;

    void reset_temporal_state () override;
    void set_aspect_limit (float maximum) override;
    render::Viewport viewport_pixels () const override;
    render::Viewport scene_pixels () const override;
    int width_pts () const override;
    int height_pts () const override;
    float scale_factor () const override;

  private:
    const core::NhalMesh*
    deforming_indices (std::span<const std::uint16_t> indices);
    bool silhouette (const render::ShadowSkin& skin) override;
    void ray_proxy (const render::Mesh& mesh,
                    const render::MeshTransform& transform) override;

    void close_scene ();
    void open_present ();

    // Core engine passes (m_frame owns the NHAL device and is destroyed last).
    core::FrameContext m_frame;
    core::ShadowPass m_shadow;
    core::ScenePass m_scene;
    core::PostPass m_post;
    core::IndirectPass m_indirect;
    core::CapturePass m_capture;

    // Moppe world passes.
    TerrainPass m_terrain;
    ForestPass m_forest;
    BouldersPass m_boulders;
    GrassPass m_grass;
    WaterPass m_water;
    std::unique_ptr<site::Genesis> m_survey;
    std::uint32_t m_survey_side = 0;
    std::uint64_t m_survey_revision = 0;
  };
}

#endif
