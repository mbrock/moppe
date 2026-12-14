// Sun shadow atlas: two cascades side by side in one depth texture,
// far-cascade reuse across small movements, and opaque mesh casters.

#include <moppe/renderer/core/shadow_pass.hh>

#include <cstring>

namespace moppe::nhal::core {
  ShadowPass::ShadowPass (FrameContext& frame) : m_frame (frame) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc caster = shadow_caster ();

    // Baked meshes are not all closed, so both their faces cast.
    RenderPipelineDesc mesh_caster = caster;
    mesh_caster.program = &shaders::mesh_shadow::program;
    mesh_caster.vertex = s.mesh_shadow[0];
    mesh_caster.cull = Cull::none;
    mesh_caster.label = "mesh shadow";
    m_mesh = device.create_render_pipeline (mesh_caster);

    RenderPipelineDesc clear = caster;
    clear.program = &shaders::shadow_clear::program;
    clear.vertex = s.shadow_clear[0];
    clear.depth_compare = CompareOp::always;
    clear.depth_bias = clear.slope_scaled_depth_bias = 0.0f;
    clear.cull = Cull::none;
    clear.label = "clear near shadow";
    m_clear = device.create_render_pipeline (clear);

    // The sun's two cascades side by side: near on the left, far on the
    // right.
    m_map = device.create_texture ({ 2 * shadow_size,
                                     shadow_size,
                                     Format::d32_float,
                                     usage_depth | usage_sampled,
                                     1,
                                     "sun shadow" });
  }

  void ShadowPass::begin_shadow_casters () {
    m_casting = true;
    m_casters.clear ();
  }

  void ShadowPass::end_shadow_casters () {
    m_casting = false;
  }

  void ShadowPass::record_caster (const NhalMesh* mesh, const Mat4& model) {
    if (mesh)
      m_casters.push_back ({ mesh, model });
  }

  void ShadowPass::clear_casters () {
    m_casters.clear ();
  }

  void ShadowPass::invalidate_far_cache () {
    m_cached_far.reset ();
  }

  bool ShadowPass::needs_far_refresh (
    const render::LocalShadowParams& params) const {
    const auto& far = params.cascades[render::LocalShadowParams::far];
    // The far map contains only terrain and static tree proxies. Small
    // movements keep sampling the map with the matrix that drew it.
    constexpr meters_t focus_limit = 32.0f * u::m;
    return !m_cached_far || m_frame.frame_reset () ||
           m_frame.frame_index () - m_far_frame >= 4 ||
           m_cached_far->radius != far.radius ||
           dot (far.focus - m_cached_far->focus,
                far.focus - m_cached_far->focus) > focus_limit * focus_limit ||
           length2 (direction_value (m_frame.params ().sun_dir) -
                    direction_value (m_cached_sun)) > 1e-6f;
  }

  void ShadowPass::render_cascades (
    const render::LocalShadowParams& params,
    float shadow_strength,
    bool refresh,
    const std::function<void (const render::ShadowCascade&,
                              std::size_t,
                              const Transient&)>& draw_cascade) {
    using Shadow = render::LocalShadowParams;
    Device& device = m_frame.device ();
    const bool do_refresh = refresh || !m_cached_far;
    const std::size_t cascades = do_refresh ? 2 : 1;

    RenderPassDesc pass;
    pass.label = "sun shadow";
    pass.depth = {
      m_map, do_refresh ? Load::clear : Load::load, Store::store, 1.0f
    };
    pass.waits[0] = { m_frame.vertex_wait_stages (), Stage::vertex };
    pass.waits[1] = { Stage::fragment, Stage::fragment };
    pass.wait_count = 2;
    device.begin_render_pass (pass);
    for (std::size_t c = 0; c < cascades; ++c) {
      device.set_viewport (
        float (c * shadow_size), 0, float (shadow_size), float (shadow_size));
      if (!do_refresh) {
        device.set_pipeline (m_clear);
        device.draw (3);
      }
      const render::ShadowCascade& cascade = params.cascades[c];
      shaders::mesh_shadow::Caster caster {};
      caster.light_view = matrix (cascade.focus_light_view_proj);
      caster.focus = lanes (position_value (cascade.focus),
                            seconds_value (m_frame.params ().time));
      const Transient caster_block = device.allocate (sizeof caster);
      std::memcpy (caster_block.data, &caster, sizeof caster);
      if (draw_cascade)
        draw_cascade (cascade, c, caster_block);
    }
    device.end_render_pass ();
    m_casters.clear ();

    if (do_refresh) {
      m_cached_far = params.cascades[Shadow::far];
      m_cached_sun = m_frame.params ().sun_dir;
      m_far_frame = m_frame.frame_index ();
    }

    // Normalised light depth per metre, for biases given in metres: a
    // cascade's box runs from a quarter to eight times its reach.
    const auto per_metre = [] (const render::ShadowCascade& cascade) {
      const float r =
        std::max (cascade.radius.numerical_value_in (u::m), 1e-3f);
      return 1.0f / (7.75f * r);
    };
    const render::ShadowCascade& near = params.cascades[Shadow::near];
    m_frame.set_sun_shadow (near.focus_light_view_proj,
                            position_value (near.focus),
                            m_cached_far->focus_light_view_proj,
                            position_value (m_cached_far->focus),
                            shadow_strength,
                            per_metre (near),
                            per_metre (*m_cached_far));
  }

  void ShadowPass::draw_mesh_casters (const Transient& caster_block,
                                      const Mat4& focus_light,
                                      const Vec3& focus) {
    if (m_casters.empty ())
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_mesh);
    device.set_buffer (0, caster_block);
    for (const Caster& c : m_casters) {
      Mat4 rel_model = c.model;
      rel_model.set (3, 0, c.model.at (3, 0) - focus[0]);
      rel_model.set (3, 1, c.model.at (3, 1) - focus[1]);
      rel_model.set (3, 2, c.model.at (3, 2) - focus[2]);
      if (!c.mesh->bounds.visible (focus_light * rel_model))
        continue;
      shaders::mesh_shadow::Draw draw {};
      draw.model = matrix (rel_model);
      draw.previous_model = draw.model;
      const Transient block = device.allocate (sizeof draw);
      std::memcpy (block.data, &draw, sizeof draw);
      device.set_buffer (1, c.mesh->vertices);
      device.set_buffer (2, block);
      // The depth-only shader ignores material and texture changes.
      // Keep gaps for transparent runs and never bridge a partial triangle.
      const auto& runs = c.mesh->runs;
      const auto opaque = [] (const render::DrawList::Run& run) {
        return run.count && !run.state.blend && !run.state.additive;
      };
      for (std::size_t i = 0; i < runs.size ();) {
        const auto& run = runs[i++];
        if (!opaque (run))
          continue;
        auto count = run.count;
        while (i < runs.size () && count % 3 == 0 &&
               runs[i].first == run.first + count && opaque (runs[i]))
          count += runs[i++].count;
        device.draw_indexed (
          c.mesh->indices, c.mesh->index_type, count, 1, run.first);
      }
    }
  }
}
