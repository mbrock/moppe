// The terrain: its heights and normals, its material sheets, the roads'
// segments, its toroidal material cache and horizon GI, and its chunks
// drawn at the levels the game's culling chose, with road ribbons laid
// again over them near the camera.

#include <moppe/environment.hh>
#include <moppe/nhal/shader_units.hh>
#include <moppe/parallel.hh>
#include <moppe/render/ground_detail.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/world/contact_grid.hh>
#include <moppe/renderer/world/field_texture.hh>
#include <moppe/renderer/world/road_buckets.hh>
#include <moppe/renderer/world/scatter_grid.hh>
#include <moppe/renderer/world/terrain_pass.hh>
#include <moppe/renderer/world/terrain_shadow.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <ranges>
#include <string_view>
#include <utility>

namespace moppe::nhal::world {
  static_assert (sizeof (core::FrameBlock) == sizeof (shaders::terrain::Frame));

  namespace {
    constexpr std::uint32_t terrain_gi_size = 1024;
    constexpr auto road_words = terrain::RoadSurface::words_per_segment;

    // A row carries the sample origin and the translation of this
    // periodic copy. Only a full batch or the end of a run submits a
    // draw. The frame arena owns the uploaded prefix until GPU completion.
    class TerrainBatch {
    public:
      using Origin = std::array<float, 4>;

      TerrainBatch (Device& device, Buffer indices, std::uint32_t count)
          : m_device (device), m_indices (indices), m_count (count) {}

      void append (Origin origin) {
        m_origins[m_size++] = origin;
        if (m_size == m_origins.size ())
          flush ();
      }

      void flush () {
        if (!m_size)
          return;
        const std::span<const Origin> rows (m_origins.data (), m_size);
        m_device.set_buffer (6, m_device.upload (rows));
        m_device.draw_indexed (m_indices, IndexType::uint32, m_count, m_size);
        m_size = 0;
      }

    private:
      Device& m_device;
      Buffer m_indices;
      std::uint32_t m_count, m_size = 0;
      std::array<Origin, 128> m_origins;
    };

    plan_extent_t terrain_period (const render::TerrainParams& t) {
      return plan_extent (t.width * t.scale[0] * u::m,
                          t.height * t.scale[2] * u::m);
    }

    int cell_index (meters_t at, meters_t step) {
      return int (std::floor ((at / step).numerical_value_in (one)));
    }

    meters_t ribbon_reach (meters_t cell_spacing) {
      return std::min (110.0f * u::m, cell_spacing * 50);
    }
  }

  TerrainPass::TerrainPass (core::FrameContext& frame, core::ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();
    const RenderPipelineDesc caster = core::shadow_caster ();

    RenderPipelineDesc terrain = scene;
    terrain.topology = Topology::triangle_strip;
    RenderPipelineDesc ribbon = terrain;
    // The material path is fixed before startup. Compiling both families
    // cost several extra seconds on Xbox, even on a warm launch.
    if (use_terrain_cache ()) {
      terrain.program = &shaders::terrain::program;
      terrain.vertex = s.terrain[0];
      terrain.fragment = s.terrain[1];
      m_draw = m_frame.scene_pipeline (terrain);

      RenderPipelineDesc terrain_far = terrain;
      terrain_far.program = &shaders::terrain_far::program;
      terrain_far.vertex = s.terrain_far[0];
      terrain_far.fragment = s.terrain_far[1];
      terrain_far.label = "terrain far";
      m_draw_far = m_frame.scene_pipeline (terrain_far);

      terrain.program = &shaders::terrain_portal::program;
      terrain.vertex = s.terrain_portal[0];
      terrain.fragment = s.terrain_portal[1];
      terrain.label = "terrain portal";
      m_portal = m_frame.scene_pipeline (terrain);

      terrain_far.program = &shaders::terrain_far_portal::program;
      terrain_far.vertex = s.terrain_far_portal[0];
      terrain_far.fragment = s.terrain_far_portal[1];
      terrain_far.label = "terrain far portal";
      m_portal_far = m_frame.scene_pipeline (terrain_far);

      ribbon.program = &shaders::road_ribbon::program;
      ribbon.vertex = s.road_ribbon[0];
      ribbon.fragment = s.road_ribbon[1];
      ribbon.label = "road ribbon";
      m_ribbon = m_frame.scene_pipeline (ribbon);

      RenderPipelineDesc bake;
      bake.program = &shaders::terrain_bake::program;
      bake.vertex = s.terrain_bake[0];
      bake.fragment = s.terrain_bake[1];
      bake.color_count = 4;
      bake.color_formats.fill (Format::rgba8_unorm);
      bake.cull = Cull::none;
      bake.depth_write = false;
      bake.label = "terrain material bake";
      m_cache_bake = device.create_render_pipeline (bake);
    } else {
      terrain.program = &shaders::terrain_live::program;
      terrain.vertex = s.terrain_live[0];
      terrain.fragment = s.terrain_live[1];
      terrain.label = "terrain live";
      m_draw = m_frame.scene_pipeline (terrain);

      ribbon.program = &shaders::road_ribbon_live::program;
      ribbon.vertex = s.road_ribbon_live[0];
      ribbon.fragment = s.road_ribbon_live[1];
      ribbon.label = "road ribbon live";
      m_ribbon = m_frame.scene_pipeline (ribbon);
    }

    ribbon.program = use_terrain_cache () ? &shaders::tread::program
                                          : &shaders::tread_live::program;
    ribbon.vertex = use_terrain_cache () ? s.tread[0] : s.tread_live[0];
    ribbon.fragment = use_terrain_cache () ? s.tread[1] : s.tread_live[1];
    ribbon.label = "subdivided tread";
    m_tread = m_frame.scene_pipeline (ribbon);
    m_tread_field = m_tread_loose = m_tread;
    if (use_terrain_cache ()) {
      ribbon.program = &shaders::tread_field::program;
      ribbon.vertex = s.tread_field[0];
      ribbon.fragment = s.tread_field[1];
      ribbon.label = "subdivided field";
      m_tread_field = m_frame.scene_pipeline (ribbon);
      ribbon.program = &shaders::tread_loose::program;
      ribbon.vertex = s.tread_loose[0];
      ribbon.fragment = s.tread_loose[1];
      ribbon.label = "subdivided unsealed road";
      m_tread_loose = m_frame.scene_pipeline (ribbon);
    }
    m_survey = device.create_compute_pipeline (
      { &shaders::tread_survey::program, s.tread_survey, "local survey" });
    m_field_survey = device.create_compute_pipeline (
      { &shaders::field_survey::program, s.field_survey, "pasture survey" });
    RenderPipelineDesc gi;
    gi.program = &shaders::terrain_gi_bake::program;
    gi.vertex = s.terrain_gi_bake[0];
    gi.fragment = s.terrain_gi_bake[1];
    gi.color_count = 3;
    gi.color_formats[0] = Format::rgba8_unorm;
    gi.color_formats[1] = Format::rgba8_unorm;
    gi.color_formats[2] = Format::rgba8_unorm;
    gi.cull = Cull::none;
    gi.depth_write = false;
    gi.label = "terrain gi bake";
    m_gi_bake = device.create_render_pipeline (gi);
    if (NearCanopy::wanted ()) {
      RenderPipelineDesc near = gi;
      near.program = &shaders::near_canopy_bake::program;
      near.vertex = s.near_canopy_bake[0];
      near.fragment = s.near_canopy_bake[1];
      near.color_count = 1;
      near.label = "near canopy bake";
      m_near_bake = device.create_render_pipeline (near);
    }

    RenderPipelineDesc terrain_caster = caster;
    terrain_caster.program = &shaders::terrain_shadow::program;
    terrain_caster.vertex = s.terrain_shadow[0];
    terrain_caster.topology = Topology::triangle_strip;
    terrain_caster.label = "terrain shadow";
    m_shadow_pipeline = device.create_render_pipeline (terrain_caster);
    terrain_caster.program = &shaders::tread_shadow::program;
    terrain_caster.vertex = s.tread_shadow[0];
    terrain_caster.fragment = s.tread_shadow[1];
    terrain_caster.label = "tread shadow";
    m_tread_caster = device.create_render_pipeline (terrain_caster);

    RenderPipelineDesc fine_blit;
    fine_blit.program = &shaders::fine_tile_blit::program;
    fine_blit.vertex = s.fine_tile_blit[0];
    fine_blit.fragment = s.fine_tile_blit[1];
    fine_blit.color_count = 1;
    fine_blit.color_formats[0] = Format::r32_float;
    fine_blit.cull = Cull::none;
    fine_blit.depth_write = false;
    fine_blit.label = "fine terrain tile blit";
    m_fine_blit = device.create_render_pipeline (fine_blit);

    const render::GroundAtlas detail = render::make_ground_atlas ();
    const TextureDesc sheet { render::GroundAtlas::width,
                              render::GroundAtlas::height,
                              Format::rgba8_unorm,
                              usage_sampled,
                              1,
                              "ground detail",
                              render::GroundAtlas::levels };
    m_detail = device.create_texture (sheet);
    core::upload_rgba (device, m_detail, sheet, detail.pixels);
  }

