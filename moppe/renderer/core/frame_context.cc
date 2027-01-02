// Frame lifecycle: dynamic resolution, scene and history targets, HZB
// occlusion pyramid, temporal resolve, exposure, present pass, and GPU
// pass timings.

#include <moppe/environment.hh>
#include <moppe/nhal/shader_units.hh>
#include <moppe/renderer/core/frame_context.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/core/light_grid.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace moppe::nhal::core {
  namespace {
    // The rain particles and the wet ground meet the same eaves.
    shaders::rain::Weather weather_block_for (const render::FrameParams& params,
                                              bool mirrored) {
      shaders::rain::Weather weather {};
      const bool paved =
        std::ranges::any_of (params.rain_roofs, [] (const auto& roof) {
          return roof.paving.has_value ();
        });
      weather.set_rain (
        std::clamp (params.rain.numerical_value_in (one), 0.0f, 1.0f) *
          proportion[one],
        paved ? 1.f : 0.f,
        std::clamp (
          params.wetness, 0.0f * proportion[one], 1.0f * proportion[one]),
        (mirrored ? 1.f : 0.f) * proportion[one]);
      const auto course = [] (const render::RainRoof& r) {
        if (!r.paving)
          return std::array<float, 4> {};
        const auto& d = direction_value (r.paving->across);
        return shaders::rain::Weather::pack_course_a (
          r.paving->origin, d[0], d[2]);
      };
      const auto axis = [] (const render::RainRoof& r) {
        const auto& d = direction_value (r.across);
        return std::array { meters_value (x_of (r.ridge)),
                            meters_value (z_of (r.ridge)),
                            d[0],
                            d[2] };
      };
      const auto& [a, b, c, d, e, f, g, h] = params.rain_roofs;
      weather.roof_a = axis (a);
      weather.course_a = course (a);
      weather.set_span_a (a.half_width, a.half_length, y_of (a.ridge), a.fall);
      weather.roof_b = axis (b);
      weather.course_b = course (b);
      weather.set_span_b (b.half_width, b.half_length, y_of (b.ridge), b.fall);
      weather.roof_c = axis (c);
      weather.course_c = course (c);
      weather.set_span_c (c.half_width, c.half_length, y_of (c.ridge), c.fall);
      weather.roof_d = axis (d);
      weather.course_d = course (d);
      weather.set_span_d (d.half_width, d.half_length, y_of (d.ridge), d.fall);
      weather.roof_e = axis (e);
      weather.course_e = course (e);
      weather.set_span_e (e.half_width, e.half_length, y_of (e.ridge), e.fall);
      weather.roof_f = axis (f);
      weather.course_f = course (f);
      weather.set_span_f (f.half_width, f.half_length, y_of (f.ridge), f.fall);
      weather.roof_g = axis (g);
      weather.course_g = course (g);
      weather.set_span_g (g.half_width, g.half_length, y_of (g.ridge), g.fall);
      weather.roof_h = axis (h);
      weather.course_h = course (h);
      weather.set_span_h (h.half_width, h.half_length, y_of (h.ridge), h.fall);
      return weather;
    }

    ResolveMode choose_resolve (const Device& device) {
      if (!device.supports_temporal_scale ())
        return ResolveMode::shader;
      const auto* v = moppe::environment ("MOPPE_TEMPORAL_RESOLVE");
      const std::string_view value = v ? v : "";
      if (value.empty () || value == "auto")
        return ResolveMode::automatic;
      return value == "shader" ? ResolveMode::shader : ResolveMode::hardware;
    }

    LightingPath choose_lighting (Device& device,
                                  render::IndirectLight indirect) {
      auto option = [] (const char* name) {
        const auto* v = moppe::environment (name);
        return std::string_view (v ? v : "");
      };
      LightingPath path;
      path.indirect = indirect;
      if (indirect == render::IndirectLight::trace &&
          !device.supports_ray_query ())
        path.indirect = render::IndirectLight::terrain;
      path.denoise = option ("MOPPE_TEMPORAL_RESOLVE") == "denoise" &&
                     device.supports_temporal_scale () &&
                     device.supports_temporal_denoise ();
      const auto view = option ("MOPPE_GI_VIEW");
      if (view == "albedo")
        path.view = LightView::albedo;
      if (view == "normal")
        path.view = LightView::normal;
      if (view == "roughness")
        path.view = LightView::roughness;
      if (view == "bounce")
        path.view = LightView::bounce;
      if (view == "visibility")
        path.view = LightView::visibility;
      if (view == "sky")
        path.view = LightView::sky;
      return path;
    }
  }

  FrameContext::FrameContext (std::unique_ptr<Device> device,
                              const WorldShaders& shaders,
                              float scale,
                              render::IndirectLight indirect)
      : m_device (std::move (device)), m_queue (*m_device), m_shaders (shaders),
        m_scale (render::valid_density (scale * render::px_per_pt)),
        m_resolve_mode (choose_resolve (*m_device)),
        m_first_vertex_counts (m_device->info ().indices_count_from_first) {
    m_path = choose_lighting (*m_device, indirect);
    if (m_path.indirect != render::IndirectLight::off) {
      constexpr const char* names[] = { "off", "screen", "terrain", "mesh" };
      std::cerr << "moppe: bounce lighting "
                << names[std::size_t (m_path.indirect)] << '\n';
    }
    make_pipelines ();
    const std::array neutral { 1.0f, 0.0f };
    m_exposure_value =
      m_device->create_buffer ({ .size = sizeof (neutral),
                                 .usage = buffer_storage_write,
                                 .label = "exposure" },
                               std::as_bytes (std::span (neutral)));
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
  std::array<float, 4>
  FrameContext::cloud_shadow_grid (const render::FrameParams& params) const {
    const position_t& camera = params.camera_pos;
    const auto& key = direction_value (params.sun_dir);
    const float rise = std::max (key[1], 0.05f);
    const meters_t below =
      cloud_base - std::clamp (y_of (camera), 0.0f * u::m, cloud_base);
    const meters_t centre_x = x_of (camera) + key[0] * below / rise;
    const meters_t centre_z = z_of (camera) + key[2] * below / rise;
    constexpr meters_t cell = cloud_shadow_span / float (cloud_shadow_cells);
    const auto corner = [=] (meters_t centre) {
      const meters_t edge = centre - 0.5f * cloud_shadow_span;
      return std::floor ((edge / cell).numerical_value_in (one)) * cell;
    };
    constexpr auto fraction = proportion[one];
    const auto ease = [] (proportion_t a, proportion_t b, proportion_t x) {
      const blend_weight_t weight =
        std::clamp (((x - a) / (b - a)).numerical_value_in (one), 0.0f, 1.0f) *
        blend_weight[one];
      const auto t = weight.numerical_value_in (one);
      return t * t * (3.0f - 2.0f * t);
    };
    const proportion_t strength =
      (m_cloud_shadows
         ? ease (0.02f * fraction, 0.10f * fraction, key[1] * fraction) *
             ease (0.0f * fraction, 0.15f * fraction, params.cloud_cover) *
             (1.0f -
              ease (0.62f * fraction, 0.92f * fraction, params.cloud_cover))
         : 0.0f) *
      fraction;
    return { meters_value (corner (centre_x)),
             meters_value (corner (centre_z)),
             1.0f / meters_value (cell),
             strength.numerical_value_in (one) };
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

    if (m_path.denoise) {
      RenderPipelineDesc split;
      split.program = &shaders::material_guides::program;
      split.vertex = m_shaders.material_guides[0];
      split.fragment = m_shaders.material_guides[1];
      split.color_count = 4;
      split.color_formats[0] = split.color_formats[1] = Format::rgba8_unorm;
      split.color_formats[2] = split.color_formats[3] = Format::r8_unorm;
      m_split_guides = m_device->create_render_pipeline (split);
    }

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
    bind_lights ();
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

  void
  FrameContext::prepare_temporal_scale (const render::FrameParams& params) {
    if (!device_resolve (m_resolve_mode, m_native_ratio) || m_path.denoise)
      return;
    m_device->prepare_temporal_scale (
      scene_capacity (params, viewport_pixels (), m_scale, m_native_ratio),
      Format::rgba16_float,
      Format::d32_float,
      Format::rg16_float,
      Format::rgba16_float);
  }

  bool
  FrameContext::begin_frame (const render::FrameParams& params,
                             const WorldLighting& lighting,
                             const std::function<void ()>& on_drawable_resize,
                             const std::function<void ()>& on_scene_resize) {
    if (!m_queue.begin ())
      return false;
    m_world_lighting = lighting;
    const render::Viewport view = viewport_pixels ();
    const auto [cap_width, cap_height, scene_width, scene_height, denoising] =
      scene_size (m_dynamic,
                  *m_device,
                  params,
                  view,
                  m_scale,
                  m_resolve_mode,
                  m_path.denoise,
                  m_native_ratio);
    if (m_width != view.width || m_height != view.height) {
      make_drawable_targets ();
      if (on_drawable_resize)
        on_drawable_resize ();
    }
    if (m_scene_cap_w != cap_width || m_scene_cap_h != cap_height ||
        bool (m_temporal_change) != denoising) {
      make_scene_targets (cap_width, cap_height, denoising);
      if (on_scene_resize)
        on_scene_resize ();
    }
    m_scene_width = scene_width;
    m_scene_height = scene_height;
    m_params = params;
    m_params.contacts = {}; // Only borrowed by the world at begin_frame.
    m_phase = Phase::ready;
    m_hzb.current = false;
    const Mat4 view_proj = params.proj * params.view;
    const Mat4 view_proj_rel = params.proj * params.relative_view ();
    // A restarted history restarts the jitter sequence too, so a frame's
    // jitter does not hang on how many frames (the loading screen's among
    // them) came before the cut.
    if (m_restart) {
      m_previous_view_proj_rel = view_proj_rel;
      m_previous_camera = params.camera_pos;
      m_view_origin = params.camera_pos;
      m_previous_elapsed = params.elapsed;
      m_frame = 0;
    }
    const float proj_x = params.proj.at (0, 0);
    const float proj_y = params.proj.at (1, 1);
    const float tan_x = std::fabs (proj_x) > 1e-6f ? 1.0f / proj_x : 1.0f;
    const float tan_y = std::fabs (proj_y) > 1e-6f ? 1.0f / proj_y : 1.0f;
    const auto& jitter = temporal_jitter[m_frame++ % temporal_jitter.size ()];
    m_frame_jitter = jitter;
    m_frame_reset = m_restart;

    const seconds_t previous_time = value_cast<float> (m_previous_elapsed);
    FrameBlock frame {};
    frame.view_proj = matrix (view_proj_rel);
    frame.previous_view_proj = matrix (m_previous_view_proj_rel);
    frame.camera_position = lanes (position_value (params.camera_pos),
                                   seconds_value (params.animation_time ()));
    frame.previous_camera_position =
      lanes (position_value (m_previous_camera), seconds_value (previous_time));
    frame.sun_direction = lanes (direction_value (params.sun_dir),
                                 params.cloud_cover.numerical_value_in (one));
    // Light flurries mostly fall through. Sustained snow loads the boughs.
    frame.sun_diffuse = linear (
      params.sun_diffuse,
      params.winter
        ? std::clamp (
            (params.rain.numerical_value_in (one) - 1.f) / 1.5f, 0.f, 1.f)
        : 0.f);
    frame.sun_specular = linear (params.sun_specular);
    frame.ambient = linear (params.ambient, params.winter ? 1.f : 0.f);
    frame.fog_color =
      linear (params.clear_color, attenuation_value (params.fog_scale));
    frame.relief = { terrain::surface_elevation_value (lighting.sea_level),
                     lighting.land_relief.numerical_value_in (u::m),
                     seconds_value (previous_time),
                     std::clamp (
                       params.mist.numerical_value_in (one), 0.0f, 1.0f) };
    // When the roof lifts, the whole room needs a clear line of sight.
    // A long lens can put the eye in the canopy several trees away.
    // Open the existing foliage fade only as far as the exposed floor.
    const auto& room = params.cutaway;
    meters_t depth = params.sight_depth;
    if (room.amount > proportion_t {}) {
      const displacement_t floor =
        room.centre - params.camera_pos - params.eye_residual;
      const auto& f = direction_value (room.forward);
      frame.set_room_centre (
        x_of (floor), y_of (floor), z_of (floor), room.height);
      frame.set_room_plan (f[0], f[2], room.half_x, room.half_z);
      const meters_t reach =
        quantity_cast<isq::length> (dot (floor, params.cam_forward));
      depth = std::max (depth, reach * room.amount.numerical_value_in (one));
    }
    auto detail = params.vegetation_detail;
    if (limit_detail ())
      detail = std::min (detail, m_dynamic.vegetation_limit ());
    m_scene_lod.update (float (m_scene_height) *
                          detail.numerical_value_in (one) * u::px,
                        std::abs (proj_y) * moppe::scale_factor[one],
                        value_cast<float> (params.elapsed - m_previous_elapsed),
                        m_frame_reset);
    frame.view_right = lanes (direction_value (params.cam_right) * tan_x,
                              2.f * pixels_value (m_scene_lod.focal ()));
    frame.view_up = lanes (direction_value (params.cam_up) * tan_y,
                           room.amount.numerical_value_in (one));
    frame.view_forward =
      lanes (direction_value (params.cam_forward), meters_value (depth));
    frame.temporal = { float (m_scene_width),
                       float (m_scene_height),
                       jitter[0] * 2.0f / float (m_scene_width),
                       jitter[1] * 2.0f / float (m_scene_height) };
    frame.temporal_blend = { m_restart ? 1.0f : 0.0f,
                             m_last_frame_used_fx ? 1.0f : 0.0f,
                             float (m_width),
                             float (m_height) };
    frame.scene_extent = { float (m_scene_width) / float (m_scene_cap_w),
                           float (m_scene_height) / float (m_scene_cap_h),
                           1.0f / float (m_scene_cap_w),
                           1.0f / float (m_scene_cap_h) };
    frame.shadow = { 0, 1.0f / shadow_size, 0, 0 };
    const direction_t sky_sun =
      length2 (direction_value (params.sky_sun_dir)) > 1e-6f
        ? params.sky_sun_dir
        : params.sun_dir;
    frame.sky_sun =
      lanes (direction_value (sky_sun), radians_value (params.sky_turn));
    frame.sky_moon = lanes (direction_value (params.sky_moon_dir),
                            params.moonlight.numerical_value_in (one));
    frame.sky_pole =
      lanes (direction_value (params.sky_pole), float (params.rock_view));
    frame.lamp = lanes (position_value (params.lamp_pos),
                        meters_value (params.lamp_reach));
    frame.lamp_color = linear (params.lamp_color);
    frame.world_gi = lighting.world_gi;
    // MOPPE_CROWN_FLOOR scales the least skylight a leaf deep in a crown
    // still gets: 1 for the old bright interiors, 0 for the baked crown
    // shade alone.
    static const float crown_floor = [] {
      const char* v = moppe::environment ("MOPPE_CROWN_FLOOR");
      return v ? std::clamp (std::strtof (v, nullptr), 0.0f, 1.0f) : 0.4f;
    }();
    // Nights are dark enough already, so they keep the lighter interiors.
    const proportion_t day =
      std::clamp (0.5f + 4.0f * float (direction_value (params.sky_sun_dir)[1]),
                  0.0f,
                  1.0f) *
      proportion[one];
    frame.near_canopy = { lighting.near_canopy[0],
                          lighting.near_canopy[1],
                          lighting.near_canopy[2],
                          std::lerp (
                            1.0f, crown_floor, day.numerical_value_in (one)) };
    frame.cloud_shadow = cloud_shadow_grid (params);
    m_lights = light_grid (*m_device, params, frame.light_grid);
    const auto weather = weather_block_for (params, puddles_mirror ());
    m_weather =
      m_device->upload<shaders::rain::Weather> (std::span (&weather, 1));
    m_cloud_slot = (m_cloud_slot + 1u) % std::uint32_t (m_cloud_shade.size ());
    m_frame_values = frame;
    upload_frame ();

    m_scene_view_proj = view_proj;
    m_scene_view_proj_rel = view_proj_rel;
    m_previous_view_proj_rel = view_proj_rel;
    m_previous_camera = params.camera_pos;
    m_previous_elapsed = params.elapsed;
    m_restart = false;
    return true;
  }

  Pipeline FrameContext::scene_pipeline (RenderPipelineDesc desc) {
    if (m_path.guides ()) {
      desc.color_count = 4;
      desc.color_formats[2] = Format::rgba8_unorm;
      desc.color_formats[3] = Format::rgba16_float;
      // Match all four attachments even when the draw keeps the guides
      // beneath it. The same mesh program can draw a surface or an overlay.
      const bool writing = desc.depth_write && !desc.preserve_color[1];
#define MOPPE_GUIDED(name, companion, writes)                                  \
  if (writing == writes && desc.program == &shaders::name::program) {          \
    desc.program = &shaders::companion::program;                               \
    desc.vertex = m_shaders.companion[0];                                      \
    desc.fragment = m_shaders.companion[1];                                    \
  }
#include <world_guides.def>
#undef MOPPE_GUIDED
      if (desc.program->color_outputs != desc.color_count)
        throw std::runtime_error (
          std::string ("NHAL: missing scene guide variant for ") +
          desc.program->name);
      desc.preserve_color[2] = desc.preserve_color[3] = !writing;
    }
    return m_device->create_render_pipeline (desc);
  }

  void FrameContext::open_scene (const char* label) {
    if (scene_open () || scene_closed ())
      return;
    RenderPassDesc pass;
    pass.label = label ? label : (scene_begun () ? "scene, resumed" : "scene");
    pass.color_count = 2;
    const Load load = scene_begun () ? Load::load : Load::clear;
    const auto& fog = m_params.clear_color;
    auto lin = [] (float x) { return std::pow (std::max (x, 0.0f), 2.2f); };
    pass.colors[0] = { m_scene_color,
                       load,
                       Store::store,
                       { lin (fog.red), lin (fog.green), lin (fog.blue), 1 } };
    pass.colors[1] = { m_scene_motion, load, Store::store, { 0, 0, 0, 0 } };
    if (m_path.guides ()) {
      pass.color_count = 4;
      pass.colors[2] = {
        m_base_metal, load, Store::store, { 0.6f, 0.6f, 0.6f, 0.0f }
      };
      pass.colors[3] = { m_normal_rough, load, Store::store, { 0, 1, 0, 1 } };
    }
    pass.depth = { m_scene_depth, load, Store::store, 0.0f };
    m_device->begin_render_pass (pass);
    m_device->set_viewport (
      0.0f, 0.0f, float (m_scene_width), float (m_scene_height));
    m_phase = Phase::open;
  }

  bool FrameContext::split_scene_pass (const char* label) {
    static const bool enabled = [] {
      const char* v = moppe::environment ("MOPPE_NHAL_SCENE_BREAKDOWN");
      return v && v[0] && v[0] != '0';
    }();
    if (!enabled || scene_closed ())
      return false;
    if (scene_open ()) {
      m_device->end_render_pass ();
      m_phase = Phase::paused;
    }
    open_scene (label);
    return true;
  }

  void FrameContext::pause_scene () {
    if (!scene_begun ())
      open_scene ();
    if (scene_open ()) {
      m_device->end_render_pass ();
      m_phase = Phase::paused;
    }
  }

  void
  FrameContext::close_scene (const std::function<void ()>& on_before_close) {
    if (scene_closed ())
      return;
    if (on_before_close)
      on_before_close ();
    if (scene_open ()) {
      m_device->end_render_pass ();
      m_phase = Phase::paused;
    }

    prepare_opaque_depth ();
    m_phase = Phase::closed;
  }

  bool FrameContext::denoise (const TemporalScaleDesc& scale,
                              Texture previous) {
    if (!m_temporal_change)
      return false;
    const std::array<TextureUse, 5> split_tex { {
      { m_base_metal, TextureAccess::sampled },
      { m_normal_rough, TextureAccess::sampled },
      { scale.color, TextureAccess::sampled },
      { scale.motion, TextureAccess::sampled },
      { scale.reset ? scale.color : previous, TextureAccess::sampled },
    } };
    RenderPassDesc split;
    split.label = "prepare material guides";
    split.color_count = 4;
    split.colors[0] = { m_diffuse, Load::discard, Store::store };
    split.colors[1] = { m_specular, Load::discard, Store::store };
    split.colors[2] = { m_roughness, Load::discard, Store::store };
    split.colors[3] = { m_temporal_change, Load::discard, Store::store };
    split.resources = { split_tex, {}, true };
    m_device->begin_render_pass (split);
    m_device->set_pipeline (m_split_guides);
    m_device->set_buffer (0, m_frame_block);
    m_device->set_texture (0, m_base_metal);
    m_device->set_texture (1, m_normal_rough);
    m_device->set_texture (2, scale.color);
    m_device->set_texture (3, scale.motion);
    m_device->set_texture (4, scale.reset ? scale.color : previous);
    m_device->draw (3);
    m_device->end_render_pass ();

    // Keep the denoiser's coordinate system fixed until the next cut.
    // relative_view includes the camera's sub-grid residual and actual
    // shake rotation. Subtract first to avoid large-world cancellation.
    const displacement_t delta = m_view_origin - m_params.camera_pos;
    const auto view = m_params.relative_view () *
                      Mat4::translation (displacement_value (delta));
    return m_device->temporal_denoise ({
      .scale = scale,
      .diffuse_albedo = m_diffuse,
      .specular_albedo = m_specular,
      .normal = m_normal_rough,
      .roughness = m_roughness,
      .temporal_change = m_temporal_change,
      .world_to_view = matrix (view),
      .view_to_clip = matrix (m_params.proj),
    });
  }

  void FrameContext::reconstruct_scene (
    const std::function<void ()>& on_before_close,
    const std::array<float, 4>& sun_glare) {
    if (resolved ())
      return;
    close_scene (on_before_close);
    // Keep resolve through final colour in one submission. Splitting them
    // can change the last bit of the displayed colour on software Vulkan.
    m_device->prepare_present (m_present);
    Texture& previous = m_history[m_frame % 2];
    Texture& next = m_history[(m_frame + 1) % 2];
    bool scaled = false;
    // Both paths share the full-resolution HDR history. The portable
    // resolve can follow the last scaled frame directly. Returning to
    // the device resets its private history through last_frame_used_fx.
    const bool hardware =
      device_resolve (m_resolve_mode, m_native_ratio) &&
      (m_resolve_mode == ResolveMode::hardware || !m_dynamic.under_pressure ());
    if (hardware) {
      // world.lisp applies +temporal.z in clip X (+jitter_x in pixels)
      // and +temporal.w in Metal clip Y (-jitter_y in +Y-down pixels),
      // and writes normalized current-to-previous UV motion.
      const TemporalScaleDesc scale {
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
      };
      scaled = denoise (scale, previous) || m_device->temporal_scale (scale);
    }
    m_last_frame_used_fx = scaled;
    if (!scaled) {
      // What every output pixel in a scene texel shares, gathered once for
      // the texel: its neighbourhood's bounds and the motion to follow.
      const std::array<TextureUse, 3> gather_tex { {
        { m_scene_color, TextureAccess::sampled },
        { m_scene_motion, TextureAccess::sampled },
        { m_scene_depth, TextureAccess::sampled },
      } };
      RenderPassDesc gather;
      gather.label = "temporal neighbourhood";
      gather.color_count = 2;
      gather.colors[0] = { m_bounds[0], Load::discard, Store::store };
      gather.colors[1] = { m_bounds[1], Load::discard, Store::store };
      gather.resources = { gather_tex, {}, true };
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

      const std::array<TextureUse, 4> resolve_tex { {
        { m_scene_color, TextureAccess::sampled },
        { m_bounds[0], TextureAccess::sampled },
        { m_bounds[1], TextureAccess::sampled },
        { previous, TextureAccess::sampled },
      } };
      RenderPassDesc pass;
      pass.label = "temporal resolve";
      pass.color_count = 1;
      pass.colors[0] = { next, Load::discard, Store::store };
      pass.resources = { resolve_tex, {}, true };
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
    m_phase = Phase::resolved;

    if (m_params.auto_exposure || sun_glare[2] > 0) {
      shaders::exposure::Meter meter {};
      meter.sun_glare = sun_glare;
      meter.scene_size = m_frame_values.temporal;
      meter.aperture = { 0.009f * std::abs (m_params.proj.at (0, 0)),
                         0.009f * std::abs (m_params.proj.at (1, 1)),
                         float (m_frame_reset),
                         float (m_params.auto_exposure) };
      const std::array<TextureUse, 2> exp_tex { {
        { m_image, TextureAccess::sampled },
        { m_scene_depth, TextureAccess::sampled },
      } };
      const std::array<BufferUse, 1> exp_buf { {
        { m_exposure_value, BufferAccess::write },
      } };
      m_device->begin_compute_pass ({ "exposure", { exp_tex, exp_buf, true } });
      m_device->set_pipeline (m_exposure);
      m_device->set_uniforms (0, meter);
      m_device->set_texture (0, m_image);
      m_device->set_texture (1, m_scene_depth);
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
    if (presented ())
      return;
    reconstruct_scene (on_before_close, sun_glare);
    shaders::present::Present present {};
    present.grade = {
      std::max (m_params.exposure_bias.numerical_value_in (one), 0.01f),
      m_device->surface_format () == Format::rgba16_float ? 0.0f : 1.0f,
      seconds_value (
        value_cast<float> (fmod (m_params.elapsed, 1000.0 * u::s))),
      m_params.bloom ? 1.0f : 0.0f
    };
    present.sun_glare = sun_glare;
    // One column of hot air in the existing present pass. Keep it off
    // foreground hands and pans by testing against the scene depth.
    auto nearest = 9.f * u::m;
    for (const auto& light : m_params.lights) {
      if (light.shape != render::LocalLight::Shape::fire)
        continue;
      const displacement_t p = light.source - m_params.camera_pos -
                               m_params.eye_residual +
                               displacement (Vec3 (0, .22f, 0));
      const auto distance = p.magnitude ();
      if (distance >= nearest || dot (p, m_params.cam_forward) < .25f * u::m)
        continue;
      nearest = distance;
      present.set_heat (
        x_of (p),
        y_of (p),
        z_of (p),
        std::min (1.f,
                  light.color.red * light.intensity.numerical_value_in (one)) *
          proportion[one]);
    }
    const scale_factor_t headroom =
      m_device->surface_headroom () * moppe::scale_factor[one];
    const auto detail =
      limit_detail () && !m_last_frame_used_fx
        ? std::clamp (1.f - float (m_scene_height) / m_height, 0.f, 1.f)
        : 0.f;
    present.set_cut_planes (m_params.near_plane,
                            m_params.far_plane,
                            headroom,
                            detail * proportion[one]);
    const Texture bloom_tex =
      m_params.bloom && run_bloom ? run_bloom (present) : bloom_fallback;
    open_display (Load::clear);
    m_device->set_pipeline (m_present);
    m_device->set_uniforms (0, present);
    m_device->set_buffer (1, m_exposure_value);
    m_device->set_buffer (2, m_frame_block);
    m_device->set_texture (0, m_image);
    m_device->set_texture (1, bloom_tex ? bloom_tex : m_black);
    m_device->set_texture (2, m_scene_depth);
    m_device->draw (3);
  }

  void FrameContext::open_display (Load load) {
    RenderPassDesc pass;
    pass.label = "present";
    pass.color_count = 1;
    pass.colors[0] = {
      m_device->backbuffer (), load, Store::store, { 0, 0, 0, 1 }
    };
    m_device->begin_render_pass (pass);
    const render::Viewport view = viewport_pixels ();
    m_device->set_viewport (
      float (view.x), float (view.y), float (view.width), float (view.height));
    m_phase = Phase::presented;
  }

  void FrameContext::set_sun_shadow (const render::ShadowCascade& near,
                                     const render::ShadowCascade& far,
                                     const std::array<float, 4>& window,
                                     proportion_t strength) {
    // Convert focus-relative shadow matrices into camera-relative coordinates
    // using exact small deltas (camera - focus is < 700 m even in 160+ km
    // worlds), eliminating float32 cancellation on sun shadow lookups.
    const auto relative = [&] (const render::ShadowCascade& cascade) {
      const displacement_t delta = m_params.camera_pos - cascade.focus;
      return matrix (cascade.focus_light_view_proj *
                     Mat4::translation (displacement_value (delta)));
    };
    // Normalised light depth per metre: the box runs from a quarter to
    // eight times the cascade's reach.
    const auto per_metre = [] (const render::ShadowCascade& cascade) {
      const meters_t r = std::max (cascade.radius, 1e-3f * u::m);
      return 1.0f / meters_value (7.75f * r);
    };
    m_frame_values.sun_view = relative (near);
    m_frame_values.sun_detail = window;
    m_frame_values.sun_view_far = relative (far);
    m_frame_values.shadow = { strength.numerical_value_in (one),
                              1.0f / shadow_size,
                              per_metre (near),
                              per_metre (far) };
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

  void FrameContext::set_aspect_limit (aspect_ratio_t maximum) {
    m_aspect_limit = maximum;
  }

  render::Viewport FrameContext::viewport_pixels () const {
    return render::fit_viewport (
      m_device->surface_width (), m_device->surface_height (), m_aspect_limit);
  }

  void FrameContext::set_display_scale (DisplayScale density,
                                        scale_factor_t native_ratio) {
    if (m_native_ratio != native_ratio)
      m_dynamic.pause ();
    m_scale = render::valid_density (density);
    m_native_ratio = native_ratio;
  }

  int FrameContext::width_pts () const {
    return render::point_extent (viewport_pixels ().width, m_scale);
  }

  int FrameContext::height_pts () const {
    return render::point_extent (viewport_pixels ().height, m_scale);
  }

  float FrameContext::scale_factor () const {
    return m_scale.numerical_value_in (u::px / u::pt);
  }

  void FrameContext::report_timings () {
    enum class Report { off, passes, frames };
    static const auto report = [] {
      const char* v = moppe::environment ("MOPPE_NHAL_TIMINGS");
      if (!v || !*v || *v == '0')
        return Report::off;
      return std::string_view (v) == "frames" ? Report::frames : Report::passes;
    }();
    if (report == Report::off)
      return;
    // Sample after submission. A fixed simulation step hides missed
    // refreshes, and the GPU's individual pass timers can overlap.
    if (report == Report::frames) {
      using namespace std::chrono;
      const auto now = steady_clock::now ().time_since_epoch ();
      const auto us = duration_cast<microseconds> (now);
      std::fprintf (stderr,
                    "moppe: NHAL submitted %lld us %ux%u %s\n",
                    static_cast<long long> (us.count ()),
                    m_scene_width,
                    m_scene_height,
                    m_last_frame_used_fx ? "hardware" : "shader");
    }
    for (const PassTiming& pass : m_device->pass_timings ())
      m_timing_sums[pass.label] += pass.milliseconds;
    if (++m_timing_frames < 120)
      return;
    if (report == Report::frames) {
      const auto view = viewport_pixels ();
      std::fprintf (stderr,
                    "moppe: NHAL viewport %ux%u on %ux%u\n",
                    view.width,
                    view.height,
                    m_device->surface_width (),
                    m_device->surface_height ());
    }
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

  bool FrameContext::prepare_opaque_depth () {
    if (!m_hzb.current) {
      build_hzb ();
      m_hzb.current = m_hzb.valid;
    }
    return m_hzb.current;
  }

  void FrameContext::build_hzb () {
    if (!scene_begun () || !use_hzb () || !m_hzb.pyramid ||
        m_scene_width > 4096 || m_scene_height > 2560) {
      m_hzb.valid = false;
      return;
    }
    const std::array<TextureUse, 1> hzb_tex { {
      { m_scene_depth, TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> hzb_buf { {
      { m_hzb.pyramid, BufferAccess::write },
    } };
    m_device->begin_compute_pass (
      { "hzb pyramid", { hzb_tex, hzb_buf, true } });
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

    // The pyramid contains jittered samples. Apply the same clip-space
    // offset the scene vertices used, including the previous frame's
    // viewport scale when the controller changes resolution.
    m_hzb.view_proj = m_scene_view_proj_rel;
    for (int col = 0; col < 4; ++col)
      for (int axis = 0; axis < 2; ++axis)
        m_hzb.view_proj.set (col,
                             axis,
                             m_scene_view_proj_rel.at (col, axis) +
                               m_frame_values.temporal[2 + axis] *
                                 m_scene_view_proj_rel.at (col, 3));
    m_hzb.eye = m_params.camera_pos;
    m_hzb.cull = hzb_cull_lanes (m_hzb.view_proj);
    m_hzb.valid = true;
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
      (m_resolve_mode != ResolveMode::shader ? usage_storage : 0);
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
                                         std::uint32_t scene_height,
                                         bool with_denoise) {
    for (Texture t : { m_scene_color,
                       m_scene_motion,
                       m_scene_depth,
                       m_base_metal,
                       m_normal_rough,
                       m_diffuse,
                       m_specular,
                       m_roughness,
                       m_temporal_change,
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
    if (m_path.guides ()) {
      const auto guide = [&] (Format format, const char* label) {
        return m_device->create_texture ({ m_scene_cap_w,
                                           m_scene_cap_h,
                                           format,
                                           usage_render_target | usage_sampled,
                                           1,
                                           label });
      };
      m_base_metal = guide (Format::rgba8_unorm, "base colour and metal");
      m_normal_rough = guide (Format::rgba16_float, "normal and roughness");
      if (with_denoise) {
        m_diffuse = guide (Format::rgba8_unorm, "diffuse albedo");
        m_specular = guide (Format::rgba8_unorm, "specular albedo");
        m_roughness = guide (Format::r8_unorm, "roughness");
        m_temporal_change = guide (Format::r8_unorm, "temporal change");
      } else {
        m_diffuse = m_specular = m_roughness = m_temporal_change = {};
      }
    }
    for (Texture& t : m_bounds)
      t = m_device->create_texture ({ m_scene_cap_w,
                                      m_scene_cap_h,
                                      Format::rgba16_float,
                                      usage_render_target | usage_sampled,
                                      1,
                                      "temporal neighbourhood" });
  }
}
