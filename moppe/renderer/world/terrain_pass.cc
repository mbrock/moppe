// The terrain: its heights and normals, its material sheets, the roads'
// segments, its toroidal material cache and horizon GI, and its chunks
// drawn at the levels the game's culling chose, with road ribbons laid
// again over them near the camera.

#include <moppe/environment.hh>
#include <moppe/nhal/shader_units.hh>
#include <moppe/parallel.hh>
#include <moppe/render/ground_detail.hh>
#include <moppe/renderer/world/field_texture.hh>
#include <moppe/renderer/world/terrain_pass.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <bit>
#include <cmath>
#include <string_view>

namespace moppe::nhal::world {
  static_assert (sizeof (core::FrameBlock) == sizeof (shaders::terrain::Frame));

  namespace {
    constexpr std::uint32_t cache_atlas_width = 1024;
    constexpr std::uint32_t cache_atlas_height = 2560;
    constexpr std::uint32_t terrain_gi_size = 1024;
    constexpr std::int64_t cache_ring_side = 510;
    constexpr std::int64_t cache_scroll_step = 8;
    constexpr float cache_world_side = 1022.0f;
    // Each ring a few times its inner neighbour's span, so the texel never
    // grows more than about fivefold from one ring to the next.
    constexpr std::array<float, 5> cache_level_spans {
      20.0f, 100.0f, 400.0f, 1600.0f, 3600.0f
    };

    meters_t ribbon_reach (meters_t cell_spacing) {
      return std::min (110.0f * u::m, cell_spacing * 50);
    }

    float cache_span_for (std::size_t level, float period_x, float period_z) {
      const float base = cache_level_spans[level];
      const float period_min = std::min (period_x, period_z);
      if (period_min <= 0.0f)
        return base;
      float span = base;
      if (period_min >= 20000.0f && level >= 1) {
        // Stretch outer rings gently on 20..160 km worlds so distant peaks
        // stay sharp out to 4..9 km while ring 0 keeps 3.9 cm/texel near feet.
        const float macro = std::sqrt (period_min / 10000.0f);
        constexpr std::array<float, 5> growth {
          1.0f, 0.12f, 0.45f, 0.65f, 1.35f
        };
        span = base * (1.0f + growth[level] * (macro - 1.0f));
      }
      return std::max (1e-3f, std::min (span, period_min * 0.48f));
    }
    constexpr std::array<std::array<int, 2>, 5> cache_level_slots { {
      { 0, 0 },
      { 512, 0 },
      { 0, 512 },
      { 512, 512 },
      { 0, 2048 },
    } };

    std::int64_t floor_div64 (std::int64_t a, std::int64_t b) {
      const std::int64_t q = a / b;
      const std::int64_t r = a % b;
      return r < 0 ? q - 1 : q;
    }
  }

  TerrainPass::TerrainPass (core::FrameContext& frame, core::ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();
    const RenderPipelineDesc caster = core::shadow_caster ();

    RenderPipelineDesc terrain = scene;
    terrain.program = &shaders::terrain::program;
    terrain.vertex = s.terrain[0];
    terrain.fragment = s.terrain[1];
    terrain.topology = Topology::triangle_strip;
    m_draw = device.create_render_pipeline (terrain);

    RenderPipelineDesc terrain_far = terrain;
    terrain_far.program = &shaders::terrain_far::program;
    terrain_far.vertex = s.terrain_far[0];
    terrain_far.fragment = s.terrain_far[1];
    terrain_far.label = "terrain far";
    m_draw_far = device.create_render_pipeline (terrain_far);

    RenderPipelineDesc terrain_live = terrain;
    terrain_live.program = &shaders::terrain_live::program;
    terrain_live.vertex = s.terrain_live[0];
    terrain_live.fragment = s.terrain_live[1];
    terrain_live.label = "terrain live";
    m_draw_live = device.create_render_pipeline (terrain_live);

    RenderPipelineDesc ribbon = terrain;
    ribbon.program = &shaders::road_ribbon::program;
    ribbon.vertex = s.road_ribbon[0];
    ribbon.fragment = s.road_ribbon[1];
    ribbon.label = "road ribbon";
    m_ribbon = device.create_render_pipeline (ribbon);

    RenderPipelineDesc ribbon_live = ribbon;
    ribbon_live.program = &shaders::road_ribbon_live::program;
    ribbon_live.vertex = s.road_ribbon_live[0];
    ribbon_live.fragment = s.road_ribbon_live[1];
    ribbon_live.label = "road ribbon live";
    m_ribbon_live = device.create_render_pipeline (ribbon_live);

    RenderPipelineDesc bake;
    bake.program = &shaders::terrain_bake::program;
    bake.vertex = s.terrain_bake[0];
    bake.fragment = s.terrain_bake[1];
    bake.color_count = 4;
    bake.color_formats[0] = Format::rgba8_unorm;
    bake.color_formats[1] = Format::rgba8_unorm;
    bake.color_formats[2] = Format::rgba8_unorm;
    bake.color_formats[3] = Format::rgba8_unorm;
    bake.cull = Cull::none;
    bake.depth_write = false;
    bake.label = "terrain material bake";
    m_cache_bake = device.create_render_pipeline (bake);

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

    RenderPipelineDesc terrain_caster = caster;
    terrain_caster.program = &shaders::terrain_shadow::program;
    terrain_caster.vertex = s.terrain_shadow[0];
    terrain_caster.topology = Topology::triangle_strip;
    terrain_caster.label = "terrain shadow";
    m_shadow_pipeline = device.create_render_pipeline (terrain_caster);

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

    const render::GroundDetail detail = render::make_ground_detail ();
    constexpr auto side = render::GroundDetail::size;
    constexpr std::uint32_t mip_count = std::bit_width (unsigned (side));
    const TextureDesc sheet { side,
                              side,
                              Format::rgba8_unorm,
                              usage_sampled,
                              1,
                              "ground detail",
                              mip_count };
    m_detail = device.create_texture (sheet);
    core::upload_rgba (device, m_detail, sheet, detail.pixels);
  }

