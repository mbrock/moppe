// The boulders: their records, the icosahedra they are shaped from, and
// the cull that counts each into its class's indirect draw.

#include <moppe/renderer/world/boulders_pass.hh>

#include <array>
#include <bit>
#include <cstring>
#include <vector>

namespace moppe::nhal::world {
  namespace {
    // The icosahedron every boulder is shaped from, and its twenty faces as
    // corner triples (shader_types.h's MOPPE_BOULDER_FACE_CORNERS).
    constexpr float icosahedron[12][3] = {
      { -0.525731f, 0.850651f, 0.0f },  { 0.525731f, 0.850651f, 0.0f },
      { -0.525731f, -0.850651f, 0.0f }, { 0.525731f, -0.850651f, 0.0f },
      { 0.0f, -0.525731f, 0.850651f },  { 0.0f, 0.525731f, 0.850651f },
      { 0.0f, -0.525731f, -0.850651f }, { 0.0f, 0.525731f, -0.850651f },
      { 0.850651f, 0.0f, -0.525731f },  { 0.850651f, 0.0f, 0.525731f },
      { -0.850651f, 0.0f, -0.525731f }, { -0.850651f, 0.0f, 0.525731f },
    };
    constexpr std::uint32_t icosahedron_faces[60] = {
      0, 11, 5,  0, 5,  1, 0, 1, 7, 0, 7,  10, 0, 10, 11, 1, 5, 9, 5, 11,
      4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3,  9,  4, 3,  4,  2, 3, 2, 6, 3,
      6, 8,  3,  8, 9,  4, 9, 5, 2, 4, 11, 6,  2, 10, 8,  6, 7, 9, 8, 1,
    };
  }

  BouldersPass::BouldersPass (core::FrameContext& frame,
                              core::ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();
    const RenderPipelineDesc caster = core::shadow_caster ();

    RenderPipelineDesc rock_caster = caster;
    rock_caster.program = &shaders::boulders_shadow::program;
    rock_caster.vertex = s.boulders_shadow[0];
    rock_caster.label = "boulder shadow";
    m_shadow_pipeline = device.create_render_pipeline (rock_caster);

    RenderPipelineDesc rock = scene;
    rock.program = &shaders::boulders::program;
    rock.vertex = s.boulders[0];
    rock.fragment = s.boulders[1];
    rock.cull = Cull::none;
    rock.label = "boulders";
    m_draw = device.create_render_pipeline (rock);

    m_cull = device.create_compute_pipeline (
      { &shaders::boulder_cull::program, s.boulder_cull, "boulder culling" });
  }

  void BouldersPass::set_boulders (
    const render::BoulderSetup& setup,
    std::span<const render::BoulderInstance> instances) {
    Device& device = m_frame.device ();
    for (Buffer* b : { &m_records,
                       &m_candidates,
                       &m_arguments,
                       &m_shadow_candidates,
                       &m_shadow_arguments })
      if (*b)
        device.destroy (*b), *b = {};
    std::vector<std::array<float, 4>> rows;
    rows.reserve (instances.size () * 3);
    for (const render::BoulderInstance& rock : instances) {
      const float radius = rock.radius.numerical_value_in (u::m);
      if (!(radius > 0.0f))
        continue;
      const Vec3 centre = position_value (rock.centre);
      const Vec3 up = rock.ground_normal.numerical_value_in (mp_units::one);
      rows.push_back ({ centre[0], centre[1], centre[2], radius });
      rows.push_back ({ up[0],
                        up[1],
                        up[2],
                        rock.moisture.numerical_value_in (mp_units::one) });
      rows.push_back ({ std::bit_cast<float> (rock.seed), 0, 0, 0 });
    }
    m_count = std::uint32_t (rows.size () / 3);
    if (!m_count)
      return;
    m_records = device.create_buffer (
      { .size = rows.size () * 16, .label = "boulder records" },
      std::as_bytes (std::span (rows)));
    auto candidates = [&] (std::uint32_t classes, const char* label) {
      return device.create_buffer (
        { .size = std::uint64_t (classes) * m_count * 8,
          .usage = buffer_storage_write,
          .label = label });
    };
    auto arguments = [&] (const char* label) {
      return device.create_buffer (
        { .size = 2 * sizeof (DrawIndexedIndirectArgs),
          .usage = buffer_storage_write | buffer_indirect,
          .label = label });
    };
    m_candidates = candidates (2, "boulder candidates");
    m_arguments = arguments ("boulder draws");
    m_shadow_candidates = candidates (1, "shadow boulder candidates");
    m_shadow_arguments = arguments ("shadow boulder draws");
    const Vec3 period = extent_value (setup.period);
    m_period[0] = period[0];
    m_period[1] = period[2];

    if (!m_indices) {
      std::vector<std::array<float, 4>> corners;
      for (const auto& c : icosahedron)
        corners.push_back ({ c[0], c[1], c[2], 0 });
      m_corners = device.create_buffer (
        { .size = corners.size () * 16, .label = "icosahedron" },
        std::as_bytes (std::span (corners)));
      m_faces = device.create_buffer (
        { .size = sizeof icosahedron_faces, .label = "icosahedron faces" },
        std::as_bytes (std::span (icosahedron_faces)));
      // Coarse: the faces themselves. Fine: four triangles a face, over
      // its corners (slots 0-2) and edge midpoints (slots 3-5).
      std::vector<std::uint16_t> indices (std::begin (icosahedron_faces),
                                          std::end (icosahedron_faces));
      constexpr std::uint16_t quarters[12] = { 0, 3, 5, 3, 1, 4,
                                               5, 4, 2, 3, 4, 5 };
      for (std::uint16_t face = 0; face < 20; ++face)
        for (std::uint16_t slot : quarters)
          indices.push_back (std::uint16_t (face * 6 + slot));
      m_indices = device.create_buffer (
        { .size = indices.size () * 2, .label = "boulder topology" },
        std::as_bytes (std::span (indices)));
    }
  }

