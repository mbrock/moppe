// The frame around the scene: beginning it, the scene's and the drawable's
// targets, the scene pass opened and closed, the temporal resolve, the
// tonemap and the HUD, and the end of the frame with its timings.

#include <moppe/nhal/renderer/nhal_renderer_impl.hh>

namespace moppe::nhal {
  namespace detail {
    void NhalRenderer::make_frame_pipelines () {
      const RenderPipelineDesc scene = scene_target ();
      m_exposure = m_device->create_compute_pipeline (
        { &shaders::exposure::program, m_shaders.exposure, "exposure" });
      m_hzb.build = m_device->create_compute_pipeline (
        { &shaders::hzb_build::program, m_shaders.hzb_build, "hzb build" });
      m_hzb.reduce = m_device->create_compute_pipeline (
        { &shaders::hzb_reduce::program, m_shaders.hzb_reduce, "hzb reduce" });
      m_hzb.pyramid =
        m_device->create_buffer ({ .size = 174763 * sizeof (float),
                                   .usage = buffer_storage_write,
                                   .label = "hzb pyramid" });
      RenderPipelineDesc rain = scene;
      rain.program = &shaders::rain::program;
      rain.vertex = m_shaders.rain[0];
      rain.fragment = m_shaders.rain[1];
      rain.blend[0] = Blend::alpha;
      rain.depth_write = false;
      rain.cull = Cull::none;
      rain.label = "drizzle";
      m_rain = m_device->create_render_pipeline (rain);

      RenderPipelineDesc resolve;
      resolve.program = &shaders::resolve::program;
      resolve.vertex = m_shaders.resolve[0];
      resolve.fragment = m_shaders.resolve[1];
      resolve.color_formats[0] = Format::rgba16_float;
      m_resolve = m_device->create_render_pipeline (resolve);
      RenderPipelineDesc neighbourhood = resolve;
      neighbourhood.program = &shaders::neighbourhood::program;
      neighbourhood.vertex = m_shaders.neighbourhood[0];
      neighbourhood.fragment = m_shaders.neighbourhood[1];
      neighbourhood.color_count = 2;
      neighbourhood.color_formats[1] = Format::rgba16_float;
      m_neighbourhood = m_device->create_render_pipeline (neighbourhood);

      RenderPipelineDesc present;
      present.program = &shaders::present::program;
      present.vertex = m_shaders.present[0];
      present.fragment = m_shaders.present[1];
      present.color_formats[0] = m_device->surface_format ();
      m_present = m_device->create_render_pipeline (present);

      RenderPipelineDesc hud = present;
      hud.program = &shaders::hud::program;
      hud.vertex = m_shaders.hud[0];
      hud.fragment = m_shaders.hud[1];
      hud.blend[0] = Blend::alpha;
      m_hud = m_device->create_render_pipeline (hud);

      RenderPipelineDesc text = hud;
      text.program = &shaders::slug_text::program;
      text.vertex = m_shaders.slug_text[0];
      text.fragment = m_shaders.slug_text[1];
      m_slug_text = m_device->create_render_pipeline (text);
    }

