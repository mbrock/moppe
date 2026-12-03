// The forest: its trees' records and the stand's rasters splatted from
// them, the cull that sorts the trees into their classes' indirect draws
// for the camera and the sun, the trunks and crowns drawn from those, and
// the leaves drifting down where the crowns have turned.

#include <moppe/nhal/renderer/nhal_renderer_impl.hh>
#include <moppe/parallel.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::nhal {
  namespace detail {
    void NhalRenderer::make_forest_pipelines () {
      const RenderPipelineDesc scene = scene_target ();
      const RenderPipelineDesc caster = shadow_caster ();
      RenderPipelineDesc forest = scene;
      forest.program = &shaders::forest::program;
      forest.vertex = m_shaders.forest[0];
      forest.fragment = m_shaders.forest[1];
      forest.label = "forest";
      m_forest.draw = m_device->create_render_pipeline (forest);
      m_forest.cull =
        m_device->create_compute_pipeline ({ &shaders::forest_cull::program,
                                             m_shaders.forest_cull,
                                             "forest culling" });

      RenderPipelineDesc tree_caster = caster;
      tree_caster.program = &shaders::forest_shadow::program;
      tree_caster.vertex = m_shaders.forest_shadow[0];
      tree_caster.label = "forest shadow";
      m_forest.shadow = m_device->create_render_pipeline (tree_caster);
      RenderPipelineDesc far_tree_caster = caster;
      far_tree_caster.program = &shaders::forest_far_shadow::program;
      far_tree_caster.vertex = m_shaders.forest_far_shadow[0];
      far_tree_caster.cull = Cull::none;
      far_tree_caster.label = "far forest shadow";
      m_forest.far_shadow = m_device->create_render_pipeline (far_tree_caster);
      {
        // The far casters' double cone: six faces up to the top (vertex
        // 0) and six down to the base (1) from the ring (2 to 7).
        std::array<std::uint16_t, far_tree_indices> cone {};
        for (std::uint16_t side = 0; side < 6; ++side) {
          const std::uint16_t a = 2 + side, b = 2 + (side + 1) % 6;
          const std::array<std::uint16_t, 6> faces { 0, a, b, 1, b, a };
          std::copy (faces.begin (), faces.end (), cone.begin () + 6 * side);
        }
        m_forest.far_indices = m_device->create_buffer (
          { .size = sizeof cone, .label = "far tree shadow cone" },
          std::as_bytes (std::span (cone)));
      }
      RenderPipelineDesc leaves = scene;
      leaves.program = &shaders::leaves::program;
      leaves.vertex = m_shaders.leaves[0];
      leaves.fragment = m_shaders.leaves[1];
      leaves.cull = Cull::none;
      leaves.label = "falling leaves";
      m_forest.leaves = m_device->create_render_pipeline (leaves);
    }

    void NhalRenderer::set_forest (
      const render::ForestSetup& setup,
      std::span<const render::ForestInstance> instances) {
      m_sun_shadow.cached_far.reset ();
      for (Buffer* b : { &m_forest.records,
                         &m_forest.classified,
                         &m_forest.candidates,
                         &m_forest.visible,
                         &m_forest.arguments,
                         &m_forest.shadow_candidates[0],
                         &m_forest.shadow_visible[0],
                         &m_forest.shadow_arguments[0],
                         &m_forest.shadow_candidates[1],
                         &m_forest.shadow_visible[1],
                         &m_forest.shadow_arguments[1] })
        if (*b)
          m_device->destroy (*b), *b = {};
      m_forest.count = std::uint32_t (instances.size ());
      m_forest.capacity = {};
      m_forest.scratch_capacity = 0;
      m_forest.slot_of_instance.clear ();
      m_forest.pending_removals.clear ();
      const Vec3 forest_period = extent_value (setup.period);
      const std::vector<float> closure =
        spread_stand (setup, instances, forest_period);
      const auto order = m_forest.grid.build (instances, forest_period);
      if (instances.empty ())
        return;
      m_forest.slot_of_instance.resize (instances.size ());
      // Four rows a tree. The stand closure that decides where a crown
      // starts is read from the splatted canopy over 24 metres.
      std::vector<std::array<float, 4>> rows (instances.size () * 4);
      parallel_for (
        order.size (), 16384, [&] (std::size_t begin, std::size_t end) {
          auto bits = [] (std::uint32_t u) { return std::bit_cast<float> (u); };
          for (std::size_t slot = begin; slot < end; ++slot) {
            const std::uint32_t original = order[slot];
            m_forest.slot_of_instance[original] = std::uint32_t (slot);
            const auto& tree = instances[original];
            const Vec3 root = position_value (tree.root);
            const Vec3 up =
              tree.ground_normal.numerical_value_in (mp_units::one);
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
      m_forest.records = m_device->create_buffer (
        { .size = rows.size () * 16, .label = "forest records" },
        std::as_bytes (std::span (rows)));
      m_forest.candidates =
        m_device->create_buffer ({ .size = 4 * forest_classes,
                                   .usage = buffer_storage_write,
                                   .label = "forest class starts" });
      m_forest.arguments = m_device->create_buffer (
        { .size = forest_classes * sizeof (DrawIndexedIndirectArgs),
          .usage = buffer_storage_write | buffer_indirect,
          .label = "forest draws" });
      for (std::size_t cascade = 0; cascade < 2; ++cascade) {
        m_forest.shadow_candidates[cascade] =
          m_device->create_buffer ({ .size = 4 * forest_classes,
                                     .usage = buffer_storage_write,
                                     .label = "shadow tree class starts" });
        m_forest.shadow_arguments[cascade] = m_device->create_buffer (
          { .size = forest_classes * sizeof (DrawIndexedIndirectArgs),
            .usage = buffer_storage_write | buffer_indirect,
            .label = "shadow tree draws" });
      }

      if (!m_forest.indices) {
        static_assert (forest_species == render::forest_species_count);
        const render::TreeArchetypeLibrary lib =
          render::build_tree_archetypes (forest_variants, forest_tiers);
        for (std::uint32_t c = 0; c < forest_classes; ++c) {
          m_forest.class_first[c] = lib.slices[c].first_index;
          m_forest.class_count[c] = lib.slices[c].index_count;
        }
        m_forest.vertices = m_device->create_buffer (
          { .size = lib.vertices.size () * sizeof (render::TreeArchetypeVertex),
            .label = "forest archetypes" },
          std::as_bytes (std::span (lib.vertices)));
        m_forest.indices = m_device->create_buffer (
          { .size = lib.indices.size () * 2, .label = "forest topology" },
          std::as_bytes (std::span (lib.indices)));
      }
    }

    void NhalRenderer::remove_forest_tree (std::uint32_t instance_index) {
      if (instance_index >= m_forest.slot_of_instance.size ())
        return;
      m_forest.pending_removals.push_back (
        m_forest.slot_of_instance[instance_index]);
      m_sun_shadow.cached_far.reset ();
    }

    std::vector<float> NhalRenderer::spread_stand (
      const render::ForestSetup& setup,
      std::span<const render::ForestInstance> instances,
      const Vec3& period) {
      for (Texture* t : { &m_forest.closure, &m_forest.litter })
        if (*t)
          m_device->destroy (*t), *t = {};
      m_forest.stand_inverse_period = { 0, 0 };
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
      const auto splat_tree =
        [&] (const render::ForestInstance& tree, int row_begin, int row_end) {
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
          const int reach =
            std::max (1, int (std::ceil (2.4f * sigma / min_step)));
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
          const float scale =
            0.70f * 3.14159265f * radius * radius /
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

      // The ground reads a stand, not one tree: blur the closure over a
      // few texels, as Metal reads it from a coarser mip.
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
      m_forest.closure = m_device->create_texture ({ size,
                                                     size,
                                                     Format::rgba8_unorm,
                                                     usage_sampled,
                                                     1,
                                                     "canopy closure" });
      m_device->write_texture (m_forest.closure,
                               std::as_bytes (std::span (bytes)));
      if (setup.litter_size && !setup.litter.empty ()) {
        m_forest.litter = m_device->create_texture ({ setup.litter_size,
                                                      setup.litter_size,
                                                      Format::r8_unorm,
                                                      usage_sampled,
                                                      1,
                                                      "fallen leaves" });
        m_device->write_texture (m_forest.litter, std::as_bytes (setup.litter));
      }
      m_forest.stand_inverse_period = { 1.0f / period[0], 1.0f / period[2] };
      m_terrain.gi_dirty = true;
      m_terrain.cache_dirty = true;
      return stands;
    }

    void NhalRenderer::bind_stand () {
      m_device->set_texture (9, m_forest.closure ? m_forest.closure : m_clear);
      m_device->set_texture (10, m_forest.litter ? m_forest.litter : m_black);
    }

    std::array<float, 4> NhalRenderer::stand_field () const {
      return { m_forest.closure ? 1.0f : 0.0f,
               m_forest.stand_inverse_period[0],
               m_forest.stand_inverse_period[1],
               0 };
    }

    NhalRenderer::ForestCullJob
    NhalRenderer::prepare_tree_cull (const Mat4& view,
                                     const Vec3& eye,
                                     float height,
                                     bool shadow,
                                     std::size_t cascade) {
      ForestCullJob job {};
      if (!m_forest.count)
        return job;
      if (!m_forest.pending_removals.empty () && m_forest.records) {
        const std::array<float, 16> buried {
          0.0f, -100000.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
          0.0f, 0.0f,       0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        };
        for (const std::uint32_t slot : m_forest.pending_removals)
          m_device->copy_to_buffer (
            m_forest.records,
            static_cast<std::uint64_t> (slot) * 64u,
            m_device->upload (std::span<const float> (buried)),
            Stage::compute);
        m_forest.pending_removals.clear ();
      }
      shaders::forest_cull::Forest forest {};
      forest.view = matrix (view);
      forest.eye = lanes (eye);
      forest.world = { m_forest.grid.period ()[0],
                       m_forest.grid.period ()[1],
                       float (m_forest.count),
                       float (m_forest.count) };
      forest.cull = { ForestGrid::row_length (view, 0),
                      ForestGrid::row_length (view, 1),
                      ForestGrid::row_length (view, 3),
                      height };
      const Vec3 view_up (m_frame_values.view_up[0],
                          m_frame_values.view_up[1],
                          m_frame_values.view_up[2]);
      const float pixel =
        shadow ? 0.0f
               : (2.0f * moppe::length (view_up)) / std::max (height, 1.0f);
      forest.mode = { shadow ? 1.0f + float (cascade) : 0.0f, 0, pixel, 0 };
      Transient& block =
        shadow ? m_forest.shadow_block[cascade] : m_forest.block;
      block = m_device->allocate (sizeof forest);
      std::memcpy (block.data, &forest, sizeof forest);

      std::array<DrawIndexedIndirectArgs, forest_classes> reset {};
      for (std::uint32_t c = 0; c < forest_classes; ++c) {
        // The shadow's classes are each species' tier 0.
        const std::uint32_t topology = shadow ? c * forest_tiers : c;
        if (shadow && cascade == render::LocalShadowParams::far)
          reset[c] = { far_tree_indices, 0, 0, 0, 0 };
        else if (topology < forest_classes)
          reset[c] = { m_forest.class_count[topology],
                       0,
                       m_forest.class_first[topology],
                       0,
                       0 };
      }
      const Buffer arguments =
        shadow ? m_forest.shadow_arguments[cascade] : m_forest.arguments;
      constexpr Stage cull_wait = Stage::vertex | Stage::compute | Stage::copy;
      m_device->copy_to_buffer (
        arguments,
        0,
        m_device->upload (std::span<const DrawIndexedIndirectArgs> (reset)),
        cull_wait);

      const auto blocks = m_forest.grid.visible_blocks (
        view,
        eye,
        height,
        shadow,
        moppe::environment ("MOPPE_FOREST_ALL_TILES"));
      const std::size_t v = shadow ? cascade + 1 : 0;
      m_forest.lanes[v] = 64 * blocks.size ();
      // One output per active lane suffices even when all trees survive
      // in one class. Grow in pages to avoid churn as the view moves.
      const std::size_t capacity = std::max<std::size_t> (
        4096, ((m_forest.lanes[v] + 4095) / 4096) * 4096);
      auto reserve = [&] (Buffer& buffer,
                          std::size_t& allocated,
                          std::size_t stride,
                          const char* label) {
        if (capacity <= allocated)
          return;
        if (buffer)
          m_device->destroy (buffer);
        allocated = capacity;
        buffer = m_device->create_buffer ({ .size = capacity * stride,
                                            .usage = buffer_storage_write,
                                            .label = label });
      };
      const Buffer candidates =
        shadow ? m_forest.shadow_candidates[cascade] : m_forest.candidates;
      Buffer& visible =
        shadow ? m_forest.shadow_visible[cascade] : m_forest.visible;
      // Six vec4s (96 bytes) per compacted visible tree instance.
      reserve (visible, m_forest.capacity[v], 96, "visible trees");
      if (blocks.empty ())
        return job;
      reserve (m_forest.classified,
               m_forest.scratch_capacity,
               4,
               "tree classification");
      job.forest = forest;
      job.ranges = m_device->upload (
        std::span<const std::array<std::uint32_t, 2>> (blocks));
      job.candidates = candidates;
      job.visible = visible;
      job.arguments = arguments;
      job.groups = std::uint32_t (blocks.size ());
      job.active = true;
      return job;
    }

    void NhalRenderer::dispatch_tree_cull_pass (const ForestCullJob& job,
                                                int pass) {
      shaders::forest_cull::Forest forest = job.forest;
      forest.mode[1] = float (pass);
      m_device->set_pipeline (m_forest.cull);
      m_device->set_uniforms (1, forest);
      m_device->set_buffer (2, m_forest.records);
      m_device->set_buffer (3, job.candidates);
      m_device->set_buffer (4, job.arguments);
      m_device->set_buffer (5, job.ranges);
      m_device->set_buffer (6, m_forest.classified);
      m_device->set_buffer (7, job.visible);
      m_device->set_uniforms (
        8,
        hzb_block<shaders::forest_cull::HzbInfo> (job.forest.mode[0] < 0.5f));
      m_device->set_buffer (9, m_hzb.pyramid);
      m_device->dispatch (pass == 1 ? 1 : job.groups);
    }

    void NhalRenderer::draw_forest () {
      if (!m_forest.count || !m_forest.visible)
        return;
      open_scene ();
      m_device->set_pipeline (m_forest.draw);
      m_device->set_buffer (0, m_frame_block);
      m_device->set_buffer (1, m_forest.block);
      m_device->set_buffer (3, m_forest.visible);
      m_device->set_buffer (4, m_forest.candidates);
      m_device->set_buffer (5, m_forest.vertices);
      m_device->set_texture (8, m_sun_shadow.map);
      bind_world_gi (10, 11, 12, 9);
      for (std::uint32_t c = 0; c < forest_classes; ++c) {
        shaders::forest::Draw draw {};
        draw.class_ = { float (c), 0, 0, 0 };
        m_device->set_uniforms (2, draw);
        m_device->draw_indexed_indirect (m_forest.indices,
                                         IndexType::uint16,
                                         m_forest.arguments,
                                         c * sizeof (DrawIndexedIndirectArgs));
      }
    }

    void NhalRenderer::draw_falling_leaves () {
      if (!m_terrain.have || !m_forest.litter || m_scene_closed)
        return;
      open_scene ();
      constexpr float cell_metres = 1.2f;
      constexpr int side = 64;
      const Vec3 camera = position_value (m_params.camera_pos);
      const auto& t = m_terrain.params;
      shaders::leaves::Leaves leaves {};
      leaves.window = { std::floor (camera[0] / cell_metres) - side / 2,
                        std::floor (camera[2] / cell_metres) - side / 2,
                        float (side),
                        cell_metres };
      leaves.lattice = {
        1.0f / t.scale[0], 1.0f / t.scale[2], t.scale[1], float (t.width)
      };
      leaves.stand_field = { 1.0f,
                             m_forest.stand_inverse_period[0],
                             m_forest.stand_inverse_period[1],
                             0.5f * side * cell_metres };
      m_device->set_pipeline (m_forest.leaves);
      m_device->set_buffer (0, m_frame_block);
      m_device->set_uniforms (1, leaves);
      m_device->set_texture (0, m_terrain.heights);
      m_device->set_texture (8, m_sun_shadow.map);
      bind_stand ();
      bind_world_gi (11, 12, 13);
      m_device->draw (6, side * side);
    }
  }
}