  bool TerrainPass::use_terrain_cache () {
    static const bool disabled = [] {
      const char* v = moppe::environment ("MOPPE_TERRAIN_CACHE");
      return v && std::string_view (v) == "0";
    }();
    return !disabled;
  }

  void
  TerrainPass::set_terrain (const render::TerrainParams& params,
                            std::span<const terrain::SurfaceElevation> heights,
                            std::span<const terrain::TerrainNormal> normals) {
    if (params.width <= 0 || params.height <= 0 ||
        heights.size () <
          std::size_t (params.width) * std::size_t (params.height) ||
        normals.size () <
          std::size_t (params.width) * std::size_t (params.height))
      return;
    Device& device = m_frame.device ();
    m_params = params;
    m_portal_patches.rebuild (m_params, m_road_segments);
    m_snow_window = {};
    m_fine_window = {};
    m_pending_fine_tiles.clear ();
    if (m_fine_heights) {
      device.destroy (m_fine_heights);
      m_fine_heights = {};
    }
    m_fine_initialized = false;
    const std::uint32_t w = params.width, h = params.height;
    for (Texture* t : { &m_heights, &m_normals })
      if (*t)
        device.destroy (*t);
    m_heights = device.create_texture (
      { w, h, Format::r32_float, usage_sampled, 1, "terrain heights" });
    static_assert (sizeof (terrain::SurfaceElevation) == sizeof (float));
    device.write_texture (m_heights, std::as_bytes (heights));
    // Normals: x and z as RG16 snorm; the shader rebuilds y.
    m_normals = device.create_texture (
      { w, h, Format::rg16_snorm, usage_sampled, 1, "terrain normals" });
    spatial::LargeVector<std::int16_t> packed (normals.size () * 2);
    parallel_for (
      normals.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const Vec3 n = normals[i].numerical_value_in (mp_units::one);
          packed[i * 2] =
            std::int16_t (std::clamp (n[0], -1.0f, 1.0f) * 32767.0f);
          packed[i * 2 + 1] =
            std::int16_t (std::clamp (n[2], -1.0f, 1.0f) * 32767.0f);
        }
      });
    device.write_texture (m_normals, std::as_bytes (std::span (packed)));

    // One index buffer per strip width, shared across every LOD.
    if (!m_strips.back ().indices) {
      // Build the largest grid first and reuse its scratch storage.
      // Keep consecutive rows close in the index stream for both
      // terrain and roads. A full-width strip can evict the previous
      // row's road search and fine terrain samples before reuse.
      std::vector<std::uint32_t> indices;
      auto strips = [&] (int rows, int columns, const char* label) {
        constexpr int width = 16;
        const int bands = (columns - 1 + width - 1) / width;
        indices.clear ();
        indices.reserve ((rows - 1) * (2 * (columns - 1) + 3 * bands));
        for (int x0 = 0; x0 + 1 < columns; x0 += width) {
          const int last = std::min (x0 + width, columns - 1);
          for (int row = 0; row + 1 < rows; ++row) {
            for (int x = x0; x <= last; ++x) {
              indices.push_back (std::uint32_t (row * columns + x));
              indices.push_back (std::uint32_t ((row + 1) * columns + x));
            }
            indices.push_back (0xffffffffu);
          }
        }
        const Buffer buffer =
          device.create_buffer ({ .size = indices.size () * 4, .label = label },
                                std::as_bytes (std::span (indices)));
        return std::pair (buffer, std::uint32_t (indices.size ()));
      };
      constexpr int smallest = water_grid (lod_count - 1).quads;
      for (int side = chunk_cells; side >= smallest; side /= 2) {
        const TerrainGrid grid { side, side };
        auto& strip = m_strips[grid.strip ()];
        std::tie (strip.indices, strip.count) =
          strips (grid.row (), grid.row (), "terrain strips");
      }
      for (auto& grid : m_ribbons)
        std::tie (grid.indices, grid.index_count) =
          strips (grid.rows, grid.columns, "road ribbon strips");
      for (unsigned i = 0; i < m_tile_mesh.size (); ++i) {
        const int edge = (1 << i) + 1;
        auto& strip = m_tile_mesh[i];
        std::tie (strip.indices, strip.count) =
          strips (edge, edge, "tread tile");
      }
      m_nodes = device.create_buffer (
        { .size = TreadTiles::controls * 4 * sizeof (TreadTiles::TileWords),
          .usage = buffer_storage_write,
          .label = "tread control vertices" });
    }
    m_have = true;
    m_gi_dirty = true;
    ensure_terrain_gi ();
    m_cache.set_period (terrain_period (params));
    if (use_terrain_cache ())
      ensure_terrain_cache ();
  }

  void TerrainPass::set_terrain_layer (render::Renderer::TerrainLayer layer,
                                       const render::TexturePixels& pixels) {
    Device& device = m_frame.device ();
    spatial::LargeVector<std::byte> scratch;
    spatial::LargeVector<std::byte> downsampled;
    auto sheet = [&] (
                   Texture& texture, const char* label, unsigned limit = 2048) {
      if (texture)
        device.destroy (texture);
      texture = {};
      if (pixels.empty () ||
          pixels.format () != render::PixelFormat::rgba8unorm)
        return;
      const unsigned w = unsigned (pixels.width ());
      const unsigned h = unsigned (pixels.height ());
      const unsigned width = std::min (w, limit);
      const unsigned height = std::min (h, limit);
      const std::size_t raw_bytes = pixels.byte_size ();
      if (w == width && h == height) {
        scratch.resize (raw_bytes);
        pixels.write_into (scratch.data ());
        texture = device.create_texture (
          { width, height, Format::rgba8_unorm, usage_sampled, 1, label });
        device.write_texture (
          texture, std::span<const std::byte> (scratch.data (), raw_bytes));
        return;
      }
      if (w == width * 2 && h == height * 2) {
        scratch.resize (raw_bytes);
        pixels.write_into (scratch.data ());
        const std::size_t out_bytes = std::size_t (width) * height * 4;
        downsampled.resize (out_bytes);
        parallel_for (height, 16, [&] (std::size_t first, std::size_t last) {
          const auto* src = scratch.data ();
          auto* dst = downsampled.data ();
          const std::size_t src_row = std::size_t (w) * 4;
          for (std::size_t z = first; z < last; ++z) {
            const auto* r0 = src + (2 * z) * src_row;
            const auto* r1 = r0 + src_row;
            auto* out = dst + z * width * 4;
            for (std::size_t x = 0; x < width; ++x) {
              const auto* p00 = r0 + x * 8;
              const auto* p01 = p00 + 4;
              const auto* p10 = r1 + x * 8;
              const auto* p11 = p10 + 4;
              auto* to = out + x * 4;
              for (std::size_t c = 0; c < 4; ++c) {
                const unsigned sum = std::to_integer<unsigned> (p00[c]) +
                                     std::to_integer<unsigned> (p01[c]) +
                                     std::to_integer<unsigned> (p10[c]) +
                                     std::to_integer<unsigned> (p11[c]);
                to[c] = std::byte ((sum + 2u) >> 2);
              }
            }
          }
        });
        texture = device.create_texture (
          { width, height, Format::rgba8_unorm, usage_sampled, 1, label });
        device.write_texture (
          texture, std::span<const std::byte> (downsampled.data (), out_bytes));
        return;
      }
      // The ground sheet carries narrow treads and signed shore edges.
      // Preserve their native footprint for grass, snow and the ground.
      texture = detail::field_texture (
        device, pixels, Format::rgba8_unorm, label, limit);
    };
    using enum render::Renderer::TerrainLayer;
    switch (layer) {
    case landscape:
      sheet (m_landscape, "landscape materials");
      break;
    case ground:
      // Preserve the native footprint of narrow treads and signed shores.
      sheet (m_ground,
             "ground materials",
             std::max (pixels.width (), pixels.height ()));
      break;
    case plants:
      sheet (m_plants, "plants");
      break;
    case more_plants:
      sheet (m_more_plants, "more plants");
      break;
    case scars:
      sheet (m_scars, "scars");
      break;
    case bedrock:
      sheet (m_bedrock, "bedrock");
      break;
    }
    mark_cache_dirty ();
  }

  void TerrainPass::set_snow_relief (plan_position_t origin,
                                     meters_t span,
                                     meters_t depth,
                                     int side,
                                     std::span<const std::uint8_t> pixels) {
    if (pixels.empty () || side <= 0 ||
        pixels.size () < std::size_t (side) * std::size_t (side) ||
        !std::isfinite (meters_value (span)) || span <= 0.0f * u::m) {
      m_snow_window = {};
      return;
    }
    Device& device = m_frame.device ();
    const std::uint32_t slots =
      std::max (1u, device.info ().frames_in_flight) + 1u;
    if (m_snow.size () != slots || m_snow_side != std::uint32_t (side)) {
      for (Texture t : m_snow)
        if (t)
          device.destroy (t);
      m_snow.clear ();
      m_snow.reserve (slots);
      for (std::uint32_t i = 0; i < slots; ++i)
        m_snow.push_back (device.create_texture ({ std::uint32_t (side),
                                                   std::uint32_t (side),
                                                   Format::r8_unorm,
                                                   usage_sampled,
                                                   1,
                                                   "packed snow" }));
      m_snow_side = std::uint32_t (side);
      m_snow_slot = 0;
    } else {
      m_snow_slot = (m_snow_slot + 1u) % slots;
    }
    device.write_texture (m_snow[m_snow_slot], std::as_bytes (pixels));
    m_snow_window =
      shaders::terrain::Terrain::pack_snow_window (origin, 1.0f / span, depth);
  }

  void TerrainPass::set_fine_terrain_window (
    const render::Renderer::FineTerrainWindow& window) {
    if (use_terrain_cache ())
      dirty_fine_window (m_cache, m_params, m_fine_window, window);
    retain_fine_tiles (m_pending_fine_tiles, window);
    m_fine_window = window;
  }

  void TerrainPass::mark_fine_tile_dirty (int slot_x, int slot_z) {
    const int side = m_fine_window.window_side;
    const int cells = m_fine_window.tile_coarse_cells;
    if (side <= 0 || cells <= 0 || !use_terrain_cache () ||
        m_params.width < cells || m_params.height < cells)
      return;
    const int tx = fine_slot_tile (
      m_fine_window.origin_tx, slot_x, side, m_params.width / cells);
    const int tz = fine_slot_tile (
      m_fine_window.origin_tz, slot_z, side, m_params.height / cells);
    m_cache.dirty_tile (tx,
                        tz,
                        cells,
                        float (m_params.scale[0]) * u::m,
                        float (m_params.scale[2]) * u::m);
  }

  void TerrainPass::upload_fine_terrain_tile (
    int slot_x,
    int slot_z,
    int tile_side,
    std::span<const terrain::SurfaceElevation> heights) {
    queue_fine_tile (m_pending_fine_tiles, slot_x, slot_z, tile_side, heights);
  }

  void TerrainPass::flush_fine_tiles () {
    if (m_pending_fine_tiles.empty ())
      return;
    Device& device = m_frame.device ();
    const std::uint32_t tile_side =
      static_cast<std::uint32_t> (m_pending_fine_tiles.front ().tile_side);
    const std::uint32_t window_side =
      static_cast<std::uint32_t> (std::max (m_fine_window.window_side, 8));
    const std::uint32_t atlas_side = tile_side * window_side;
    if (!m_fine_heights) {
      m_fine_heights =
        device.create_texture ({ atlas_side,
                                 atlas_side,
                                 Format::r32_float,
                                 usage_render_target | usage_sampled,
                                 1,
                                 "fine terrain heights" });
      m_fine_initialized = false;
    }

    // Pace uploads within the 16 MiB NHAL frame arena (each 256x256 R32F tile
    // uses 256 KiB; 12 tiles = 3 MiB, leaving ample room for scene uniforms).
    constexpr std::size_t max_tiles_per_frame = 12;
    const std::size_t batch =
      std::min (m_pending_fine_tiles.size (), max_tiles_per_frame);

    RenderPassDesc pass;
    pass.label = "fine terrain tile upload";
    pass.color_count = 1;
    pass.colors[0] = { m_fine_heights,
                       m_fine_initialized ? Load::load : Load::clear,
                       Store::store,
                       { 0, 0, 0, 0 } };
    device.begin_render_pass (pass);
    device.set_viewport (0.0f, 0.0f, float (atlas_side), float (atlas_side));
    device.set_pipeline (m_fine_blit);
    std::array<std::array<int, 2>, max_tiles_per_frame> uploaded {};
    for (std::size_t i = 0; i < batch; ++i) {
      const PendingFineTile& tile = m_pending_fine_tiles[i];
      uploaded[i] = { tile.slot_x, tile.slot_z };
      shaders::fine_tile_blit::Blit blit {};
      blit.rect = { float (tile.slot_x * tile.tile_side),
                    float (tile.slot_z * tile.tile_side),
                    float (tile.tile_side),
                    float (atlas_side) };
      device.set_uniforms (0, blit);
      device.set_buffer (1,
                         device.upload (std::span<const float> (tile.heights)));
      device.draw (6);
    }
    device.end_render_pass ();
    m_fine_initialized = true;
    m_pending_fine_tiles.erase (m_pending_fine_tiles.begin (),
                                m_pending_fine_tiles.begin () +
                                  static_cast<std::ptrdiff_t> (batch));
    // Repaint the camera-local material cache rings over the new tiles so
    // macro normals, slopes, cliffs, and snow accumulation pick up their
    // refined detail, without touching the global 1024x1024 map or horizon
    // GI.
    for (std::size_t i = 0; i < batch; ++i)
      mark_fine_tile_dirty (uploaded[i][0], uploaded[i][1]);
  }

  void TerrainPass::set_roads (const render::Renderer::RoadSetup& setup) {
    Device& device = m_frame.device ();
    for (Buffer* b : { &m_road_rows, &m_road_index })
      if (*b)
        device.destroy (*b), *b = {};
    m_road_setup = setup;
    m_road_setup.segment_rows = {};
    m_road_setup.index = {};
    m_road_segments.assign (setup.segment_rows.begin (),
                            setup.segment_rows.end ());
    m_portal_patches.rebuild (m_params, m_road_segments);
    m_road_buckets.assign (setup.index.begin (), setup.index.end ());
    m_ribbon_seen.assign (setup.segment_rows.size () /
                            render::Renderer::RoadSetup::rows_per_segment,
                          0u);
    m_ribbon_stamp = 0;
    m_deck_segments.clear ();
    mark_cache_dirty ();
    if (setup.segment_rows.empty () || setup.index.empty () ||
        setup.buckets_x <= 0 || setup.buckets_z <= 0)
      return;
    // Unlike the bank, the riverbed cannot stand in for a distant road.
    // Keep the surfaced spans in view as far as their supporting meshes.
    const auto directory = 2 * setup.buckets_x * setup.buckets_z;
    for (std::uint32_t s = 0; s < m_ribbon_seen.size (); ++s)
      if (setup.segment_rows[3 * s + 1][3] == 2.f &&
          (setup.index[directory + road_words * s + 2] >> 30))
        m_deck_segments.push_back (s);
    m_road_rows = device.create_buffer (
      { .size = setup.segment_rows.size_bytes (), .label = "road segments" },
      std::as_bytes (setup.segment_rows));
    const auto split = refine_road_buckets (m_params, setup);
    const auto buckets = split.empty () ? setup.index : std::span (split);
    m_road_index = device.create_buffer (
      { .size = buckets.size_bytes (), .label = "road buckets" },
      std::as_bytes (buckets));
  }

  void TerrainPass::clear_chunks () {
    m_chunks.clear ();
  }

  void TerrainPass::mark_gi_dirty () {
    m_gi_dirty = true;
  }

  void TerrainPass::mark_cache_dirty () {
    m_cache.invalidate ();
  }

  void TerrainPass::prepare_contacts (const render::FrameParams& params,
                                      std::span<const LocalStone> stones,
                                      std::span<const RootField> roots) {
    m_contacts =
      contact_grid (m_frame.device (), params, stones, roots, &m_tyre_index);
    // Clear both producers before culling. A treeless bank can have
    // chips alone, a meadow can have shrubs without any rock tiles.
    auto& device = m_frame.device ();
    if (!m_scatter_grid)
      m_scatter_grid = device.create_buffer (
        { .size = ScatterGrid::words * sizeof (std::uint32_t),
          .usage = buffer_storage_write,
          .label = "ground scatter index" });
    const bool active = params.contact_view != render::ContactView::off;
    const bool shrubs = active && params.undergrowth.has_value ();
    const auto count = ScatterGrid::size (active, shrubs);
    const auto clear = device.allocate (count * sizeof (std::uint32_t));
    ScatterGrid::reset (
      { static_cast<std::uint32_t*> (clear.data), count }, active, shrubs);
    device.copy_to_buffer (m_scatter_grid, 0, clear);
    m_scree_chips = {};
    constexpr std::array<std::uint32_t, 4> empty {};
    m_empty_scree = device.upload (std::span<const std::uint32_t> (empty));
  }

  void TerrainPass::bind_contacts () const {
    m_frame.device ().set_buffer (12, m_contacts);
  }

  void TerrainPass::bind_stone_contacts () const {
    bind_contacts ();
    auto& device = m_frame.device ();
    device.set_buffer (13, m_scatter_grid);
    if (m_scree_chips)
      device.set_buffer (14, m_scree_chips);
    else
      device.set_buffer (14, m_empty_scree);
  }

  void TerrainPass::bind_roads (int first) {
    Device& device = m_frame.device ();
    if (!m_no_roads) {
      // Even an empty road-point lookup reads segment zero's mitres.
      using Road = render::Renderer::RoadSetup;
      const std::array<std::array<float, 4>, Road::rows_per_segment> none {};
      m_no_roads =
        device.create_buffer ({ .size = sizeof (none), .label = "no roads" },
                              std::as_bytes (std::span (none)));
    }
    device.set_buffer (first, m_road_rows ? m_road_rows : m_no_roads);
    device.set_buffer (first + 1, m_road_index ? m_road_index : m_no_roads);
  }

  void TerrainPass::ensure_terrain_cache () {
    if (m_cache_atlas[0])
      return;
    Device& device = m_frame.device ();
    const std::array<Format, 4> formats {
      Format::rgba8_unorm,
      Format::rgba8_unorm,
      Format::rgba8_unorm,
      Format::rgba8_unorm,
    };
    const std::array<const char*, 4> labels {
      "terrain cache albedo",
      "terrain cache slope",
      "terrain cache normal",
      "terrain cache grain",
    };
    for (std::size_t i = 0; i < formats.size (); ++i)
      m_cache_atlas[i] =
        device.create_texture ({ MaterialCache::atlas_width,
                                 MaterialCache::atlas_height,
                                 formats[i],
                                 usage_render_target | usage_sampled,
                                 1,
                                 labels[i] });
  }

  void TerrainPass::ensure_terrain_gi () {
    if (m_sky_gi)
      return;
    Device& device = m_frame.device ();
    const auto make = [&] (const char* label) {
      return device.create_texture ({ terrain_gi_size,
                                      terrain_gi_size,
                                      Format::rgba8_unorm,
                                      usage_render_target | usage_sampled,
                                      1,
                                      label });
    };
    m_sky_gi = make ("terrain sky gi");
    m_horizon_a = make ("terrain horizon a");
    m_horizon_b = make ("terrain horizon b");
  }

  void TerrainPass::update_gi (Texture canopy_closure) {
    Device& device = m_frame.device ();
    const auto revision = device.pipeline_revision (m_gi_bake);
    if (std::exchange (m_gi_revision, revision) != revision)
      mark_gi_dirty ();
    if (!m_have || !m_gi_dirty) {
      bake_near_canopy ();
      return;
    }
    ensure_terrain_gi ();
    m_frame.pause_dynamic_resolution ();
    const auto& p = m_params;
    const meters_t r_start =
      std::max ({ 1e-3f, p.scale[0], p.scale[2] }) * u::m;
    const plan_extent_t period = terrain_period (p);
    const meters_t period_min = std::min (x_of (period), z_of (period));
    const meters_t r_end = std::max (r_start * 2.0f, 0.42f * period_min);
    constexpr int steps = 48;
    const scale_factor_t r_ratio =
      std::pow ((r_end / r_start).numerical_value_in (one),
                1.0f / float (steps - 1)) *
      scale_factor[one];
    shaders::terrain_gi_bake::GiBake bake {};
    bake.dims = { float (p.width), float (p.height), p.scale[0], p.scale[2] };
    bake.params = { p.scale[1],
                    meters_value (r_start),
                    r_ratio.numerical_value_in (one),
                    float (terrain_gi_size) };
    bake.canopy = { 48.0f, canopy_closure ? 1.0f : 0.0f, 0.0f, 0.0f };
    RenderPassDesc pass;
    pass.label = "terrain gi bake";
    pass.color_count = 3;
    pass.colors[0] = { m_sky_gi, Load::discard, Store::store };
    pass.colors[1] = { m_horizon_a, Load::discard, Store::store };
    pass.colors[2] = { m_horizon_b, Load::discard, Store::store };
    device.begin_render_pass (pass);
    device.set_viewport (
      0.0f, 0.0f, float (terrain_gi_size), float (terrain_gi_size));
    device.set_pipeline (m_gi_bake);
    device.set_uniforms (0, bake);
    device.set_texture (0, m_heights);
    device.set_texture (1, canopy_closure ? canopy_closure : m_frame.clear ());
    device.draw (3);
    device.end_render_pass ();
    m_gi_dirty = false;
    m_near_dirty = m_near_canopy != nullptr;
    bake_near_canopy ();
  }

  void TerrainPass::follow_canopy (NearCanopy* canopy, const position_t& eye) {
    m_near_canopy = m_have ? canopy : nullptr;
    if (m_near_canopy && m_near_canopy->follow (eye, terrain_period (m_params)))
      m_near_dirty = true;
  }

  void TerrainPass::bake_near_canopy () {
    if (!m_near_canopy || !m_sky_gi)
      return;
    Device& device = m_frame.device ();
    const auto revision = device.pipeline_revision (m_near_bake);
    if (std::exchange (m_near_revision, revision) == revision && !m_near_dirty)
      return;
    constexpr auto side = std::uint32_t (NearCanopy::side);
    if (!m_near_sky) {
      m_near_sky = device.create_texture ({ terrain_gi_size,
                                            terrain_gi_size + side,
                                            Format::rgba8_unorm,
                                            usage_render_target | usage_sampled,
                                            1,
                                            "near canopy sky" });
      for (auto& foliage : m_foliage)
        foliage = device.create_texture ({ side,
                                           side,
                                           Format::rgba8_unorm,
                                           usage_sampled,
                                           1,
                                           "near canopy foliage" });
    }
    m_foliage_turn = (m_foliage_turn + 1) % m_foliage.size ();
    const Texture foliage = m_foliage[m_foliage_turn];
    device.write_texture (foliage, std::as_bytes (m_near_canopy->cells ()));

    const plan_extent_t period = terrain_period (m_params);
    const plan_position_t corner = m_near_canopy->corner ();
    shaders::near_canopy_bake::NearBake bake {};
    bake.region = { meters_value (x_of (corner)),
                    meters_value (z_of (corner)),
                    1.0f / meters_value (x_of (period)),
                    1.0f / meters_value (z_of (period)) };
    RenderPassDesc pass;
    pass.label = "near canopy bake";
    pass.color_count = 1;
    pass.colors[0] = { m_near_sky, Load::discard, Store::store };
    device.begin_render_pass (pass);
    device.set_viewport (
      0.0f, 0.0f, float (terrain_gi_size), float (terrain_gi_size + side));
    device.set_pipeline (m_near_bake);
    device.set_uniforms (0, bake);
    device.set_texture (0, m_sky_gi);
    device.set_texture (1, m_horizon_a);
    device.set_texture (2, m_horizon_b);
    device.set_texture (3, foliage);
    device.draw (3);
    device.end_render_pass ();
    m_near_dirty = false;
  }

  core::GroundLight TerrainPass::bounce_ground () {
    using Field = core::GroundLight;
    if (!m_have || !m_cache_atlas[0] || m_frame.scene_closed ())
      return {};
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    if (!m_bounce) {
      RenderPipelineDesc d;
      d.program = &shaders::bounce_ground::program;
      d.vertex = m_frame.shaders ().bounce_ground[0];
      d.fragment = m_frame.shaders ().bounce_ground[1];
      d.color_formats[0] = Format::rgba16_float;
      d.label = "ground radiance";
      m_bounce = device.create_render_pipeline (d);
      m_ground_light = device.create_texture ({
        Field::side,
        Field::side,
        Format::rgba16_float,
        usage_render_target | usage_sampled,
        1,
        "ground radiance and height",
      });
    }
    const auto snap = [] (meters_t at) {
      return std::floor ((at / Field::cell).numerical_value_in (one)) *
               Field::cell -
             Field::span / 2.f;
    };
    const position_t eye = m_frame.params ().camera_pos;
    Field field { .field = m_ground_light,
                  .origin =
                    plan_position (snap (x_of (eye)), snap (z_of (eye))) };
    shaders::bounce_ground::GroundLight settings {};
    field.describe (settings);
    RenderPassDesc pass;
    pass.label = "ground radiance";
    pass.color_count = 1;
    pass.colors[0] = { m_ground_light, Load::discard, Store::store };
    device.begin_render_pass (pass);
    device.set_viewport (0, 0, float (Field::side), float (Field::side));
    device.set_pipeline (m_bounce);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_block ({}, {}));
    device.set_uniforms (2, settings);
    device.set_uniforms (5, terrain_cache_block ());
    device.set_texture (0, m_heights);
    device.set_texture (2, fine_heights ());
    device.set_texture (4, m_cache_atlas[0]);
    device.set_texture (5, m_cache_atlas[1]);
    device.set_texture (6, m_cache_atlas[2]);
    device.set_texture (8, m_shadow.map ());
    device.set_texture (9, m_cache_atlas[3]);
    m_frame.bind_cloud_shade (10);
    m_frame.bind_lights ();
    device.draw (3);
    device.end_render_pass ();
    return field;
  }

  void TerrainPass::update_cache (const TerrainStandInfo& stand,
                                  const TerrainWaterInfo& water) {
    if (!m_have || !use_terrain_cache ())
      return;
    ensure_terrain_cache ();
    Device& device = m_frame.device ();
    const auto [strips, cold_fill] =
      m_cache.update (plan (m_frame.params ().camera_pos),
                      device.pipeline_revision (m_cache_bake));
    if (strips.empty ())
      return;

    if (cold_fill)
      m_frame.pause_dynamic_resolution ();

    const Load load = cold_fill ? Load::discard : Load::load;
    RenderPassDesc pass;
    pass.label = "terrain material cache";
    pass.color_count = 4;
    for (std::size_t i = 0; i < 4; ++i)
      pass.colors[i] = { m_cache_atlas[i], load, Store::store };
    device.begin_render_pass (pass);
    device.set_pipeline (m_cache_bake);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_block (stand, water));
    bind_ground_textures (stand);
    device.set_texture (2, fine_heights ());
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    bind_roads ();
    device.set_buffer (5, device.upload (strips));
    device.draw (6, std::uint32_t (strips.size () / 3));
    device.end_render_pass ();
  }

  shaders::terrain::Cache TerrainPass::terrain_cache_block () const {
    shaders::terrain::Cache cache {};
    static_assert (sizeof (cache) ==
                   MaterialCache::rings * sizeof (cache.level0));
    cache.level0 = m_cache.lookup (0);
    cache.level1 = m_cache.lookup (1);
    cache.level2 = m_cache.lookup (2);
    cache.level3 = m_cache.lookup (3);
    cache.level4 = m_cache.lookup (4);
    cache.level5 = m_cache.lookup (5);
    cache.level6 = m_cache.lookup (6);
    cache.level7 = m_cache.lookup (7);
    return cache;
  }

  void TerrainPass::draw_terrain (const render::ChunkDraw* chunks,
                                  int count,
                                  const TerrainStandInfo& stand,
                                  const TerrainWaterInfo& water) {
    if (!m_have || !chunks || count <= 0)
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    m_chunks.assign (chunks, chunks + count);
    const position_t& eye = m_frame.params ().camera_pos;
    const auto& t = m_params;
    const auto chunk_d2 = [&] (const render::ChunkDraw& c) {
      return ChunkBounds (t, c).distance_squared (eye);
    };
    // Partition into near (Subdivided, < 176 m in 3D) and far (Native+,
    // >= 176 m in 3D including ground directly below high-flying aircraft),
    // sorting each group strictly front-to-back for early-Z rejection.
    std::ranges::sort (
      m_chunks, [&] (const render::ChunkDraw& a, const render::ChunkDraw& b) {
        const bool a_near = a.lod == render::TerrainLod::Subdivided;
        const bool b_near = b.lod == render::TerrainLod::Subdivided;
        if (a_near != b_near)
          return a_near;
        return chunk_d2 (a) < chunk_d2 (b);
      });
    if (use_terrain_cache ()) {
      std::size_t split = 0;
      while (split < m_chunks.size () &&
             m_chunks[split].lod == render::TerrainLod::Subdivided)
        ++split;
      const std::span<const render::ChunkDraw> sorted (m_chunks);
      // On an 80 km map even a single near patch is 625 m wide.
      // Keep neighbouring slopes opaque so hidden-surface removal
      // works all the way up to the narrow strip above the tunnel.
      const core::PlanFrustum view (m_frame.scene_view_proj_rel ());
      const auto cut = [&] (const render::ChunkDraw& c) {
        constexpr meters_t reach = 1581.f * u::m;
        return m_portal_patches.intersects (c) && chunk_d2 (c) < reach * reach;
      };
      const auto draw = [&] (auto run, Pipeline solid, Pipeline portal) {
        const auto submit = [&] (Pipeline pipeline,
                                 std::span<const render::ChunkDraw> parts) {
          if (!parts.empty ()) {
            device.set_pipeline (pipeline);
            bind_ground_cached (stand, water);
            draw_chunks (parts);
          }
        };
        while (!run.empty ()) {
          std::size_t n = 0;
          while (n < run.size () && !cut (run[n]))
            ++n;
          submit (solid, run.first (n));
          run = run.subspan (n);
          if (run.empty ())
            break;
          std::array<render::ChunkDraw, PortalPatches::max_parts> tiles;
          std::size_t front = 0, back = tiles.size ();
          m_portal_patches.split (run.front (), [&] (const auto& c, bool hole) {
            const ChunkBounds box (t, c);
            constexpr meters_t rim = .1f * u::m;
            const meters_t rx = .5f * (box.x1 - box.x0);
            const meters_t rz = .5f * (box.z1 - box.z0);
            if (view.admits (box.x0 + rx - x_of (eye),
                             box.z0 + rz - z_of (eye),
                             rx + rim,
                             rz + rim))
              tiles[hole ? --back : front++] = c;
          });
          submit (solid, std::span (tiles).first (front));
          submit (portal, std::span (tiles).subspan (back));
          run = run.subspan (1);
        }
      };
      draw (sorted.first (split), m_draw, m_portal);
      if (split < sorted.size ())
        m_frame.split_scene_pass ("terrain: far");
      draw (sorted.subspan (split), m_draw_far, m_portal_far);
    } else {
      device.set_pipeline (m_draw);
      bind_ground (stand, water);
      draw_chunks (m_chunks);
    }
    draw_road_ribbons (stand, water);
  }

  void TerrainPass::draw_shadow_cascade (const render::ShadowCascade& cascade,
                                         std::size_t index,
                                         const Transient& caster_block,
                                         const TerrainStandInfo& stand,
                                         const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    const meters_t focus_x = x_of (cascade.focus),
                   focus_z = z_of (cascade.focus);
    device.set_pipeline (m_shadow_pipeline);
    device.set_buffer (0, caster_block);
    device.set_uniforms (1, terrain_block (stand, water));
    bind_roads ();
    device.set_buffer (5, m_frame.frame_block ());
    device.set_texture (0, m_heights);
    device.set_texture (2, fine_heights ());
    const auto& t = m_params;
    const int chunks_x = t.width / chunk_cells;
    const int chunks_z = t.height / chunk_cells;
    const meters_t chunk_width = chunk_cells * t.scale[0] * u::m;
    const meters_t chunk_depth = chunk_cells * t.scale[2] * u::m;
    const meters_t reach = cascade.radius;
    if (!m_have || chunks_x <= 0 || chunks_z <= 0 ||
        chunk_width <= 0.0f * u::m || chunk_depth <= 0.0f * u::m ||
        !isfinite (focus_x) || !isfinite (focus_z) || !isfinite (reach) ||
        reach < 0.0f * u::m)
      return;
    const bool large_world = std::max (t.scale[0], t.scale[2]) > 3.0f;
    const bool near = index == render::LocalShadowParams::near;
    const int lod = int (near ? (large_world ? render::TerrainLod::Subdivided
                                             : render::TerrainLod::Native)
                              : (large_world ? render::TerrainLod::Native
                                             : render::TerrainLod::Stride2));
    // On the 80 km map the 625 m patch dwarfs the 27 m inset. Use
    // the 33 by 33 index template with the same quarter-cell spacing.
    // This splits the patch into 16 tiles with identical triangles.
    // Still keep the full depth of both near projections at low sun.
    const bool fine = lod == int (render::TerrainLod::Subdivided);
    const auto grid = terrain_grid (
      chunk_cells, lod, fine ? render::terrain_patch_cells : chunk_cells);
    const int cells = grid.cells;
    const int parts = chunk_cells / cells;
    const meters_t width = chunk_width / parts, depth = chunk_depth / parts;
    shaders::terrain_shadow::Chunk chunk {};
    chunk.placement = { 0, 0, lod_step[lod], float (grid.row ()) };
    device.set_uniforms (2, chunk);
    const Strip& strip = m_strips[grid.strip ()];
    TerrainBatch batch (device, strip.indices, strip.count);
    visit_shadow_tiles (cascade, near, width, depth, [&] (int x, int z) {
      const int ix = terrain::wrap_index (x, chunks_x * parts);
      const int iz = terrain::wrap_index (z, chunks_z * parts);
      batch.append ({ float (ix * cells),
                      float (iz * cells),
                      meters_value ((x - ix) * width),
                      meters_value ((z - iz) * depth) });
    });
    batch.flush ();
    if (near && !m_pages.empty ()) {
      device.set_pipeline (m_tread_caster);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, terrain_block (stand, water));
      device.set_buffer (5, caster_block);
      bind_contacts ();
      bind_roads ();
      draw_tread_tiles (false);
      draw_tread_tiles (true);
    }
  }

  void TerrainPass::bind_ground_cached (const TerrainStandInfo& stand,
                                        const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_block (stand, water));
    device.set_uniforms (5, terrain_cache_block ());
    device.set_texture (0, m_heights);
    device.set_texture (1, m_normals);
    device.set_texture (2, fine_heights ());
    device.set_texture (3, m_detail);
    device.set_texture (4, m_cache_atlas[0]);
    device.set_texture (5, m_cache_atlas[1]);
    device.set_texture (6, m_cache_atlas[2]);
    device.set_texture (7, m_ground ? m_ground : m_frame.white ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    device.set_texture (9, m_cache_atlas[3]);
    m_frame.bind_world_gi (10, 11, 12);
    device.set_texture (
      13, m_snow.empty () ? m_frame.clear () : m_snow[m_snow_slot]);
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    device.set_texture (15, water.shore_surf ? water.shore_surf : water.still);
    device.set_buffer (7, m_frame.weather_block ());
    bind_roads ();
    bind_stone_contacts ();
  }

  void TerrainPass::bind_ground (const TerrainStandInfo& stand,
                                 const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_block (stand, water));
    bind_ground_textures (stand);
    // Geometry always uses the same refined surface. The live
    // material fits all four stand readings in one sample.
    device.set_texture (2, fine_heights ());
    device.set_texture (9,
                        stand.live_stand ? stand.live_stand : m_frame.clear ());
    m_frame.bind_world_gi (10, -1, -1);
    device.set_texture (
      13, m_snow.empty () ? m_frame.clear () : m_snow[m_snow_slot]);
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    device.set_texture (15, water.shore_surf ? water.shore_surf : water.still);
    device.set_buffer (7, m_frame.weather_block ());
    bind_roads ();
    bind_stone_contacts ();
  }

  void TerrainPass::bind_ground_textures (const TerrainStandInfo& stand) {
    Device& device = m_frame.device ();
    device.set_texture (0, m_heights);
    device.set_texture (1, m_normals);
    device.set_texture (3, m_detail);
    device.set_texture (6, m_landscape ? m_landscape : m_frame.white ());
    device.set_texture (7, m_ground ? m_ground : m_frame.white ());
    device.set_texture (5, m_plants ? m_plants : m_frame.clear ());
    device.set_texture (4, m_more_plants ? m_more_plants : m_frame.clear ());
    device.set_texture (11, m_scars ? m_scars : m_frame.clear ());
    device.set_texture (12, m_bedrock ? m_bedrock : m_frame.clear ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    device.set_texture (9, stand.closure ? stand.closure : m_frame.clear ());
    device.set_texture (10, stand.litter ? stand.litter : m_frame.black ());
  }

  bool TerrainPass::prepare_ways () {
    m_tread_tiles.clear ();
    m_pages.clear ();
    m_widest = 0;
    m_floor_radius = {};
    m_loose_tread = true;
    m_tread_radius = {};
    bool worn_field = false;
    bool over_bore = false;
    const auto pitch = .25f * m_params.scale[0] * u::m;
    // Leave tunnel mouths to the terrain's portal pass. Window
    // corners can be two parent cells beyond the displacement fade,
    // and the aperture query reaches 11.5 m past either endpoint.
    const auto aperture = 12.f * u::m + 1.415f * (4.75f * u::m + 2.f * pitch);
    for (auto& grid : m_ribbons)
      grid.instances.clear ();
    if (!m_have)
      return false;
    static const bool detail = [] {
      const auto* v = moppe::environment ("MOPPE_TREAD_TILES");
      return !v || std::string_view (v) != "0";
    }();
    const int bx_count = m_road_setup.buckets_x;
    const int bz_count = m_road_setup.buckets_z;
    if (!m_road_rows || m_road_segments.empty () || bx_count <= 0 ||
        bz_count <= 0 ||
        m_road_buckets.size () <
          2 * std::size_t (bx_count) * std::size_t (bz_count))
      return false;
    const auto& t = m_params;
    const plan_extent_t period = terrain_period (t);
    const meters_t period_x = x_of (period), period_z = z_of (period);
    if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m)
      return false;
    // Well inside where the finest level begins to morph away.
    const meters_t reach = ribbon_reach (t.scale[0] * u::m);
    const meters_t eye_x = x_of (m_frame.params ().camera_pos);
    const meters_t eye_z = z_of (m_frame.params ().camera_pos);
    if (!isfinite (eye_x) || !isfinite (eye_z))
      return false;
    const meters_t cell_x = period_x / float (bx_count);
    const meters_t cell_z = period_z / float (bz_count);
    const meters_t cam_x =
      eye_x -
      period_x * std::floor ((eye_x / period_x).numerical_value_in (one));
    const meters_t cam_z =
      eye_z -
      period_z * std::floor ((eye_z / period_z).numerical_value_in (one));
    int x0 = cell_index (cam_x - reach, cell_x);
    int x1 = cell_index (cam_x + reach, cell_x);
    int z0 = cell_index (cam_z - reach, cell_z);
    int z1 = cell_index (cam_z + reach, cell_z);
    if (x1 - x0 + 1 >= bx_count) {
      x0 = 0;
      x1 = bx_count - 1;
    }
    if (z1 - z0 + 1 >= bz_count) {
      z0 = 0;
      z1 = bz_count - 1;
    }
    constexpr std::size_t stride =
      render::Renderer::RoadSetup::rows_per_segment;
    const std::size_t segment_count = m_road_segments.size () / stride;
    if (++m_ribbon_stamp == 0) {
      std::ranges::fill (m_ribbon_seen, 0u);
      m_ribbon_stamp = 1;
    }
    const std::uint32_t stamp = m_ribbon_stamp;
    const core::PlanFrustum view (m_frame.scene_view_proj_rel ());
    const auto add = [&] (std::uint32_t s, meters_t range, unsigned kind) {
      const auto& [ax, az, bx, bz] = m_road_segments[stride * s];
      const meters_t mx = 0.5f * (ax + bx) * u::m;
      const meters_t mz = 0.5f * (az + bz) * u::m;
      const meters_t ox = terrain::whole_periods (meters_value (eye_x - mx),
                                                  meters_value (period_x)) *
                          u::m;
      const meters_t oz = terrain::whole_periods (meters_value (eye_z - mz),
                                                  meters_value (period_z)) *
                          u::m;
      const meters_t half = 0.5f * std::hypot (bx - ax, bz - az) * u::m;
      const meters_t dx = mx + ox - eye_x, dz = mz + oz - eye_z;
      const auto distance = hypot (dx, dz);
      if (distance > range + half)
        return;

      // ribbon-control can extend a mitre by twice the cross
      // section. The cubic bow is at most 2 m * t * (1 - t).
      const auto& shape = m_road_segments[stride * s + 2];
      const meters_t width =
        (shape[2] > 0 ? shape[2] : m_road_setup.half_width) * u::m;
      const meters_t shoulder =
        (shape[3] > 0 ? shape[3] : m_road_setup.shoulder) * u::m;
      const meters_t batter =
        (kind == 1 ? 1.6f : 1.f) * m_road_setup.blend * u::m;
      const meters_t pad =
        2.f * (width + shoulder + batter + 0.30f * u::m) + 0.5f * u::m;
      if (view.admits (dx,
                       dz,
                       0.5f * std::abs (bx - ax) * u::m + pad,
                       0.5f * std::abs (bz - az) * u::m + pad)) {
        // Use the surveyed length, never the moving eye. On short
        // hikes a sample every 40 cm already follows the bank closely.
        const auto first_grid = kind == 1 ? 3u : 0u;
        const auto lod = kind == 1 && half <= 3.2f * u::m ? 1u : 0u;
        const auto& grid = m_ribbons[first_grid + lod];
        const TreadTiles::TileWords instance {
          float (s), meters_value (ox), meters_value (oz), float (kind)
        };
        const auto& level = m_road_segments[stride * s + 1];
        const auto first = m_tread_tiles.size ();
        if (detail && level[3] != 2.f &&
            m_tread_tiles.add ({ unsigned (grid.rows),
                                 unsigned (grid.columns),
                                 plan_position (ax * u::m + ox, az * u::m + oz),
                                 plan_position (bx * u::m + ox, bz * u::m + oz),
                                 level[0] * u::m,
                                 level[1] * u::m,
                                 width,
                                 shoulder,
                                 kind == 1,
                                 kind == 3,
                                 false,
                                 s,
                                 level[2] == 0.f },
                               m_frame.params ().camera_pos,
                               m_tyre_index != 0,
                               &view)) {
          m_loose_tread &= kind != 3;
          m_tread_radius = std::max (m_tread_radius, distance + half + pad);
          m_pages.push_back (instance);
          m_pages.push_back (
            { float (grid.rows), float (grid.columns), float (first), 0 });
          m_widest = std::max (m_widest, m_tread_tiles.size () - first);
        } else {
          const auto level =
            m_frame.limit_detail ()
              ? TreadTiles::ribbon_lod (2.f * half,
                                        distance - half - pad,
                                        m_frame.scene_lod ().focal ())
              : 0u;
          m_ribbons[first_grid + std::max (lod, level)].instances.push_back (
            instance);
        }
      }
    };
    for (const auto s : m_deck_segments) {
      const auto finish =
        m_road_buckets[2 * bx_count * bz_count + road_words * s + 2] >> 30;
      add (s, 2500.f * u::m, finish == 2 ? 3 : 0);
    }
    for (int bz = z0; bz <= z1; ++bz) {
      const std::size_t row =
        std::size_t (terrain::wrap_index (bz, bz_count)) * bx_count;
      for (int bx = x0; bx <= x1; ++bx) {
        const std::size_t slot =
          row + std::size_t (terrain::wrap_index (bx, bx_count));
        const std::uint32_t offset = m_road_buckets[2 * slot];
        const std::uint32_t count = m_road_buckets[2 * slot + 1];
        if (offset > m_road_buckets.size () ||
            count > m_road_buckets.size () - offset)
          continue;
        for (std::uint32_t k = 0; k < count; ++k) {
          const std::uint32_t s = m_road_buckets[offset + k];
          if (s >= segment_count || m_ribbon_seen[s] == stamp)
            continue;
          m_ribbon_seen[s] = stamp;
          const auto kind = unsigned (m_road_segments[stride * s + 1][3]);
          const auto profile = 2 * bx_count * bz_count + road_words * s + 2;
          if (kind == 0 || kind == 3 || (kind == 1 && m_road_buckets[profile]))
            add (s, reach, kind);
          else if (detail && !over_bore &&
                   (kind == 6 || (!worn_field && kind == 1))) {
            const auto& [x, z, u_end, v_end] = m_road_segments[stride * s];
            const auto a = plan_position (x, z);
            const auto b = plan_position (u_end, v_end);
            const auto centre = a + .5f * (b - a);
            const auto eye = plan (m_frame.params ().camera_pos);
            const auto d = terrain::nearest_image (centre, eye, period) - eye;
            const auto gap = length (d) - .5f * length (b - a);
            if (kind == 6)
              over_bore = gap < aperture;
            else
              worn_field = gap < 9.f * u::m;
          }
        }
      }
    }
    if (worn_field && !over_bore && t.scale[0] == t.scale[2] &&
        abs (m_frame.params ().ground_clearance) < 6.5f * u::m) {
      const auto first = m_tread_tiles.size ();
      if (const auto w =
            m_tread_tiles.field (plan (m_frame.params ().camera_pos),
                                 pitch,
                                 m_tyre_index != 0,
                                 &view)) {
        m_floor_radius = w->radius;
        m_floor_offset = w->origin - plan (m_frame.params ().camera_pos);
        m_floor_pitch = w->step;
        m_pages.push_back ({ meters_value (x_of (w->origin)),
                             meters_value (z_of (w->origin)),
                             meters_value (w->step),
                             float (w->split) });
        m_pages.push_back (
          { float (w->side), float (w->side), float (first), 1 });
      }
    }
    if (m_pages.empty ())
      return false;
    m_tread_tiles.finish (m_frame.scene_height ());
    static const bool report = [] {
      const auto* v = moppe::environment ("MOPPE_TREAD_REPORT");
      return v && std::string_view (v) == "1";
    }();
    if (report && stamp % 30 == 1) {
      std::cerr << "moppe: tread tiles: " << m_pages.size () / 2 << " pages, "
                << m_tread_tiles.size () << " controls, "
                << m_tread_tiles.cost () << " vertices, field "
                << meters_value (m_floor_radius) << " m\n";
    }
    for (bool field : { false, true }) {
      const auto& groups = m_tread_tiles.batches (field);
      auto& tiles = field ? m_floor_tiles : m_tiles;
      for (unsigned i = 0; i < groups.size (); ++i)
        if (!groups[i].empty ())
          tiles[i] = m_frame.device ().upload (std::span (groups[i]));
    }
    return true;
  }

  void TerrainPass::survey_ways (const TerrainStandInfo& stand,
                                 const TerrainWaterInfo& water) {
    auto& device = m_frame.device ();
    using Jobs = std::span<const TreadTiles::TileWords>;
    const auto bind = [&] (Pipeline program, Jobs jobs) {
      device.set_pipeline (program);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, terrain_block (stand, water));
      bind_roads ();
      device.set_buffer (6, device.upload (jobs));
      device.set_buffer (7, m_frame.weather_block ());
      device.set_buffer (8, m_nodes);
      device.set_texture (0, m_heights);
      device.set_texture (1, m_normals);
      device.set_texture (2, fine_heights ());
      device.set_texture (7, m_ground ? m_ground : m_frame.white ());
      device.set_texture (
        13, m_snow.empty () ? m_frame.clear () : m_snow[m_snow_slot]);
    };
    // A drive can meet a graded road within one field. Dispatch the
    // square separately so its thousands of samples never set the
    // width of every ribbon group.
    Jobs pages (m_pages);
    if (m_floor_radius > meters_t {}) {
      const auto groups = (unsigned (pages.back ()[0]) + 7) / 8;
      bind (m_field_survey, pages.last (2));
      device.dispatch (groups, groups);
      pages = pages.first (pages.size () - 2);
    }
    if (!pages.empty ()) {
      bind (m_survey, pages);
      device.dispatch ((m_widest + 63) / 64, unsigned (pages.size () / 2));
    }
  }

  void TerrainPass::draw_tread_tiles (bool field) {
    auto& device = m_frame.device ();
    device.set_buffer (8, m_nodes);
    device.set_texture (3, m_detail);
    const auto& groups = m_tread_tiles.batches (field);
    for (unsigned i = 0; i < groups.size (); ++i) {
      if (groups[i].empty ())
        continue;
      const auto n = (1u << i) + 1;
      shaders::tread::Ribbon ribbon {};
      ribbon.grid = { float (n), float (n), field ? 1.f : 0.f, 0 };
      device.set_uniforms (2, ribbon);
      device.set_buffer (6, field ? m_floor_tiles[i] : m_tiles[i]);
      const auto& strip = m_tile_mesh[i];
      device.draw_indexed (strip.indices,
                           IndexType::uint32,
                           strip.count,
                           std::uint32_t (groups[i].size ()));
    }
  }

  void TerrainPass::draw_road_ribbons (const TerrainStandInfo& stand,
                                       const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    const auto bind = [&] {
      if (use_terrain_cache ())
        bind_ground_cached (stand, water);
      else
        bind_ground (stand, water);
    };
    if (!m_pages.empty ()) {
      m_frame.split_scene_pass ("terrain: tread");
      // Decks use the ordinary ribbon. The bank of an unsealed
      // survey can meet a paved road, but never carries its paint.
      const bool loose =
        m_loose_tread && m_cache.roads_painted (m_tread_radius);
      device.set_pipeline (loose ? m_tread_loose : m_tread);
      bind ();
      draw_tread_tiles (false);
      if (m_floor_radius > meters_t {}) {
        m_frame.split_scene_pass ("terrain: field");
        // The field's square is centred on the nearest terrain node,
        // at most half a cell from the eye. Even for a one-cell radius
        // its farthest corner is only 1.5 * sqrt(2) radii away.
        const bool painted = m_cache.roads_painted (2.2f * m_floor_radius);
        device.set_pipeline (painted ? m_tread_field : m_tread);
        bind ();
        draw_tread_tiles (true);
      }
    }
    if (std::ranges::all_of (
          m_ribbons, [] (const RibbonGrid& g) { return g.instances.empty (); }))
      return;
    m_frame.split_scene_pass ("terrain: ribbons");
    device.set_pipeline (m_ribbon);
    bind ();
    device.set_buffer (8, m_nodes);
    for (const auto& grid : m_ribbons) {
      if (grid.instances.empty ())
        continue;
      shaders::road_ribbon::Ribbon ribbon {};
      ribbon.grid = { float (grid.rows),
                      float (grid.columns),
                      m_road_setup.half_width + m_road_setup.shoulder,
                      0 };
      device.set_uniforms (2, ribbon);
      device.set_buffer (6, device.upload (std::span (grid.instances)));
      device.draw_indexed (grid.indices,
                           IndexType::uint32,
                           grid.index_count,
                           std::uint32_t (grid.instances.size ()));
    }
  }

  void
  TerrainPass::draw_canopy_grid (std::span<const OrderedChunk> order) const {
    static_assert (sizeof (shaders::far_canopy_macro::Chunk) ==
                   sizeof (shaders::terrain::Chunk));
    draw_chunks (order | std::views::transform (
                           [this] (const OrderedChunk& item) -> const auto& {
                             return m_chunks[item.index];
                           }));
  }

  void TerrainPass::draw_chunks (const auto& chunks) const {
    Device& device = m_frame.device ();
    const core::PlanFrustum view (m_frame.scene_view_proj_rel ());
    const position_t& eye = m_frame.params ().camera_pos;
    std::size_t begin = 0;
    while (begin < chunks.size ()) {
      const auto& c = chunks[begin];
      const int lod = std::clamp (int (c.lod), 0, lod_count - 1);
      // Change the index template, never the spacing. Cull tiles of
      // at most 32 by 32 quads against the projected side planes. No
      // height bound is needed for snow, road cuts or the canopy.
      const auto grid =
        terrain_grid (c.cells, lod, render::terrain_patch_cells);
      const int cells = grid.cells;
      shaders::terrain::Chunk chunk {};
      chunk.placement = { 0, 0, lod_step[lod], float (grid.row ()) };
      chunk.morph = { c.morph_start,
                      c.morph_end,
                      lod_step[std::min (lod + 1, lod_count - 1)],
                      0 };
      device.set_uniforms (2, chunk);
      const Strip& strip = m_strips[grid.strip ()];
      TerrainBatch batch (device, strip.indices, strip.count);
      const meters_t rx = .5f * cells * m_params.scale[0] * u::m;
      const meters_t rz = .5f * cells * m_params.scale[2] * u::m;
      // Allow for rounding a wrapped position before subtracting the eye.
      constexpr meters_t rim = .1f * u::m;
      do {
        const auto& part = chunks[begin++];
        for (int z = part.z0; z < part.z0 + part.cells; z += cells) {
          for (int x = part.x0; x < part.x0 + part.cells; x += cells) {
            if (cells < part.cells) {
              const meters_t dx =
                (x * m_params.scale[0] + part.offset_x) * u::m - x_of (eye);
              const meters_t dz =
                (z * m_params.scale[2] + part.offset_z) * u::m - z_of (eye);
              if (!view.admits (dx + rx, dz + rz, rx + rim, rz + rim))
                continue;
            }
            batch.append (
              { float (x), float (z), part.offset_x, part.offset_z });
          }
        }
      } while (begin < chunks.size () && chunks[begin].lod == c.lod &&
               chunks[begin].cells == c.cells &&
               chunks[begin].morph_start == c.morph_start &&
               chunks[begin].morph_end == c.morph_end);
      batch.flush ();
    }
  }

  shaders::terrain::Terrain
  TerrainPass::terrain_block (const TerrainStandInfo& stand,
                              const TerrainWaterInfo& water) const {
    shaders::terrain::Terrain terrain {};
    terrain.snow_window = m_snow_window;
    const auto& melt = m_frame.params ().snow_melt;
    const std::array slots { &terrain.thaw_a, &terrain.thaw_b, &terrain.thaw_c,
                             &terrain.thaw_d, &terrain.thaw_e, &terrain.thaw_f,
                             &terrain.thaw_g, &terrain.thaw_h };
    static_assert (slots.size () == SnowMelt {}.patches.size ());
    for (std::size_t i = 0; i < melt.count; ++i) {
      const auto& patch = melt.patches[i];
      *slots[i] = shaders::terrain::Terrain::pack_thaw_a (patch.center,
                                                          1.f / patch.radius);
    }
    // The pasture grid is always the last survey job. Its third
    // slot is the index of the first control node in the buffer.
    if (m_floor_radius > meters_t {})
      terrain.set_tread_window (
        m_floor_offset, 1.f / m_floor_pitch, m_pages.back ()[2]);
    const auto& p = m_params;
    terrain.scale = { p.scale[0],
                      p.scale[1],
                      p.scale[2],
                      !water.levels     ? -1.f
                      : water.flow_rows ? 1.0f / float (water.flow_rows)
                                        : 0.0f };
    terrain.fields = { m_landscape && m_ground ? 1.0f : 0.0f,
                       stand.closure ? 1.0f : 0.0f,
                       stand.inverse_period[0],
                       stand.inverse_period[1] };
    terrain.size = { float (p.width),
                     float (p.height),
                     water.shore_size[0],
                     water.shore_size[1] };
    terrain.roads = { meters_value (ribbon_reach (p.scale[0] * u::m)),
                      float (m_road_setup.buckets_x),
                      float (m_road_setup.buckets_z),
                      m_road_rows ? 1.0f : 0.0f };
    terrain.road_shape = { m_road_setup.half_width,
                           m_road_setup.shoulder,
                           m_road_setup.crown,
                           m_road_setup.blend };
    terrain.road_batter = { m_road_setup.cut_slope,
                            m_road_setup.fill_slope,
                            float (m_tyre_index),
                            meters_value (m_floor_radius) };
    const FineLookup fine = fine_lookup ();
    terrain.fine_window = fine.window;
    terrain.fine_mask = fine.mask;
    return terrain;
  }

  TerrainPass::FineLookup TerrainPass::fine_lookup () const {
    const bool fine_ready = m_fine_heights && m_fine_window.window_side > 0;
    FineLookup fine;
    fine.window = { float (m_fine_window.origin_tx),
                    float (m_fine_window.origin_tz),
                    float (m_fine_window.tile_coarse_cells),
                    fine_ready ? float (m_fine_window.window_side) : 0.0f };
    auto valid_mask = m_fine_window.valid_mask;
    for (const PendingFineTile& tile : m_pending_fine_tiles)
      valid_mask[tile.word ()] &= static_cast<std::uint16_t> (~tile.bit ());
    fine.mask = { float (valid_mask[0]),
                  float (valid_mask[1]),
                  float (valid_mask[2]),
                  float (valid_mask[3]) };
    return fine;
  }

  core::WorldLighting
  TerrainPass::world_lighting (Texture canopy_closure) const {
    core::WorldLighting lighting {};
    lighting.sea_level =
      terrain::surface_elevation_point (m_params.sea_level * u::m);
    lighting.land_relief =
      terrain::ElevationChange (m_params.land_relief * u::m);
    const plan_extent_t period = terrain_period (m_params);
    const meters_t period_x = x_of (period), period_z = z_of (period);
    lighting.world_gi = {
      m_have && period_x > 0.0f * u::m ? 1.0f / meters_value (period_x) : 0.0f,
      m_have && period_z > 0.0f * u::m ? 1.0f / meters_value (period_z) : 0.0f,
      m_have ? 1.0f : 0.0f,
      canopy_closure ? 1.0f : 0.0f,
    };
    lighting.sky_gi = m_sky_gi;
    if (m_near_canopy) {
      const plan_position_t corner = m_near_canopy->corner ();
      lighting.near_canopy = { meters_value (x_of (corner)),
                               meters_value (z_of (corner)),
                               1.0f };
      lighting.sky_gi = m_near_sky;
    }
    lighting.horizon_a = m_horizon_a;
    lighting.horizon_b = m_horizon_b;
    lighting.canopy_closure = canopy_closure;
    return lighting;
  }
}