  bool TerrainPass::use_terrain_cache () const {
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

    // Strip index templates per level, whole chunks and patches, with the
    // all-ones restart between rows.
    if (!m_chunk_indices[0]) {
      auto strips = [&] (int verts, const char* label) {
        std::vector<std::uint32_t> indices;
        for (int row = 0; row + 1 < verts; ++row) {
          for (int x = 0; x < verts; ++x) {
            indices.push_back (std::uint32_t (row * verts + x));
            indices.push_back (std::uint32_t ((row + 1) * verts + x));
          }
          indices.push_back (0xffffffffu);
        }
        const Buffer buffer =
          device.create_buffer ({ .size = indices.size () * 4, .label = label },
                                std::as_bytes (std::span (indices)));
        return std::pair (buffer, std::uint32_t (indices.size ()));
      };
      for (int lod = 0; lod < lod_count; ++lod) {
        std::tie (m_chunk_indices[lod], m_chunk_index_count[lod]) =
          strips (lod_verts[lod], "terrain chunk strips");
        std::tie (m_patch_indices[lod], m_patch_index_count[lod]) =
          strips (patch_verts (lod), "terrain patch strips");
      }
    }
    m_have = true;
    m_gi_dirty = true;
    ensure_terrain_gi ();
    m_cache_dirty = true;
    if (use_terrain_cache ())
      ensure_terrain_cache ();
  }

