// Frame lifecycle: dynamic resolution, scene and history targets, HZB
// occlusion pyramid, temporal resolve, exposure, present pass, and GPU
// pass timings.

#include <moppe/environment.hh>
#include <moppe/renderer/core/frame_context.hh>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string_view>

namespace moppe::nhal::core {
  FrameContext::FrameContext (std::unique_ptr<Device> device,
                              const WorldShaders& shaders,
                              float scale)
      : m_device (std::move (device)), m_shaders (shaders),
        m_scale (std::isfinite (scale) && scale > 0.0f ? scale : 1.0f),
        m_first_vertex_counts (m_device->info ().indices_count_from_first) {
    make_pipelines ();
    const float neutral = 1.0f;
    m_exposure_value = m_device->create_buffer (
      { .size = 4, .usage = buffer_storage_write, .label = "exposure" },
      std::as_bytes (std::span (&neutral, 1)));
    {
      const std::vector<float> open (cloud_shadow_cells * cloud_shadow_cells,
                                     1.0f);
      const std::uint32_t ring =
        std::max (m_device->info ().frames_in_flight, 3u) + 1u;
      for (std::uint32_t i = 0; i < ring; ++i)
        m_cloud_shade.push_back (
          m_device->create_buffer ({ .size = open.size () * sizeof (float),
                                     .usage = buffer_storage_write,
                                     .label = "cloud shade" },
                                   std::as_bytes (std::span (open))));
      if (const char* v = moppe::environment ("MOPPE_CLOUD_SHADOWS"))
        m_cloud_shadows = std::string_view (v) != "0";
    }
    const std::uint8_t white[4] = { 255, 255, 255, 255 };
    m_white = m_device->create_texture (
      { 1, 1, Format::rgba8_unorm, usage_sampled, 1, "white" });
    m_device->write_texture (m_white, std::as_bytes (std::span (white)));
    const std::uint8_t black[4] = { 0, 0, 0, 255 };
    m_black = m_device->create_texture (
      { 1, 1, Format::rgba8_unorm, usage_sampled, 1, "black" });
    m_device->write_texture (m_black, std::as_bytes (std::span (black)));
    const std::uint8_t clear[4] = { 0, 0, 0, 0 };
    m_clear = m_device->create_texture (
      { 1, 1, Format::rgba8_unorm, usage_sampled, 1, "clear" });
    m_device->write_texture (m_clear, std::as_bytes (std::span (clear)));
    const std::uint8_t gi_open[4] = { 128, 128, 255, 255 };
    m_gi_open = m_device->create_texture (
      { 1, 1, Format::rgba8_unorm, usage_sampled, 1, "open sky gi" });
    m_device->write_texture (m_gi_open, std::as_bytes (std::span (gi_open)));
  }

  // Where the cloud-shadow grid lies on the cloud base: centred where the
  // key light from the camera's height meets it, snapped to whole cells
  // so the shade does not swim as the camera moves; and how much shadow
  // to show. A sun near the horizon or under the clouds' own cover (an
  // overcast, already dimmed) shows none.
  std::array<float, 4> FrameContext::cloud_shadow_grid (
    const Vec3& camera, const Vec3& key, float cloud_cover) const {
    const float rise = std::max (key[1], 0.05f);
    const float below = cloud_base_metres -
                        std::clamp (float (camera[1]), 0.0f, cloud_base_metres);
    const float centre_x = camera[0] + key[0] * below / rise;
    const float centre_z = camera[2] + key[2] * below / rise;
    const float cell = cloud_shadow_span_metres / float (cloud_shadow_cells);
    const float half = 0.5f * cloud_shadow_span_metres;
    const float corner_x = std::floor ((centre_x - half) / cell) * cell;
    const float corner_z = std::floor ((centre_z - half) / cell) * cell;
    const auto ease = [] (float a, float b, float x) {
      const float t = std::clamp ((x - a) / (b - a), 0.0f, 1.0f);
      return t * t * (3.0f - 2.0f * t);
    };
    const float strength = m_cloud_shadows
                             ? ease (0.02f, 0.10f, key[1]) *
                                 (1.0f - ease (0.62f, 0.92f, cloud_cover))
                             : 0.0f;
    return { corner_x, corner_z, 1.0f / cell, strength };
  }

