// Core post-processing: GTAO, sun shafts, motion blur, sun glare, and bloom.

#include <moppe/renderer/core/post_pass.hh>

#include <algorithm>
#include <cmath>

namespace moppe::nhal::core {
  PostPass::PostPass (FrameContext& frame, ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();

    RenderPipelineDesc bright;
    bright.program = &shaders::bloom_bright::program;
    bright.vertex = s.bloom_bright[0];
    bright.fragment = s.bloom_bright[1];
    bright.color_formats[0] = Format::rgba16_float;
    m_bloom_bright = device.create_render_pipeline (bright);

    RenderPipelineDesc blur = bright;
    blur.program = &shaders::bloom_blur::program;
    blur.vertex = s.bloom_blur[0];
    blur.fragment = s.bloom_blur[1];
    m_bloom_blur = device.create_render_pipeline (blur);

    RenderPipelineDesc dof = bright;
    dof.program = &shaders::depth_of_field::program;
    dof.vertex = s.depth_of_field[0];
    dof.fragment = s.depth_of_field[1];
    m_depth_of_field = device.create_render_pipeline (dof);

    RenderPipelineDesc smear = bright;
    smear.program = &shaders::motion_blur::program;
    smear.vertex = s.motion_blur[0];
    smear.fragment = s.motion_blur[1];
    m_motion_blur = device.create_render_pipeline (smear);

    RenderPipelineDesc occlusion;
    occlusion.program = &shaders::gtao::program;
    occlusion.vertex = s.gtao[0];
    occlusion.fragment = s.gtao[1];
    occlusion.color_formats[0] = Format::rg16_float;
    m_gtao = device.create_render_pipeline (occlusion);

    RenderPipelineDesc occlusion_apply;
    occlusion_apply.program = &shaders::gtao_apply::program;
    occlusion_apply.vertex = s.gtao_apply[0];
    occlusion_apply.fragment = s.gtao_apply[1];
    occlusion_apply.color_formats[0] = Format::rgba16_float;
    occlusion_apply.blend[0] = Blend::premultiplied;
    m_gtao_apply = device.create_render_pipeline (occlusion_apply);

    RenderPipelineDesc shafts;
    shafts.program = &shaders::shafts::program;
    shafts.vertex = s.shafts[0];
    shafts.fragment = s.shafts[1];
    shafts.color_formats[0] = Format::rgba16_float;
    m_shafts = device.create_render_pipeline (shafts);

    RenderPipelineDesc shafts_apply = shafts;
    shafts_apply.program = &shaders::shafts_apply::program;
    shafts_apply.vertex = s.shafts_apply[0];
    shafts_apply.fragment = s.shafts_apply[1];
    shafts_apply.blend[0] = Blend::additive;
    m_shafts_apply = device.create_render_pipeline (shafts_apply);
  }

  void PostPass::on_drawable_resize () {
    Device& device = m_frame.device ();
    for (Texture t : { m_dof_image, m_blurred, m_bloom[0], m_bloom[1] })
      if (t)
        device.destroy (t);
    // Made when a frame first blurs.
    m_dof_image = {};
    m_blurred = {};
    m_bloom_width = std::max (1u, m_frame.width () / 4);
    m_bloom_height = std::max (1u, m_frame.height () / 4);
    for (Texture& t : m_bloom)
      t = device.create_texture ({ m_bloom_width,
                                   m_bloom_height,
                                   Format::rgba16_float,
                                   usage_render_target | usage_sampled,
                                   1,
                                   "bloom" });
  }

  void PostPass::on_scene_resize () {
    Device& device = m_frame.device ();
    for (Texture t : { m_ao, m_shafts_half })
      if (t)
        device.destroy (t);
    m_half_cap_w = std::max (1u, (m_frame.scene_cap_w () + 1u) / 2u);
    m_half_cap_h = std::max (1u, (m_frame.scene_cap_h () + 1u) / 2u);
    m_half_width = m_half_cap_w;
    m_half_height = m_half_cap_h;
    m_ao = device.create_texture ({ m_half_cap_w,
                                    m_half_cap_h,
                                    Format::rg16_float,
                                    usage_render_target | usage_sampled,
                                    1,
                                    "occlusion" });
    m_shafts_half =
      device.create_texture ({ m_half_cap_w,
                               m_half_cap_h,
                               Format::rgba16_float,
                               usage_render_target | usage_sampled,
                               1,
                               "sun shafts" });
  }