    bool NhalRenderer::begin_frame (const FrameParams& params) {
      if (!m_device->begin_frame ())
        return false;
      const render::Viewport view = viewport_pixels ();
      const float base_scale = scene_scale (params);
      const std::uint32_t cap_width =
        std::max (1u, std::uint32_t (std::lround (view.width * base_scale)));
      const std::uint32_t cap_height =
        std::max (1u, std::uint32_t (std::lround (view.height * base_scale)));
      std::uint32_t min_width = 1u;
      std::uint32_t min_height = 1u;
      proportion_t minimum_share = float (render::DynamicResolution::fewest) /
                                   float (render::DynamicResolution::steps) *
                                   proportion[one];
      if (use_temporal_scaler ()) {
        const float max_scale = m_device->temporal_scale_max ();
        if (max_scale >= 1.0f &&
            float (view.width) / float (cap_width) <= max_scale &&
            float (view.height) / float (cap_height) <= max_scale) {
          // Stay within MetalFX's max scale so dynamic resolution never drops
          // out into shader resolve and oscillates back and forth.
          const auto min_even = [max_scale] (std::uint32_t out,
                                             std::uint32_t cap) {
            const std::uint32_t raw =
              std::uint32_t (std::ceil (double (out) / double (max_scale)));
            const std::uint32_t even = raw < cap ? ((raw + 1u) & ~1u) : cap;
            return std::clamp (even, 1u, cap);
          };
          min_width = min_even (view.width, cap_width);
          min_height = min_even (view.height, cap_height);
          const float share_floor =
            std::max (float (min_width) / float (cap_width),
                      float (min_height) / float (cap_height));
          minimum_share =
            std::max (minimum_share, share_floor * proportion[one]);
        }
      }
      hold_frame_rate (params, minimum_share);
      const float dynamic_share =
        m_dynamic.share ().numerical_value_in (mp_units::one);
      auto aligned_even = [] (std::uint32_t value, std::uint32_t cap) {
        if (cap < 2u)
          return std::clamp (value, 1u, cap);
        const std::uint32_t clamped = std::clamp (value, 2u, cap);
        return clamped == cap ? cap : std::max (2u, clamped & ~1u);
      };
      const std::uint32_t scene_width =
        std::max (min_width,
                  aligned_even (std::uint32_t (std::lround (float (cap_width) *
                                                            dynamic_share)),
                                cap_width));
      const std::uint32_t scene_height =
        std::max (min_height,
                  aligned_even (std::uint32_t (std::lround (float (cap_height) *
                                                            dynamic_share)),
                                cap_height));
      if (m_width != view.width || m_height != view.height)
        make_drawable_targets ();
      if (m_scene_cap_w != cap_width || m_scene_cap_h != cap_height)
        make_scene_targets (cap_width, cap_height);
      m_scene_width = scene_width;
      m_scene_height = scene_height;
      m_post.half_width = std::max (1u, (m_scene_width + 1u) / 2u);
      m_post.half_height = std::max (1u, (m_scene_height + 1u) / 2u);
      m_params = params;
      m_terrain.chunks.clear ();
      m_scene_open = m_scene_begun = m_scene_closed = m_resolved = m_presented =
        false;
      const Mat4 view_proj = params.proj * params.view;
      const Vec3& camera = position_value (params.camera_pos);
      const Vec3& sun_dir = direction_value (params.sun_dir);
      const Vec3& sky_sun_dir = direction_value (params.sky_sun_dir);
      const float time = seconds_value (params.time);
      // A restarted history restarts the jitter sequence too, so a frame's
      // jitter does not hang on how many frames (the loading screen's
      // among them) came before the cut.
      if (m_restart)
        m_previous_view_proj = view_proj, m_previous_time = time, m_frame = 0;
      const float tan_x = 1.0f / params.proj.at (0, 0);
      const float tan_y = 1.0f / params.proj.at (1, 1);
      const auto& jitter = temporal_jitter[m_frame++ % temporal_jitter.size ()];
      m_frame_jitter = jitter;
      m_frame_reset = m_restart;

      FrameBlock frame {};
      frame.view_proj = matrix (view_proj);
      frame.previous_view_proj = matrix (m_previous_view_proj);
      frame.camera_position = lanes (camera, time);
      frame.sun_direction =
        lanes (sun_dir, params.cloud_cover.numerical_value_in (one));
      frame.sun_diffuse = linear (params.sun_diffuse);
      frame.sun_specular = linear (params.sun_specular);
      frame.ambient = linear (params.ambient);
      frame.fog_color =
        linear (params.clear_color, attenuation_value (params.fog_scale));
      frame.relief = { m_terrain.params.sea_level,
                       m_terrain.params.land_relief,
                       m_previous_time,
                       std::clamp (
                         params.mist.numerical_value_in (one), 0.0f, 1.0f) };
      frame.view_right = lanes (direction_value (params.cam_right) * tan_x);
      frame.view_up = lanes (direction_value (params.cam_up) * tan_y);
      frame.view_forward = lanes (direction_value (params.cam_forward));
      frame.temporal = { float (m_scene_width),
                         float (m_scene_height),
                         jitter[0] * 2.0f / float (m_scene_width),
                         jitter[1] * 2.0f / float (m_scene_height) };
      frame.temporal_blend = {
        m_restart ? 1.0f : 0.1f, 0.0f, float (m_width), float (m_height)
      };
      frame.scene_extent = { float (m_scene_width) / float (m_scene_cap_w),
                             float (m_scene_height) / float (m_scene_cap_h),
                             1.0f / float (m_scene_cap_w),
                             1.0f / float (m_scene_cap_h) };
      frame.shadow = { 0, 1.0f / shadow_size, 0, 0 };
      const Vec3 sky_sun =
        length2 (sky_sun_dir) > 1e-6f ? sky_sun_dir : sun_dir;
      frame.sky_sun = lanes (sky_sun, radians_value (params.sky_turn));
      frame.sky_moon = lanes (direction_value (params.sky_moon_dir),
                              params.moonlight.numerical_value_in (one));
      frame.sky_pole = lanes (direction_value (params.sky_pole));
      frame.lamp = lanes (position_value (params.lamp_pos),
                          meters_value (params.lamp_reach));
      frame.lamp_color = linear (params.lamp_color);
      const float period_x =
        float (m_terrain.params.width) * m_terrain.params.scale[0];
      const float period_z =
        float (m_terrain.params.height) * m_terrain.params.scale[2];
      frame.world_gi = {
        m_terrain.have && period_x > 0.0f ? 1.0f / period_x : 0.0f,
        m_terrain.have && period_z > 0.0f ? 1.0f / period_z : 0.0f,
        m_terrain.have ? 1.0f : 0.0f,
        m_forest.closure ? 1.0f : 0.0f,
      };
      m_frame_values = frame;
      upload_frame ();
      if (m_terrain.have && m_terrain.gi_dirty)
        update_terrain_gi ();
      if (m_terrain.have && use_terrain_cache ())
        update_terrain_cache ();
      const ForestCullJob trees =
        prepare_tree_cull (view_proj, camera, float (m_scene_height), false);
      const GrassCullJob grass = prepare_grass_cull (view_proj, params);
      const RockCullJob rocks =
        prepare_rock_cull (view_proj, camera, float (m_scene_height), false);
      if (trees.active || grass.active || rocks.active) {
        constexpr Stage cull_wait =
          Stage::vertex | Stage::compute | Stage::copy;
        m_device->begin_compute_pass ("visibility culling", cull_wait, true);
        if (trees.active)
          dispatch_tree_cull_pass (trees, 0);
        if (grass.active)
          dispatch_grass_wave0 (grass);
        if (rocks.active)
          dispatch_rock_cull (rocks);
        if (trees.active || grass.active) {
          m_device->compute_barrier ();
          if (trees.active)
            dispatch_tree_cull_pass (trees, 1);
          if (grass.active)
            dispatch_grass_wave1 (grass);
        }
        if (trees.active) {
          m_device->compute_barrier ();
          dispatch_tree_cull_pass (trees, 2);
        }
        m_device->end_compute_pass ();
      }

      m_scene_view_proj = view_proj;
      m_scene_eye = camera;
      m_previous_view_proj = view_proj;
      m_previous_time = time;
      m_restart = false;
      return true;
    }

