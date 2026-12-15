// The boulders: their records, the icosahedra they are shaped from, and
// the cull that counts each into its class's indirect draw.

#include <moppe/nhal/shader_units.hh>
#include <moppe/renderer/world/boulders_pass.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace moppe::nhal::world {
  namespace {
    std::vector<std::array<float, 4>>
    boulder_rows (std::span<const render::BoulderInstance> instances) {
      std::vector<std::array<float, 4>> rows;
      rows.reserve (instances.size () * 3);
      for (const auto& rock : instances) {
        if (!isfinite (rock.radius) || rock.radius <= 0.f * u::m)
          continue;
        rows.push_back (core::lanes (position_value (rock.centre),
                                     meters_value (rock.radius)));
        rows.push_back (
          core::lanes (rock.ground_normal.numerical_value_in (one),
                       rock.moisture.numerical_value_in (one)));
        rows.push_back ({ std::bit_cast<float> (rock.seed), 0, 0, 0 });
      }
      return rows;
    }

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
    m_scree = device.create_compute_pipeline (
      { &shaders::scree::program, s.scree, "stone chips" });
  }

  void BouldersPass::destroy_boulder_buffers () {
    Device& device = m_frame.device ();
    m_chips_visible = false;
    for (Buffer* b : { &m_records,
                       &m_chips,
                       &m_chip_arguments,
                       &m_candidates,
                       &m_arguments,
                       &m_shadow_candidates,
                       &m_shadow_arguments })
      if (*b)
        device.destroy (*b), *b = {};
    m_count = 0;
    m_class_capacity = 0;
    m_pool_blocks = 0;
    m_pool_full_logged = false;
    m_free_blocks.clear ();
    m_retired_blocks.clear ();
    m_tile_allocations.clear ();
    m_pending_uploads.clear ();
  }

  void BouldersPass::ensure_topology () {
    if (m_indices)
      return;
    Device& device = m_frame.device ();
    // Start from the 12 icosahedron unit-sphere corners (indices 0..11, used
    // directly by coarse boulders and shadows), then subdivide twice into a
    // shared 162-vertex, 320-triangle icosphere for sculpted near-field rocks.
    std::vector<std::array<float, 4>> corners;
    corners.reserve (162);
    for (const auto& c : icosahedron)
      corners.push_back ({ c[0], c[1], c[2], 0.0f });

    std::vector<std::uint16_t> tris (std::begin (icosahedron_faces),
                                     std::end (icosahedron_faces));
    auto subdivide = [&] () {
      std::map<std::pair<std::uint16_t, std::uint16_t>, std::uint16_t> mids;
      auto midpoint = [&] (std::uint16_t a, std::uint16_t b) -> std::uint16_t {
        const auto key = a < b ? std::pair { a, b } : std::pair { b, a };
        if (const auto it = mids.find (key); it != mids.end ())
          return it->second;
        const auto& pa = corners[a];
        const auto& pb = corners[b];
        const direction_t dir = unit_direction (
          normalized (Vec3 (pa[0] + pb[0], pa[1] + pb[1], pa[2] + pb[2])));
        const Vec3 m = direction_value (dir);
        const std::uint16_t idx = std::uint16_t (corners.size ());
        corners.push_back ({ m[0], m[1], m[2], 0.0f });
        mids.emplace (key, idx);
        return idx;
      };
      std::vector<std::uint16_t> next;
      next.reserve (tris.size () * 4u);
      for (std::size_t i = 0; i < tris.size (); i += 3u) {
        const std::uint16_t a = tris[i];
        const std::uint16_t b = tris[i + 1u];
        const std::uint16_t c = tris[i + 2u];
        const std::uint16_t ab = midpoint (a, b);
        const std::uint16_t bc = midpoint (b, c);
        const std::uint16_t ca = midpoint (c, a);
        next.insert (next.end (),
                     { a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca });
      }
      tris = std::move (next);
    };
    subdivide ();
    subdivide ();

    m_corners = device.create_buffer (
      { .size = corners.size () * 16, .label = "icosphere corners" },
      std::as_bytes (std::span (corners)));
    // Coarse: 20 faces (60 indices). Fine: 320 faces (960 indices).
    std::vector<std::uint16_t> indices (std::begin (icosahedron_faces),
                                        std::end (icosahedron_faces));
    indices.insert (indices.end (), tris.begin (), tris.end ());
    m_indices = device.create_buffer (
      { .size = indices.size () * 2, .label = "boulder topology" },
      std::as_bytes (std::span (indices)));
  }

  void BouldersPass::begin_boulder_tiles (spatial_extent_t period,
                                          int tiles_x,
                                          int tiles_z) {
    Device& device = m_frame.device ();
    destroy_boulder_buffers ();
    m_streaming = true;
    m_period = core::world_period (period);
    m_dimensions = { std::max (1, tiles_x), std::max (1, tiles_z) };
    if (x_of (m_period) <= 0.f * u::m || z_of (m_period) <= 0.f * u::m)
      return;
    // Fixed upper bound: 2048 blocks * 64 rocks * 48 B = 6 MiB VRAM across any
    // world extent.
    constexpr std::uint32_t max_pool_blocks = 2048u;
    const auto area = value_cast<double> (x_of (m_period)) * z_of (m_period);
    const auto estimated = std::uint32_t (std::ceil (
      std::max (1.0, area.numerical_value_in (u::m * u::m) / 1e6) * 160.0));
    m_pool_blocks = std::clamp (estimated, 128u, max_pool_blocks);
    m_class_capacity = m_pool_blocks * 64u;
    m_records =
      device.create_buffer ({ .size = std::uint64_t (m_pool_blocks) * 64u * 48u,
                              .label = "boulder records pool" });
    auto candidates = [&] (std::uint32_t classes, const char* label) {
      return device.create_buffer (
        { .size = std::uint64_t (classes) * m_class_capacity * 8u,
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
    m_free_blocks.resize (m_pool_blocks);
    for (std::uint32_t i = 0; i < m_pool_blocks; ++i)
      m_free_blocks[i] = m_pool_blocks - 1u - i;
    ensure_topology ();
  }

  void BouldersPass::set_boulder_tile (
    int tx, int tz, std::span<const render::BoulderInstance> instances) {
    if (!m_streaming || !m_records)
      return;
    const int wx = terrain::wrap_index (tx, m_dimensions[0]);
    const int wz = terrain::wrap_index (tz, m_dimensions[1]);
    evict_boulder_tile (wx, wz);
    if (instances.empty ())
      return;
    auto rows = boulder_rows (instances);
    const auto count = std::uint32_t (rows.size () / 3u);
    if (!count)
      return;
    const std::uint32_t blocks_needed = (count + 63u) / 64u;
    if (m_free_blocks.size () < blocks_needed) {
      if (!m_pool_full_logged) {
        m_pool_full_logged = true;
        std::fprintf (stderr,
                      "moppe: boulder pool full (%u blocks); deferring tile\n",
                      m_pool_blocks);
      }
      return;
    }
    PendingTileUpload upload;
    upload.key = tile_key (wx, wz);
    upload.count = count;
    upload.blocks.resize (blocks_needed);
    for (std::uint32_t b = 0; b < blocks_needed; ++b) {
      upload.blocks[b] = m_free_blocks.back ();
      m_free_blocks.pop_back ();
    }
    upload.rows = std::move (rows);
    m_pending_uploads.push_back (std::move (upload));
  }

  void BouldersPass::evict_boulder_tile (int tx, int tz) {
    if (!m_streaming)
      return;
    const int wx = terrain::wrap_index (tx, m_dimensions[0]);
    const int wz = terrain::wrap_index (tz, m_dimensions[1]);
    const std::uint64_t key = tile_key (wx, wz);
    for (auto it = m_pending_uploads.begin (); it != m_pending_uploads.end ();
         ++it) {
      if (it->key == key) {
        for (const std::uint32_t block : it->blocks)
          m_free_blocks.push_back (block);
        m_pending_uploads.erase (it);
        break;
      }
    }
    const auto alloc = m_tile_allocations.find (key);
    if (alloc == m_tile_allocations.end ())
      return;
    m_count -= alloc->second.count;
    const std::uint64_t ready = m_frame_serial + 4u;
    for (const std::uint32_t block : alloc->second.blocks)
      m_retired_blocks.push_back ({ ready, block });
    m_tile_allocations.erase (alloc);
  }

  void BouldersPass::begin_frame () {
    m_chips_visible = false;
    ++m_frame_serial;
    while (!m_retired_blocks.empty () &&
           m_retired_blocks.front ().ready_frame <= m_frame_serial) {
      m_free_blocks.push_back (m_retired_blocks.front ().block);
      m_retired_blocks.pop_front ();
    }
    if (!m_streaming || !m_records || m_pending_uploads.empty ())
      return;
    Device& device = m_frame.device ();
    constexpr std::size_t max_bytes_per_frame = 4u << 20;
    std::size_t bytes_sent = 0;
    while (!m_pending_uploads.empty ()) {
      const std::size_t tile_bytes =
        m_pending_uploads.front ().rows.size () * 16u;
      if (bytes_sent > 0 && bytes_sent + tile_bytes > max_bytes_per_frame)
        break;
      PendingTileUpload upload = std::move (m_pending_uploads.front ());
      m_pending_uploads.pop_front ();
      bytes_sent += tile_bytes;

      std::vector<std::array<std::uint32_t, 2>> ranges;
      ranges.reserve (upload.blocks.size ());
      std::uint32_t offset = 0;
      std::size_t b = 0;
      while (b < upload.blocks.size ()) {
        const std::uint32_t run_start_block = upload.blocks[b];
        const std::uint32_t run_first_rock = offset;
        std::uint32_t run_rocks = 0;
        while (b < upload.blocks.size ()) {
          const std::uint32_t blk = upload.blocks[b];
          const std::uint32_t n = std::min (64u, upload.count - offset);
          ranges.push_back ({ blk * 64u, n });
          offset += n;
          run_rocks += n;
          ++b;
          if (n < 64u || b >= upload.blocks.size () ||
              upload.blocks[b] != blk + 1u)
            break;
        }
        const std::span<const std::array<float, 4>> slice (
          upload.rows.data () + std::size_t (run_first_rock) * 3u,
          std::size_t (run_rocks) * 3u);
        device.copy_to_buffer (m_records,
                               std::uint64_t (run_start_block) * 64u * 48u,
                               device.upload (slice));
      }
      m_count += upload.count;
      m_tile_allocations[upload.key] = { upload.count,
                                         std::move (upload.blocks),
                                         std::move (ranges) };
    }
  }

  void BouldersPass::set_boulders (
    const render::BoulderSetup& setup,
    std::span<const render::BoulderInstance> instances) {
    Device& device = m_frame.device ();
    destroy_boulder_buffers ();
    m_streaming = false;
    auto rows = boulder_rows (instances);
    m_count = std::uint32_t (rows.size () / 3);
    m_class_capacity = m_count;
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
    m_period = core::world_period (setup.period);
    ensure_topology ();
  }

  RockCullJob BouldersPass::prepare_cull (const Mat4& view,
                                          const position_t& eye,
                                          pixels_t height,
                                          bool shadow) {
    RockCullJob job {};
    if (!m_count)
      return job;
    Device& device = m_frame.device ();
    shaders::boulder_cull::Forest block {};
    block.view = core::matrix (view);
    block.set_eye (eye);
    block.set_world (std::array { x_of (m_period), z_of (m_period) },
                     float (m_count),
                     float (m_class_capacity));
    block.cull = { core::row_length (view, 0),
                   core::row_length (view, 1),
                   core::row_length (view, 3),
                   pixels_value (height) };
    // Tiny stones live only around the eye. Keep them out of the streamed
    // tiles, colliders and shadow casters, with a fixed 192 KiB ceiling.
    constexpr std::uint32_t chip_limit = 4096;
    if (!shadow) {
      // The trailing word counts attempted reservations. The draw itself
      // counts only successful ones.
      const std::uint32_t init[6] { 60, 0, 0, 0, 0, 0 };
      if (!m_chips) {
        m_chips = device.create_buffer ({ .size = chip_limit * 48u,
                                          .usage = buffer_storage_write,
                                          .label = "stone chips" });
        m_chip_arguments = device.create_buffer (
          { .size = sizeof init,
            .usage = buffer_storage_write | buffer_indirect,
            .label = "stone chip draw" });
      }
      device.copy_to_buffer (
        m_chip_arguments,
        0,
        device.upload (std::span<const std::uint32_t> (init)));
    }
    block.mode = {
      shadow ? 1.0f : 0.0f, m_streaming ? 1.0f : 0.0f, float (chip_limit), 0
    };
    Transient& uniforms = shadow ? m_shadow_block : m_block;
    uniforms = device.allocate (sizeof block);
    std::memcpy (uniforms.data, &block, sizeof block);
    const DrawIndexedIndirectArgs reset[2] = { { 60, 0, 0, 0, 0 },
                                               { 960, 0, 60, 0, 0 } };
    const Buffer arguments = shadow ? m_shadow_arguments : m_arguments;
    device.copy_to_buffer (
      arguments,
      0,
      device.upload (std::span<const DrawIndexedIndirectArgs> (reset)));
    if (m_streaming) {
      m_cull_blocks.clear ();
      m_cull_blocks.reserve (m_tile_allocations.size () * 4u);
      // A fan fits in one workgroup. Expand only the tiles within reach,
      // including a margin for satellites crossing a tile boundary.
      const auto near_axis =
        [] (meters_t at, meters_t period, int n, std::uint32_t tile) {
          const meters_t step = period / float (n);
          const meters_t centre = (float (tile) + 0.5f) * step;
          return abs (terrain::minimum_image_delta (centre - at, period)) <
                 step * 0.5f + 38.0f * u::m;
        };
      m_near_blocks.clear ();
      for (const auto& [key, alloc] : m_tile_allocations) {
        m_cull_blocks.insert (
          m_cull_blocks.end (), alloc.ranges.begin (), alloc.ranges.end ());
        if (!shadow &&
            near_axis (x_of (eye),
                       x_of (m_period),
                       m_dimensions[0],
                       std::uint32_t (key >> 32)) &&
            near_axis (z_of (eye),
                       z_of (m_period),
                       m_dimensions[1],
                       std::uint32_t (key)))
          m_near_blocks.insert (
            m_near_blocks.end (), alloc.ranges.begin (), alloc.ranges.end ());
      }
      if (!m_near_blocks.empty ()) {
        job.scree_groups = std::uint32_t (m_near_blocks.size ());
        job.scree_ranges = device.upload (
          std::span<const std::array<std::uint32_t, 2>> (m_near_blocks));
      }
      if (m_cull_blocks.empty ())
        return job;
      job.ranges = device.upload (
        std::span<const std::array<std::uint32_t, 2>> (m_cull_blocks));
      job.groups = std::uint32_t (m_cull_blocks.size ());
    } else {
      const std::array<std::uint32_t, 2> dummy { 0u, 0u };
      job.ranges = device.upload (std::span<const std::uint32_t> (dummy));
      job.groups = (m_count + 63) / 64;
      job.scree_groups = job.groups;
      job.scree_ranges = job.ranges;
    }
    job.uniforms = uniforms;
    job.candidates = shadow ? m_shadow_candidates : m_candidates;
    job.arguments = arguments;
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
    device.set_buffer (7, job.ranges);
    device.dispatch (job.groups);
  }

  void BouldersPass::dispatch_scree (const RockCullJob& job,
                                     TerrainPass& terrain,
                                     const TerrainStandInfo& stand,
                                     const TerrainWaterInfo& water) {
    if (!job.scree_groups)
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_scree);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, job.uniforms);
    device.set_buffer (2, m_records);
    device.set_buffer (3, m_chips);
    device.set_buffer (4, m_chip_arguments);
    device.set_buffer (5, job.scree_ranges);
    device.set_uniforms (6, terrain.terrain_block (stand, water));
    terrain.bind_roads (7);
    device.set_texture (0, terrain.heights ());
    device.set_texture (2, terrain.fine_heights ());
    device.dispatch (64, job.scree_groups);
    m_chips_visible = true;
  }

  void BouldersPass::draw_boulders (Texture terrain_ground) {
    if (!m_count || !m_block.data || !m_indices)
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_draw);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, m_block);
    device.set_buffer (3, m_records);
    device.set_buffer (4, m_candidates);
    device.set_buffer (5, m_corners);
    device.set_texture (7, terrain_ground ? terrain_ground : m_frame.white ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    m_frame.bind_world_gi (10, 11, 12, 9);
    for (std::uint32_t fine = 0; fine < 2; ++fine) {
      shaders::boulders::Draw draw {};
      draw.class_ = { float (fine * m_class_capacity), float (fine), 0, 0 };
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_arguments,
                                    fine * sizeof (DrawIndexedIndirectArgs));
    }
    if (m_chips_visible) {
      shaders::boulders::Draw draw {};
      draw.class_ = { 0, 2, 0, 0 };
      device.set_uniforms (2, draw);
      device.set_buffer (3, m_chips);
      device.draw_indexed_indirect (
        m_indices, IndexType::uint16, m_chip_arguments);
    }
  }

  void BouldersPass::draw_shadow_cascade (const Transient& caster_block) {
    if (!m_count || !m_shadow_block.data || !m_indices)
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
