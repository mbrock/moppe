// Core post-processing: GTAO, sun shafts, motion blur, sun glare, and bloom.

#include <moppe/nhal/shader_units.hh>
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

    RenderPipelineDesc puddles;
    puddles.program = &shaders::puddle_mirror::program;
    puddles.vertex = s.puddle_mirror[0];
    puddles.fragment = s.puddle_mirror[1];
    puddles.color_formats[0] = Format::rgba16_float;
    m_puddles = device.create_render_pipeline (puddles);
    puddles.program = &shaders::puddle_apply::program;
    puddles.vertex = s.puddle_apply[0];
    puddles.fragment = s.puddle_apply[1];
    puddles.blend[0] = Blend::premultiplied;
    m_puddles_apply = device.create_render_pipeline (puddles);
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
    for (Texture t : { m_ao, m_shafts_half, m_mirrored })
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
    m_mirrored = {};
  }

  void PostPass::update_half_dimensions () {
    m_half_width = std::max (1u, (m_frame.scene_width () + 1u) / 2u);
    m_half_height = std::max (1u, (m_frame.scene_height () + 1u) / 2u);
  }

  shaders::gtao::Post PostPass::post_block () const {
    const auto& scene = m_frame.frame_values ();
    shaders::gtao::Post post {};
    post.eye = scene.camera_position;
    post.ray_forward = scene.view_forward;
    post.eye[3] = post.ray_forward[3] = 0.f;
    post.ray_right = scene.view_right;
    post.ray_up = scene.view_up;
    post.occlusion = m_block.occlusion;
    if (post.occlusion[2] <= 0.0f || post.occlusion[3] <= 0.0f) {
      post.occlusion[2] = meters_value (m_frame.params ().near_plane);
      post.occlusion[3] = meters_value (m_frame.params ().far_plane);
    }
    post.scene_extent = scene.scene_extent;
    return post;
  }

  // How fast the weather's mist takes a surface from sight, at the eye's own
  // height in it. The layers and their scale are VALLEY-MIST's.
  quantity<isq::attenuation[one / u::m]> PostPass::mist_at_eye () const {
    const auto& scene = m_frame.frame_values ();
    const auto& [sea, land_relief, time, mist] = scene.relief;
    const float layer = std::clamp (land_relief * 0.145f, 38.0f, 95.0f);
    const float height =
      std::max (scene.camera_position[1] - sea - 0.03f * land_relief, 0.0f) /
      layer;
    return mist * 0.0095f * std::exp (-height) * isq::attenuation[one / u::m];
  }

  void PostPass::apply_gtao (const render::OpaqueLighting& params) {
    if (m_frame.resolved () || m_frame.scene_closed () || !m_ao ||
        !m_frame.scene_width () || !m_frame.scene_height ())
      return;
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    auto post = post_block ();
    post.set_occlusion (
      params.radius, params.strength, params.near_plane, params.far_plane);
    post.set_shafts (0.0f * u::m, mist_at_eye (), 0.0f);
    // Width, height and jitter in NDC for exact depth reconstruction.
    post.blur = m_frame.frame_values ().temporal;
    // Eye-relative centre and strength, then the two plan axes' data.
    const std::size_t count =
      std::min (params.footing_count, params.footings.size ());
    post.eye[3] = float (count);
    // A storage binding must remain valid even in open country.
    using Lane = decltype (post.eye);
    std::array<Lane, 2 * std::tuple_size_v<decltype (params.footings)>>
      packed {};
    for (std::size_t i = 0; i < count; ++i) {
      const auto& box = params.footings[i];
      packed[2 * i] = lanes (displacement_value (box.centre),
                             box.shade.numerical_value_in (one));
      packed[2 * i + 1] = { direction_value (box.forward)[0],
                            direction_value (box.forward)[2],
                            meters_value (box.half_width),
                            meters_value (box.half_depth) };
    }
    const Transient footings = device.upload<Lane> (
      std::span (packed).first (2 * std::max<std::size_t> (count, 1)));
    m_block = post;
    auto pass = [&] (Texture target,
                     const char* label,
                     std::span<const TextureUse> textures) {
      RenderPassDesc desc;
      desc.label = label;
      desc.color_count = 1;
      desc.colors[0] = { target,
                         target == m_frame.scene_color () ? Load::load
                                                          : Load::discard,
                         Store::store };
      desc.resources = { textures, {}, true };
      device.begin_render_pass (desc);
    };
    const std::array<TextureUse, 1> ao_tex { {
      { m_frame.scene_depth (), TextureAccess::sampled },
    } };
    pass (m_ao, "occlusion", ao_tex);
    device.set_viewport (
      0.0f, 0.0f, float (m_half_width), float (m_half_height));
    device.set_pipeline (m_gtao);
    device.set_uniforms (0, post);
    device.set_buffer (1, footings);
    device.set_texture (0, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();

    const std::array<TextureUse, 2> ao_apply_tex { {
      { m_ao, TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
    } };
    pass (m_frame.scene_color (), "occlusion apply", ao_apply_tex);
    device.set_viewport (0.0f,
                         0.0f,
                         float (m_frame.scene_width ()),
                         float (m_frame.scene_height ()));
    device.set_pipeline (m_gtao_apply);
    shaders::gtao::Post applied = post;
    applied.blur = { 1.0f / float (std::max (m_half_cap_w, 1u)),
                     1.0f / float (std::max (m_half_cap_h, 1u)),
                     float (m_half_width),
                     float (m_half_height) };
    device.set_uniforms (0, applied);
    device.set_texture (0, m_ao);
    device.set_texture (1, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
  }

  void PostPass::mirror_puddles (const render::OpaqueLighting& params) {
    if (m_frame.scene_closed () || m_frame.resolved () ||
        !m_frame.puddles_mirror ())
      return;
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    // Many days never see a puddle.
    if (!m_mirrored)
      m_mirrored = device.create_texture ({ m_frame.scene_cap_w (),
                                            m_frame.scene_cap_h (),
                                            Format::rgba16_float,
                                            usage_render_target | usage_sampled,
                                            1,
                                            "puddle reflections" });
    auto post = post_block ();
    post.set_occlusion (
      params.radius, params.strength, params.near_plane, params.far_plane);
    post.shaft_color[3] =
      std::clamp (m_frame.params ().rain.numerical_value_in (one), 0.0f, 1.0f);
    post.blur = { 1.0f / float (m_frame.scene_width ()),
                  1.0f / float (m_frame.scene_height ()),
                  0,
                  0 };
    const std::array<TextureUse, 2> scene { {
      { m_frame.scene_color (), TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
    } };
    RenderPassDesc march;
    march.label = "puddle mirror";
    march.color_count = 1;
    march.colors[0] = { m_mirrored, Load::discard, Store::store };
    march.resources = { scene, {}, true };
    device.begin_render_pass (march);
    const auto whole_scene = [&] {
      device.set_viewport (0.0f,
                           0.0f,
                           float (m_frame.scene_width ()),
                           float (m_frame.scene_height ()));
    };
    whole_scene ();
    device.set_pipeline (m_puddles);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, post);
    device.set_texture (0, m_frame.scene_color ());
    device.set_texture (1, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();

    const std::array<TextureUse, 1> water { {
      { m_mirrored, TextureAccess::sampled },
    } };
    RenderPassDesc desc;
    desc.label = "puddle mirror apply";
    desc.color_count = 1;
    desc.colors[0] = { m_frame.scene_color (), Load::load, Store::store };
    desc.resources = { water, {}, true };
    device.begin_render_pass (desc);
    whole_scene ();
    device.set_pipeline (m_puddles_apply);
    device.set_texture (0, m_mirrored);
    device.draw (3);
    device.end_render_pass ();
  }

  void
  PostPass::apply_light_shafts (const render::LightShaftParams& params,
                                const std::function<void ()>& close_scene) {
    const bool sun = m_frame.frame_values ().shadow[0] > 0.f;
    if ((!sun && !m_frame.frame_values ().light_grid[2]) ||
        m_frame.resolved () || !m_shafts_half || !m_frame.scene_width () ||
        !m_frame.scene_height ())
      return;
    if (close_scene)
      close_scene ();
    Device& device = m_frame.device ();
    auto post = post_block ();
    post.set_shafts (
      params.max_distance, 0.011f * isq::attenuation[one / u::m], 24.0f);
    post.blur = { 1.0f / float (m_frame.scene_width ()),
                  1.0f / float (m_frame.scene_height ()),
                  0,
                  0 };
    post.shaft_color =
      linear (params.sun_color,
              sun ? params.strength.numerical_value_in (mp_units::one) : 0.f);
    for (int c = 0; c < 3; ++c)
      post.shaft_color[c] *= post.shaft_color[3];

    const std::array<TextureUse, 2> march_tex { {
      { m_frame.scene_depth (), TextureAccess::sampled },
      { m_shadow.map (), TextureAccess::sampled },
    } };
    RenderPassDesc march;
    march.label = "sun shafts";
    march.color_count = 1;
    march.colors[0] = { m_shafts_half, Load::discard, Store::store };
    march.resources = { march_tex, {}, true };
    device.begin_render_pass (march);
    device.set_viewport (
      0.0f, 0.0f, float (m_half_width), float (m_half_height));
    device.set_pipeline (m_shafts);
    m_frame.bind_lights ();
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, post);
    device.set_texture (0, m_frame.scene_depth ());
    device.set_texture (8, m_shadow.map ());
    device.draw (3);
    device.end_render_pass ();

    shaders::gtao::Post applied = post;
    applied.blur = { 1.0f / float (std::max (m_half_cap_w, 1u)),
                     1.0f / float (std::max (m_half_cap_h, 1u)),
                     float (m_half_width),
                     float (m_half_height) };
    const std::array<TextureUse, 2> shafts_apply_tex { {
      { m_shafts_half, TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
    } };
    RenderPassDesc desc;
    desc.label = "sun shafts apply";
    desc.color_count = 1;
    desc.colors[0] = { m_frame.scene_color (), Load::load, Store::store };
    desc.resources = { shafts_apply_tex, {}, true };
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
    // Subtle gameplay defocus costs a full drawable pass and softens
    // a reconstructed image twice. Keep deliberate close-up focus.
    if (m_frame.limit_detail () && params.max_blur <= 3.f * u::pt)
      return;
    const pixels_t max_blur_px =
      (points_value (params.max_blur) * m_frame.scale_factor ()) * u::px;
    const proportion_t near_s = params.near_strength;
    const proportion_t far_s = params.far_strength;
    if (!m_frame.width () || !m_frame.height () ||
        !std::isfinite (pixels_value (max_blur_px)) ||
        !std::isfinite (near_s.numerical_value_in (one)) ||
        !std::isfinite (far_s.numerical_value_in (one)) ||
        max_blur_px <= 0.35f * u::px ||
        (near_s <= 0.005f * proportion[one] &&
         far_s <= 0.005f * proportion[one]))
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
    dof.set_lens (
      std::max (params.focus_distance, 0.5f * u::m),
      std::min (max_blur_px, (0.025f * float (m_frame.height ())) * u::px),
      params.near_plane,
      params.far_plane);
    dof.set_curve (
      std::clamp (near_s, 0.0f * proportion[one], 1.0f * proportion[one]),
      std::clamp (far_s, 0.0f * proportion[one], 1.0f * proportion[one]),
      1.0f / float (std::max (m_frame.width (), 1u)),
      1.0f / float (std::max (m_frame.height (), 1u)));
    const std::array<TextureUse, 2> dof_tex { {
      { m_frame.image (), TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
    } };
    RenderPassDesc desc;
    desc.label = "depth of field";
    desc.color_count = 1;
    desc.colors[0] = { m_dof_image, Load::discard, Store::store };
    desc.resources = { dof_tex, {}, true };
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
    if (m_frame.limit_detail () || !std::isfinite (strength) ||
        strength <= 0.0f || !m_frame.width () || !m_frame.height ())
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
    const pixels_t longest = (0.035f * float (m_frame.height ())) * u::px;
    smear.set_streak (std::min (strength, 1.0f) * proportion[one],
                      longest,
                      most_taps,
                      std::max (longest / most_taps, 1.0f * u::px));
    const std::array<TextureUse, 3> blur_tex { {
      { m_frame.image (), TextureAccess::sampled },
      { m_frame.scene_motion (), TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
    } };
    RenderPassDesc desc;
    desc.label = "motion blur";
    desc.color_count = 1;
    desc.colors[0] = { m_blurred, Load::discard, Store::store };
    desc.resources = { blur_tex, {}, true };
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
    if (!std::isfinite (w) || !std::isfinite (visibility) || w <= 0.0f ||
        visibility <= 0.0f)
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
    if (!m_bloom[0] || !m_bloom[1] || !m_bloom_width || !m_bloom_height)
      return {};
    Device& device = m_frame.device ();
    auto pass = [&] (Texture target,
                     const char* label,
                     std::span<const TextureUse> textures,
                     std::span<const BufferUse> buffers = {}) {
      RenderPassDesc desc;
      desc.label = label;
      desc.color_count = 1;
      desc.colors[0] = { target, Load::discard, Store::store };
      desc.resources = { textures, buffers, true };
      device.begin_render_pass (desc);
    };
    const std::array<TextureUse, 1> bright_tex { {
      { m_frame.image (), TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> bright_buf { {
      { m_frame.exposure_value (), BufferAccess::read },
    } };
    pass (m_bloom[0], "bloom bright pass", bright_tex, bright_buf);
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
      const std::array<TextureUse, 1> blur_tex { {
        { m_bloom[i], TextureAccess::sampled },
      } };
      pass (m_bloom[1 - i], "bloom blur", blur_tex);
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