    bool NhalRenderer::use_hzb () const {
      static const bool disabled = [] {
        const char* v = moppe::environment ("MOPPE_NO_HZB");
        return v && std::string_view (v) == "1";
      }();
      return !disabled;
    }

    void NhalRenderer::build_hzb () {
      if (!m_scene_begun || !use_hzb () || !m_hzb.pyramid ||
          m_scene_width > 2560 || m_scene_height > 1280) {
        m_hzb.valid = false;
        return;
      }
      m_device->begin_compute_pass ("hzb pyramid", Stage::fragment, true);
      m_device->set_pipeline (m_hzb.build);
      shaders::hzb_build::Build build {};
      build.dims = {
        float (m_scene_width), float (m_scene_height), 512.0f, 256.0f
      };
      m_device->set_uniforms (0, build);
      m_device->set_texture (0, m_scene_depth);
      m_device->set_buffer (1, m_hzb.pyramid);
      m_device->dispatch (512 / 8, 256 / 8);

      m_device->set_pipeline (m_hzb.reduce);
      std::uint32_t src_w = 512, src_h = 256, src_off = 0;
      for (std::uint32_t mip = 1; mip <= 8; ++mip) {
        m_device->compute_barrier ();
        const std::uint32_t dst_w = src_w / 2;
        const std::uint32_t dst_h = src_h / 2;
        const std::uint32_t dst_off = src_off + src_w * src_h;
        shaders::hzb_reduce::Reduce red {};
        red.params = {
          float (dst_w), float (dst_h), float (src_off), float (dst_off)
        };
        m_device->set_uniforms (0, red);
        m_device->set_buffer (1, m_hzb.pyramid);
        m_device->dispatch ((dst_w + 7) / 8, (dst_h + 7) / 8);
        src_w = dst_w;
        src_h = dst_h;
        src_off = dst_off;
      }
      m_device->end_compute_pass ();

      m_hzb.view_proj = m_scene_view_proj;
      m_hzb.eye = m_scene_eye;
      m_hzb.cull = { ForestGrid::row_length (m_scene_view_proj, 0),
                     ForestGrid::row_length (m_scene_view_proj, 1),
                     ForestGrid::row_length (m_scene_view_proj, 3),
                     0.0f };
      m_hzb.valid = true;
    }