  void PostPass::update_half_dimensions () {
    m_half_width = std::max (1u, (m_frame.scene_width () + 1u) / 2u);
    m_half_height = std::max (1u, (m_frame.scene_height () + 1u) / 2u);
  }

  shaders::gtao::Post PostPass::post_block (const position_t& eye,
                                            const direction_t& forward,
                                            const Vec3& right,
                                            const Vec3& up) const {
    shaders::gtao::Post post {};
    post.eye = lanes (position_value (eye));
    post.ray_forward = lanes (direction_value (forward));
    post.ray_right = lanes (right);
    post.ray_up = lanes (up);
    post.occlusion = m_block.occlusion;
    if (post.occlusion[2] <= 0.0f || post.occlusion[3] <= 0.0f) {
      post.occlusion[2] = render::camera_near_m;
      post.occlusion[3] = render::camera_far_m;
    }
    post.scene_extent = {
      float (m_frame.scene_width ()) / float (m_frame.scene_cap_w ()),
      float (m_frame.scene_height ()) / float (m_frame.scene_cap_h ()),
      1.0f / float (m_frame.scene_cap_w ()),
      1.0f / float (m_frame.scene_cap_h ())
    };
    return post;
  }

  void PostPass::apply_gtao (const render::GtaoParams& params) {
    if (m_frame.resolved () || m_frame.scene_closed ())
      return;
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    shaders::gtao::Post post = post_block (
      params.camera_pos, params.forward, params.right_span, params.up_span);
    post.occlusion = { params.radius.numerical_value_in (u::m),
                       params.strength.numerical_value_in (mp_units::one),
                       params.near_plane.numerical_value_in (u::m),
                       params.far_plane.numerical_value_in (u::m) };
    post.blur = { 1.0f / float (m_frame.scene_width ()),
                  1.0f / float (m_frame.scene_height ()),
                  0,
                  0 };
    m_block = post;
    auto pass = [&] (Texture target, const char* label) {
      RenderPassDesc desc;
      desc.label = label;
      desc.color_count = 1;
      desc.colors[0] = { target,
                         target == m_frame.scene_color () ? Load::load
                                                          : Load::discard,
                         Store::store };
      desc.waits[0] = { Stage::fragment, Stage::fragment };
      desc.wait_count = 1;
      device.begin_render_pass (desc);
    };
    pass (m_ao, "occlusion");
    device.set_viewport (
      0.0f, 0.0f, float (m_half_width), float (m_half_height));
    device.set_pipeline (m_gtao);
    device.set_uniforms (0, post);
    device.set_texture (0, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();

    pass (m_frame.scene_color (), "occlusion apply");
    device.set_viewport (0.0f,
                         0.0f,
                         float (m_frame.scene_width ()),
                         float (m_frame.scene_height ()));
    device.set_pipeline (m_gtao_apply);
    shaders::gtao::Post applied = post;
    applied.blur = { 1.0f / float (m_half_cap_w),
                     1.0f / float (m_half_cap_h),
                     float (m_half_width),
                     float (m_half_height) };
    device.set_uniforms (0, applied);
    device.set_texture (0, m_ao);
    device.set_texture (1, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
  }

  void
  PostPass::apply_light_shafts (const render::LightShaftParams& params,
                                const std::function<void ()>& close_scene) {
    if (m_frame.frame_values ().shadow[0] <= 0.0f || m_frame.resolved ())
      return;
    if (close_scene)
      close_scene ();
    Device& device = m_frame.device ();
    shaders::gtao::Post post = post_block (
      params.camera_pos, params.forward, params.right_span, params.up_span);
    post.shafts = {
      params.max_distance.numerical_value_in (u::m), 0.011f, 24.0f, 0
    };
    post.blur = { 1.0f / float (m_frame.scene_width ()),
                  1.0f / float (m_frame.scene_height ()),
                  0,
                  0 };
    post.shaft_color = linear (
      params.sun_color, params.strength.numerical_value_in (mp_units::one));
    const float strength = post.shaft_color[3];
    for (int c = 0; c < 3; ++c)
      post.shaft_color[c] *= strength;

    RenderPassDesc march;
    march.label = "sun shafts";
    march.color_count = 1;
    march.colors[0] = { m_shafts_half, Load::discard, Store::store };
    march.waits[0] = { Stage::fragment, Stage::fragment };
    march.wait_count = 1;
    device.begin_render_pass (march);
    device.set_viewport (
      0.0f, 0.0f, float (m_half_width), float (m_half_height));
    device.set_pipeline (m_shafts);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, post);
    device.set_texture (0, m_frame.scene_depth ());
    device.set_texture (8, m_shadow.map ());
    device.draw (3);
    device.end_render_pass ();

    shaders::gtao::Post applied = post;
    applied.blur = { 1.0f / float (m_half_cap_w),
                     1.0f / float (m_half_cap_h),
                     float (m_half_width),
                     float (m_half_height) };
    RenderPassDesc desc;
    desc.label = "sun shafts apply";
    desc.color_count = 1;
    desc.colors[0] = { m_frame.scene_color (), Load::load, Store::store };
    desc.waits[0] = { Stage::fragment, Stage::fragment };
    desc.wait_count = 1;
    device.begin_render_pass (desc);
    device.set_viewport (0.0f,
                         0.0f,
                         float (m_frame.scene_width ()),
                         float (m_frame.scene_height ()));
    device.set_pipeline (m_shafts_apply);
    device.set_uniforms (0, applied);
    device.set_texture (0, m_shafts_half);
    device.set_texture (1, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
  }

  void PostPass::apply_depth_of_field (
    const render::DepthOfFieldParams& params,
    const std::function<void ()>& reconstruct_scene) {
    const float max_blur_px =
      points_value (params.max_blur) * m_frame.scale_factor ();
    const float near_s = params.near_strength.numerical_value_in (one);
    const float far_s = params.far_strength.numerical_value_in (one);
    if (max_blur_px <= 0.35f || (near_s <= 0.005f && far_s <= 0.005f))
      return;
    if (reconstruct_scene)
      reconstruct_scene ();
    Device& device = m_frame.device ();
    if (!m_dof_image)
      m_dof_image =
        device.create_texture ({ m_frame.width (),
                                 m_frame.height (),
                                 Format::rgba16_float,
                                 usage_render_target | usage_sampled,
                                 1,
                                 "depth of field" });
    shaders::depth_of_field::Dof dof {};
    dof.lens = { std::max (params.focus_distance.numerical_value_in (u::m),
                           0.5f),
                 std::min (max_blur_px, 0.025f * float (m_frame.height ())),
                 params.near_plane.numerical_value_in (u::m),
                 params.far_plane.numerical_value_in (u::m) };
    dof.curve = { std::clamp (near_s, 0.0f, 1.0f),
                  std::clamp (far_s, 0.0f, 1.0f),
                  1.0f / float (std::max (m_frame.width (), 1u)),
                  1.0f / float (std::max (m_frame.height (), 1u)) };
    RenderPassDesc desc;
    desc.label = "depth of field";
    desc.color_count = 1;
    desc.colors[0] = { m_dof_image, Load::discard, Store::store };
    desc.waits[0] = { Stage::fragment | Stage::compute, Stage::fragment };
    desc.wait_count = 1;
    device.begin_render_pass (desc);
    device.set_pipeline (m_depth_of_field);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, dof);
    device.set_texture (0, m_frame.image ());
    device.set_texture (1, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
    m_frame.set_image (m_dof_image);
  }

  void PostPass::apply_motion_blur (
    float strength, const std::function<void ()>& reconstruct_scene) {
    if (strength <= 0.0f)
      return;
    if (reconstruct_scene)
      reconstruct_scene ();
    Device& device = m_frame.device ();
    if (!m_blurred)
      m_blurred = device.create_texture ({ m_frame.width (),
                                           m_frame.height (),
                                           Format::rgba16_float,
                                           usage_render_target | usage_sampled,
                                           1,
                                           "motion blurred" });
    shaders::motion_blur::Smear smear {};
    // At most some three and a half hundredths of the frame's height, in
    // taps three output pixels apart.
    constexpr float most_taps = 12.0f;
    const float longest = 0.035f * float (m_frame.height ());
    smear.streak = { std::min (strength, 1.0f),
                     longest,
                     most_taps,
                     std::max (longest / most_taps, 1.0f) };
    RenderPassDesc desc;
    desc.label = "motion blur";
    desc.color_count = 1;
    desc.colors[0] = { m_blurred, Load::discard, Store::store };
    desc.waits[0] = { Stage::fragment | Stage::compute, Stage::fragment };
    desc.wait_count = 1;
    device.begin_render_pass (desc);
    device.set_pipeline (m_motion_blur);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, smear);
    device.set_texture (0, m_frame.image ());
    device.set_texture (1, m_frame.scene_motion ());
    device.set_texture (2, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
    m_frame.set_image (m_blurred);
  }

  std::array<float, 4> PostPass::sun_glare () const {
    const auto& params = m_frame.params ();
    const Mat4 view_proj = params.proj * params.view;
    const Vec3& sun = direction_value (params.sun_dir);
    const float visibility =
      params.sun_visibility.numerical_value_in (mp_units::one);
    auto row = [&] (int r) {
      return view_proj.element (r) * sun[0] +
             view_proj.element (4 + r) * sun[1] +
             view_proj.element (8 + r) * sun[2];
    };
    const float w = row (3);
    if (w <= 0.0f || visibility <= 0.0f)
      return { 0, 0, 0, 1 };
    const float nx = row (0) / w, ny = row (1) / w;
    const float edge =
      1.0f - std::max (
               0.0f, (std::max (std::abs (nx), std::abs (ny)) - 0.85f) / 0.45f);
    if (edge <= 0.0f)
      return { 0, 0, 0, 1 };
    return { nx * 0.5f + 0.5f,
             1.0f - (ny * 0.5f + 0.5f),
             visibility * std::min (edge, 1.0f),
             float (m_frame.width ()) /
               float (std::max (m_frame.height (), 1u)) };
  }

  Texture PostPass::bloom (const shaders::present::Present& present) {
    Device& device = m_frame.device ();
    auto pass = [&] (Texture target, const char* label, Stage wait_after) {
      RenderPassDesc desc;
      desc.label = label;
      desc.color_count = 1;
      desc.colors[0] = { target, Load::discard, Store::store };
      desc.waits[0] = { wait_after, Stage::fragment };
      desc.wait_count = 1;
      device.begin_render_pass (desc);
    };
    pass (m_bloom[0], "bloom bright pass", Stage::fragment | Stage::compute);
    device.set_pipeline (m_bloom_bright);
    device.set_uniforms (0, present);
    device.set_buffer (1, m_frame.exposure_value ());
    device.set_texture (0, m_frame.image ());
    device.draw (3);
    device.end_render_pass ();
    const std::array<float, 2> steps[2] = {
      { 1.0f / float (m_bloom_width), 0.0f },
      { 0.0f, 1.0f / float (m_bloom_height) },
    };
    for (int i = 0; i < 2; ++i) {
      pass (m_bloom[1 - i], "bloom blur", Stage::fragment);
      device.set_pipeline (m_bloom_blur);
      shaders::bloom_blur::Blur blur {};
      blur.direction = { steps[i][0], steps[i][1], 0, 0 };
      device.set_uniforms (0, blur);
      device.set_texture (0, m_bloom[i]);
      device.draw (3);
      device.end_render_pass ();
    }
    return m_bloom[0];
  }
}
