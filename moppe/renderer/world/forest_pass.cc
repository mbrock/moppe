// The forest: its trees' records and the stand's rasters splatted from
// them, the cull that sorts the trees into their classes' indirect draws
// for the camera and the sun, the trunks and crowns drawn from those, and
// the leaves drifting down where the crowns have turned.

#include <moppe/environment.hh>
#include <moppe/parallel.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/renderer/world/forest_pass.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace moppe::nhal::world {
  ForestPass::ForestPass (core::FrameContext& frame, core::ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();
    const RenderPipelineDesc caster = core::shadow_caster ();

    RenderPipelineDesc forest = scene;
    forest.program = &shaders::forest::program;
    forest.vertex = s.forest[0];
    forest.fragment = s.forest[1];
    forest.label = "forest";
    m_draw = device.create_render_pipeline (forest);

    m_cull = device.create_compute_pipeline (
      { &shaders::forest_cull::program, s.forest_cull, "forest culling" });

    RenderPipelineDesc tree_caster = caster;
    tree_caster.program = &shaders::forest_shadow::program;
    tree_caster.vertex = s.forest_shadow[0];
    tree_caster.label = "forest shadow";
    m_shadow_pipeline = device.create_render_pipeline (tree_caster);

    RenderPipelineDesc far_tree_caster = caster;
    far_tree_caster.program = &shaders::forest_far_shadow::program;
    far_tree_caster.vertex = s.forest_far_shadow[0];
    far_tree_caster.cull = Cull::none;
    far_tree_caster.label = "far forest shadow";
    m_far_shadow = device.create_render_pipeline (far_tree_caster);

    {
      // The far casters' double cone: six faces up to the top (vertex 0)
      // and six down to the base (1) from the ring (2 to 7).
      std::array<std::uint16_t, far_tree_indices> cone {};
      for (std::uint16_t side = 0; side < 6; ++side) {
        const std::uint16_t a = 2 + side, b = 2 + (side + 1) % 6;
        const std::array<std::uint16_t, 6> faces { 0, a, b, 1, b, a };
        std::copy (faces.begin (), faces.end (), cone.begin () + 6 * side);
      }
      m_far_indices = device.create_buffer (
        { .size = sizeof cone, .label = "far tree shadow cone" },
        std::as_bytes (std::span (cone)));
    }

    RenderPipelineDesc leaves = scene;
    leaves.program = &shaders::leaves::program;
    leaves.vertex = s.leaves[0];
    leaves.fragment = s.leaves[1];
    leaves.cull = Cull::none;
    leaves.label = "falling leaves";
    m_leaves = device.create_render_pipeline (leaves);
  }

  void ForestPass::destroy_forest_buffers () {
    Device& device = m_frame.device ();
    for (Buffer* b : { &m_records,
                       &m_classified,
                       &m_candidates,
                       &m_visible,
                       &m_arguments,
                       &m_shadow_candidates[0],
                       &m_shadow_visible[0],
                       &m_shadow_arguments[0],
                       &m_shadow_candidates[1],
                       &m_shadow_visible[1],
                       &m_shadow_arguments[1] })
      if (*b)
        device.destroy (*b), *b = {};
    m_count = 0;
    m_capacity = {};
    m_scratch_capacity = 0;
    m_slot_of_instance.clear ();
    m_slot_of_tree_id.clear ();
    m_pending_removals.clear ();
    m_pending_uploads.clear ();
    m_tile_allocations.clear ();
    m_free_blocks.clear ();
    m_retired_blocks.clear ();
    m_pool_blocks = 0;
    m_pool_full_logged = false;
  }

  void ForestPass::ensure_draw_resources () {
    Device& device = m_frame.device ();
    if (!m_candidates)
      m_candidates = device.create_buffer ({ .size = 4 * forest_classes,
                                             .usage = buffer_storage_write,
                                             .label = "forest class starts" });
    if (!m_arguments)
      m_arguments = device.create_buffer (
        { .size = forest_classes * sizeof (DrawIndexedIndirectArgs),
          .usage = buffer_storage_write | buffer_indirect,
          .label = "forest draws" });
    for (std::size_t cascade = 0; cascade < 2; ++cascade) {
      if (!m_shadow_candidates[cascade])
        m_shadow_candidates[cascade] =
          device.create_buffer ({ .size = 4 * forest_classes,
                                  .usage = buffer_storage_write,
                                  .label = "shadow tree class starts" });
      if (!m_shadow_arguments[cascade])
        m_shadow_arguments[cascade] = device.create_buffer (
          { .size = forest_classes * sizeof (DrawIndexedIndirectArgs),
            .usage = buffer_storage_write | buffer_indirect,
            .label = "shadow tree draws" });
    }
    if (!m_indices) {
      static_assert (forest_species == render::forest_species_count);
      const render::TreeArchetypeLibrary lib =
        render::build_tree_archetypes (forest_variants, forest_tiers);
      for (std::uint32_t c = 0; c < forest_classes; ++c) {
        m_class_first[c] = lib.slices[c].first_index;
        m_class_count[c] = lib.slices[c].index_count;
      }
      m_vertices = device.create_buffer (
        { .size = lib.vertices.size () * sizeof (render::TreeArchetypeVertex),
          .label = "forest archetypes" },
        std::as_bytes (std::span (lib.vertices)));
      m_indices = device.create_buffer (
        { .size = lib.indices.size () * 2, .label = "forest topology" },
        std::as_bytes (std::span (lib.indices)));
    }
  }

  float ForestPass::sample_stand_closure (const Vec3& root,
                                          float fallback) const {
    if (m_closure_r.empty () || m_closure_size == 0 ||
        m_stand_inverse_period[0] <= 0.0f || m_stand_inverse_period[1] <= 0.0f)
      return fallback;
    const float size = float (m_closure_size);
    float gx = root[0] * m_stand_inverse_period[0] * size - 0.5f;
    float gz = root[2] * m_stand_inverse_period[1] * size - 0.5f;
    gx -= std::floor (gx / size) * size;
    gz -= std::floor (gz / size) * size;
    const auto x0 = std::uint32_t (gx) % m_closure_size;
    const auto z0 = std::uint32_t (gz) % m_closure_size;
    const std::uint32_t x1 = (x0 + 1) % m_closure_size;
    const std::uint32_t z1 = (z0 + 1) % m_closure_size;
    const float fx = gx - std::floor (gx);
    const float fz = gz - std::floor (gz);
    const auto at = [&] (std::uint32_t x, std::uint32_t z) {
      return float (m_closure_r[std::size_t (z) * m_closure_size + x]) / 255.0f;
    };
    const float a = at (x0, z0) * (1.0f - fx) + at (x1, z0) * fx;
    const float b = at (x0, z1) * (1.0f - fx) + at (x1, z1) * fx;
    return a * (1.0f - fz) + b * fz;
  }

  bool ForestPass::set_stand (const render::ForestStandSetup& setup) {
    Device& device = m_frame.device ();
    for (Texture* t : { &m_closure, &m_litter })
      if (*t)
        device.destroy (*t), *t = {};
    m_closure_r.clear ();
    m_closure_size = 0;
    m_stand_inverse_period = { 0, 0 };
    const Vec3 period = extent_value (setup.period);
    if (period[0] <= 0.0f || period[2] <= 0.0f)
      return true;
    if (setup.closure_size &&
        setup.closure_rgba.size () ==
          std::size_t (setup.closure_size) * setup.closure_size * 4) {
      m_closure = device.create_texture ({ setup.closure_size,
                                           setup.closure_size,
                                           Format::rgba8_unorm,
                                           usage_sampled,
                                           1,
                                           "canopy closure" });
      device.write_texture (m_closure, std::as_bytes (setup.closure_rgba));
      const std::size_t count =
        std::size_t (setup.closure_size) * setup.closure_size;
      m_closure_r.resize (count);
      for (std::size_t i = 0; i < count; ++i)
        m_closure_r[i] = setup.closure_rgba[i * 4];
      m_closure_size = setup.closure_size;
    }
    if (setup.litter_size &&
        setup.litter.size () ==
          std::size_t (setup.litter_size) * setup.litter_size) {
      m_litter = device.create_texture ({ setup.litter_size,
                                          setup.litter_size,
                                          Format::r8_unorm,
                                          usage_sampled,
                                          1,
                                          "fallen leaves" });
      device.write_texture (m_litter, std::as_bytes (setup.litter));
    }
    m_stand_inverse_period = { 1.0f / period[0], 1.0f / period[2] };
    return true;
  }

  void ForestPass::begin_forest_tiles (spatial_extent_t period,
                                       int tiles_x,
                                       int tiles_z) {
    Device& device = m_frame.device ();
    destroy_forest_buffers ();
    m_streaming = true;
    const Vec3 p = extent_value (period);
    m_grid.init_streaming (p, tiles_x, tiles_z);
    if (p[0] <= 0.0f || p[2] <= 0.0f)
      return;
    // Fixed upper bound: 8192 blocks * 64 trees * 64 B = 32 MiB VRAM across
    // any world extent (10 km, 40 km, 100 km+). Small test worlds size down.
    constexpr std::uint32_t max_pool_blocks = 8192u;
    const double area_km2 = (double (p[0]) * double (p[2])) / 1e6;
    const auto estimated =
      std::uint32_t (std::ceil (std::max (1.0, area_km2) * 400.0));
    m_pool_blocks = std::clamp (estimated, 256u, max_pool_blocks);
    m_records =
      device.create_buffer ({ .size = std::uint64_t (m_pool_blocks) * 64u * 64u,
                              .label = "forest records pool" });
    m_free_blocks.resize (m_pool_blocks);
    for (std::uint32_t i = 0; i < m_pool_blocks; ++i)
      m_free_blocks[i] = m_pool_blocks - 1u - i;
    ensure_draw_resources ();
  }

  void ForestPass::set_forest_tile (
    int tx, int tz, std::span<const render::ForestInstance> instances) {
    if (!m_streaming || !m_records)
      return;
    const auto& dims = m_grid.dimensions ();
    const int wx = terrain::wrap_index (tx, dims[0]);
    const int wz = terrain::wrap_index (tz, dims[1]);
    evict_forest_tile (wx, wz);
    if (instances.empty ())
      return;
    const std::uint32_t count = std::uint32_t (instances.size ());
    const std::uint32_t blocks_needed = (count + 63u) / 64u;
    if (m_free_blocks.size () < blocks_needed) {
      if (!m_pool_full_logged) {
        m_pool_full_logged = true;
        std::fprintf (stderr,
                      "moppe: forest pool full (%u blocks); deferring tile\n",
                      m_pool_blocks);
      }
      return;
    }
    PendingTileUpload upload;
    upload.key = tile_key (wx, wz);
    upload.tx = wx;
    upload.tz = wz;
    upload.count = count;
    upload.low = std::numeric_limits<float>::max ();
    upload.high = -upload.low;
    upload.blocks.resize (blocks_needed);
    for (std::uint32_t b = 0; b < blocks_needed; ++b) {
      upload.blocks[b] = m_free_blocks.back ();
      m_free_blocks.pop_back ();
    }
    upload.tree_ids.resize (count);
    upload.rows.resize (std::size_t (count) * 4u);
    auto bits = [] (std::uint32_t u) { return std::bit_cast<float> (u); };
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto& tree = instances[i];
      const Vec3 root = position_value (tree.root);
      const Vec3 up = tree.ground_normal.numerical_value_in (mp_units::one);
      const float height = meters_value (tree.height);
      const float crown = meters_value (tree.crown_radius);
      const float cover = tree.canopy_cover.numerical_value_in (mp_units::one);
      const float stand = sample_stand_closure (root, cover);
      const float centre = root[1] + 0.52f * height;
      upload.low = std::min (upload.low, centre);
      upload.high = std::max (upload.high, centre);
      upload.bound = std::max (upload.bound, 0.55f * height + 1.4f * crown);
      upload.crown = std::max (upload.crown, crown);
      const std::uint32_t id = tree.id ? tree.id : tree.seed;
      upload.tree_ids[i] = id;
      std::array<float, 4>* dst = upload.rows.data () + std::size_t (i) * 4u;
      dst[0] = { root[0], root[1], root[2], height };
      dst[1] = { up[0], up[1], up[2], crown };
      dst[2] = { cover,
                 tree.moisture.numerical_value_in (mp_units::one),
                 stand,
                 tree.autumn.numerical_value_in (mp_units::one) };
      dst[3] = { bits (tree.seed),
                 bits (std::uint32_t (tree.species)),
                 bits (std::uint32_t (tree.age)),
                 bits (id) };
    }
    m_pending_uploads.push_back (std::move (upload));
  }

  void ForestPass::evict_forest_tile (int tx, int tz) {
    if (!m_streaming)
      return;
    const auto& dims = m_grid.dimensions ();
    const int wx = terrain::wrap_index (tx, dims[0]);
    const int wz = terrain::wrap_index (tz, dims[1]);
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
    for (const std::uint32_t id : alloc->second.tree_ids)
      m_slot_of_tree_id.erase (id);
    // Keep retired blocks untouched until every in-flight frame finishes.
    const std::uint64_t ready = m_frame_serial + 4u;
    for (const std::uint32_t block : alloc->second.blocks)
      m_retired_blocks.push_back ({ ready, block });
    m_tile_allocations.erase (alloc);
    m_grid.evict_tile (wx, wz);
    m_count = m_grid.resident_tree_count ();
  }

  bool ForestPass::begin_frame () {
    ++m_frame_serial;
    while (!m_retired_blocks.empty () &&
           m_retired_blocks.front ().ready_frame <= m_frame_serial) {
      m_free_blocks.push_back (m_retired_blocks.front ().block);
      m_retired_blocks.pop_front ();
    }
    bool uploaded = false;
    if (m_streaming && m_records && !m_pending_uploads.empty ()) {
      Device& device = m_frame.device ();
      // Cap transient arena usage well inside the 16 MiB per-frame arena.
      constexpr std::size_t max_bytes_per_frame = 8u << 20;
      std::size_t bytes_sent = 0;
      while (!m_pending_uploads.empty ()) {
        const std::size_t tile_bytes =
          m_pending_uploads.front ().rows.size () * 16u;
        if (bytes_sent > 0 && bytes_sent + tile_bytes > max_bytes_per_frame)
          break;
        PendingTileUpload upload = std::move (m_pending_uploads.front ());
        m_pending_uploads.pop_front ();
        bytes_sent += tile_bytes;

        std::vector<detail::ForestGrid::Block> ranges;
        ranges.reserve (upload.blocks.size ());
        std::uint32_t offset = 0;
        std::size_t b = 0;
        while (b < upload.blocks.size ()) {
          const std::uint32_t run_start_block = upload.blocks[b];
          const std::uint32_t run_first_tree = offset;
          std::uint32_t run_trees = 0;
          while (b < upload.blocks.size ()) {
            const std::uint32_t blk = upload.blocks[b];
            const std::uint32_t n = std::min (64u, upload.count - offset);
            ranges.push_back ({ blk * 64u, n });
            for (std::uint32_t k = 0; k < n; ++k)
              m_slot_of_tree_id[upload.tree_ids[offset + k]] = blk * 64u + k;
            offset += n;
            run_trees += n;
            ++b;
            // Coalesce consecutive full blocks into one copy_to_buffer call.
            if (n < 64u || b >= upload.blocks.size () ||
                upload.blocks[b] != blk + 1u)
              break;
          }
          const std::span<const std::array<float, 4>> slice (
            upload.rows.data () + std::size_t (run_first_tree) * 4u,
            std::size_t (run_trees) * 4u);
          device.copy_to_buffer (m_records,
                                 std::uint64_t (run_start_block) * 64u * 64u,
                                 device.upload (slice),
                                 Stage::compute);
        }
        m_grid.set_tile (upload.tx,
                         upload.tz,
                         ranges,
                         upload.count,
                         upload.low,
                         upload.high,
                         upload.bound,
                         upload.crown);
        m_tile_allocations[upload.key] = { std::move (upload.blocks),
                                           std::move (upload.tree_ids) };
        uploaded = true;
      }
      m_count = m_grid.resident_tree_count ();
    }
    return uploaded;
  }

  bool
  ForestPass::set_forest (const render::ForestSetup& setup,
                          std::span<const render::ForestInstance> instances) {
    Device& device = m_frame.device ();
    destroy_forest_buffers ();
    m_streaming = false;
    m_closure_r.clear ();
    m_closure_size = 0;
    m_count = std::uint32_t (instances.size ());
    const Vec3 forest_period = extent_value (setup.period);
    bool stand_updated = false;
    const std::vector<float> closure =
      spread_stand (setup, instances, forest_period, stand_updated);
    const auto order = m_grid.build (instances, forest_period);
    if (instances.empty ())
      return stand_updated;
    m_slot_of_instance.resize (instances.size ());
    // Four rows a tree. The stand closure that decides where a crown starts
    // is read from the splatted canopy over 24 metres.
    std::vector<std::array<float, 4>> rows (instances.size () * 4);
    parallel_for (
      order.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        auto bits = [] (std::uint32_t u) { return std::bit_cast<float> (u); };
        for (std::size_t slot = begin; slot < end; ++slot) {
          const std::uint32_t original = order[slot];
          m_slot_of_instance[original] = std::uint32_t (slot);
          const auto& tree = instances[original];
          const Vec3 root = position_value (tree.root);
          const Vec3 up = tree.ground_normal.numerical_value_in (mp_units::one);
          const float cover =
            tree.canopy_cover.numerical_value_in (mp_units::one);
          std::array<float, 4>* dst = rows.data () + slot * 4;
          dst[0] = {
            root[0], root[1], root[2], tree.height.numerical_value_in (u::m)
          };
          dst[1] = {
            up[0], up[1], up[2], tree.crown_radius.numerical_value_in (u::m)
          };
          dst[2] = { cover,
                     tree.moisture.numerical_value_in (mp_units::one),
                     closure.empty () ? cover : closure[original],
                     tree.autumn.numerical_value_in (mp_units::one) };
          dst[3] = { bits (tree.seed),
                     bits (std::uint32_t (tree.species)),
                     bits (std::uint32_t (tree.age)),
                     bits (original) };
        }
      });
    m_records = device.create_buffer (
      { .size = rows.size () * 16, .label = "forest records" },
      std::as_bytes (std::span (rows)));
    ensure_draw_resources ();
    return stand_updated;
  }

  bool ForestPass::remove_forest_tree (std::uint32_t tree_id) {
    if (m_streaming) {
      bool removed = false;
      const auto found = m_slot_of_tree_id.find (tree_id);
      if (found != m_slot_of_tree_id.end ()) {
        m_pending_removals.push_back (found->second);
        m_slot_of_tree_id.erase (found);
        removed = true;
      }
      for (PendingTileUpload& upload : m_pending_uploads) {
        for (std::uint32_t i = 0; i < upload.tree_ids.size (); ++i) {
          if (upload.tree_ids[i] == tree_id) {
            std::array<float, 4>* dst =
              upload.rows.data () + std::size_t (i) * 4u;
            dst[0] = { 0.0f, -100000.0f, 0.0f, 0.0f };
            dst[1] = { 0.0f, 1.0f, 0.0f, 0.0f };
            dst[2] = { 0.0f, 0.0f, 0.0f, 0.0f };
            dst[3] = { 0.0f, 0.0f, 0.0f, 0.0f };
            removed = true;
          }
        }
      }
      return removed;
    }
    if (tree_id >= m_slot_of_instance.size ())
      return false;
    m_pending_removals.push_back (m_slot_of_instance[tree_id]);
    return true;
  }

  std::vector<float>
  ForestPass::spread_stand (const render::ForestSetup& setup,
                            std::span<const render::ForestInstance> instances,
                            const Vec3& period,
                            bool& stand_updated) {
    Device& device = m_frame.device ();
    for (Texture* t : { &m_closure, &m_litter })
      if (*t)
        device.destroy (*t), *t = {};
    m_stand_inverse_period = { 0, 0 };
    if (instances.empty () || period[0] <= 0.0f || period[2] <= 0.0f)
      return {};
    const std::uint32_t size = std::uint32_t (std::clamp (
      std::ceil (std::max (period[0], period[2]) / 3.0f), 256.0f, 1024.0f));
    const float step_x = period[0] / float (size);
    const float step_z = period[2] / float (size);
    const auto wrap = [&] (int v) {
      v %= int (size);
      return v < 0 ? v + int (size) : v;
    };
    std::vector<float> depth (std::size_t (size) * size, 0.0f);
    std::vector<float> opt_depth (depth.size (), 0.0f);
    std::vector<float> height_sum (depth.size (), 0.0f);
    std::vector<float> warmth_sum (depth.size (), 0.0f);
    const float max_step = std::max (step_x, step_z);
    const float min_step = std::min (step_x, step_z);
    const auto splat_tree = [&] (const render::ForestInstance& tree,
                                 int row_begin,
                                 int row_end) {
      const Vec3 root = position_value (tree.root);
      const float radius = tree.crown_radius.numerical_value_in (u::m);
      const float height = tree.height.numerical_value_in (u::m);
      float species_opacity = 0.68f;
      float top_share = 0.90f;
      float warmth = 0.0f;
      switch (tree.species) {
      case render::ForestSpecies::Conifer:
        species_opacity = 0.92f;
        top_share = 0.86f;
        break;
      case render::ForestSpecies::Broadleaf:
        species_opacity = 0.68f;
        top_share = 0.90f;
        warmth = tree.autumn.numerical_value_in (one);
        break;
      case render::ForestSpecies::Pine:
        species_opacity = 0.52f;
        top_share = 0.92f;
        break;
      case render::ForestSpecies::FellBirch:
        species_opacity = 0.45f;
        top_share = 0.82f;
        warmth = tree.autumn.numerical_value_in (one);
        break;
      case render::ForestSpecies::Snag:
        species_opacity = 0.06f;
        top_share = 0.0f;
        break;
      }
      const float crown_top = height * top_share;
      const float sigma = std::max (0.49f * radius, 0.45f * max_step);
      const int reach = std::max (1, int (std::ceil (2.4f * sigma / min_step)));
      const int cx = int (std::floor (root[0] / step_x));
      const int cz = int (std::floor (root[2] / step_z));
      const int span = 2 * reach + 1;
      const float inv_2sigma2 = -0.5f / (sigma * sigma);
      constexpr int stack_cap = 32;
      float wx_stack[stack_cap], wz_stack[stack_cap];
      int xi_stack[stack_cap], zi_stack[stack_cap];
      std::vector<float> wx_heap, wz_heap;
      std::vector<int> xi_heap, zi_heap;
      float* wx = wx_stack;
      float* wz = wz_stack;
      int* xi = xi_stack;
      int* zi = zi_stack;
      if (span > stack_cap) {
        wx_heap.resize (std::size_t (span));
        wz_heap.resize (std::size_t (span));
        xi_heap.resize (std::size_t (span));
        zi_heap.resize (std::size_t (span));
        wx = wx_heap.data ();
        wz = wz_heap.data ();
        xi = xi_heap.data ();
        zi = zi_heap.data ();
      }
      float sum_x = 0.0f;
      for (int k = 0; k < span; ++k) {
        const int x = wrap (cx - reach + k);
        xi[k] = x;
        const float dx = terrain::minimum_image_delta (
          (x + 0.5f) * step_x - root[0], period[0]);
        const float w = std::exp (dx * dx * inv_2sigma2);
        wx[k] = w;
        sum_x += w;
      }
      float sum_z = 0.0f;
      for (int k = 0; k < span; ++k) {
        const int z = wrap (cz - reach + k);
        zi[k] = z;
        const float dz = terrain::minimum_image_delta (
          (z + 0.5f) * step_z - root[2], period[2]);
        const float w = std::exp (dz * dz * inv_2sigma2);
        wz[k] = w;
        sum_z += w;
      }
      const float scale = 0.70f * 3.14159265f * radius * radius /
                          (step_x * step_z * std::max (sum_x * sum_z, 0.0001f));
      for (int kz = 0; kz < span; ++kz) {
        const int z = zi[kz];
        if (z < row_begin || z >= row_end)
          continue;
        const float row_scale = scale * wz[kz];
        const std::size_t row = std::size_t (z) * size;
        for (int kx = 0; kx < span; ++kx) {
          const std::size_t idx = row + std::size_t (xi[kx]);
          const float area_w = row_scale * wx[kx];
          const float opt_w = area_w * species_opacity;
          depth[idx] += area_w;
          opt_depth[idx] += opt_w;
          height_sum[idx] += opt_w * crown_top;
          warmth_sum[idx] += opt_w * warmth;
        }
      }
    };

    const std::size_t bands = std::min (
      parallel_width (), std::max<std::size_t> (1, std::size_t (size) / 16));
    if (bands <= 1 || instances.size () < 4096) {
      for (const render::ForestInstance& tree : instances)
        splat_tree (tree, 0, int (size));
    } else {
      const auto band_of = [&] (int z) {
        return ((std::size_t (z) + 1) * bands - 1) / size;
      };
      std::vector<std::vector<std::vector<std::uint32_t>>> bins (
        bands, std::vector<std::vector<std::uint32_t>> (bands));
      parallel_for (bands, 1, [&] (std::size_t p_begin, std::size_t p_end) {
        for (std::size_t part = p_begin; part < p_end; ++part) {
          const std::size_t i_begin = instances.size () * part / bands;
          const std::size_t i_end = instances.size () * (part + 1) / bands;
          auto& local = bins[part];
          const std::size_t expected = (i_end - i_begin) / bands + 16;
          for (auto& bin : local)
            bin.reserve (expected);
          for (std::size_t i = i_begin; i < i_end; ++i) {
            const render::ForestInstance& tree = instances[i];
            const Vec3 root = position_value (tree.root);
            const float radius = tree.crown_radius.numerical_value_in (u::m);
            const float sigma = std::max (0.49f * radius, 0.45f * max_step);
            const int reach =
              std::max (1, int (std::ceil (2.4f * sigma / min_step)));
            const auto id = std::uint32_t (i);
            if (2 * reach + 1 >= int (size)) {
              for (std::size_t b = 0; b < bands; ++b)
                local[b].push_back (id);
              continue;
            }
            const int cz = int (std::floor (root[2] / step_z));
            const int z0 = wrap (cz - reach);
            const int z1 = wrap (cz + reach);
            const std::size_t b0 = band_of (z0);
            const std::size_t b1 = band_of (z1);
            if (z0 <= z1) {
              for (std::size_t b = b0; b <= b1; ++b)
                local[b].push_back (id);
            } else if (b0 <= b1) {
              for (std::size_t b = 0; b < bands; ++b)
                local[b].push_back (id);
            } else {
              for (std::size_t b = b0; b < bands; ++b)
                local[b].push_back (id);
              for (std::size_t b = 0; b <= b1; ++b)
                local[b].push_back (id);
            }
          }
        }
      });
      parallel_for (bands, 1, [&] (std::size_t b_begin, std::size_t b_end) {
        for (std::size_t b = b_begin; b < b_end; ++b) {
          const int row_begin = int (std::size_t (size) * b / bands);
          const int row_end = int (std::size_t (size) * (b + 1) / bands);
          for (std::size_t part = 0; part < bands; ++part)
            for (std::uint32_t id : bins[part][b])
              splat_tree (instances[id], row_begin, row_end);
        }
      });
    }

    std::vector<float> closure (depth.size ());
    parallel_for (
      depth.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i)
          closure[i] = 1.0f - std::exp (-depth[i]);
      });

    // Each tree's stand: the mean closure over 24 metres around it.
    std::vector<float> stands (instances.size ());
    const int reach_x = std::max (1, int (std::ceil (12.0f / step_x)));
    const int reach_z = std::max (1, int (std::ceil (12.0f / step_z)));
    const int samples = (2 * reach_x + 1) * (2 * reach_z + 1);
    parallel_for (
      instances.size (), 8192, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const Vec3 root = position_value (instances[i].root);
          const int cx = int (std::floor (root[0] / step_x));
          const int cz = int (std::floor (root[2] / step_z));
          float sum = 0;
          for (int z = cz - reach_z; z <= cz + reach_z; ++z) {
            const std::size_t row = std::size_t (wrap (z)) * size;
            for (int x = cx - reach_x; x <= cx + reach_x; ++x)
              sum += closure[row + std::size_t (wrap (x))];
          }
          stands[i] = sum / float (samples);
        }
      });

    // The ground reads a stand, not one tree: blur the closure over a few
    // texels, as Metal reads it from a coarser mip.
    std::vector<float> blurred = closure;
    std::vector<float> temp (blurred.size ());
    for (int pass = 0; pass < 2; ++pass) {
      parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t z = begin; z < end; ++z) {
          const float* src = blurred.data () + z * size;
          float* dst = temp.data () + z * size;
          dst[0] = (src[size - 1] + src[0] + src[1]) / 3.0f;
          for (std::uint32_t x = 1; x + 1 < size; ++x)
            dst[x] = (src[x - 1] + src[x] + src[x + 1]) / 3.0f;
          dst[size - 1] = (src[size - 2] + src[size - 1] + src[0]) / 3.0f;
        }
      });
      parallel_for (size, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t z = begin; z < end; ++z) {
          const std::size_t zp = z == 0 ? size - 1 : z - 1;
          const std::size_t zn = z + 1 == size ? 0 : z + 1;
          const float* s0 = temp.data () + zp * size;
          const float* s1 = temp.data () + z * size;
          const float* s2 = temp.data () + zn * size;
          float* dst = blurred.data () + z * size;
          for (std::uint32_t x = 0; x < size; ++x)
            dst[x] = (s0[x] + s1[x] + s2[x]) / 3.0f;
        }
      });
    }
    // RGBA8 canopy sheet: R blurred stand closure, G crown-top height
    // (0..48 m), B species-weighted optical density, A autumn warmth.
    constexpr float max_canopy_height = 48.0f;
    std::vector<std::uint8_t> bytes (blurred.size () * 4);
    auto pack = [] (float v) {
      return std::uint8_t (std::lround (255.0f * std::clamp (v, 0.0f, 1.0f)));
    };
    parallel_for (
      blurred.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const float od = opt_depth[i];
          const float h =
            od > 1e-4f ? (height_sum[i] / od) / max_canopy_height : 0.0f;
          const float dens = 1.0f - std::exp (-od);
          const float warm = od > 1e-4f ? warmth_sum[i] / od : 0.0f;
          bytes[i * 4 + 0] = pack (blurred[i]);
          bytes[i * 4 + 1] = pack (h);
          bytes[i * 4 + 2] = pack (dens);
          bytes[i * 4 + 3] = pack (warm);
        }
      });
    m_closure = device.create_texture (
      { size, size, Format::rgba8_unorm, usage_sampled, 1, "canopy closure" });
    device.write_texture (m_closure, std::as_bytes (std::span (bytes)));
    if (setup.litter_size && !setup.litter.empty ()) {
      m_litter = device.create_texture ({ setup.litter_size,
                                          setup.litter_size,
                                          Format::r8_unorm,
                                          usage_sampled,
                                          1,
                                          "fallen leaves" });
      device.write_texture (m_litter, std::as_bytes (setup.litter));
    }
    m_stand_inverse_period = { 1.0f / period[0], 1.0f / period[2] };
    stand_updated = true;
    return stands;
  }

  void ForestPass::bind_stand () {
    Device& device = m_frame.device ();
    device.set_texture (9, m_closure ? m_closure : m_frame.clear ());
    device.set_texture (10, m_litter ? m_litter : m_frame.black ());
  }

  TerrainStandInfo ForestPass::stand_info () const {
    return { m_closure, m_litter, m_stand_inverse_period };
  }

  std::array<float, 4> ForestPass::stand_field () const {
    return { m_closure ? 1.0f : 0.0f,
             m_stand_inverse_period[0],
             m_stand_inverse_period[1],
             0 };
  }

  void ForestPass::log_cull_lanes () const {
    if (moppe::environment ("MOPPE_MEMORY_REPORT"))
      std::fprintf (
        stderr,
        "moppe: forest cull lanes: trees=%u camera=%zu near=%zu far=%zu\n",
        m_count,
        m_lanes[0],
        m_lanes[1],
        m_lanes[2]);
  }

  ForestCullJob ForestPass::prepare_cull (const Mat4& view,
                                          const Vec3& eye,
                                          float height,
                                          bool shadow,
                                          std::size_t cascade) {
    ForestCullJob job {};
    if (!m_count)
      return job;
    Device& device = m_frame.device ();
    if (!m_pending_removals.empty () && m_records) {
      const std::array<float, 16> buried {
        0.0f, -100000.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f,       0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
      };
      for (const std::uint32_t slot : m_pending_removals)
        device.copy_to_buffer (m_records,
                               static_cast<std::uint64_t> (slot) * 64u,
                               device.upload (std::span<const float> (buried)),
                               Stage::compute);
      m_pending_removals.clear ();
    }
    shaders::forest_cull::Forest forest {};
    forest.view = core::matrix (view);
    forest.eye = core::lanes (eye);
    forest.world = {
      m_grid.period ()[0], m_grid.period ()[1], float (m_count), float (m_count)
    };
    forest.cull = { core::row_length (view, 0),
                    core::row_length (view, 1),
                    core::row_length (view, 3),
                    height };
    const auto& vu = m_frame.frame_values ().view_up;
    const Vec3 view_up (vu[0], vu[1], vu[2]);
    const float pixel =
      shadow ? 0.0f
             : (2.0f * moppe::length (view_up)) / std::max (height, 1.0f);
    forest.mode = { shadow ? 1.0f + float (cascade) : 0.0f, 0, pixel, 0 };
    Transient& block = shadow ? m_shadow_block[cascade] : m_block;
    block = device.allocate (sizeof forest);
    std::memcpy (block.data, &forest, sizeof forest);

    std::array<DrawIndexedIndirectArgs, forest_classes> reset {};
    for (std::uint32_t c = 0; c < forest_classes; ++c) {
      // The shadow's classes are each species' tier 0.
      const std::uint32_t topology = shadow ? c * forest_tiers : c;
      if (shadow && cascade == render::LocalShadowParams::far)
        reset[c] = { far_tree_indices, 0, 0, 0, 0 };
      else if (topology < forest_classes)
        reset[c] = {
          m_class_count[topology], 0, m_class_first[topology], 0, 0
        };
    }
    const Buffer arguments = shadow ? m_shadow_arguments[cascade] : m_arguments;
    constexpr Stage cull_wait = Stage::vertex | Stage::compute | Stage::copy;
    device.copy_to_buffer (
      arguments,
      0,
      device.upload (std::span<const DrawIndexedIndirectArgs> (reset)),
      cull_wait);

    const auto blocks = m_grid.visible_blocks (
      view, eye, height, shadow, moppe::environment ("MOPPE_FOREST_ALL_TILES"));
    const std::size_t v = shadow ? cascade + 1 : 0;
    m_lanes[v] = 64 * blocks.size ();
    // One output per active lane suffices even when all trees survive in
    // one class. Grow in pages to avoid churn as the view moves.
    const std::size_t capacity =
      std::max<std::size_t> (4096, ((m_lanes[v] + 4095) / 4096) * 4096);
    auto reserve = [&] (Buffer& buffer,
                        std::size_t& allocated,
                        std::size_t stride,
                        const char* label) {
      if (capacity <= allocated)
        return;
      if (buffer)
        device.destroy (buffer);
      allocated = capacity;
      buffer = device.create_buffer ({ .size = capacity * stride,
                                       .usage = buffer_storage_write,
                                       .label = label });
    };
    const Buffer candidates =
      shadow ? m_shadow_candidates[cascade] : m_candidates;
    Buffer& visible = shadow ? m_shadow_visible[cascade] : m_visible;
    // Six vec4s (96 bytes) per compacted visible tree instance.
    reserve (visible, m_capacity[v], 96, "visible trees");
    if (blocks.empty ())
      return job;
    reserve (m_classified, m_scratch_capacity, 4, "tree classification");
    job.forest = forest;
    job.ranges =
      device.upload (std::span<const std::array<std::uint32_t, 2>> (blocks));
    job.candidates = candidates;
    job.visible = visible;
    job.arguments = arguments;
    job.groups = std::uint32_t (blocks.size ());
    job.active = true;
    return job;
  }

  void ForestPass::dispatch_cull_pass (const ForestCullJob& job, int pass) {
    Device& device = m_frame.device ();
    shaders::forest_cull::Forest forest = job.forest;
    forest.mode[1] = float (pass);
    device.set_pipeline (m_cull);
    device.set_uniforms (1, forest);
    device.set_buffer (2, m_records);
    device.set_buffer (3, job.candidates);
    device.set_buffer (4, job.arguments);
    device.set_buffer (5, job.ranges);
    device.set_buffer (6, m_classified);
    device.set_buffer (7, job.visible);
    device.set_uniforms (8,
                         m_frame.hzb_block<shaders::forest_cull::HzbInfo> (
                           job.forest.mode[0] < 0.5f));
    device.set_buffer (9, m_frame.hzb_pyramid ());
    device.dispatch (pass == 1 ? 1 : job.groups);
  }

  void ForestPass::draw_forest () {
    if (!m_count || !m_visible)
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_draw);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_buffer (1, m_block);
    device.set_buffer (3, m_visible);
    device.set_buffer (4, m_candidates);
    device.set_buffer (5, m_vertices);
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_world_gi (10, 11, 12, 9);
    for (std::uint32_t c = 0; c < forest_classes; ++c) {
      shaders::forest::Draw draw {};
      draw.class_ = { float (c), 0, 0, 0 };
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_arguments,
                                    c * sizeof (DrawIndexedIndirectArgs));
    }
  }

  void ForestPass::draw_shadow_cascade (std::size_t index,
                                        const Transient& caster_block) {
    if (!m_count || !m_shadow_visible[index])
      return;
    Device& device = m_frame.device ();
    const bool far = index == render::LocalShadowParams::far;
    device.set_pipeline (far ? m_far_shadow : m_shadow_pipeline);
    device.set_buffer (0, caster_block);
    device.set_buffer (1, m_shadow_block[index]);
    device.set_buffer (3, m_shadow_visible[index]);
    device.set_buffer (4, m_shadow_candidates[index]);
    if (!far)
      device.set_buffer (5, m_vertices);
    for (std::uint32_t cls = 0; cls < forest_shadow_classes; ++cls) {
      shaders::forest_shadow::Draw draw {};
      draw.class_ = { float (cls), 0, 0, 0 };
      device.set_uniforms (2, draw);
      device.draw_indexed_indirect (far ? m_far_indices : m_indices,
                                    IndexType::uint16,
                                    m_shadow_arguments[index],
                                    cls * sizeof (DrawIndexedIndirectArgs));
    }
  }

  void ForestPass::draw_falling_leaves (const TerrainPass& terrain) {
    if (!terrain.have () || !m_litter || m_frame.scene_closed ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    constexpr float cell_metres = 1.2f;
    constexpr int side = 64;
    const Vec3 camera = position_value (m_frame.params ().camera_pos);
    const auto& t = terrain.params ();
    shaders::leaves::Leaves leaves {};
    leaves.window = { std::floor (camera[0] / cell_metres) - side / 2,
                      std::floor (camera[2] / cell_metres) - side / 2,
                      float (side),
                      cell_metres };
    leaves.lattice = {
      1.0f / t.scale[0], 1.0f / t.scale[2], t.scale[1], float (t.width)
    };
    leaves.stand_field = { 1.0f,
                           m_stand_inverse_period[0],
                           m_stand_inverse_period[1],
                           0.5f * side * cell_metres };
    device.set_pipeline (m_leaves);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, leaves);
    device.set_texture (0, terrain.heights ());
    device.set_texture (8, m_shadow.map ());
    bind_stand ();
    m_frame.bind_world_gi (11, 12, 13);
    device.draw (6, side * side);
  }
}