    void NhalRenderer::close_scene () {
      if (m_scene_closed)
        return;
      const float rain = m_params.rain.numerical_value_in (one);
      if (!m_scene_begun || !m_glass.empty () || rain > 0.0f)
        open_scene ();
      draw_model_glass ();
      if (rain > 0.0f) {
        // The rain, last in the scene so it falls in front of
        // everything it does not pass behind: 1 is a drizzle, and
        // heavier rain is more drops of it, up to a downpour at 2.5.
        const std::uint32_t drops =
          std::uint32_t (7000.0f * std::clamp (rain, 0.0f, 2.5f));
        m_device->set_pipeline (m_rain);
        m_device->set_buffer (0, m_frame_block);
        shaders::rain::Weather weather {};
        weather.rain = { std::clamp (rain, 0.0f, 1.0f), float (drops), 0, 0 };
        m_device->set_uniforms (1, weather);
        m_device->draw (6, drops);
      }
      if (m_scene_open) {
        m_device->end_render_pass ();
        m_scene_open = false;
      }
      m_scene_closed = true;
      build_hzb ();
    }

    bool NhalRenderer::use_temporal_scaler () const {
      if (!m_device->supports_temporal_scale ())
        return false;
      static const bool forced_shader = [] {
        const char* v = moppe::environment ("MOPPE_TEMPORAL_RESOLVE");
        return v && std::string_view (v) == "shader";
      }();
      return !forced_shader;
    }

    void NhalRenderer::reconstruct_scene () {
      if (m_resolved)
        return;
      close_scene ();
      Texture& previous = m_history[m_frame % 2];
      Texture& next = m_history[(m_frame + 1) % 2];
      bool scaled = false;
      if (use_temporal_scaler ()) {
        // world.lisp applies +temporal.z in clip X (+jitter_x in pixels)
        // and +temporal.w in Metal clip Y (-jitter_y in +Y-down pixels),
        // and writes normalized current-to-previous UV motion.
        scaled = m_device->temporal_scale ({
          .color = m_scene_color,
          .depth = m_scene_depth,
          .motion = m_scene_motion,
          .output = next,
          .input_width = m_scene_width,
          .input_height = m_scene_height,
          .jitter_x = m_frame_jitter[0],
          .jitter_y = -m_frame_jitter[1],
          .motion_scale_x = float (m_scene_width),
          .motion_scale_y = float (m_scene_height),
          .depth_reversed = true,
          .reset = m_frame_reset || !m_last_frame_used_fx,
        });
      }
      m_last_frame_used_fx = scaled;
      if (!scaled) {
        // What every output pixel in a scene texel shares, gathered once
        // for the texel: its neighbourhood's bounds and the motion to
        // follow.
        RenderPassDesc gather;
        gather.label = "temporal neighbourhood";
        gather.color_count = 2;
        gather.colors[0] = { m_bounds[0], Load::discard, Store::store };
        gather.colors[1] = { m_bounds[1], Load::discard, Store::store };
        gather.waits[0] = { Stage::fragment, Stage::fragment };
        gather.wait_count = 1;
        m_device->begin_render_pass (gather);
        m_device->set_viewport (
          0.0f, 0.0f, float (m_scene_width), float (m_scene_height));
        m_device->set_pipeline (m_neighbourhood);
        m_device->set_buffer (0, m_frame_block);
        m_device->set_texture (0, m_scene_color);
        m_device->set_texture (1, m_scene_motion);
        m_device->set_texture (2, m_scene_depth);
        m_device->draw (3);
        m_device->end_render_pass ();
        RenderPassDesc pass;
        pass.label = "temporal resolve";
        pass.color_count = 1;
        pass.colors[0] = { next, Load::discard, Store::store };
        pass.waits[0] = { Stage::fragment, Stage::fragment };
        pass.wait_count = 1;
        m_device->begin_render_pass (pass);
        m_device->set_pipeline (m_resolve);
        m_device->set_buffer (0, m_frame_block);
        m_device->set_texture (0, m_scene_color);
        m_device->set_texture (1, m_bounds[0]);
        m_device->set_texture (2, m_bounds[1]);
        m_device->set_texture (3, previous);
        m_device->draw (3);
        m_device->end_render_pass ();
      }
      m_image = next;
      m_resolved = true;

      if (m_params.auto_exposure) {
        m_device->begin_compute_pass ("exposure");
        m_device->set_pipeline (m_exposure);
        m_device->set_texture (0, m_image);
        m_device->set_buffer (1, m_exposure_value);
        m_device->dispatch (1);
        m_device->end_compute_pass ();
      }
    }

