#include <moppe/nhal/ray_queries.hh>
#include <moppe/nhal/shader_units.hh>
#include <moppe/renderer/core/indirect_pass.hh>
#include <moppe/renderer/core/shadow_pass.hh>

#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>

namespace moppe::nhal::core {
  IndirectPass::IndirectPass (FrameContext& frame, ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    const auto& path = frame.lighting_path ();
    if (path.indirect == render::IndirectLight::off &&
        path.view == LightView::final)
      return;
    const auto& s = frame.shaders ();
    if (m_frame.trace_enabled ())
      m_generate = frame.device ().create_compute_pipeline (
        { &shaders::diffuse_rays::program, s.diffuse_rays, "lighting rays" });
    RenderPipelineDesc gather;
    gather.program = &shaders::diffuse_gather::program;
    gather.vertex = s.diffuse_gather[0];
    gather.fragment = s.diffuse_gather[1];
    gather.color_count = 2;
    gather.color_formats[0] = gather.color_formats[1] = Format::rgba16_float;
    m_gather = frame.device ().create_render_pipeline (gather);

    RenderPipelineDesc filter;
    filter.program = &shaders::diffuse_filter::program;
    filter.vertex = s.diffuse_filter[0];
    filter.fragment = s.diffuse_filter[1];
    filter.color_formats[0] = Format::rgba16_float;
    m_filter = frame.device ().create_render_pipeline (filter);

    RenderPipelineDesc apply;
    apply.program = &shaders::diffuse_apply::program;
    apply.vertex = s.diffuse_apply[0];
    apply.fragment = s.diffuse_apply[1];
    apply.color_formats[0] = Format::rgba16_float;
    apply.blend[0] = Blend::premultiplied;
    m_apply = frame.device ().create_render_pipeline (apply);
  }

  void IndirectPass::on_scene_resize () {
    if (!m_gather)
      return;
    auto& device = m_frame.device ();
    auto target = [&] (Texture& t, const char* label) {
      if (t)
        device.destroy (t);
      t = device.create_texture ({ (m_frame.scene_cap_w () + 1u) / 2u,
                                   (m_frame.scene_cap_h () + 1u) / 2u,
                                   Format::rgba16_float,
                                   usage_render_target | usage_sampled,
                                   1,
                                   label });
    };
    target (m_light, "incident diffuse");
    for (auto& geometry : m_geometry)
      target (geometry, "receiver normal and depth");
    for (auto& filtered : m_filtered)
      target (filtered, "diffuse history");
    m_previous = {};
    m_last_frame = 0;
    // Ray buffers are linear. Their dimensions may change between
    // dispatches, so retain enough storage across small window resizes.
    const auto cols = (m_frame.scene_cap_w () + 1u) / 2u;
    const auto rows = (m_frame.scene_cap_h () + 1u) / 2u;
    const auto cells = std::min (cols * rows, max_ray_count);
    if (m_queries && cells <= m_ray_capacity && cells * 2 >= m_ray_capacity)
      return;
    release_rays ();
    // Grow in 1 MiB increments across both buffers.
    constexpr auto batch = 16384u;
    m_ray_capacity =
      std::min (max_ray_count, ((cells + batch - 1) / batch) * batch);
  }

  void IndirectPass::release_rays () {
    auto& device = m_frame.device ();
    if (m_queries)
      device.destroy (m_queries);
    if (m_hits)
      device.destroy (m_hits);
    m_queries = m_hits = {};
  }

  // Allocate on the first useful batch. Loading, sky-only views and
  // oversized captures may never have one.
  bool IndirectPass::allocate_rays () {
    const auto bytes = sizeof (std::array<float, 4>) * m_ray_capacity;
    auto& device = m_frame.device ();
    try {
      // Origin, direction and the path chosen by the light sampler.
      m_queries = device.create_buffer ({ .size = 3 * bytes,
                                          .usage = buffer_storage_write,
                                          .label = "lighting rays" });
      m_hits = device.create_buffer ({ .size = bytes,
                                       .usage = buffer_storage_write,
                                       .label = "ray intersections" });
      return true;
    } catch (const std::runtime_error& error) {
      release_rays ();
      m_frame.use_terrain_fallback ();
      std::cerr << "moppe: using terrain lighting after ray allocation failed: "
                << error.what () << '\n';
      return false;
    }
  }