  void FrameContext::make_pipelines () {
    m_exposure = m_device->create_compute_pipeline (
      { &shaders::exposure::program, m_shaders.exposure, "exposure" });
    m_hzb.build = m_device->create_compute_pipeline (
      { &shaders::hzb_build::program, m_shaders.hzb_build, "hzb build" });
    m_hzb.reduce = m_device->create_compute_pipeline (
      { &shaders::hzb_reduce::program, m_shaders.hzb_reduce, "hzb reduce" });
    m_hzb.pyramid = m_device->create_buffer ({ .size = 174763 * sizeof (float),
                                               .usage = buffer_storage_write,
                                               .label = "hzb pyramid" });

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
  }

  Texture
  FrameContext::texture_or_white (const render::Texture* texture) const {
    return texture ? static_cast<const NhalTexture*> (texture)->handle
                   : m_white;
  }

  Texture
  FrameContext::texture_or_white (const render::TexturePtr& texture) const {
    return texture_or_white (texture.get ());
  }

  void FrameContext::set_world_lighting (const WorldLighting& lighting) {
    m_world_lighting = lighting;
  }

  void FrameContext::bind_world_gi (int sky_slot,
                                    int ha_slot,
                                    int hb_slot,
                                    int closure_slot) {
    const Texture sky =
      m_world_lighting.sky_gi ? m_world_lighting.sky_gi : m_gi_open;
    const Texture ha =
      m_world_lighting.horizon_a ? m_world_lighting.horizon_a : m_clear;
    const Texture hb =
      m_world_lighting.horizon_b ? m_world_lighting.horizon_b : m_clear;
    if (sky_slot >= 0)
      m_device->set_texture (std::uint32_t (sky_slot), sky);
    if (ha_slot >= 0)
      m_device->set_texture (std::uint32_t (ha_slot), ha);
    if (hb_slot >= 0)
      m_device->set_texture (std::uint32_t (hb_slot), hb);
    if (closure_slot >= 0)
      m_device->set_texture (std::uint32_t (closure_slot),
                             m_world_lighting.canopy_closure
                               ? m_world_lighting.canopy_closure
                               : m_clear);
  }

  void FrameContext::offer_platform_drawable (void* drawable) {
    m_device->offer_drawable (drawable);
  }