    void NhalRenderer::draw_hud_text (const render::TextList& text) {
      m_hud_text = text;
    }

    void NhalRenderer::draw_hud (const DrawList& list) {
      open_present ();
      shaders::hud::Hud hud {};
      hud.projection = matrix (Mat4::hud_ortho (width_pts (), height_pts ()));
      hud.output = { m_device->surface_format () == Format::rgba16_float ? 1.0f
                                                                         : 0.0f,
                     m_scale,
                     0,
                     0 };
      if (!list.empty ()) {
        m_device->set_pipeline (m_hud);
        m_device->set_uniforms (0, hud);
        const Transient vertices =
          m_device->upload (std::span (list.vertices ()));
        for (const DrawList::Run& run : list.runs ()) {
          if (!run.count)
            continue;
          const std::uint32_t first = m_first_vertex_counts ? run.first : 0;
          m_device->set_buffer (1,
                                advanced (vertices,
                                          std::uint64_t (run.first - first) *
                                            sizeof (render::Vertex)));
          m_device->set_texture (0, texture_or_white (run.texture));
          m_device->draw (run.count, 1, first);
        }
      }
      if (!m_hud_text.empty ()) {
        m_device->set_pipeline (m_slug_text);
        m_device->set_uniforms (0, hud);
        const auto& quads = m_hud_text.quads ();
        for (const render::TextList::Run& run : m_hud_text.runs ()) {
          const auto* glyphs =
            static_cast<const NhalGlyphSet*> (run.glyphs.get ());
          if (!glyphs || !run.count)
            continue;
          // Each run's quads in a slice of their own: Direct3D's instance
          // index does not count from a draw's first instance.
          m_device->set_buffer (1,
                                m_device->upload (std::span (quads).subspan (
                                  run.first, run.count)));
          m_device->set_buffer (2, glyphs->curves);
          m_device->set_buffer (3, glyphs->bands);
          m_device->draw (6, run.count);
        }
        m_hud_text.clear ();
      }
    }

    void NhalRenderer::end_frame () {
      open_present ();
      m_device->end_render_pass ();
      end_device_frame ();
      m_previous_models.swap (m_current_models);
      m_current_models.clear ();
      m_previous_vertices.swap (m_current_vertices);
      for (auto& [id, vertices] : m_current_vertices)
        vertices.clear ();
      report_timings ();
    }

    void NhalRenderer::report_timings () {
      static const bool wanted = [] {
        const char* v = moppe::environment ("MOPPE_NHAL_TIMINGS");
        return v && *v && *v != '0';
      }();
      if (!wanted)
        return;
      for (const PassTiming& pass : m_device->pass_timings ())
        m_timing_sums[pass.label] += pass.milliseconds;
      if (++m_timing_frames < 120)
        return;
      double total = 0;
      std::cerr << "moppe: NHAL GPU ms:";
      for (const auto& [label, sum] : m_timing_sums) {
        std::cerr << ' ' << label << '=' << sum / m_timing_frames;
        total += sum / m_timing_frames;
      }
      std::cerr << " total=" << total << ", the scene at " << m_scene_width
                << 'x' << m_scene_height << std::endl;
      m_timing_sums.clear ();
      m_timing_frames = 0;
    }

    void NhalRenderer::reset_temporal_state () {
      m_restart = true;
      m_hzb.valid = false;
      m_dynamic.pause ();
      m_device->flush_resources ();
    }

    void NhalRenderer::set_aspect_limit (float maximum) {
      m_aspect_limit = maximum;
    }

    render::Viewport NhalRenderer::viewport_pixels () const {
      return render::fit_viewport (m_device->surface_width (),
                                   m_device->surface_height (),
                                   m_aspect_limit *
                                     aspect_ratio[mp_units::one]);
    }