  RockCullJob BouldersPass::prepare_cull (const Mat4& view,
                                          const Vec3& eye,
                                          float height,
                                          bool shadow) {
    RockCullJob job {};
    if (!m_count)
      return job;
    Device& device = m_frame.device ();
    shaders::boulder_cull::Forest block {};
    block.view = core::matrix (view);
    block.eye = core::lanes (eye);
    block.world = {
      m_period[0], m_period[1], float (m_count), float (m_count)
    };
    block.cull = { core::row_length (view, 0),
                   core::row_length (view, 1),
                   core::row_length (view, 3),
                   height };
    block.mode = { shadow ? 1.0f : 0.0f, 0, 0, 0 };
    Transient& uniforms = shadow ? m_shadow_block : m_block;
    uniforms = device.allocate (sizeof block);
    std::memcpy (uniforms.data, &block, sizeof block);
    const DrawIndexedIndirectArgs reset[2] = { { 60, 0, 0, 0, 0 },
                                               { 240, 0, 60, 0, 0 } };
    const Buffer arguments = shadow ? m_shadow_arguments : m_arguments;
    constexpr Stage cull_wait = Stage::vertex | Stage::compute | Stage::copy;
    device.copy_to_buffer (
      arguments,
      0,
      device.upload (std::span<const DrawIndexedIndirectArgs> (reset)),
      cull_wait);
    job.uniforms = uniforms;
    job.candidates = shadow ? m_shadow_candidates : m_candidates;
    job.arguments = arguments;
    job.groups = (m_count + 63) / 64;
    job.shadow = shadow;
    job.active = true;
    return job;
  }

  void BouldersPass::dispatch_cull (const RockCullJob& job) {
    Device& device = m_frame.device ();
    device.set_pipeline (m_cull);
    device.set_buffer (1, job.uniforms);
    device.set_buffer (2, m_records);
    device.set_buffer (3, job.candidates);
    device.set_buffer (4, job.arguments);
    device.set_uniforms (
      5, m_frame.hzb_block<shaders::boulder_cull::HzbInfo> (!job.shadow));
    device.set_buffer (6, m_frame.hzb_pyramid ());
    device.dispatch (job.groups);
  }

  void BouldersPass::draw_boulders (Texture terrain_ground) {
    if (!m_count)
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_draw);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, m_block);
    device.set_buffer (3, m_records);
    device.set_buffer (4, m_candidates);
    device.set_buffer (5, m_corners);
    device.set_buffer (6, m_faces);
    device.set_texture (7, terrain_ground ? terrain_ground : m_frame.white ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_world_gi (10, 11, 12, 9);
    for (std::uint32_t fine = 0; fine < 2; ++fine) {
      shaders::boulders::Draw draw {};
      draw.class_ = { float (fine * m_count), float (fine), 0, 0 };
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_arguments,
                                    fine * sizeof (DrawIndexedIndirectArgs));
    }
  }

  void BouldersPass::draw_shadow_cascade (const Transient& caster_block) {
    if (!m_count)
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_shadow_pipeline);
    device.set_buffer (0, caster_block);
    device.set_buffer (1, m_shadow_block);
    device.set_buffer (3, m_records);
    device.set_buffer (4, m_shadow_candidates);
    device.set_buffer (5, m_corners);
    shaders::boulders_shadow::Draw draw {};
    device.set_uniforms (2, draw);
    device.draw_indexed_indirect (
      m_indices, IndexType::uint16, m_shadow_arguments);
  }
}
