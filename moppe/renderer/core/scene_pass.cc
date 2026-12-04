// Generic scene and HUD drawing: sky, rain, draw lists and meshes through
// uber pipelines, deferred glass, world-space Slug text, and HUD overlay.

#include <moppe/renderer/core/scene_pass.hh>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <optional>

namespace moppe::nhal::core {
  ScenePass::ScenePass (FrameContext& frame, ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = scene_target ();

    RenderPipelineDesc sky = scene;
    sky.program = &shaders::sky::program;
    sky.vertex = s.sky[0];
    sky.fragment = s.sky[1];
    sky.cull = Cull::none;
    sky.depth_write = false;
    m_sky = device.create_render_pipeline (sky);

    RenderPipelineDesc rain = scene;
    rain.program = &shaders::rain::program;
    rain.vertex = s.rain[0];
    rain.fragment = s.rain[1];
    rain.blend[0] = Blend::alpha;
    rain.depth_write = false;
    rain.cull = Cull::none;
    rain.label = "drizzle";
    m_rain = device.create_render_pipeline (rain);

    // Lettering over the surface it lies on: premultiplied by its coverage,
    // tested against the surface's depth but not writing it.
    RenderPipelineDesc lettering = scene;
    lettering.program = &shaders::world_text::program;
    lettering.vertex = s.world_text[0];
    lettering.fragment = s.world_text[1];
    lettering.blend[0] = Blend::premultiplied;
    lettering.depth_write = false;
    lettering.cull = Cull::none;
    lettering.label = "world text";
    m_world_text = device.create_render_pipeline (lettering);

    // What the scene hides of a label: where its surfaces are nearer.
    RenderPipelineDesc behind = lettering;
    behind.depth_compare = CompareOp::less;
    behind.label = "world labels behind";
    m_world_labels_behind = device.create_render_pipeline (behind);

    RenderPipelineDesc hud;
    hud.program = &shaders::hud::program;
    hud.vertex = s.hud[0];
    hud.fragment = s.hud[1];
    hud.color_formats[0] = device.surface_format ();
    hud.blend[0] = Blend::alpha;
    m_hud = device.create_render_pipeline (hud);

    RenderPipelineDesc text = hud;
    text.program = &shaders::slug_text::program;
    text.vertex = s.slug_text[0];
    text.fragment = s.slug_text[1];
    m_slug_text = device.create_render_pipeline (text);

    // Pre-warm the draw-list pipeline states used on every world frame so
    // the opening title screen does not stall compiling them lazily.
    for (const int key : { 28, 12, 23, 5, 21, 7 }) {
      render::DrawState state;
      state.blend = (key & 1) != 0;
      state.additive = (key & 2) != 0;
      state.depth_test = (key & 4) != 0;
      state.depth_write = (key & 8) != 0;
      state.cull = (key & 16) != 0;
      uber (state);
    }
  }