    int NhalRenderer::width_pts () const {
      return int (float (viewport_pixels ().width) / m_scale);
    }

    int NhalRenderer::height_pts () const {
      return int (float (viewport_pixels ().height) / m_scale);
    }

    float NhalRenderer::scale_factor () const {
      return m_scale;
    }

    void NhalRenderer::upload_frame () {
      m_frame_block = m_device->allocate (sizeof m_frame_values);
      std::memcpy (m_frame_block.data, &m_frame_values, sizeof m_frame_values);
    }

    float NhalRenderer::scene_scale (const FrameParams& params) const {
      const float point_relative = 1.0f / std::max (1.0f, m_scale);
      const render::Viewport view = viewport_pixels ();
      const double pixels = double (view.width) * view.height;
      const float affordable =
        params.scene_megapixel_budget > 0.0f && pixels > 0
          ? float (std::sqrt (params.scene_megapixel_budget * 1.0e6 / pixels))
          : 1.0f;
      const float override_scale =
        params.render_scale_override.numerical_value_in (one);
      float scale = params.scene_scale.numerical_value_in (one) *
                    std::min (point_relative, affordable);
      if (override_scale > 0.0f)
        scale = override_scale;
      // Ordinary full-budget scene scale before dynamic resolution shrinks
      // the active viewport inside the fixed-capacity scene targets.
      return std::clamp (scale, 0.25f, 1.0f);
    }

    void NhalRenderer::hold_frame_rate (const FrameParams& params,
                                        proportion_t minimum_share) {
      const float target = params.frame_rate_target.numerical_value_in (u::Hz);
      if (target <= 0.0f) {
        m_dynamic = {};
        return;
      }
      double milliseconds = 0;
      for (const PassTiming& pass : m_device->pass_timings ())
        milliseconds += pass.milliseconds;
      const float refresh =
        float (m_device->next_frame_timing ().refresh_seconds);
      m_dynamic.observe (seconds (float (milliseconds) * 0.001f),
                         seconds (std::max (1.0f / target, refresh)),
                         minimum_share);
    }

    void NhalRenderer::make_drawable_targets () {
      for (Texture t : { m_history[0],
                         m_history[1],
                         m_post.blurred,
                         m_post.bloom[0],
                         m_post.bloom[1] })
        if (t)
          m_device->destroy (t);
      const render::Viewport view = viewport_pixels ();
      m_width = view.width;
      m_height = view.height;
      const TextureUsage history_usage =
        usage_render_target | usage_sampled |
        (use_temporal_scaler () ? usage_storage : 0);
      for (Texture& t : m_history)
        t = m_device->create_texture ({ m_width,
                                        m_height,
                                        Format::rgba16_float,
                                        history_usage,
                                        1,
                                        "temporal history" });
      // Made when a frame first blurs.
      m_post.blurred = {};
      m_post.bloom_width = std::max (1u, m_width / 4);
      m_post.bloom_height = std::max (1u, m_height / 4);
      for (Texture& t : m_post.bloom)
        t = m_device->create_texture ({ m_post.bloom_width,
                                        m_post.bloom_height,
                                        Format::rgba16_float,
                                        usage_render_target | usage_sampled,
                                        1,
                                        "bloom" });
      m_restart = true;
    }