  void
  TerrainPass::set_terrain_materials (const render::TexturePixels& landscape,
                                      const render::TexturePixels& ground,
                                      const render::TexturePixels& plants,
                                      const render::TexturePixels& more_plants,
                                      const render::TexturePixels& scars,
                                      const render::TexturePixels& bedrock) {
    Device& device = m_frame.device ();
    spatial::LargeVector<std::byte> scratch;
    spatial::LargeVector<std::byte> downsampled;
    auto sheet = [&] (Texture& texture,
                      const render::TexturePixels& pixels,
                      const char* label,
                      unsigned limit = 2048) {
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
    sheet (m_landscape, landscape, "landscape materials");
    sheet (m_ground,
           ground,
           "ground materials",
           std::max (ground.width (), ground.height ()));
    sheet (m_plants, plants, "plants");
    sheet (m_more_plants, more_plants, "more plants");
    sheet (m_scars, scars, "scars");
    sheet (m_bedrock, bedrock, "bedrock");
    m_cache_dirty = true;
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
    const render::Renderer::FineTerrainWindow& was = m_fine_window;
    if (window.origin_tx != was.origin_tx ||
        window.origin_tz != was.origin_tz ||
        window.tile_coarse_cells != was.tile_coarse_cells ||
        window.window_side != was.window_side) {
      // The window's edge, where the fine field fades into the coarse one,
      // has moved: repaint every ring.
      for (CacheLevel& lvl : m_cache_levels)
        lvl.valid = false;
      m_cache_dirty_rects.clear ();
    } else {
      // A tile that became refined, or stopped being, changes the ground
      // over itself and the fringe its neighbours fade across.
      const int side = std::min (window.window_side, 8);
      for (int sz = 0; sz < side; ++sz)
        for (int sx = 0; sx < side; ++sx) {
          const int bit = (sz % 2) * 8 + sx;
          if (((window.valid_mask[sz / 2] ^ was.valid_mask[sz / 2]) >> bit) & 1)
            mark_fine_tile_dirty (sx, sz);
        }
    }
    m_fine_window = window;
  }

  void TerrainPass::mark_fine_tile_dirty (int slot_x, int slot_z) {
    const int side = m_fine_window.window_side;
    if (side <= 0)
      return;
    auto wrap = [side] (int v) { return ((v % side) + side) % side; };
    // The window's tile in this slot, in coarse cells.
    const int tx =
      m_fine_window.origin_tx + wrap (slot_x - m_fine_window.origin_tx);
    const int tz =
      m_fine_window.origin_tz + wrap (slot_z - m_fine_window.origin_tz);
    const float tile = float (m_fine_window.tile_coarse_cells);
    const float cell_x = m_params.scale[0];
    const float cell_z = m_params.scale[2];
    m_cache_dirty_rects.push_back ({ (float (tx) - 0.5f) * tile * cell_x,
                                     (float (tz) - 0.5f) * tile * cell_z,
                                     (float (tx) + 1.5f) * tile * cell_x,
                                     (float (tz) + 1.5f) * tile * cell_z });
  }

  void TerrainPass::upload_fine_terrain_tile (
    int slot_x,
    int slot_z,
    int tile_side,
    std::span<const terrain::SurfaceElevation> heights) {
    if (slot_x < 0 || slot_z < 0 || tile_side <= 0 ||
        heights.size () < std::size_t (tile_side) * std::size_t (tile_side))
      return;
    static_assert (sizeof (terrain::SurfaceElevation) == sizeof (float));
    PendingFineTile* target = nullptr;
    for (PendingFineTile& queued : m_pending_fine_tiles) {
      if (queued.slot_x == slot_x && queued.slot_z == slot_z) {
        target = &queued;
        break;
      }
    }
    if (!target) {
      m_pending_fine_tiles.emplace_back ();
      target = &m_pending_fine_tiles.back ();
      target->slot_x = slot_x;
      target->slot_z = slot_z;
    }
    target->tile_side = tile_side;
    target->heights.resize (heights.size ());
    for (std::size_t i = 0; i < heights.size (); ++i)
      target->heights[i] = terrain::surface_elevation_value (heights[i]);
  }

  bool TerrainPass::flush_fine_tiles () {
    if (m_pending_fine_tiles.empty ())
      return false;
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
    pass.waits[0] = { Stage::vertex | Stage::fragment | Stage::compute,
                      Stage::fragment };
    pass.wait_count = 1;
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
    return true;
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
    m_road_buckets.assign (setup.index.begin (), setup.index.end ());
    m_ribbon_seen.assign (setup.segment_rows.size () /
                            render::Renderer::RoadSetup::rows_per_segment,
                          0u);
    m_ribbon_stamp = 0;
    if (setup.segment_rows.empty () || setup.index.empty () ||
        setup.buckets_x <= 0 || setup.buckets_z <= 0)
      return;
    m_road_rows = device.create_buffer (
      { .size = setup.segment_rows.size_bytes (), .label = "road segments" },
      std::as_bytes (setup.segment_rows));
    m_road_index = device.create_buffer (
      { .size = setup.index.size_bytes (), .label = "road buckets" },
      std::as_bytes (setup.index));
    m_cache_dirty = true;
  }

  void TerrainPass::clear_chunks () {
    m_chunks.clear ();
  }

  void TerrainPass::mark_gi_dirty () {
    m_gi_dirty = true;
  }

  void TerrainPass::mark_cache_dirty () {
    m_cache_dirty = true;
  }

  void TerrainPass::bind_roads (int first) {
    Device& device = m_frame.device ();
    if (!m_no_roads) {
      const std::array<float, 8> none {};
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
        device.create_texture ({ cache_atlas_width,
                                 cache_atlas_height,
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
    if (!m_have || !m_gi_dirty)
      return;
    ensure_terrain_gi ();
    m_frame.pause_dynamic_resolution ();
    Device& device = m_frame.device ();
    const auto& p = m_params;
    const float r_start = std::max ({ 1e-3f, p.scale[0], p.scale[2] });
    const float period_min =
      std::min (float (p.width) * p.scale[0], float (p.height) * p.scale[2]);
    const float r_end = std::max (r_start * 2.0f, 0.42f * period_min);
    constexpr int steps = 48;
    const float r_ratio = std::pow (r_end / r_start, 1.0f / float (steps - 1));
    shaders::terrain_gi_bake::GiBake bake {};
    bake.dims = { float (p.width), float (p.height), p.scale[0], p.scale[2] };
    bake.params = { p.scale[1], r_start, r_ratio, float (terrain_gi_size) };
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
  }

  void TerrainPass::update_cache (const TerrainStandInfo& stand,
                                  const TerrainWaterInfo& water) {
    if (!m_have || !use_terrain_cache ())
      return;
    ensure_terrain_cache ();
    if (m_cache_dirty) {
      m_cache_global_valid = false;
      for (auto& lvl : m_cache_levels)
        lvl.valid = false;
      m_cache_dirty = false;
    }

    const Vec3 camera = position_value (m_frame.params ().camera_pos);
    if (!std::isfinite (camera[0]) || !std::isfinite (camera[2]))
      return;
    const auto& p = m_params;
    const float period_x = float (p.width) * p.scale[0];
    const float period_z = float (p.height) * p.scale[2];
    auto& strips = m_cache_strips;
    strips.clear ();
    auto push_strip = [&] (float x0,
                           float y0,
                           float x1,
                           float y1,
                           float slot_x,
                           float slot_y,
                           float active,
                           float footprint,
                           float origin_x,
                           float origin_z,
                           float span,
                           float road_reach) {
      strips.push_back ({ x0, y0, x1, y1 });
      strips.push_back ({ slot_x, slot_y, active, footprint });
      strips.push_back ({ origin_x, origin_z, span, road_reach });
    };

    const bool cold_fill = !m_cache_global_valid;
    if (!m_cache_global_valid) {
      const float global_footprint =
        std::max (period_x, period_z) / cache_world_side;
      push_strip (0.0f,
                  1024.0f,
                  1024.0f,
                  2048.0f,
                  0.0f,
                  1024.0f,
                  cache_world_side,
                  global_footprint,
                  0.0f,
                  0.0f,
                  0.0f,
                  0.0f);
      m_cache_global_valid = true;
    }

    struct Span1D {
      int a, b;
    };
    auto wrap_axis = [] (std::int64_t a0, std::int64_t a1) {
      std::array<Span1D, 4> out {};
      int count = 0;
      const std::int64_t len = a1 - a0;
      if (len >= cache_ring_side) {
        out[count++] = { 0, int (cache_ring_side) + 2 };
        return std::pair (out, count);
      }
      auto mod = [] (std::int64_t v) -> int {
        const std::int64_t r = v % cache_ring_side;
        return int (r < 0 ? r + cache_ring_side : r);
      };
      const int start = mod (a0);
      const int end = start + int (len);
      bool touches_zero = false, touches_last = false;
      if (end <= int (cache_ring_side)) {
        out[count++] = { start + 1, end + 1 };
        touches_zero = (start == 0);
        touches_last = (end == int (cache_ring_side));
      } else {
        out[count++] = { start + 1, int (cache_ring_side) + 1 };
        out[count++] = { 1, end - int (cache_ring_side) + 1 };
        touches_zero = true;
        touches_last = true;
      }
      // Mirror ring texel 509 to slot pixel 0 and ring texel 0 to pixel 511.
      if (touches_last)
        out[count++] = { 0, 1 };
      if (touches_zero)
        out[count++] = { int (cache_ring_side) + 1, int (cache_ring_side) + 2 };
      return std::pair (out, count);
    };

    for (std::size_t i = 0; i < m_cache_levels.size (); ++i) {
      auto& lvl = m_cache_levels[i];
      const float span = cache_span_for (i, period_x, period_z);
      const float texel = span / float (cache_ring_side);
      const auto desired_ix = std::int64_t (
        std::floor (double (camera[0]) / texel - 0.5 * cache_ring_side));
      const auto desired_iz = std::int64_t (
        std::floor (double (camera[2]) / texel - 0.5 * cache_ring_side));
      std::int64_t next_ix = lvl.ix;
      std::int64_t next_iz = lvl.iz;
      if (!lvl.valid || std::abs (desired_ix - lvl.ix) >= cache_scroll_step)
        next_ix =
          floor_div64 (desired_ix, cache_scroll_step) * cache_scroll_step;
      if (!lvl.valid || std::abs (desired_iz - lvl.iz) >= cache_scroll_step)
        next_iz =
          floor_div64 (desired_iz, cache_scroll_step) * cache_scroll_step;
      const bool moved = !lvl.valid || next_ix != lvl.ix || next_iz != lvl.iz;
      if (!moved && m_cache_dirty_rects.empty ())
        continue;

      const float origin_x = float (double (next_ix) * texel);
      const float origin_z = float (double (next_iz) * texel);
      const float slot_x = float (cache_level_slots[i][0]);
      const float slot_y = float (cache_level_slots[i][1]);
      auto emit_rect = [&] (std::int64_t rx0,
                            std::int64_t rz0,
                            std::int64_t rx1,
                            std::int64_t rz1) {
        if (rx1 <= rx0 || rz1 <= rz0)
          return;
        const auto [xs, xn] = wrap_axis (rx0, rx1);
        const auto [ys, yn] = wrap_axis (rz0, rz1);
        for (int yi = 0; yi < yn; ++yi)
          for (int xi = 0; xi < xn; ++xi)
            push_strip (slot_x + float (xs[xi].a),
                        slot_y + float (ys[yi].a),
                        slot_x + float (xs[xi].b),
                        slot_y + float (ys[yi].b),
                        slot_x,
                        slot_y,
                        float (cache_ring_side),
                        texel,
                        origin_x,
                        origin_z,
                        span,
                        1.0f);
      };

      const std::int64_t dx = next_ix - lvl.ix;
      const std::int64_t dz = next_iz - lvl.iz;
      const bool whole = !lvl.valid || std::abs (dx) >= cache_ring_side ||
                         std::abs (dz) >= cache_ring_side;
      if (moved && whole) {
        push_strip (slot_x,
                    slot_y,
                    slot_x + 512.0f,
                    slot_y + 512.0f,
                    slot_x,
                    slot_y,
                    float (cache_ring_side),
                    texel,
                    origin_x,
                    origin_z,
                    span,
                    1.0f);
      } else if (moved) {
        if (dx > 0)
          emit_rect (lvl.ix + cache_ring_side,
                     next_iz,
                     next_ix + cache_ring_side,
                     next_iz + cache_ring_side);
        else if (dx < 0)
          emit_rect (next_ix, next_iz, lvl.ix, next_iz + cache_ring_side);

        const std::int64_t rem_x0 = dx < 0 ? lvl.ix : next_ix;
        const std::int64_t rem_x1 =
          dx > 0 ? lvl.ix + cache_ring_side : next_ix + cache_ring_side;
        if (dz > 0)
          emit_rect (rem_x0,
                     lvl.iz + cache_ring_side,
                     rem_x1,
                     next_iz + cache_ring_side);
        else if (dz < 0)
          emit_rect (rem_x0, next_iz, rem_x1, lvl.iz);
      }

      // Ground whose fine heights changed since the ring was painted: the
      // part of each such rectangle the ring holds, in any period's copy.
      if (!whole)
        for (const std::array<float, 4>& r : m_cache_dirty_rects)
          for (int wz = -1; wz <= 1; ++wz)
            for (int wx = -1; wx <= 1; ++wx) {
              const double x0 = double (r[0]) + wx * double (period_x);
              const double z0 = double (r[1]) + wz * double (period_z);
              const double x1 = double (r[2]) + wx * double (period_x);
              const double z1 = double (r[3]) + wz * double (period_z);
              emit_rect (
                std::max (next_ix, std::int64_t (std::floor (x0 / texel))),
                std::max (next_iz, std::int64_t (std::floor (z0 / texel))),
                std::min (next_ix + cache_ring_side,
                          std::int64_t (std::ceil (x1 / texel)) + 1),
                std::min (next_iz + cache_ring_side,
                          std::int64_t (std::ceil (z1 / texel)) + 1));
            }

      lvl.ix = next_ix;
      lvl.iz = next_iz;
      lvl.origin_x = origin_x;
      lvl.origin_z = origin_z;
      lvl.valid = true;
    }
    m_cache_dirty_rects.clear ();

    if (strips.empty ())
      return;

    if (cold_fill)
      m_frame.pause_dynamic_resolution ();

    Device& device = m_frame.device ();
    const Load load = cold_fill ? Load::discard : Load::load;
    RenderPassDesc pass;
    pass.label = "terrain material cache";
    pass.color_count = 4;
    for (std::size_t i = 0; i < 4; ++i)
      pass.colors[i] = { m_cache_atlas[i], load, Store::store };
    pass.waits[0] = { Stage::fragment, Stage::fragment };
    pass.wait_count = 1;
    device.begin_render_pass (pass);
    device.set_pipeline (m_cache_bake);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_block (stand, water));
    bind_ground_textures (stand);
    device.set_texture (2, fine_heights ());
    bind_roads ();
    device.set_buffer (
      5, device.upload (std::span<const std::array<float, 4>> (strips)));
    device.draw (6, std::uint32_t (strips.size () / 3));
    device.end_render_pass ();
  }

  shaders::terrain::Cache TerrainPass::terrain_cache_block () const {
    shaders::terrain::Cache cache {};
    const float period_x = float (m_params.width) * m_params.scale[0];
    const float period_z = float (m_params.height) * m_params.scale[2];
    auto fill = [&] (std::size_t i) -> std::array<float, 4> {
      const auto& lvl = m_cache_levels[i];
      const float span = cache_span_for (i, period_x, period_z);
      return { lvl.origin_x, lvl.origin_z, span, 1.0f / span };
    };
    cache.level0 = fill (0);
    cache.level1 = fill (1);
    cache.level2 = fill (2);
    cache.level3 = fill (3);
    cache.level4 = fill (4);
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
    const Vec3 eye = m_frame.scene_eye ();
    const auto& t = m_params;
    const auto chunk_d2 = [&] (const render::ChunkDraw& c) {
      const float x0 = float (c.x0) * t.scale[0] + c.offset_x;
      const float x1 = float (c.x0 + c.cells) * t.scale[0] + c.offset_x;
      const float z0 = float (c.z0) * t.scale[2] + c.offset_z;
      const float z1 = float (c.z0 + c.cells) * t.scale[2] + c.offset_z;
      const float dx = std::max ({ 0.0f, x0 - eye[0], eye[0] - x1 });
      const float dz = std::max ({ 0.0f, z0 - eye[2], eye[2] - z1 });
      return dx * dx + dz * dz;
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
      auto emit_range = [&] (std::size_t begin, std::size_t end) {
        while (begin < end) {
          const render::ChunkDraw& c = m_chunks[begin];
          const int lod = std::clamp (int (c.lod), 0, lod_count - 1);
          const bool patch = c.cells == render::terrain_patch_cells;
          shaders::terrain::Chunk chunk {};
          chunk.placement = { 0.0f,
                              0.0f,
                              lod_step[lod],
                              float (patch ? patch_verts (lod)
                                           : lod_verts[lod]) };
          chunk.morph = { c.morph_start,
                          c.morph_end,
                          lod_step[std::min (lod + 1, lod_count - 1)],
                          0 };
          // Consecutive chunks on the same grid share an indexed draw.
          // Keep the front-to-back order and each chunk's period offset.
          m_chunk_origins.clear ();
          do {
            const auto& next = m_chunks[begin++];
            m_chunk_origins.push_back ({ float (next.x0),
                                         float (next.z0),
                                         next.offset_x,
                                         next.offset_z });
          } while (begin < end && m_chunks[begin].lod == c.lod &&
                   m_chunks[begin].cells == c.cells &&
                   m_chunks[begin].morph_start == c.morph_start &&
                   m_chunks[begin].morph_end == c.morph_end);
          const std::span<const std::array<float, 4>> origins (m_chunk_origins);
          device.set_buffer (6, device.upload (origins));
          device.set_uniforms (2, chunk);
          device.draw_indexed (
            patch ? m_patch_indices[lod] : m_chunk_indices[lod],
            IndexType::uint32,
            patch ? m_patch_index_count[lod] : m_chunk_index_count[lod],
            std::uint32_t (m_chunk_origins.size ()));
        }
      };
      if (split > 0) {
        device.set_pipeline (m_draw);
        bind_ground_cached (stand, water);
        emit_range (0, split);
      }
      if (split < m_chunks.size ()) {
        device.set_pipeline (m_draw_far);
        bind_ground_cached (stand, water);
        emit_range (split, m_chunks.size ());
      }
    } else {
      device.set_pipeline (m_draw_live);
      bind_ground (stand, water);
      draw_chunks ();
    }
    draw_road_ribbons (stand, water);
  }

  void TerrainPass::draw_shadow_cascade (const render::ShadowCascade& cascade,
                                         std::size_t index,
                                         const Transient& caster_block,
                                         const TerrainStandInfo& stand,
                                         const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    const Vec3 focus = position_value (cascade.focus);
    device.set_pipeline (m_shadow_pipeline);
    device.set_buffer (0, caster_block);
    device.set_uniforms (1, terrain_block (stand, water));
    device.set_texture (0, m_heights);
    device.set_texture (2, fine_heights ());
    const auto& t = m_params;
    const int chunks_x = t.width / chunk_cells;
    const int chunks_z = t.height / chunk_cells;
    const float chunk_width = chunk_cells * t.scale[0];
    const float chunk_depth = chunk_cells * t.scale[2];
    const float reach = cascade.radius.numerical_value_in (u::m);
    if (!m_have || chunks_x <= 0 || chunks_z <= 0 || chunk_width <= 0.0f ||
        chunk_depth <= 0.0f || !std::isfinite (focus[0]) ||
        !std::isfinite (focus[2]) || !std::isfinite (reach) || reach < 0.0f)
      return;
    const float draw_reach =
      reach + 0.5f * std::hypot (chunk_width, chunk_depth);
    const int centre_x = int (std::floor (focus[0] / chunk_width));
    const int centre_z = int (std::floor (focus[2] / chunk_depth));
    const int reach_x = int (std::ceil (reach / chunk_width)) + 1;
    const int reach_z = int (std::ceil (reach / chunk_depth)) + 1;
    auto floor_div = [] (int v, int d) { return v / d - (v % d < 0 ? 1 : 0); };
    const bool large_world = std::max (t.scale[0], t.scale[2]) > 3.0f;
    const int lod = int (index == render::LocalShadowParams::near
                           ? (large_world ? render::TerrainLod::Subdivided
                                          : render::TerrainLod::Native)
                           : (large_world ? render::TerrainLod::Native
                                          : render::TerrainLod::Stride2));
    for (int z = centre_z - reach_z; z <= centre_z + reach_z; ++z)
      for (int x = centre_x - reach_x; x <= centre_x + reach_x; ++x) {
        const float dx = (x + 0.5f) * chunk_width - focus[0];
        const float dz = (z + 0.5f) * chunk_depth - focus[2];
        if (dx * dx + dz * dz > draw_reach * draw_reach)
          continue;
        const int wrap_x = floor_div (x, chunks_x);
        const int wrap_z = floor_div (z, chunks_z);
        shaders::terrain_shadow::Chunk chunk {};
        chunk.placement = { float ((x - wrap_x * chunks_x) * chunk_cells),
                            float ((z - wrap_z * chunks_z) * chunk_cells),
                            lod_step[lod],
                            float (lod_verts[lod]) };
        chunk.offset = {
          wrap_x * chunks_x * chunk_width, 0, wrap_z * chunks_z * chunk_depth, 0
        };
        device.set_uniforms (2, chunk);
        device.draw_indexed (
          m_chunk_indices[lod], IndexType::uint32, m_chunk_index_count[lod]);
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
    bind_roads ();
  }

  void TerrainPass::bind_ground (const TerrainStandInfo& stand,
                                 const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain_block (stand, water));
    bind_ground_textures (stand);
    m_frame.bind_world_gi (2, -1, -1);
    device.set_texture (
      13, m_snow.empty () ? m_frame.clear () : m_snow[m_snow_slot]);
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    device.set_texture (15, water.shore_surf ? water.shore_surf : water.still);
    bind_roads ();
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

  void TerrainPass::draw_road_ribbons (const TerrainStandInfo& stand,
                                       const TerrainWaterInfo& water) {
    const int bx_count = m_road_setup.buckets_x;
    const int bz_count = m_road_setup.buckets_z;
    if (!m_road_rows || m_road_segments.empty () || bx_count <= 0 ||
        bz_count <= 0 ||
        m_road_buckets.size () <
          2 * std::size_t (bx_count) * std::size_t (bz_count))
      return;
    Device& device = m_frame.device ();
    constexpr int rows = 33;
    constexpr int columns = 53;
    if (!m_ribbon_indices) {
      std::vector<std::uint32_t> indices;
      for (int row = 0; row + 1 < rows; ++row) {
        for (int x = 0; x < columns; ++x) {
          indices.push_back (std::uint32_t (row * columns + x));
          indices.push_back (std::uint32_t ((row + 1) * columns + x));
        }
        indices.push_back (0xffffffffu);
      }
      m_ribbon_indices = device.create_buffer (
        { .size = indices.size () * 4, .label = "road ribbon strips" },
        std::as_bytes (std::span (indices)));
      m_ribbon_index_count = std::uint32_t (indices.size ());
    }
    const auto& t = m_params;
    const float period_x = t.width * t.scale[0];
    const float period_z = t.height * t.scale[2];
    if (period_x <= 0.0f || period_z <= 0.0f)
      return;
    // Well inside where the finest level begins to morph away.
    const float reach = meters_value (ribbon_reach (t.scale[0] * u::m));
    const Vec3 camera = position_value (m_frame.params ().camera_pos);
    if (!std::isfinite (camera[0]) || !std::isfinite (camera[2]))
      return;
    const float cell_x = period_x / float (bx_count);
    const float cell_z = period_z / float (bz_count);
    const float cam_x =
      camera[0] - period_x * std::floor (camera[0] / period_x);
    const float cam_z =
      camera[2] - period_z * std::floor (camera[2] / period_z);
    int x0 = int (std::floor ((cam_x - reach) / cell_x));
    int x1 = int (std::floor ((cam_x + reach) / cell_x));
    int z0 = int (std::floor ((cam_z - reach) / cell_z));
    int z1 = int (std::floor ((cam_z + reach) / cell_z));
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
    m_ribbon_instances.clear ();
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
          const auto& [ax, az, bx_end, bz_end] = m_road_segments[stride * s];
          const float kind = m_road_segments[stride * s + 1][3];
          // Footpaths and faint paths are worn, not built; a bridge's deck is a
          // mesh.
          if (kind == 1.0f || kind == 2.0f || kind == 5.0f)
            continue;
          const float mx = 0.5f * (ax + bx_end);
          const float mz = 0.5f * (az + bz_end);
          const float ox = terrain::whole_periods (camera[0] - mx, period_x);
          const float oz = terrain::whole_periods (camera[2] - mz, period_z);
          const float half = 0.5f * std::hypot (bx_end - ax, bz_end - az);
          if (std::hypot (mx + ox - camera[0], mz + oz - camera[2]) >
              reach + half)
            continue;
          m_ribbon_instances.push_back ({ float (s), ox, oz, 0.0f });
        }
      }
    }
    if (m_ribbon_instances.empty ())
      return;
    if (use_terrain_cache ()) {
      device.set_pipeline (m_ribbon);
      bind_ground_cached (stand, water);
    } else {
      device.set_pipeline (m_ribbon_live);
      bind_ground (stand, water);
    }
    shaders::road_ribbon::Ribbon ribbon {};
    ribbon.grid = { float (rows),
                    float (columns),
                    m_road_setup.half_width + m_road_setup.shoulder,
                    0 };
    device.set_uniforms (2, ribbon);
    device.set_buffer (6,
                       device.upload (std::span<const std::array<float, 4>> (
                         m_ribbon_instances)));
    device.draw_indexed (m_ribbon_indices,
                         IndexType::uint32,
                         m_ribbon_index_count,
                         std::uint32_t (m_ribbon_instances.size ()));
  }

  void TerrainPass::draw_chunks () {
    Device& device = m_frame.device ();
    for (const render::ChunkDraw& c : m_chunks) {
      const int lod = std::clamp (int (c.lod), 0, lod_count - 1);
      const bool patch = c.cells == render::terrain_patch_cells;
      shaders::terrain::Chunk chunk {};
      chunk.placement = { float (c.x0),
                          float (c.z0),
                          lod_step[lod],
                          float (patch ? patch_verts (lod) : lod_verts[lod]) };
      chunk.morph = { c.morph_start,
                      c.morph_end,
                      lod_step[std::min (lod + 1, lod_count - 1)],
                      0 };
      chunk.offset = { c.offset_x, 0, c.offset_z, 0 };
      device.set_uniforms (2, chunk);
      device.draw_indexed (patch ? m_patch_indices[lod] : m_chunk_indices[lod],
                           IndexType::uint32,
                           patch ? m_patch_index_count[lod]
                                 : m_chunk_index_count[lod]);
    }
  }

  shaders::terrain::Terrain
  TerrainPass::terrain_block (const TerrainStandInfo& stand,
                              const TerrainWaterInfo& water) const {
    shaders::terrain::Terrain terrain {};
    terrain.snow_window = m_snow_window;
    const auto& p = m_params;
    terrain.scale = { p.scale[0], p.scale[1], p.scale[2], p.tex_scale };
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
    terrain.road_batter = {
      m_road_setup.cut_slope,
      m_road_setup.fill_slope,
      std::clamp (m_frame.params ().rain.numerical_value_in (one), 0.0f, 1.0f),
      0
    };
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
    for (const PendingFineTile& pending : m_pending_fine_tiles) {
      if (pending.slot_x >= 0 && pending.slot_x < 8 && pending.slot_z >= 0 &&
          pending.slot_z < 8) {
        const std::size_t word = static_cast<std::size_t> (pending.slot_z / 2);
        const unsigned bit =
          static_cast<unsigned> ((pending.slot_z % 2) * 8 + pending.slot_x);
        valid_mask[word] &= static_cast<std::uint16_t> (~(1u << bit));
      }
    }
    fine.mask = { float (valid_mask[0]),
                  float (valid_mask[1]),
                  float (valid_mask[2]),
                  float (valid_mask[3]) };
    return fine;
  }

  core::WorldLighting
  TerrainPass::world_lighting (Texture canopy_closure) const {
    core::WorldLighting lighting {};
    lighting.sea_level = m_params.sea_level;
    lighting.land_relief = m_params.land_relief;
    const float period_x = float (m_params.width) * m_params.scale[0];
    const float period_z = float (m_params.height) * m_params.scale[2];
    lighting.world_gi = {
      m_have && period_x > 0.0f ? 1.0f / period_x : 0.0f,
      m_have && period_z > 0.0f ? 1.0f / period_z : 0.0f,
      m_have ? 1.0f : 0.0f,
      canopy_closure ? 1.0f : 0.0f,
    };
    lighting.sky_gi = m_sky_gi;
    lighting.horizon_a = m_horizon_a;
    lighting.horizon_b = m_horizon_b;
    lighting.canopy_closure = canopy_closure;
    return lighting;
  }
}