  bool IndirectPass::intersect (std::uint32_t cols,
                                std::uint32_t rows,
                                Transient settings) {
    const auto& mesh = m_shadow.ray_geometry ();
    if (!m_generate || !m_frame.trace_enabled () || mesh.size () == 0 ||
        cols * rows > max_ray_count ||
        mesh.frame_index () != m_frame.frame_index () ||
        (!m_queries && !allocate_rays ()))
      return false;
    static_assert (RayGeometry::max_triangles <= max_ray_triangles);
    auto& device = m_frame.device ();
    const std::array<TextureUse, 2> ray_tex { {
      { m_frame.scene_depth (), TextureAccess::sampled },
      { m_frame.normal_rough (), TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> ray_buf { {
      { m_queries, BufferAccess::write },
    } };
    device.begin_compute_pass ({ "lighting rays", { ray_tex, ray_buf, true } });
    device.set_pipeline (m_generate);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, settings);
    device.set_buffer (2, m_queries);
    device.set_texture (1, m_frame.scene_depth ());
    device.set_texture (2, m_frame.normal_rough ());
    m_frame.bind_lights ();
    device.dispatch ((cols + 7u) / 8u, (rows + 7u) / 8u);
    device.end_compute_pass ();
    const bool traced = device.trace_rays ({
      .positions = device.upload<float> (mesh.positions ()),
      .triangle_count = std::uint32_t (mesh.size ()),
      .rays = m_queries,
      .hits = m_hits,
      .ray_count = cols * rows,
    });
    // The first frame is often open water. Report substantial increases
    // without logging every change of pose during a ride.
    if (traced && mesh.size () > m_reported_triangles * 3 / 2) {
      std::cerr << "moppe: traced " << cols * rows << " lighting rays against "
                << mesh.size () << " triangles\n";
      m_reported_triangles = mesh.size ();
    }
    // The initial device-side build can permanently disable ray
    // queries. Retire this frame's buffers then, not at the next resize.
    if (!traced && !device.supports_ray_query ()) {
      release_rays ();
      m_frame.use_terrain_fallback ();
    }
    return traced;
  }

  void IndirectPass::index_ground (Texture field) {
    auto& device = m_frame.device ();
    static_assert (GroundLight::side == 256);
    if (!m_index) {
      m_index =
        device.create_compute_pipeline ({ &shaders::ground_cells::program,
                                          m_frame.shaders ().ground_cells,
                                          "ground cells" });
      // One bilinear patch per cell and an envelope per eight by eight.
      constexpr auto side = GroundLight::side;
      constexpr auto count = side * side + (side / 8) * (side / 8);
      m_cells = device.create_buffer ({
        .size = count * sizeof (std::array<float, 4>),
        .usage = buffer_storage_write,
        .label = "ground cells and bounds",
      });
    }
    const std::array<TextureUse, 1> textures { {
      { field, TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> buffers { {
      { m_cells, BufferAccess::write },
    } };
    device.begin_compute_pass ({ "ground cells", { textures, buffers, true } });
    device.set_pipeline (m_index);
    device.set_texture (0, field);
    device.set_buffer (1, m_cells);
    device.dispatch (32, 33);
    device.end_compute_pass ();
  }

  void IndirectPass::apply (const render::OpaqueLighting& params,
                            GroundLight ground) {
    if (!m_light || m_frame.scene_closed ())
      return;
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    const auto w = m_frame.scene_width ();
    const auto h = m_frame.scene_height ();
    const auto cols = (w + 1u) / 2u;
    const auto rows = (h + 1u) / 2u;
    using Block = shaders::diffuse_gather::Bounce;
    static_assert (sizeof (Block) == sizeof (shaders::diffuse_apply::Bounce));
    static_assert (sizeof (Block) == sizeof (shaders::diffuse_rays::Bounce));
    static_assert (sizeof (Block) == sizeof (shaders::diffuse_filter::Bounce));
    const auto frame = m_frame.frame_index ();
    const auto index = frame % 2;
    Block block {};
    if (!m_frame.frame_reset () && frame == m_last_frame + 1)
      block.history_region = m_previous;
    ground.describe (block);
    block.set_planes (
      params.near_plane, params.far_plane, 7.5f * u::m, .86f * proportion[one]);
    block.gather = { float (cols),
                     float (rows),
                     float (m_frame.lighting_path ().view),
                     float (frame % 256u) };
    auto settings = device.upload<Block> (std::span (&block, 1));
    const auto& mesh = m_shadow.ray_geometry ();
    if (ground.field)
      index_ground (ground.field);
    const bool traced = intersect (cols, rows, settings);
    if (traced) {
      // The generator may still read its slice. Allocate a separate one
      // now that we know the device accepted this batch.
      block.trace_info = { 1.f, float (mesh.size ()), 0.f, 0.f };
      settings = device.upload<Block> (std::span (&block, 1));
    }
    const std::array<TextureUse, 5> gather_tex { {
      { m_frame.scene_color (), TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
      { m_frame.normal_rough (), TextureAccess::sampled },
      { ground.field ? ground.field : m_frame.black (),
        TextureAccess::sampled },
      { m_shadow.map (), TextureAccess::sampled },
    } };
    const std::array<BufferUse, 4> gather_buf { {
      { ground.field ? m_cells : Buffer {}, BufferAccess::read },
      { m_frame.cloud_shade (), BufferAccess::read },
      { traced ? m_queries : Buffer {}, BufferAccess::read },
      { traced ? m_hits : Buffer {}, BufferAccess::read },
    } };
    RenderPassDesc pass;
    pass.label = "diffuse gather";
    pass.color_count = 2;
    pass.colors[0] = { m_light, Load::discard, Store::store };
    pass.colors[1] = { m_geometry[index], Load::discard, Store::store };
    pass.resources = { gather_tex, gather_buf, true };
    device.begin_render_pass (pass);
    device.set_viewport (0, 0, float (cols), float (rows));
    device.set_pipeline (m_gather);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, settings);
    device.set_texture (0, m_frame.scene_color ());
    device.set_texture (1, m_frame.scene_depth ());
    device.set_texture (2, m_frame.normal_rough ());
    device.set_texture (3, ground.field ? ground.field : m_frame.black ());
    device.set_texture (4, m_shadow.map ());
    // The branch without a field never follows a cell address.
    device.set_buffer (5, ground.field ? m_cells : m_frame.cloud_shade ());
    m_frame.bind_cloud_shade (10);
    m_frame.bind_lights ();
    using Lane = std::array<float, 4>;
    if (traced) {
      device.set_buffer (2, m_queries);
      device.set_buffer (3, m_hits);
      device.set_buffer (4, device.upload<Lane> (mesh.surfaces ()));
    } else {
      // The portable shader path needs valid, unread storage bindings.
      const Lane zero {};
      const auto stub = device.upload<Lane> (std::span (&zero, 1));
      for (int i = 2; i <= 4; ++i)
        device.set_buffer (i, stub);
    }
    device.draw (3);
    device.end_render_pass ();

    const std::array<TextureUse, 5> filter_tex { {
      { m_light, TextureAccess::sampled },
      { m_geometry[index], TextureAccess::sampled },
      { m_filtered[1 - index], TextureAccess::sampled },
      { m_geometry[1 - index], TextureAccess::sampled },
      { m_frame.scene_motion (), TextureAccess::sampled },
    } };
    RenderPassDesc filter;
    filter.label = "diffuse filter";
    filter.color_count = 1;
    filter.colors[0] = { m_filtered[index], Load::discard, Store::store };
    filter.resources = { filter_tex, {}, true };
    device.begin_render_pass (filter);
    device.set_viewport (0, 0, float (cols), float (rows));
    device.set_pipeline (m_filter);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, settings);
    device.set_texture (0, m_light);
    device.set_texture (1, m_geometry[index]);
    device.set_texture (2, m_filtered[1 - index]);
    device.set_texture (3, m_geometry[1 - index]);
    device.set_texture (4, m_frame.scene_motion ());
    device.draw (3);
    device.end_render_pass ();
    m_last_frame = frame;
    m_previous = m_frame.frame_values ().temporal;

    const std::array<TextureUse, 5> apply_tex { {
      { m_filtered[index], TextureAccess::sampled },
      { m_geometry[index], TextureAccess::sampled },
      { m_frame.scene_depth (), TextureAccess::sampled },
      { m_frame.base_metal (), TextureAccess::sampled },
      { m_frame.normal_rough (), TextureAccess::sampled },
    } };
    RenderPassDesc apply;
    apply.label = "diffuse reconstruction";
    apply.color_count = 1;
    apply.colors[0] = { m_frame.scene_color (), Load::load, Store::store };
    apply.resources = { apply_tex, {}, true };
    device.begin_render_pass (apply);
    device.set_viewport (0, 0, float (w), float (h));
    device.set_pipeline (m_apply);
    device.set_buffer (1, settings);
    device.set_texture (0, m_filtered[index]);
    device.set_texture (1, m_geometry[index]);
    device.set_texture (2, m_frame.scene_depth ());
    device.set_texture (3, m_frame.base_metal ());
    device.set_texture (4, m_frame.normal_rough ());
    device.draw (3);
    device.end_render_pass ();
  }
}