    void NhalRenderer::make_scene_targets (std::uint32_t scene_width,
                                           std::uint32_t scene_height) {
      for (Texture t : { m_scene_color,
                         m_scene_motion,
                         m_scene_depth,
                         m_water.beneath,
                         m_water.beneath_depth,
                         m_bounds[0],
                         m_bounds[1],
                         m_post.ao,
                         m_post.shafts_half,
                         m_post.submerged })
        if (t)
          m_device->destroy (t);
      m_post.submerged = {};
      m_hzb.valid = false;
      // Allocate the scene targets once at full-budget capacity; dynamic
      // resolution scales only the active viewport within them.
      m_scene_cap_w = scene_width;
      m_scene_cap_h = scene_height;
      m_scene_width = scene_width;
      m_scene_height = scene_height;
      m_post.half_cap_w = std::max (1u, (m_scene_cap_w + 1u) / 2u);
      m_post.half_cap_h = std::max (1u, (m_scene_cap_h + 1u) / 2u);
      m_post.half_width = m_post.half_cap_w;
      m_post.half_height = m_post.half_cap_h;
      m_scene_color =
        m_device->create_texture ({ m_scene_cap_w,
                                    m_scene_cap_h,
                                    Format::rgba16_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "scene" });
      m_scene_motion =
        m_device->create_texture ({ m_scene_cap_w,
                                    m_scene_cap_h,
                                    Format::rg16_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "scene motion" });
      m_scene_depth = m_device->create_texture ({ m_scene_cap_w,
                                                  m_scene_cap_h,
                                                  Format::d32_float,
                                                  usage_depth | usage_sampled,
                                                  1,
                                                  "scene depth" });
      m_water.beneath =
        m_device->create_texture ({ m_scene_cap_w,
                                    m_scene_cap_h,
                                    Format::rgba16_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "scene beneath water" });
      m_water.beneath_depth =
        m_device->create_texture ({ m_scene_cap_w,
                                    m_scene_cap_h,
                                    Format::r32_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "scene depth beneath water" });
      for (Texture& t : m_bounds)
        t = m_device->create_texture ({ m_scene_cap_w,
                                        m_scene_cap_h,
                                        Format::rgba16_float,
                                        usage_render_target | usage_sampled,
                                        1,
                                        "temporal neighbourhood" });
      m_post.ao =
        m_device->create_texture ({ m_post.half_cap_w,
                                    m_post.half_cap_h,
                                    Format::rg16_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "occlusion" });
      m_post.shafts_half =
        m_device->create_texture ({ m_post.half_cap_w,
                                    m_post.half_cap_h,
                                    Format::rgba16_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "sun shafts" });
    }

    void NhalRenderer::open_scene () {
      if (m_scene_open || m_scene_closed)
        return;
      RenderPassDesc pass;
      pass.label = m_scene_begun ? "scene, resumed" : "scene";
      pass.color_count = 2;
      const Load load = m_scene_begun ? Load::load : Load::clear;
      const auto& fog = m_params.clear_color;
      auto lin = [] (float x) { return std::pow (std::max (x, 0.0f), 2.2f); };
      pass.colors[0] = {
        m_scene_color,
        load,
        Store::store,
        { lin (fog.red), lin (fog.green), lin (fog.blue), 1 }
      };
      pass.colors[1] = { m_scene_motion, load, Store::store, { 0, 0, 0, 0 } };
      pass.depth = { m_scene_depth, load, Store::store, 0.0f };
      if (!m_scene_begun) {
        // Vertex reads compute-culled draws; fragment reads sun shadow and
        // material cache, so scene vertices can overlap the shadow pass.
        pass.waits[0] = { Stage::compute | Stage::copy, Stage::vertex };
        pass.waits[1] = { Stage::fragment, Stage::fragment };
        pass.wait_count = 2;
      } else {
        pass.waits[0] = { Stage::fragment, Stage::fragment };
        pass.wait_count = 1;
      }
      m_device->begin_render_pass (pass);
      m_device->set_viewport (
        0.0f, 0.0f, float (m_scene_width), float (m_scene_height));
      m_scene_open = m_scene_begun = true;
    }

    void NhalRenderer::open_present () {
      if (m_presented)
        return;
      reconstruct_scene ();
      shaders::present::Present present {};
      present.grade = {
        std::max (m_params.exposure_bias.numerical_value_in (one), 0.01f),
        m_device->surface_format () == Format::rgba16_float ? 0.0f : 1.0f,
        std::fmod (seconds_value (m_params.time), 1000.0f),
        m_params.bloom ? 1.0f : 0.0f
      };
      present.sun_glare = sun_glare ();
      if (m_params.bloom)
        bloom (present);
      RenderPassDesc pass;
      pass.label = "present";
      pass.color_count = 1;
      pass.colors[0] = {
        m_device->backbuffer (), Load::clear, Store::store, { 0, 0, 0, 1 }
      };
      pass.waits[0] = { Stage::fragment | Stage::compute, Stage::fragment };
      pass.wait_count = 1;
      m_device->begin_render_pass (pass);
      const render::Viewport view = viewport_pixels ();
      m_device->set_viewport (float (view.x),
                              float (view.y),
                              float (view.width),
                              float (view.height));
      m_device->set_pipeline (m_present);
      m_device->set_uniforms (0, present);
      m_device->set_buffer (1, m_exposure_value);
      m_device->set_texture (0, m_image);
      m_device->set_texture (1, m_post.bloom[0]);
      m_device->draw (3);
      m_presented = true;
    }
  }
}