  void ScenePass::draw_sky (const render::SkyParams&) {
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_sky);
    device.set_buffer (0, m_frame.frame_block ());
    device.draw (3);
  }

  void ScenePass::draw_list (const render::DrawList& list,
                             std::uint64_t motion_id) {
    if (list.empty () || m_shadow.casting ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    const std::vector<render::Vertex>& now = list.vertices ();
    const Transient vertices = device.upload (std::span (now));
    std::optional<Transient> before;
    if (motion_id) {
      if (auto found = m_previous_vertices.find (motion_id);
          found != m_previous_vertices.end () &&
          found->second.size () == now.size ())
        before =
          device.upload (std::span<const render::Vertex> (found->second));
      m_current_vertices[motion_id].assign (now.begin (), now.end ());
    }
    draw_runs (vertices,
               nullptr,
               list.runs (),
               Mat4 {},
               Mat4 {},
               {},
               before ? &*before : nullptr);
  }

  void ScenePass::draw_mesh (const render::Mesh& mesh,
                             const Mat4& model,
                             std::uint64_t motion_id) {
    const auto& m = static_cast<const NhalMesh&> (mesh);
    if (!m.vertices)
      return;
    if (m_shadow.casting ()) {
      m_shadow.record_caster (&m, model);
      return;
    }
    Mat4 rel_model = model;
    const Vec3& eye = m_frame.scene_eye ();
    rel_model.set (3, 0, model.at (3, 0) - eye[0]);
    rel_model.set (3, 1, model.at (3, 1) - eye[1]);
    rel_model.set (3, 2, model.at (3, 2) - eye[2]);
    if (!m.wind &&
        !m.bounds.visible (m_frame.scene_view_proj_rel () * rel_model))
      return;
    m_frame.open_scene ();
    Mat4 previous = model;
    if (motion_id) {
      if (auto found = m_previous_models.find (motion_id);
          found != m_previous_models.end ())
        previous = found->second;
      m_current_models[motion_id] = model;
    }
    draw_runs ({}, &m, m.runs, model, previous);
  }

  void ScenePass::draw_model_glass () {
    if (m_glass.empty ())
      return;
    m_frame.open_scene ();
    for (const GlassRun& g : m_glass)
      draw_runs (g.vertices,
                 g.mesh.get (),
                 std::span (&g.run, 1),
                 g.model,
                 g.previous,
                 uber (g.run.state),
                 g.previous_vertices.data ? &g.previous_vertices : nullptr);
    m_glass.clear ();
  }

  void ScenePass::flush_deferred_scene_draws () {
    const float rain = m_frame.params ().rain.numerical_value_in (one);
    if (!m_frame.scene_begun () || !m_glass.empty () || rain > 0.0f)
      m_frame.open_scene ();
    draw_model_glass ();
    if (rain > 0.0f) {
      // The rain, last in the scene so it falls in front of everything it
      // does not pass behind: 1 is a drizzle, and heavier rain is more
      // drops of it, up to a downpour at 2.5.
      const std::uint32_t drops =
        std::uint32_t (7000.0f * std::clamp (rain, 0.0f, 2.5f));
      Device& device = m_frame.device ();
      device.set_pipeline (m_rain);
      device.set_buffer (0, m_frame.frame_block ());
      shaders::rain::Weather weather {};
      weather.rain = { std::clamp (rain, 0.0f, 1.0f), float (drops), 0, 0 };
      device.set_uniforms (1, weather);
      device.draw (6, drops);
    }
  }

  void ScenePass::draw_world_text (const render::WorldText& text) {
    const auto& placed = static_cast<const NhalWorldText&> (text);
    if (placed.runs.empty () || m_shadow.casting () || m_frame.scene_closed ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_world_text);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_world_gi (10, 11, 12, 9);
    for (const NhalWorldText::Run& run : placed.runs) {
      const auto& glyphs = static_cast<const NhalGlyphSet&> (*run.glyphs);
      device.set_buffer (1, run.quads);
      device.set_buffer (2, glyphs.curves);
      device.set_buffer (3, glyphs.bands);
      device.draw (6, run.count);
    }
  }

  void ScenePass::draw_world_labels (const render::TextList& text) {
    if (text.empty () || m_shadow.casting () || m_frame.scene_closed ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    // Behind the scene's surfaces faintly, then in front of them.
    std::vector<render::GlyphQuad> faint = text.quads ();
    for (render::GlyphQuad& quad : faint)
      quad.color[3] *= 0.3f;
    for (const bool behind : { true, false }) {
      const std::vector<render::GlyphQuad>& quads =
        behind ? faint : text.quads ();
      device.set_pipeline (behind ? m_world_labels_behind : m_world_text);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_world_gi (10, 11, 12, 9);
      for (const render::TextList::Run& run : text.runs ()) {
        const auto* glyphs =
          static_cast<const NhalGlyphSet*> (run.glyphs.get ());
        if (!glyphs || !run.count)
          continue;
        device.set_buffer (
          1, device.upload (std::span (quads).subspan (run.first, run.count)));
        device.set_buffer (2, glyphs->curves);
        device.set_buffer (3, glyphs->bands);
        device.draw (6, run.count);
      }
    }
  }

  void ScenePass::draw_hud_text (const render::TextList& text) {
    m_hud_text = text;
  }

  void ScenePass::draw_hud (const render::DrawList& list,
                            const std::function<void ()>& ensure_present) {
    if (ensure_present)
      ensure_present ();
    Device& device = m_frame.device ();
    shaders::hud::Hud hud {};
    hud.projection =
      matrix (Mat4::hud_ortho (m_frame.width_pts (), m_frame.height_pts ()));
    hud.output = { device.surface_format () == Format::rgba16_float ? 1.0f
                                                                    : 0.0f,
                   m_frame.scale_factor (),
                   0,
                   0 };
    if (!list.empty ()) {
      device.set_pipeline (m_hud);
      device.set_uniforms (0, hud);
      const Transient vertices = device.upload (std::span (list.vertices ()));
      for (const render::DrawList::Run& run : list.runs ()) {
        if (!run.count)
          continue;
        const std::uint32_t first =
          m_frame.first_vertex_counts () ? run.first : 0;
        device.set_buffer (1,
                           advanced (vertices,
                                     std::uint64_t (run.first - first) *
                                       sizeof (render::Vertex)));
        device.set_texture (0, m_frame.texture_or_white (run.texture));
        device.draw (run.count, 1, first);
      }
    }
    if (!m_hud_text.empty ()) {
      device.set_pipeline (m_slug_text);
      device.set_uniforms (0, hud);
      const auto& quads = m_hud_text.quads ();
      for (const render::TextList::Run& run : m_hud_text.runs ()) {
        const auto* glyphs =
          static_cast<const NhalGlyphSet*> (run.glyphs.get ());
        if (!glyphs || !run.count)
          continue;
        // Each run's quads in a slice of their own: Direct3D's instance
        // index does not count from a draw's first instance.
        device.set_buffer (
          1, device.upload (std::span (quads).subspan (run.first, run.count)));
        device.set_buffer (2, glyphs->curves);
        device.set_buffer (3, glyphs->bands);
        device.draw (6, run.count);
      }
      m_hud_text.clear ();
    }
  }

  bool ScenePass::in_scene (position_t centre, meters_t radius) const {
    const float r = meters_value (radius);
    return MeshBounds { centre, displacement (Vec3 (r, r, r)) }.visible (
      m_frame.scene_view_proj ());
  }

  float ScenePass::scene_focal_pixels () const {
    return 0.5f * float (m_frame.scene_height ()) *
           std::abs (m_frame.params ().proj.at (1, 1));
  }

  Pipeline ScenePass::uber (const render::DrawState& state) {
    const int key = (state.blend ? 1 : 0) | (state.additive ? 2 : 0) |
                    (state.depth_test ? 4 : 0) | (state.depth_write ? 8 : 0) |
                    (state.cull ? 16 : 0);
    Pipeline& pipeline = m_uber[key];
    if (pipeline)
      return pipeline;
    const WorldShaders& s = m_frame.shaders ();
    RenderPipelineDesc desc;
    desc.program = &shaders::uber::program;
    desc.vertex = s.uber[0];
    desc.fragment = s.uber[1];
    desc.color_formats[0] = Format::rgba16_float;
    desc.color_formats[1] = Format::rg16_float;
    desc.color_count = 2;
    desc.blend[0] = state.additive ? Blend::additive
                    : state.blend  ? Blend::alpha
                                   : Blend::none;
    desc.preserve_color[1] =
      !state.depth_write && (state.blend || state.additive);
    desc.depth_format = Format::d32_float;
    desc.depth_compare =
      state.depth_test ? CompareOp::greater_equal : CompareOp::always;
    desc.depth_write = state.depth_write;
    desc.cull = state.cull ? Cull::back : Cull::none;
    pipeline = m_frame.device ().create_render_pipeline (desc);
    std::cerr << "moppe: NHAL draw-list pipeline " << key << " (blend "
              << state.blend << ", additive " << state.additive
              << ", depth test " << state.depth_test << ", write "
              << state.depth_write << ", cull " << state.cull << ")"
              << std::endl;
    return pipeline;
  }

  void ScenePass::draw_runs (const Transient& streamed,
                             const NhalMesh* mesh,
                             std::span<const render::DrawList::Run> runs,
                             const Mat4& model,
                             const Mat4& previous,
                             Pipeline program,
                             const Transient* streamed_before) {
    Device& device = m_frame.device ();
    shaders::uber::Draw draw {};
    const Vec3& eye = m_frame.scene_eye ();
    const Vec3 prev_eye = m_frame.previous_camera ();
    Mat4 model_rel = model;
    model_rel.set (3, 0, model.at (3, 0) - eye[0]);
    model_rel.set (3, 1, model.at (3, 1) - eye[1]);
    model_rel.set (3, 2, model.at (3, 2) - eye[2]);
    Mat4 previous_rel = previous;
    previous_rel.set (3, 0, previous.at (3, 0) - prev_eye[0]);
    previous_rel.set (3, 1, previous.at (3, 1) - prev_eye[1]);
    previous_rel.set (3, 2, previous.at (3, 2) - prev_eye[2]);
    draw.model = matrix (model_rel);
    draw.previous_model = matrix (previous_rel);
    // The normal matrix: the inverse transpose of the model's 3x3.
    float m[3][3];
    for (int c = 0; c < 3; ++c)
      for (int r = 0; r < 3; ++r)
        m[c][r] = model.at (c, r);
    const float det = m[0][0] * (m[1][1] * m[2][2] - m[2][1] * m[1][2]) -
                      m[1][0] * (m[0][1] * m[2][2] - m[2][1] * m[0][2]) +
                      m[2][0] * (m[0][1] * m[1][2] - m[1][1] * m[0][2]);
    const float inv = std::abs (det) > 1e-12f ? 1.0f / det : 1.0f;
    auto cof = [&] (int c, int r) {
      const int c1 = (c + 1) % 3, c2 = (c + 2) % 3;
      const int r1 = (r + 1) % 3, r2 = (r + 2) % 3;
      return (m[c1][r1] * m[c2][r2] - m[c2][r1] * m[c1][r2]) * inv;
    };
    draw.normal_x = { cof (0, 0), cof (0, 1), cof (0, 2), 0 };
    draw.normal_y = { cof (1, 0), cof (1, 1), cof (1, 2), 0 };
    draw.normal_z = { cof (2, 0), cof (2, 1), cof (2, 2), 0 };
    draw.normal_x[3] = streamed_before ? 1.0f : 0.0f;
    draw.normal_y[3] = !mesh || mesh->wind ? 1.0f : 0.0f;
    const Transient block = device.allocate (sizeof draw);
    std::memcpy (block.data, &draw, sizeof draw);

    render::DrawState current;
    bool first = true;
    for (const render::DrawList::Run& run : runs) {
      if (!run.count)
        continue;
      if (run.state.glass && !program) {
        const auto* texture = static_cast<const NhalTexture*> (run.texture);
        m_glass.push_back ({ streamed,
                             streamed_before ? *streamed_before : Transient {},
                             mesh ? mesh->shared_from_this () : nullptr,
                             texture ? texture->shared_from_this () : nullptr,
                             run,
                             model,
                             previous });
        continue;
      }
      if (first || run.state != current) {
        device.set_pipeline (program ? program : uber (run.state));
        current = run.state;
        first = false;
      }
      // Each run's vertices from its first: by the draw's first vertex where
      // the shader's index counts from it, and otherwise (Direct3D) by
      // binding the buffer from that vertex.
      const std::uint32_t first_vertex =
        m_frame.first_vertex_counts () ? run.first : 0;
      const std::uint64_t offset =
        std::uint64_t (run.first - first_vertex) * sizeof (render::Vertex);
      device.set_buffer (0, m_frame.frame_block ());
      if (mesh) {
        device.set_buffer (1, mesh->vertices);
        device.set_buffer (3, mesh->vertices);
      } else {
        device.set_buffer (1, advanced (streamed, offset));
        device.set_buffer (
          3, advanced (streamed_before ? *streamed_before : streamed, offset));
      }
      device.set_buffer (2, block);
      device.set_texture (0, m_frame.texture_or_white (run.texture));
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_world_gi (10, 11, 12, 9);
      if (mesh)
        device.draw_indexed (
          mesh->indices, mesh->index_type, run.count, 1, run.first);
      else
        device.draw (run.count, 1, first_vertex);
    }
  }

  void ScenePass::advance_motion_history () {
    m_previous_models.swap (m_current_models);
    m_current_models.clear ();
    m_previous_vertices.swap (m_current_vertices);
    for (auto& [id, vertices] : m_current_vertices)
      vertices.clear ();
  }
}
