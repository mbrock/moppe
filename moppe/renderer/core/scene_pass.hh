// Generic 3D scene and HUD drawing: sky, rain, draw lists and baked meshes
// through cached uber pipelines, deferred glass, world-space Slug lettering,
// and HUD quads + Slug text.
#ifndef MOPPE_RENDERER_CORE_SCENE_PASS_HH
#define MOPPE_RENDERER_CORE_SCENE_PASS_HH

#include <moppe/renderer/core/motion_history.hh>
#include <moppe/renderer/core/shadow_pass.hh>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace moppe::nhal::core {
  class ScenePass {
  public:
    ScenePass (FrameContext& frame, ShadowPass& shadow);

    // Fills this frame's cloud-shade buffer from the clouds, before the
    // scene draws anything the sun lights.
    void bake_cloud_shadow ();
    void draw_sky (const render::SkyParams& params);
    void draw_list (const render::DrawList& list, std::uint64_t motion_id);
    void draw_stream (const render::DeformedMesh& stream,
                      const NhalMesh* topology,
                      std::uint64_t motion_id);
    void draw_mesh (const render::Mesh& mesh,
                    const render::MeshTransform& model,
                    std::uint64_t motion_id);
    void draw_model_glass ();
    void flush_deferred_scene_draws ();

    void draw_world_text (const render::WorldText& text);
    void draw_world_labels (const render::TextList& text);

    void draw_hud_text (const render::TextList& text);
    void draw_hud_dial (const render::Dial& dial);
    void draw_hud_curves (const render::CurveList& curves,
                          const std::function<void ()>& ensure_present);
    void draw_hud (const render::DrawList& list,
                   const std::function<void ()>& ensure_present);

    bool in_scene (position_t centre, meters_t radius) const;
    bool in_scene (const NhalMesh& mesh,
                   const render::MeshTransform& model) const;
    float scene_focal_pixels () const;

    // Draws runs through their states' uber pipelines, or all of them
    // through `program` when one is given. `streamed_before`, where given,
    // holds the previous frame's position triples for motion vectors.
    void draw_runs (const Transient& streamed,
                    const NhalMesh* mesh,
                    std::span<const render::DrawList::Run> runs,
                    const render::MeshTransform& model,
                    const render::MeshTransform& previous,
                    Pipeline program = {},
                    const Transient* streamed_before = nullptr);

    void advance_motion_history ();
    void reset_motion_history ();

  private:
    struct GlassRun {
      Transient vertices, previous_positions;
      std::shared_ptr<const NhalMesh> mesh;
      std::shared_ptr<const NhalTexture> texture;
      render::DrawList::Run run;
      render::MeshTransform model, previous;
    };

    Pipeline uber (const render::DrawState& state,
                   bool mask = false,
                   bool opaque = false);
    void draw_covers ();
    void ensure_cloud_textures ();
    void draw_flight_clouds ();

    FrameContext& m_frame;
    ShadowPass& m_shadow;

    Pipeline m_sky, m_cloud_shadow, m_rain, m_hud, m_dial, m_slug_text,
      m_hud_bezier, m_world_text, m_world_labels_behind;
    Pipeline m_flight_clouds;
    bool m_in_clouds = false;
    Texture m_cloud_shape, m_cloud_weather;
    // Draw state plus the depth-only mask and the solid mesh variants.
    std::array<Pipeline, 512> m_uber {};
    std::array<Pipeline, 2> m_sprites {};

    std::vector<GlassRun> m_glass, m_covers;
    std::vector<render::GlyphQuad> m_faint_labels;
    render::TextList m_hud_text;
    MotionHistory<render::MeshTransform> m_models;
    MotionHistory<MotionStream> m_streams;
  };
}

#endif