  bool
  FrameContext::begin_frame (const render::FrameParams& params,
                             const WorldLighting& lighting,
                             const std::function<void ()>& on_drawable_resize,
                             const std::function<void ()>& on_scene_resize) {
    if (!m_device->begin_frame ())
      return false;
    m_world_lighting = lighting;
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
        minimum_share = std::max (minimum_share, share_floor * proportion[one]);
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
    if (m_width != view.width || m_height != view.height) {
      make_drawable_targets ();
      if (on_drawable_resize)
        on_drawable_resize ();
    }
    if (m_scene_cap_w != cap_width || m_scene_cap_h != cap_height) {
      make_scene_targets (cap_width, cap_height);
      if (on_scene_resize)
        on_scene_resize ();
    }
    m_scene_width = scene_width;
    m_scene_height = scene_height;
    m_params = params;
    m_scene_open = m_scene_begun = m_scene_closed = m_resolved = m_presented =
      false;
    m_wait_fragment_before_vertex = false;
    const Mat4 view_proj = params.proj * params.view;
    Mat4 view_rot = params.view;
    view_rot.set (3, 0, 0.0f);
    view_rot.set (3, 1, 0.0f);
    view_rot.set (3, 2, 0.0f);
    const Mat4 view_proj_rel = params.proj * view_rot;
    const Vec3& camera = position_value (params.camera_pos);
    const Vec3& sun_dir = direction_value (params.sun_dir);
    const Vec3& sky_sun_dir = direction_value (params.sky_sun_dir);
    const float time = seconds_value (params.time);
    // A restarted history restarts the jitter sequence too, so a frame's
    // jitter does not hang on how many frames (the loading screen's among
    // them) came before the cut.
    if (m_restart) {
      m_previous_view_proj_rel = view_proj_rel;
      m_previous_camera = camera;
      m_previous_time = time;
      m_frame = 0;
    }
    const float proj_x = params.proj.at (0, 0);
    const float proj_y = params.proj.at (1, 1);
    const float tan_x = std::fabs (proj_x) > 1e-6f ? 1.0f / proj_x : 1.0f;
    const float tan_y = std::fabs (proj_y) > 1e-6f ? 1.0f / proj_y : 1.0f;
    const auto& jitter = temporal_jitter[m_frame++ % temporal_jitter.size ()];
    m_frame_jitter = jitter;
    m_frame_reset = m_restart;

    FrameBlock frame {};
    frame.view_proj = matrix (view_proj_rel);
    frame.previous_view_proj = matrix (m_previous_view_proj_rel);
    frame.camera_position = lanes (camera, time);
    frame.previous_camera_position = lanes (m_previous_camera, m_previous_time);
    frame.sun_direction =
      lanes (sun_dir, params.cloud_cover.numerical_value_in (one));
    frame.sun_diffuse = linear (params.sun_diffuse);
    frame.sun_specular = linear (params.sun_specular);
    frame.ambient = linear (params.ambient);
    frame.fog_color =
      linear (params.clear_color, attenuation_value (params.fog_scale));
    frame.relief = { lighting.sea_level,
                     lighting.land_relief,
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
    const Vec3 sky_sun = length2 (sky_sun_dir) > 1e-6f ? sky_sun_dir : sun_dir;
    frame.sky_sun = lanes (sky_sun, radians_value (params.sky_turn));
    frame.sky_moon = lanes (direction_value (params.sky_moon_dir),
                            params.moonlight.numerical_value_in (one));
    frame.sky_pole = lanes (direction_value (params.sky_pole));
    frame.lamp = lanes (position_value (params.lamp_pos),
                        meters_value (params.lamp_reach));
    frame.lamp_color = linear (params.lamp_color);
    frame.world_gi = lighting.world_gi;
    frame.cloud_shadow = cloud_shadow_grid (
      camera, sun_dir, params.cloud_cover.numerical_value_in (one));
    m_cloud_slot = (m_cloud_slot + 1u) % std::uint32_t (m_cloud_shade.size ());
    m_frame_values = frame;
    upload_frame ();

    m_scene_view_proj = view_proj;
    m_scene_view_proj_rel = view_proj_rel;
    m_scene_eye = camera;
    m_previous_view_proj_rel = view_proj_rel;
    m_previous_camera = camera;
    m_previous_time = time;
    m_restart = false;
    return true;
  }

  void FrameContext::open_scene (const char* label) {
    if (m_scene_open || m_scene_closed)
      return;
    RenderPassDesc pass;
    pass.label = label ? label : (m_scene_begun ? "scene, resumed" : "scene");
    pass.color_count = 2;
    const Load load = m_scene_begun ? Load::load : Load::clear;
    const auto& fog = m_params.clear_color;
    auto lin = [] (float x) { return std::pow (std::max (x, 0.0f), 2.2f); };
    pass.colors[0] = { m_scene_color,
                       load,
                       Store::store,
                       { lin (fog.red), lin (fog.green), lin (fog.blue), 1 } };
    pass.colors[1] = { m_scene_motion, load, Store::store, { 0, 0, 0, 0 } };
    pass.depth = { m_scene_depth, load, Store::store, 0.0f };
    if (!m_scene_begun) {
      // Vertex reads compute-culled draws; fragment reads sun shadow and
      // material cache, so scene vertices can overlap the shadow pass.
      pass.waits[0] = { vertex_wait_stages (), Stage::vertex };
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

  bool FrameContext::split_scene_pass (const char* label) {
    static const bool enabled = [] {
      const char* v = moppe::environment ("MOPPE_NHAL_SCENE_BREAKDOWN");
      return v && v[0] && v[0] != '0';
    }();
    if (!enabled || m_scene_closed)
      return false;
    if (m_scene_open) {
      m_device->end_render_pass ();
      m_scene_open = false;
    }
    open_scene (label);
    return true;
  }

  void FrameContext::pause_scene () {
    if (!m_scene_begun)
      open_scene ();
    if (m_scene_open) {
      m_device->end_render_pass ();
      m_scene_open = false;
    }
  }

  void
  FrameContext::close_scene (const std::function<void ()>& on_before_close) {
    if (m_scene_closed)
      return;
    if (on_before_close)
      on_before_close ();
    if (m_scene_open) {
      m_device->end_render_pass ();
      m_scene_open = false;
    }
    m_scene_closed = true;
    build_hzb ();
  }

  void FrameContext::reconstruct_scene (
    const std::function<void ()>& on_before_close) {
    if (m_resolved)
      return;
    close_scene (on_before_close);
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
      // What every output pixel in a scene texel shares, gathered once for
      // the texel: its neighbourhood's bounds and the motion to follow.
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

  void FrameContext::open_present (
    const std::function<void ()>& on_before_close,
    const std::array<float, 4>& sun_glare,
    const std::function<Texture (const shaders::present::Present&)>& run_bloom,
    Texture bloom_fallback) {
    if (m_presented)
      return;
    reconstruct_scene (on_before_close);
    shaders::present::Present present {};
    present.grade = {
      std::max (m_params.exposure_bias.numerical_value_in (one), 0.01f),
      m_device->surface_format () == Format::rgba16_float ? 0.0f : 1.0f,
      std::fmod (seconds_value (m_params.time), 1000.0f),
      m_params.bloom ? 1.0f : 0.0f
    };
    present.sun_glare = sun_glare;
    const Texture bloom_tex =
      m_params.bloom && run_bloom ? run_bloom (present) : bloom_fallback;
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
    m_device->set_viewport (
      float (view.x), float (view.y), float (view.width), float (view.height));
    m_device->set_pipeline (m_present);
    m_device->set_uniforms (0, present);
    m_device->set_buffer (1, m_exposure_value);
    m_device->set_texture (0, m_image);
    m_device->set_texture (1, bloom_tex ? bloom_tex : m_black);
    m_device->draw (3);
    m_presented = true;
  }

  void FrameContext::set_sun_shadow (const Mat4& near_focus_view,
                                     const Vec3& near_focus,
                                     const Mat4& far_focus_view,
                                     const Vec3& far_focus,
                                     float strength,
                                     float near_per_metre,
                                     float far_per_metre) {
    // Convert focus-relative shadow matrices into camera-relative coordinates
    // using exact small deltas (camera - focus is < 700 m even in 160+ km
    // worlds), eliminating float32 cancellation on sun shadow lookups.
    const Mat4 near_cam =
      near_focus_view * Mat4::translation (m_scene_eye - near_focus);
    const Mat4 far_cam =
      far_focus_view * Mat4::translation (m_scene_eye - far_focus);
    m_frame_values.sun_view = matrix (near_cam);
    m_frame_values.sun_view_far = matrix (far_cam);
    m_frame_values.shadow = {
      strength, 1.0f / shadow_size, near_per_metre, far_per_metre
    };
    upload_frame ();
  }

  void FrameContext::swap_scene_color (Texture& other) {
    std::swap (m_scene_color, other);
  }

  void FrameContext::set_image (Texture image) {
    m_image = image;
  }

  void FrameContext::pause_dynamic_resolution () {
    m_dynamic.pause ();
  }

  void FrameContext::reset_temporal_state () {
    m_restart = true;
    m_hzb.valid = false;
    m_dynamic.pause ();
    m_device->flush_resources ();
  }

  void FrameContext::set_aspect_limit (float maximum) {
    m_aspect_limit = maximum;
  }

  render::Viewport FrameContext::viewport_pixels () const {
    return render::fit_viewport (m_device->surface_width (),
                                 m_device->surface_height (),
                                 m_aspect_limit * aspect_ratio[mp_units::one]);
  }

  int FrameContext::width_pts () const {
    return int (float (viewport_pixels ().width) / m_scale);
  }

  int FrameContext::height_pts () const {
    return int (float (viewport_pixels ().height) / m_scale);
  }

  float FrameContext::scale_factor () const {
    return m_scale;
  }

  void FrameContext::report_timings () {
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
    std::cerr << " total=" << total << ", the scene at " << m_scene_width << 'x'
              << m_scene_height << std::endl;
    m_timing_sums.clear ();
    m_timing_frames = 0;
  }

  void FrameContext::upload_frame () {
    m_frame_block = m_device->allocate (sizeof m_frame_values);
    std::memcpy (m_frame_block.data, &m_frame_values, sizeof m_frame_values);
  }

  bool FrameContext::use_hzb () const {
    static const bool disabled = [] {
      const char* v = moppe::environment ("MOPPE_NO_HZB");
      return v && std::string_view (v) == "1";
    }();
    return !disabled;
  }

  void FrameContext::build_hzb () {
    if (!m_scene_begun || !use_hzb () || !m_hzb.pyramid ||
        m_scene_width > 4096 || m_scene_height > 2560) {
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

    m_hzb.view_proj = m_scene_view_proj_rel;
    m_hzb.eye = m_scene_eye;
    m_hzb.cull = { row_length (m_scene_view_proj_rel, 0),
                   row_length (m_scene_view_proj_rel, 1),
                   row_length (m_scene_view_proj_rel, 3),
                   0.0f };
    m_hzb.valid = true;
  }

  bool FrameContext::use_temporal_scaler () const {
    if (!m_device->supports_temporal_scale ())
      return false;
    static const bool forced_shader = [] {
      const char* v = moppe::environment ("MOPPE_TEMPORAL_RESOLVE");
      return v && std::string_view (v) == "shader";
    }();
    return !forced_shader;
  }

  float FrameContext::scene_scale (const render::FrameParams& params) const {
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
    return std::isfinite (scale) ? std::clamp (scale, 0.25f, 1.0f) : 1.0f;
  }

  void FrameContext::hold_frame_rate (const render::FrameParams& params,
                                      proportion_t minimum_share) {
    const float target = params.frame_rate_target.numerical_value_in (u::Hz);
    if (!std::isfinite (target) || target <= 0.0f) {
      m_dynamic = {};
      return;
    }
    double milliseconds = 0;
    for (const PassTiming& pass : m_device->pass_timings ())
      milliseconds += pass.milliseconds;
    const float raw_refresh =
      float (m_device->next_frame_timing ().refresh_seconds);
    const float refresh =
      std::isfinite (raw_refresh) && raw_refresh > 0.0f ? raw_refresh : 0.0f;
    m_dynamic.observe (seconds (float (milliseconds) * 0.001f),
                       seconds (std::max (1.0f / target, refresh)),
                       minimum_share);
  }

  void FrameContext::make_drawable_targets () {
    for (Texture t : { m_history[0], m_history[1] })
      if (t)
        m_device->destroy (t);
    const render::Viewport view = viewport_pixels ();
    m_width = std::max (1u, view.width);
    m_height = std::max (1u, view.height);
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
    m_restart = true;
  }

  void FrameContext::make_scene_targets (std::uint32_t scene_width,
                                         std::uint32_t scene_height) {
    for (Texture t : { m_scene_color,
                       m_scene_motion,
                       m_scene_depth,
                       m_bounds[0],
                       m_bounds[1] })
      if (t)
        m_device->destroy (t);
    m_hzb.valid = false;
    // Allocate the scene targets once at full-budget capacity; dynamic
    // resolution scales only the active viewport within them.
    m_scene_cap_w = scene_width;
    m_scene_cap_h = scene_height;
    m_scene_width = scene_width;
    m_scene_height = scene_height;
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
    for (Texture& t : m_bounds)
      t = m_device->create_texture ({ m_scene_cap_w,
                                      m_scene_cap_h,
                                      Format::rgba16_float,
                                      usage_render_target | usage_sampled,
                                      1,
                                      "temporal neighbourhood" });
  }
}
