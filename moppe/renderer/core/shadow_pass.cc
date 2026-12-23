// Sun shadow atlas: two cascades and a high-resolution inset,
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

    // A valid binding on devices running without shadows. Defer the
    // 40 MiB atlas until a frame actually asks for it.
    m_empty = device.create_texture ({ 1,
                                       1,
                                       Format::d32_float,
                                       usage_depth | usage_sampled,
                                       1,
                                       "no shadows" });
  }

  render::TrunkCasters* ShadowPass::begin_shadow_casters () {
    m_casting = true;
    clear_casters ();
    if (!m_frame.trace_enabled ())
      return nullptr;
    m_rays.begin (m_frame.frame_index (), m_frame.params ().camera_pos);
    return &m_rays;
  }

  void ShadowPass::end_shadow_casters () {
    m_casting = false;
    if (!m_frame.trace_enabled ())
      return;
    // Take all nearby submissions before the sun-frustum culls. An unseen
    // wall can still block a headlight or bounce light into the view.
    for (const Caster& caster : m_casters)
      m_rays.add (caster.mesh->rays, caster.model);
    m_rays.finish ();
  }

  void ShadowPass::record_caster (const NhalMesh* mesh,
                                  const render::MeshTransform& model) {
    if (mesh)
      m_casters.push_back ({ mesh, model });
  }

  void ShadowPass::record_skin (const render::ShadowSkin& skin,
                                const NhalMesh* topology) {
    m_skins.push_back ({ topology,
                         m_frame.device ().upload (skin.positions),
                         skin.model,
                         { skin.runs.begin (), skin.runs.end () } });
  }

  void ShadowPass::record_proxy (const RayProxy& proxy,
                                 const render::MeshTransform& model) {
    if (m_frame.trace_enabled ())
      m_rays.add (proxy, model);
  }

  void ShadowPass::clear_casters () {
    m_casters.clear ();
    m_skins.clear ();
    m_rays.clear ();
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
    // Update streamed changes within the original four frames.
    // Stationary views need only occasional refreshes under load.
    const auto lifetime =
      !m_stream_changed && m_frame.limit_detail () ? 20u : 4u;
    return !m_cached_far || m_frame.frame_reset () ||
           m_frame.frame_index () - m_far_frame >= lifetime ||
           m_cached_far->radius != far.radius ||
           dot (far.focus - m_cached_far->focus,
                far.focus - m_cached_far->focus) > focus_limit * focus_limit ||
           length2 (direction_value (m_frame.params ().sun_dir) -
                    direction_value (m_cached_sun)) > 1e-6f;
  }

  void ShadowPass::render_cascades (
    const render::LocalShadowParams& params,
    const ShadowInset& inset,
    proportion_t shadow_strength,
    bool refresh,
    nxt::function_ref<
      void (const render::ShadowCascade&, std::size_t, const Transient&, bool)>
      draw_cascade) {
    using Shadow = render::LocalShadowParams;
    Device& device = m_frame.device ();
    const bool do_refresh = refresh || !m_cached_far;
    const std::size_t cascades = do_refresh ? 2 : 1;

    if (!m_map)
      m_map = device.create_texture ({ 2 * shadow_size + shadow_inset_width,
                                       shadow_size,
                                       Format::d32_float,
                                       usage_depth | usage_sampled,
                                       1,
                                       "sun shadow" });
    RenderPassDesc pass;
    pass.label = "sun shadow";
    pass.depth = {
      m_map, do_refresh ? Load::clear : Load::load, Store::store, 1.0f
    };
    device.begin_render_pass (pass);
    // Reuse the near cull, its wrap origin and its compacted instances.
    // The crop changes only the projection into the atlas.
    auto close = params.cascades[Shadow::near];
    close.focus_light_view_proj = inset.clip * close.focus_light_view_proj;
    close.light_view_proj = inset.clip * close.light_view_proj;
    const auto draw = [&] (const render::ShadowCascade& cascade,
                           std::size_t c,
                           std::uint32_t x,
                           std::uint32_t width) {
      device.set_viewport (float (x), 0, float (width), float (shadow_size));
      if (!do_refresh) {
        device.set_pipeline (m_clear);
        device.draw (3);
      }
      shaders::mesh_shadow::Caster caster {};
      caster.light_view = matrix (cascade.focus_light_view_proj);
      caster.focus =
        lanes (position_value (cascade.focus),
               seconds_value (m_frame.params ().animation_time ()));
      const Transient caster_block = device.allocate (sizeof caster);
      std::memcpy (caster_block.data, &caster, sizeof caster);
      draw_cascade (cascade, c, caster_block, width == shadow_inset_width);
      if (c == Shadow::near)
        draw_mesh_casters (caster_block,
                           cascade.focus_light_view_proj,
                           cascade.focus,
                           x == 0 && inset.window[3] <= 6.f
                             ? &close.focus_light_view_proj
                             : nullptr);
    };
    for (std::size_t c = 0; c < cascades; ++c)
      draw (params.cascades[c], c, c * shadow_size, shadow_size);

    draw (close, Shadow::near, 2 * shadow_size, shadow_inset_width);
    device.end_render_pass ();
    m_casters.clear ();
    m_skins.clear ();

    if (do_refresh) {
      m_cached_far = params.cascades[Shadow::far];
      m_cached_sun = m_frame.params ().sun_dir;
      m_far_frame = m_frame.frame_index ();
      m_stream_changed = false;
    }

    m_frame.set_sun_shadow (params.cascades[Shadow::near],
                            *m_cached_far,
                            inset.window,
                            shadow_strength);
  }

  void ShadowPass::draw_mesh_casters (const Transient& caster_block,
                                      const Mat4& focus_light,
                                      const position_t& focus,
                                      const Mat4* inset) {
    if (m_casters.empty () && m_skins.empty ())
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_mesh);
    device.set_buffer (0, caster_block);
    for (const auto& skin : m_skins) {
      shaders::mesh_shadow::Draw draw {};
      draw.model = matrix (skin.model.relative_to (position_value (focus)));
      draw.normal_x[3] = 1.f; // tightly packed positions
      device.set_buffer (1, skin.positions);
      device.set_uniforms (2, draw);
      for (const auto& run : skin.runs)
        device.draw_indexed (skin.topology->indices,
                             skin.topology->index_type,
                             run.count,
                             1,
                             run.first);
    }
    for (const Caster& c : m_casters) {
      const auto rel_model = c.model.relative_to (position_value (focus));
      if (!c.mesh->bounds.visible (focus_light * rel_model))
        continue;
      if (inset && inside_shadow_inset (*inset * rel_model,
                                        c.mesh->bounds.centre,
                                        c.mesh->bounds.half_extent))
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
        return run.count && run.state.opaque ();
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
