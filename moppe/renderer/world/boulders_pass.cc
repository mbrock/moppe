// The boulders: their records, the icosahedra they are shaped from, and
// the cull that counts each into its class's indirect draw.

#include <moppe/nhal/shader_units.hh>
#include <moppe/render/boulder_lod.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/world/boulders_pass.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace moppe::nhal::world {
  namespace {
    // The eye draws all three nested hulls. The inset only draws the
    // fine hull. A separate draw of small chips reuses the middle hull.
    constexpr std::uint32_t hull_levels = 3;
    constexpr std::uint32_t fine_hull = hull_levels - 1;

    // The eye and sun share the first 192 KiB. In the tail each
    // bin holds the short sky and sun occluders that can reach it.
    constexpr std::uint32_t chip_limit = 4096;
    constexpr std::uint32_t chip_side = 40;
    constexpr std::uint32_t chip_slots = 16;
    constexpr std::uint32_t chip_cells = chip_side * chip_side;
    constexpr std::uint32_t chip_offset = 3 * chip_limit;
    constexpr std::uint32_t chip_header = 5;
    constexpr auto chip_counts = chip_header + chip_cells;
    constexpr auto chip_tail = chip_offset + chip_cells * chip_slots;
    // 15 m across. Only scatter inside 7 m and shade inside 6.5 m.
    // Even the largest chip (247 mm radius) reaches less than a
    // cell. Leaf shadows reach less than half that. Reserve every
    // write to the overflow as if all those bins were already full.
    constexpr meters_t pitch = 15.f * u::m / float (chip_side);
    static_assert (pitch > .247f * u::m * 1.5f);
    static_assert (pitch > .125f * u::m * 2.8f);
    static_assert (pitch > .223f * .108f * u::m * 2.8f * 2.f);
    static_assert (pitch > .028f * u::m * 2.8f * 2.f);
    constexpr auto fibre_cells = 64u * 64u;
    constexpr auto fibre_offset =
      chip_tail + 9u * chip_limit + 4u * fibre_cells;
    static_assert (fibre_offset * 16u % 256u == 0u);
    // gather-roots reserves one tuft at most in each of 64 x 64
    // cells. Keep the two indirect draws in the same argument block.
    constexpr auto chip_lanes = fibre_offset + 3u * fibre_cells;
    constexpr auto fibre_args = 6 * sizeof (std::uint32_t);

    // Every fibre has eight triangular sections along a bending stem.
    constexpr unsigned stems = 8, stations = 8;
    constexpr auto fibres = [] {
      std::array<std::uint16_t, stems*(stations - 1) * 3 * 6> out {};
      unsigned index = 0;
      for (unsigned stem = 0; stem != stems; ++stem)
        for (unsigned ring = 0; ring + 1 != stations; ++ring)
          for (unsigned side = 0; side != 3; ++side) {
            const unsigned base = 3 * (stations * stem + ring);
            const auto a = base + side;
            const auto b = base + (side + 1) % 3;
            for (const auto i : { a, b, a + 3, a + 3, b, b + 3 })
              out[index++] = std::uint16_t (i);
          }
      return out;
    }();

    static_assert (std::ranges::max (fibres) == 3 * stations * stems - 1);

    // Both passes need the same offsets. The fragment reads the header
    // alongside the counts. The scatter pass writes the counts atomically.
    constexpr std::array<std::uint32_t, 4> chip_layout {
      chip_side, chip_slots, chip_offset, chip_header
    };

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
        const auto& strike = plan_value (rock.bed.strike);
        rows.push_back ({ std::bit_cast<float> (rock.seed),
                          strike[0],
                          strike[1],
                          rock.bed.limestone.numerical_value_in (one) });
      }
      return rows;
    }

    std::vector<BoulderSeed>
    boulder_seeds (std::span<const std::array<float, 4>> rows) {
      std::vector<BoulderSeed> seeds;
      seeds.reserve (rows.size () / 3);
      for (std::size_t i = 0; i < rows.size (); i += 3) {
        if (rows[i][3] * u::m < BoulderWindow::min_radius)
          continue;
        const auto& normal = rows[i + 1];
        const auto& id = rows[i + 2];
        seeds.push_back ({ rows[i],
                           { normal[0], normal[1], normal[2] },
                           std::bit_cast<std::uint32_t> (id[0]),
                           { plan_unit_direction (Vec2 (id[1], id[2])),
                             id[3] * proportion[one] } });
      }
      return seeds;
    }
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
    m_draw = m_frame.scene_pipeline (rock);

    rock.program = &shaders::bank_fibres::program;
    rock.vertex = s.bank_fibres[0];
    rock.fragment = s.bank_fibres[1];
    rock.label = "exposed roots and bent straw";
    m_fibres = m_frame.scene_pipeline (rock);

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
                       &m_chip_counts,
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
    m_static_seeds.clear ();
    m_window = {};
  }

  void BouldersPass::ensure_topology () {
    if (m_indices)
      return;
    Device& device = m_frame.device ();
    const auto& mesh = boulder_topology ();
    const auto& corners = mesh.corners;
    // Append the 80-face mesh also used by the local ray scene.
    auto indices = mesh.indices;
    indices.insert (indices.end (), mesh.medium.begin (), mesh.medium.end ());
    indices.insert (indices.end (), fibres.begin (), fibres.end ());
    m_corners = device.create_buffer (
      { .size = corners.size () * 16, .label = "icosphere corners" },
      std::as_bytes (std::span (corners)));
    m_indices = device.create_buffer (
      { .size = indices.size () * 2, .label = "boulder topology" },
      std::as_bytes (std::span (indices)));
  }

  void BouldersPass::allocate_cull_buffers () {
    Device& device = m_frame.device ();
    // One uint index per rock per class. The sun and eye share a layout.
    auto candidates = [&] (const char* label) {
      return device.create_buffer (
        { .size = std::uint64_t (m_class_capacity) * hull_levels *
                  sizeof (std::uint32_t),
          .usage = buffer_storage_write,
          .label = label });
    };
    auto arguments = [&] (const char* label) {
      return device.create_buffer (
        { .size = hull_levels * sizeof (DrawIndexedIndirectArgs),
          .usage = buffer_storage_write | buffer_indirect,
          .label = label });
    };
    m_candidates = candidates ("boulder candidates");
    m_arguments = arguments ("boulder draws");
    m_shadow_candidates = candidates ("shadow boulder candidates");
    m_shadow_arguments = arguments ("shadow boulder draws");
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
    allocate_cull_buffers ();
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

  // Include chips and satellites just outside their parent's tile.
  bool BouldersPass::near_tile (std::uint64_t key,
                                const position_t& eye,
                                meters_t reach) const {
    const auto near_axis =
      [reach] (meters_t at, meters_t period, int n, std::uint32_t tile) {
        const meters_t step = period / float (n);
        const meters_t centre = (float (tile) + .5f) * step;
        return abs (terrain::minimum_image_delta (centre - at, period)) <
               step * .5f + reach;
      };
    return near_axis (x_of (eye),
                      x_of (m_period),
                      m_dimensions[0],
                      std::uint32_t (key >> 32)) &&
           near_axis (
             z_of (eye), z_of (m_period), m_dimensions[1], std::uint32_t (key));
  }

  std::span<const RiverRocks::RockLanes> BouldersPass::river_rocks () {
    const auto& eye = m_frame.params ().camera_pos;
    m_river.begin ();
    m_river.include (m_static_seeds, eye, m_period);
    for (const auto& [key, tile] : m_tile_allocations)
      if (near_tile (key, eye, RiverRocks::reach + 24.f * u::m))
        m_river.include (tile.seeds, eye, m_period);
    return m_river.finish ();
  }

  void BouldersPass::begin_frame () {
    m_chips_visible = false;
    upload_tiles ();
    m_window.begin ();
    const bool trace = m_frame.trace_enabled ();
    const bool fields =
      m_frame.params ().contact_view != render::ContactView::off;
    if (trace || fields) {
      const auto& eye = m_frame.params ().camera_pos;
      m_window.include (m_static_seeds, eye, m_period);
      for (const auto& [key, tile] : m_tile_allocations)
        if (near_tile (key, eye))
          m_window.include (tile.seeds, eye, m_period);
    }
    m_window.finish (trace, fields);
  }

  void BouldersPass::upload_tiles () {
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
                                         std::move (ranges),
                                         boulder_seeds (upload.rows) };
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
    m_static_seeds = boulder_seeds (rows);
    if (!m_count)
      return;
    m_records = device.create_buffer (
      { .size = rows.size () * 16, .label = "boulder records" },
      std::as_bytes (std::span (rows)));
    allocate_cull_buffers ();
    m_period = core::world_period (setup.period);
    ensure_topology ();
  }

  RockCullJob BouldersPass::prepare_cull (const Mat4& view,
                                          const position_t& eye,
                                          pixels_t height,
                                          const core::ShadowInset* inset) {
    const bool shadow = inset != nullptr;
    RockCullJob job {};
    if (!m_count)
      return job;
    Device& device = m_frame.device ();
    shaders::boulder_cull::Forest block {};
    block.view = core::matrix (view);
    if (inset)
      block.tree_window = inset->window;
    block.set_eye (eye);
    block.set_world (std::array { x_of (m_period), z_of (m_period) },
                     float (m_count),
                     float (m_class_capacity));
    block.cull = core::frustum_cull_lanes (view, height);
    if (!shadow) {
      // The chip draw has a reservation counter at word 5. The
      // root draw starts at 6 and needs no overflow counter.
      const auto& mesh = boulder_topology ();
      const auto first = std::uint32_t (mesh.indices.size ());
      const auto count = std::uint32_t (mesh.medium.size ());
      const std::uint32_t init[11] {
        count,         0, first, 0, 0, 0, std::uint32_t (fibres.size ()), 0,
        first + count, 0, 0
      };
      if (!m_chips) {
        m_chip_counts =
          device.create_buffer ({ .size = chip_counts * sizeof (std::uint32_t),
                                  .usage = buffer_storage_write,
                                  .label = "scree counts" });
        m_chips = device.create_buffer ({ .size = chip_lanes * 16u,
                                          .usage = buffer_storage_write,
                                          .label = "stone chips" });
        m_chip_arguments = device.create_buffer (
          { .size = sizeof init,
            .usage = buffer_storage_write | buffer_indirect,
            .label = "stone chip draw" });
      }
      if (m_frame.params ().contact_view != render::ContactView::off) {
        std::array<std::uint32_t, chip_counts> bins {};
        std::copy (chip_layout.begin (), chip_layout.end (), bins.begin ());
        device.copy_to_buffer (
          m_chip_counts,
          0,
          device.upload (std::span<const std::uint32_t> (bins)));
      }
      device.copy_to_buffer (
        m_chip_arguments,
        0,
        device.upload (std::span<const std::uint32_t> (init)));
    }
    block.mode = { shadow ? 1.0f : 0.0f,
                   m_streaming ? 1.0f : 0.0f,
                   float (chip_limit),
                   m_streaming ? meters_value (render::boulder_reach) : 0.f };
    Transient& uniforms = shadow ? m_shadow_block : m_block;
    uniforms = device.allocate (sizeof block);
    std::memcpy (uniforms.data, &block, sizeof block);
    const DrawIndexedIndirectArgs reset[hull_levels] = { { 60, 0, 0, 0, 0 },
                                                         { 240, 0, 1020, 0, 0 },
                                                         { 960, 0, 60, 0, 0 } };
    const Buffer arguments = shadow ? m_shadow_arguments : m_arguments;
    device.copy_to_buffer (
      arguments,
      0,
      device.upload (std::span<const DrawIndexedIndirectArgs> (reset)));
    if (m_streaming) {
      m_cull_blocks.clear ();
      m_cull_blocks.reserve (m_tile_allocations.size () * 4u);
      m_near_blocks.clear ();
      for (const auto& [key, alloc] : m_tile_allocations) {
        m_cull_blocks.insert (
          m_cull_blocks.end (), alloc.ranges.begin (), alloc.ranges.end ());
        if (!shadow && near_tile (key, eye))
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

  void BouldersPass::record_ray_casters () const {
    for (const auto& stone : m_window.stones ())
      if (stone.rays)
        m_shadow.record_proxy (*stone.rays,
                               { Mat4::identity (), stone.instance.centre });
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
    const auto ground = terrain.terrain_block (stand, water);
    // The last row scatters the loose stones at the rider's feet. A
    // cut through a meadow may have no parent boulder in its near tiles.
    const auto rows = job.scree_groups + (ground.roads[3] > .5f ? 1u : 0u);
    if (!rows)
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_scree);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, job.uniforms);
    device.set_buffer (2, m_records);
    device.set_buffer (3, m_chips);
    device.set_buffer (4, m_chip_arguments);
    device.set_buffer (5, job.scree_groups ? job.scree_ranges : job.ranges);
    device.set_uniforms (6, ground);
    terrain.bind_roads (7);
    terrain.bind_contacts ();
    const bool contacts =
      m_frame.params ().contact_view != render::ContactView::off;
    shaders::scree::Fan fan {};
    std::copy (chip_layout.begin (), chip_layout.end (), fan.fan_grid.begin ());
    fan.fan_options = { contacts ? 1.f : 0.f,
                        water.levels ? 1.f : 0.f,
                        float (job.scree_groups),
                        terrain.near_ways () ? float (fibre_offset) : 0.f };
    device.set_buffer (9, m_chip_counts);
    device.set_uniforms (10, fan);
    if (contacts)
      terrain.set_scree (m_chip_counts, m_chips);
    device.set_texture (13, water.levels ? water.levels : m_frame.black ());
    device.set_texture (0, terrain.heights ());
    device.set_texture (2, terrain.fine_heights ());
    device.dispatch (64, rows);
    m_chips_visible = true;
  }

  void BouldersPass::draw_boulders (TerrainPass& terrain,
                                    const TerrainWaterInfo& water) {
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
    const bool contacts = terrain.have () && m_frame.params ().contact_view !=
                                               render::ContactView::off;
    device.set_uniforms (6, terrain.terrain_block ({}, water));
    terrain.bind_roads (7);
    terrain.bind_stone_contacts ();
    device.set_texture (
      0, terrain.heights () ? terrain.heights () : m_frame.black ());
    device.set_texture (
      2, terrain.fine_heights () ? terrain.fine_heights () : m_frame.black ());
    device.set_texture (
      7, terrain.ground () ? terrain.ground () : m_frame.white ());
    device.set_texture (13, water.levels ? water.levels : m_frame.black ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    m_frame.bind_world_gi (10, 11, 12, 9);
    for (std::uint32_t level = 0; level < hull_levels; ++level) {
      shaders::boulders::Draw draw {};
      draw.class_ = { float (level * m_class_capacity),
                      0.5f * float (level),
                      contacts && level ? 1.f : 0.f,
                      water.levels ? 1.f : 0.f };
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_arguments,
                                    level * sizeof (DrawIndexedIndirectArgs));
    }
    draw_chips ();
    if (m_chips_visible && terrain.near_ways ()) {
      device.set_pipeline (m_fibres);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_buffer (3, m_chips, 16u * fibre_offset);
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      device.draw_indexed_indirect (
        m_indices, IndexType::uint16, m_chip_arguments, fibre_args);
    }
  }

  void BouldersPass::draw_chips () {
    if (!m_chips_visible)
      return;
    Device& device = m_frame.device ();
    shaders::boulders::Draw draw {};
    const bool contacts =
      m_frame.params ().contact_view != render::ContactView::off;
    draw.class_ = { 0, 2, contacts ? 1.f : 0.f, 0 };
    device.set_uniforms (2, draw);
    device.set_buffer (3, m_chips);
    device.draw_indexed_indirect (
      m_indices, IndexType::uint16, m_chip_arguments);
  }

  void BouldersPass::draw_shadow_cascade (const Transient& caster_block,
                                          bool inset,
                                          Texture ground) {
    if (!m_count || !m_shadow_block.data || !m_indices)
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_shadow_pipeline);
    device.set_buffer (0, caster_block);
    device.set_buffer (1, m_shadow_block);
    device.set_buffer (3, m_records);
    device.set_buffer (4, m_shadow_candidates);
    device.set_buffer (5, m_corners);
    device.set_buffer (6, m_frame.frame_block ());
    device.set_texture (7, ground ? ground : m_frame.white ());
    for (std::uint32_t level = inset ? fine_hull : 0; level < hull_levels;
         ++level) {
      shaders::boulders_shadow::Draw draw {};
      draw.class_[0] = float (level * m_class_capacity);
      draw.class_[1] = 0.5f * float (level);
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_shadow_arguments,
                                    level * sizeof (DrawIndexedIndirectArgs));
    }
    draw_chips ();
  }
}
