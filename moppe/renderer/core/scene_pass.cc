// Generic scene and HUD drawing: sky, rain, draw lists and meshes through
// uber pipelines, deferred glass, world-space Slug text, and HUD overlay.

#include <moppe/nhal/shader_units.hh>
#include <moppe/parallel.hh>
#include <moppe/render/model_scale.hh>
#include <moppe/renderer/core/scene_pass.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <optional>

namespace moppe::nhal::core {
  ScenePass::ScenePass (FrameContext& frame, ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = scene_target ();

    RenderPipelineDesc sky = scene;
    sky.program = &shaders::sky::program;
    sky.vertex = s.sky[0];
    sky.fragment = s.sky[1];
    sky.cull = Cull::none;
    sky.depth_write = false;
    m_sky = m_frame.scene_pipeline (sky);
    RenderPipelineDesc flight;
    flight.program = &shaders::flight_clouds::program;
    flight.vertex = s.flight_clouds[0];
    flight.fragment = s.flight_clouds[1];
    flight.color_formats[0] = Format::rgba16_float;
    flight.blend[0] = Blend::premultiplied;
    m_flight_clouds = device.create_render_pipeline (flight);
    m_cloud_shadow = device.create_compute_pipeline (
      { &shaders::cloud_shadow::program, s.cloud_shadow, "cloud shadow" });

    RenderPipelineDesc rain = scene;
    rain.program = &shaders::rain::program;
    rain.vertex = s.rain[0];
    rain.fragment = s.rain[1];
    rain.blend[0] = Blend::alpha;
    rain.depth_write = false;
    rain.cull = Cull::none;
    rain.label = "drizzle";
    m_rain = m_frame.scene_pipeline (rain);

    // Lettering over the surface it lies on: premultiplied by its coverage,
    // tested against the surface's depth but not writing it.
    RenderPipelineDesc lettering = scene;
    lettering.program = &shaders::world_text::program;
    lettering.vertex = s.world_text[0];
    lettering.fragment = s.world_text[1];
    lettering.blend[0] = Blend::premultiplied;
    lettering.depth_write = false;
    lettering.cull = Cull::none;
    lettering.label = "world text";
    m_world_text = m_frame.scene_pipeline (lettering);

    // What the scene hides of a label: where its surfaces are nearer.
    RenderPipelineDesc behind = lettering;
    behind.depth_compare = CompareOp::less;
    behind.label = "world labels behind";
    m_world_labels_behind = m_frame.scene_pipeline (behind);

    RenderPipelineDesc hud;
    hud.program = &shaders::hud::program;
    hud.vertex = s.hud[0];
    hud.fragment = s.hud[1];
    hud.color_formats[0] = device.surface_format ();
    hud.blend[0] = Blend::alpha;
    m_hud = device.create_render_pipeline (hud);

    RenderPipelineDesc dial = hud;
    dial.program = &shaders::dial::program;
    dial.vertex = s.dial[0];
    dial.fragment = s.dial[1];
    dial.label = "action wheel";
    m_dial = device.create_render_pipeline (dial);

    RenderPipelineDesc text = hud;
    text.program = &shaders::slug_text::program;
    text.vertex = s.slug_text[0];
    text.fragment = s.slug_text[1];
    m_slug_text = device.create_render_pipeline (text);

    RenderPipelineDesc bezier = hud;
    bezier.program = &shaders::hud_bezier::program;
    bezier.vertex = s.hud_bezier[0];
    bezier.fragment = s.hud_bezier[1];
    bezier.label = "hud bezier";
    m_hud_bezier = device.create_render_pipeline (bezier);

    // Pre-warm the draw-list pipeline states used on every world frame so
    // the opening title screen does not stall compiling them lazily.
    for (const int key : { 28, 12, 23, 5, 21, 7 }) {
      render::DrawState state;
      state.blend = (key & 1) != 0;
      state.additive = (key & 2) != 0;
      state.depth_test = (key & 4) != 0;
      state.depth_write = (key & 8) != 0;
      state.cull = (key & 16) != 0;
      uber (state);
      if (key == 5 || key == 7) {
        state.sprite = true;
        uber (state);
      }
      if (state.depth_write)
        uber (state, false, true);
    }
  }

  void ScenePass::ensure_cloud_textures () {
    if (m_cloud_shape && m_cloud_weather)
      return;
    Device& device = m_frame.device ();

    // Deterministic bit-identical integer hashes for tileable 3D/2D procedural
    // cloud volumes, baked in parallel at startup.
    auto hash3 = [] (int x, int y, int z, std::uint32_t seed) -> std::uint32_t {
      std::uint32_t h = static_cast<std::uint32_t> (x) * 374761393u +
                        static_cast<std::uint32_t> (y) * 668265263u +
                        static_cast<std::uint32_t> (z) * 2147483647u +
                        seed * 1597334677u;
      h = (h ^ (h >> 13)) * 1274126177u;
      return h ^ (h >> 16);
    };
    auto hash_f = [] (std::uint32_t h) -> noise_signal_t {
      return float (h & 0x00ffffffu) * (1.0f / 16777216.0f) * noise_signal[one];
    };
    auto wrap_i = [] (int i, int p) -> int { return ((i % p) + p) % p; };
    auto fade = [] (float t) -> float {
      return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    };
    auto pack = [] (noise_signal_t v) -> std::uint8_t {
      return std::uint8_t (std::lround (
        255.0f * std::clamp (v.numerical_value_in (one), 0.0f, 1.0f)));
    };

    // Periodic 3D inverted Worley (billowing cauliflower puffs in [0, 1]).
    auto worley3 = [&] (proportion_t u,
                        proportion_t v,
                        proportion_t w,
                        int cells,
                        std::uint32_t seed) -> noise_signal_t {
      const float fx = u.numerical_value_in (one) * float (cells);
      const float fy = v.numerical_value_in (one) * float (cells);
      const float fz = w.numerical_value_in (one) * float (cells);
      const int ix = int (std::floor (fx));
      const int iy = int (std::floor (fy));
      const int iz = int (std::floor (fz));
      float min_d2 = 1e9f;
      for (int dz = -1; dz <= 1; ++dz) {
        const int cz = wrap_i (iz + dz, cells);
        for (int dy = -1; dy <= 1; ++dy) {
          const int cy = wrap_i (iy + dy, cells);
          for (int dx = -1; dx <= 1; ++dx) {
            const int cx = wrap_i (ix + dx, cells);
            const std::uint32_t h = hash3 (cx, cy, cz, seed);
            const noise_signal_t jx = hash_f (h);
            const noise_signal_t jy = hash_f (h * 1664525u + 1013904223u);
            const noise_signal_t jz = hash_f (h * 22695477u + 1u);
            const float px = float (ix + dx) + 0.12f +
                             0.76f * jx.numerical_value_in (one) - fx;
            const float py = float (iy + dy) + 0.12f +
                             0.76f * jy.numerical_value_in (one) - fy;
            const float pz = float (iz + dz) + 0.12f +
                             0.76f * jz.numerical_value_in (one) - fz;
            const float d2 = px * px + py * py + pz * pz;
            if (d2 < min_d2)
              min_d2 = d2;
          }
        }
      }
      return std::clamp (1.0f - std::sqrt (min_d2) * 0.92f, 0.0f, 1.0f) *
             noise_signal[one];
    };

    // Periodic 3D gradient Perlin noise in [0, 1].
    auto grad3 = [&] (int x,
                      int y,
                      int z,
                      float dx,
                      float dy,
                      float dz,
                      std::uint32_t seed) -> noise_signal_t {
      constexpr std::array<std::array<float, 3>, 12> dirs { {
        { 1, 1, 0 },
        { -1, 1, 0 },
        { 1, -1, 0 },
        { -1, -1, 0 },
        { 1, 0, 1 },
        { -1, 0, 1 },
        { 1, 0, -1 },
        { -1, 0, -1 },
        { 0, 1, 1 },
        { 0, -1, 1 },
        { 0, 1, -1 },
        { 0, -1, -1 },
      } };
      const auto& g = dirs[hash3 (x, y, z, seed) % 12u];
      return (g[0] * dx + g[1] * dy + g[2] * dz) * noise_signal[one];
    };
    auto perlin3 = [&] (proportion_t u,
                        proportion_t v,
                        proportion_t w,
                        int cells,
                        std::uint32_t seed) -> noise_signal_t {
      const float fx = u.numerical_value_in (one) * float (cells);
      const float fy = v.numerical_value_in (one) * float (cells);
      const float fz = w.numerical_value_in (one) * float (cells);
      const int x0 = int (std::floor (fx));
      const int y0 = int (std::floor (fy));
      const int z0 = int (std::floor (fz));
      const float tx = fx - float (x0);
      const float ty = fy - float (y0);
      const float tz = fz - float (z0);
      const float ux = fade (tx);
      const float uy = fade (ty);
      const float uz = fade (tz);
      const int ix0 = wrap_i (x0, cells), ix1 = wrap_i (x0 + 1, cells);
      const int iy0 = wrap_i (y0, cells), iy1 = wrap_i (y0 + 1, cells);
      const int iz0 = wrap_i (z0, cells), iz1 = wrap_i (z0 + 1, cells);
      const noise_signal_t c000 = grad3 (ix0, iy0, iz0, tx, ty, tz, seed);
      const noise_signal_t c100 = grad3 (ix1, iy0, iz0, tx - 1, ty, tz, seed);
      const noise_signal_t c010 = grad3 (ix0, iy1, iz0, tx, ty - 1, tz, seed);
      const noise_signal_t c110 =
        grad3 (ix1, iy1, iz0, tx - 1, ty - 1, tz, seed);
      const noise_signal_t c001 = grad3 (ix0, iy0, iz1, tx, ty, tz - 1, seed);
      const noise_signal_t c101 =
        grad3 (ix1, iy0, iz1, tx - 1, ty, tz - 1, seed);
      const noise_signal_t c011 =
        grad3 (ix0, iy1, iz1, tx, ty - 1, tz - 1, seed);
      const noise_signal_t c111 =
        grad3 (ix1, iy1, iz1, tx - 1, ty - 1, tz - 1, seed);
      const noise_signal_t x00 = c000 + ux * (c100 - c000);
      const noise_signal_t x10 = c010 + ux * (c110 - c010);
      const noise_signal_t x01 = c001 + ux * (c101 - c001);
      const noise_signal_t x11 = c011 + ux * (c111 - c011);
      const noise_signal_t y0v = x00 + uy * (x10 - x00);
      const noise_signal_t y1v = x01 + uy * (x11 - x01);
      return std::clamp (0.5f * noise_signal[one] +
                           0.65f * (y0v + uz * (y1v - y0v)),
                         0.0f * noise_signal[one],
                         1.0f * noise_signal[one]);
    };

    // 1. Cloud billows. Keep the 8 slices across in step with
    // sample-cloud-volume. Each slice carries one periodic texel
    // around its edges, so two bilinear taps suffice per sample.
    constexpr int period = 46;
    constexpr int slices = 48;
    constexpr int tile_sz = period + 2;
    constexpr int atlas_w = tile_sz * 8;
    constexpr int atlas_h = tile_sz * (slices / 8);
    std::vector<std::uint8_t> shape (
      std::size_t (atlas_w) * std::size_t (atlas_h) * 4u, 0);
    parallel_for (slices, 2, [&] (std::size_t z_begin, std::size_t z_end) {
      std::array<std::uint8_t, period * period * 4> slice_buf {};
      for (std::size_t iz = z_begin; iz < z_end; ++iz) {
        const proportion_t w =
          (float (iz) + 0.5f) / float (slices) * proportion[one];
        for (int iy = 0; iy < period; ++iy) {
          const proportion_t v =
            (float (iy) + 0.5f) / float (period) * proportion[one];
          for (int ix = 0; ix < period; ++ix) {
            const proportion_t u =
              (float (ix) + 0.5f) / float (period) * proportion[one];
            const noise_signal_t w1 = worley3 (u, v, w, 4, 11u);
            const noise_signal_t w2 = worley3 (u, v, w, 8, 23u);
            const noise_signal_t w3 = worley3 (u, v, w, 14, 37u);
            const noise_signal_t w4 = worley3 (u, v, w, 20, 53u);
            const noise_signal_t p = 0.55f * perlin3 (u, v, w, 4, 71u) +
                                     0.30f * perlin3 (u, v, w, 8, 83u) +
                                     0.15f * perlin3 (u, v, w, 16, 97u);
            // Keep the large lobes convex. Inverting the Worley term
            // in a Perlin remap flattened the very crests it shaped.
            const noise_signal_t base = 0.56f * w1 + 0.19f * w2 + 0.25f * p;
            const noise_signal_t med = 0.68f * w2 + 0.32f * w3;
            const noise_signal_t hi = 0.63f * w3 + 0.37f * w4;
            const noise_signal_t wisp = 0.52f * p + 0.48f * w4;
            const std::size_t o =
              (std::size_t (iy) * period + std::size_t (ix)) * 4u;
            slice_buf[o + 0] = pack (base);
            slice_buf[o + 1] = pack (med);
            slice_buf[o + 2] = pack (hi);
            slice_buf[o + 3] = pack (wisp);
          }
        }
        const int tx = int (iz) % 8;
        const int ty = int (iz) / 8;
        for (int ly = 0; ly < tile_sz; ++ly) {
          const int sy = wrap_i (ly - 1, period);
          const int gy = ty * tile_sz + ly;
          for (int lx = 0; lx < tile_sz; ++lx) {
            const int sx = wrap_i (lx - 1, period);
            const int gx = tx * tile_sz + lx;
            const std::size_t src =
              (std::size_t (sy) * period + std::size_t (sx)) * 4u;
            const std::size_t dst =
              (std::size_t (gy) * atlas_w + std::size_t (gx)) * 4u;
            for (std::size_t c = 0; c < 4u; ++c)
              shape[dst + c] = slice_buf[src + c];
          }
        }
      }
    });

    // 2. Tileable 256x256 RGBA8 macro weather, cloud-type, fibrous cirrus,
    //    and storm/overcast billow map.
    auto value2 = [&] (float u, float v, int cells, std::uint32_t seed) {
      const float fx = u * float (cells);
      const float fy = v * float (cells);
      const int x0 = int (std::floor (fx));
      const int y0 = int (std::floor (fy));
      const float tx = fade (fx - float (x0));
      const float ty = fade (fy - float (y0));
      const int ix0 = wrap_i (x0, cells), ix1 = wrap_i (x0 + 1, cells);
      const int iy0 = wrap_i (y0, cells), iy1 = wrap_i (y0 + 1, cells);
      const noise_signal_t a = hash_f (hash3 (ix0, iy0, 0, seed));
      const noise_signal_t b = hash_f (hash3 (ix1, iy0, 0, seed));
      const noise_signal_t c = hash_f (hash3 (ix0, iy1, 0, seed));
      const noise_signal_t d = hash_f (hash3 (ix1, iy1, 0, seed));
      return (a + tx * (b - a)) +
             ty * ((c + tx * (d - c)) - (a + tx * (b - a)));
    };
    auto fbm2 = [&] (float u, float v, int base_cells, std::uint32_t seed) {
      return 0.50f * value2 (u, v, base_cells, seed) +
             0.25f * value2 (u, v, base_cells * 2, seed + 17u) +
             0.15f * value2 (u, v, base_cells * 4, seed + 31u) +
             0.10f * value2 (u, v, base_cells * 8, seed + 53u);
    };
    constexpr int weather_side = 256;
    std::vector<std::uint8_t> weather (
      std::size_t (weather_side) * std::size_t (weather_side) * 4u, 0);
    parallel_for (
      weather_side, 16, [&] (std::size_t y_begin, std::size_t y_end) {
        for (std::size_t y = y_begin; y < y_end; ++y) {
          const float v = (float (y) + 0.5f) / float (weather_side);
          for (int x = 0; x < weather_side; ++x) {
            const float u = (float (x) + 0.5f) / float (weather_side);
            const float wx =
              fbm2 (u, v, 3, 211u).numerical_value_in (one) - 0.5f;
            const float wy =
              fbm2 (u + 0.37f, v + 0.61f, 3, 223u).numerical_value_in (one) -
              0.5f;
            // Domain-warped cloud streets with open Nordic sky lanes.
            const noise_signal_t cov_raw =
              fbm2 (u + 0.14f * wx, v + 0.14f * wy, 3, 229u);
            const noise_signal_t cov =
              std::clamp ((cov_raw - 0.16f * noise_signal[one]) / 0.68f,
                          0.0f * noise_signal[one],
                          1.0f * noise_signal[one]);
            // Independent vertical cloud type (stratocumulus -> congestus).
            const noise_signal_t ctype = std::clamp (
              fbm2 (u + 0.10f * wy, v - 0.10f * wx, 2, 241u) * 1.35f -
                0.18f * noise_signal[one],
              0.0f * noise_signal[one],
              1.0f * noise_signal[one]);
            // Anisotropic wind-sheared high ice-crystal cirrus & mare's tails.
            const float cu = u + 0.16f * wx;
            const float cv = v + 0.06f * wy;
            const noise_signal_t c_broad =
              value2 (cu, cv * 2.0f, 3, 257u) * 0.55f +
              value2 (cu * 2.0f, cv * 4.0f, 4, 269u) * 0.30f +
              value2 (cu * 3.0f, cv * 8.0f, 6, 281u) * 0.15f;
            const noise_signal_t cirrus =
              std::clamp ((c_broad - 0.36f * noise_signal[one]) / 0.44f,
                          0.0f * noise_signal[one],
                          1.0f * noise_signal[one]);
            // Rolling dark-belly / bright-rift storm stratocumulus texture.
            const noise_signal_t storm =
              std::clamp (fbm2 (u + 0.08f * wx, v + 0.08f * wy, 5, 307u),
                          0.0f * noise_signal[one],
                          1.0f * noise_signal[one]);
            const std::size_t dst =
              (y * std::size_t (weather_side) + std::size_t (x)) * 4u;
            weather[dst + 0] = pack (cov);
            weather[dst + 1] = pack (ctype);
            weather[dst + 2] = pack (cirrus);
            weather[dst + 3] = pack (storm);
          }
        }
      });

    m_cloud_shape = device.create_texture ({ std::uint32_t (atlas_w),
                                             std::uint32_t (atlas_h),
                                             Format::rgba8_unorm,
                                             usage_sampled,
                                             1,
                                             "cloud shape volume" });
    m_cloud_weather = device.create_texture ({ std::uint32_t (weather_side),
                                               std::uint32_t (weather_side),
                                               Format::rgba8_unorm,
                                               usage_sampled,
                                               1,
                                               "cloud weather map" });
    device.write_texture (
      m_cloud_shape, std::as_bytes (std::span (shape)), atlas_w * 4, 0);
    device.write_texture (m_cloud_weather,
                          std::as_bytes (std::span (weather)),
                          weather_side * 4,
                          0);
  }

  void ScenePass::bake_cloud_shadow () {
    if (!m_frame.shows_cloud_shadow ())
      return;
    ensure_cloud_textures ();
    Device& device = m_frame.device ();
    const std::array<TextureUse, 2> cloud_tex { {
      { m_cloud_shape, TextureAccess::sampled },
      { m_cloud_weather, TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> cloud_buf { {
      { m_frame.cloud_shade (), BufferAccess::write },
    } };
    device.begin_compute_pass (
      { "cloud shadow", { cloud_tex, cloud_buf, true } });
    device.set_pipeline (m_cloud_shadow);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_texture (0, m_cloud_shape);
    device.set_texture (1, m_cloud_weather);
    device.set_buffer (1, m_frame.cloud_shade ());
    device.dispatch (cloud_shadow_cells / 8u, cloud_shadow_cells / 8u);
    device.end_compute_pass ();
  }

  void ScenePass::draw_sky (const render::SkyParams&) {
    ensure_cloud_textures ();
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    m_in_clouds = y_of (m_frame.params ().camera_pos) > 1140.0f * u::m &&
                  m_frame.params ().cloud_cover > 0.0f * proportion[one];
    device.set_pipeline (m_sky);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_texture (0, m_cloud_shape);
    device.set_texture (1, m_cloud_weather);
    device.draw (3);
  }

  void ScenePass::draw_list (const render::DrawList& list,
                             std::uint64_t motion_id) {
    if (list.empty () || m_shadow.casting ())
      return;
    draw_stream ({ list.vertices (), {}, list.runs (), list.origin (), 0 },
                 nullptr,
                 motion_id);
  }

  void ScenePass::draw_stream (const render::DeformedMesh& stream,
                               const NhalMesh* topology,
                               std::uint64_t motion_id) {
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    const auto now = stream.vertices;
    const Transient vertices = device.upload (now);
    std::optional<Transient> before;
    position_t previous_origin = stream.origin;
    if (motion_id) {
      auto [previous, current] = m_streams.record (motion_id);
      if (previous && previous->matches (stream)) {
        previous_origin = previous->origin;
        before = device.upload (std::span (previous->positions));
      }
      current.capture (stream);
    }
    draw_runs (vertices,
               topology,
               stream.runs,
               { {}, stream.origin },
               { {}, previous_origin },
               {},
               before ? &*before : nullptr);
  }

  void ScenePass::draw_mesh (const render::Mesh& mesh,
                             const render::MeshTransform& placement,
                             std::uint64_t motion_id) {
    const auto model = render::ModelScale::placed (placement);
    const auto& m = static_cast<const NhalMesh&> (mesh);
    if (!m.vertices)
      return;
    if (m_shadow.casting ()) {
      m_shadow.record_caster (&m, model);
      return;
    }
    if (!in_scene (m, model))
      return;
    m_frame.open_scene ();
    auto previous = model;
    if (motion_id) {
      auto [prior, current] = m_models.record (motion_id);
      if (prior)
        previous = *prior;
      current = model;
    }
    if (model.dissolve > proportion_t {}) {
      if (model.dissolve < 1.f * proportion[one])
        for (const auto& run : m.runs) {
          const auto* texture = static_cast<const NhalTexture*> (run.texture);
          m_covers.push_back (
            { {},
              {},
              m.shared_from_this (),
              texture ? texture->shared_from_this () : nullptr,
              run,
              model,
              previous });
        }
      return;
    }
    draw_runs ({}, &m, m.runs, model, previous);
  }

  // Composite a solid assembly over an already lit scene. First find
  // its nearest skin, otherwise a roof with boards, seams, insulation
  // and a ceiling fades at four different speeds. While the wall is
  // dissolving, leave the room's motion and material guides intact.
  void ScenePass::draw_covers () {
    if (m_covers.empty ())
      return;
    m_frame.open_scene ();
    for (bool mask : { true, false })
      for (const GlassRun& g : m_covers) {
        auto state = g.run.state;
        if (mask && (state.glass || !state.depth_write))
          continue;
        state.depth_write = mask;
        state.blend = !mask;
        draw_runs (g.vertices,
                   g.mesh.get (),
                   std::span (&g.run, 1),
                   g.model,
                   g.previous,
                   uber (state, mask));
      }
    m_covers.clear ();
  }

  void ScenePass::draw_model_glass () {
    if (m_glass.empty ())
      return;
    m_frame.open_scene ();
    for (const GlassRun& g : m_glass)
      draw_runs (g.vertices,
                 g.mesh.get (),
                 std::span (&g.run, 1),
                 g.model,
                 g.previous,
                 uber (g.run.state),
                 g.previous_positions.data ? &g.previous_positions : nullptr);
    m_glass.clear ();
  }

  // Behind the wings but in front of the land and sea. The ordinary
  // sky draw has already shaded the pixels without a depth sample.
  void ScenePass::draw_flight_clouds () {
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    RenderPassDesc pass;
    pass.label = "flight clouds";
    pass.color_count = 1;
    pass.colors[0] = { m_frame.scene_color (), Load::load, Store::store };
    device.begin_render_pass (pass);
    device.set_viewport (0.0f,
                         0.0f,
                         float (m_frame.scene_width ()),
                         float (m_frame.scene_height ()));
    device.set_pipeline (m_flight_clouds);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_texture (0, m_cloud_shape);
    device.set_texture (1, m_cloud_weather);
    device.set_texture (2, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
  }

  void ScenePass::flush_deferred_scene_draws () {
    if (m_in_clouds) {
      draw_flight_clouds ();
      m_in_clouds = false;
    }
    const scale_factor_t rain = m_frame.params ().rain;
    if (!m_frame.scene_begun () || !m_glass.empty () ||
        rain > 0.0f * scale_factor[one])
      m_frame.open_scene ();
    draw_model_glass ();
    draw_covers ();
    if (rain > 0.0f * scale_factor[one]) {
      // The rain, last in the scene so it falls in front of everything it
      // does not pass behind: 1 is a drizzle, and heavier rain is more
      // drops of it, up to a downpour at 2.5.
      const scale_factor_t intensity =
        std::min (rain, 2.5f * scale_factor[one]);
      const auto drops =
        std::uint32_t (7000.0f * intensity.numerical_value_in (one));
      if (drops > 0) {
        Device& device = m_frame.device ();
        device.set_pipeline (m_rain);
        device.set_buffer (0, m_frame.frame_block ());
        device.set_buffer (1, m_frame.weather_block ());
        device.draw (6, drops);
      }
    }
  }

  void ScenePass::draw_world_text (const render::WorldText& text) {
    const auto& placed = static_cast<const NhalWorldText&> (text);
    if (placed.runs.empty () || m_shadow.casting () || m_frame.scene_closed ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_world_text);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    m_frame.bind_world_gi (10, 11, 12, 9);
    for (const NhalWorldText::Run& run : placed.runs) {
      const auto& glyphs = static_cast<const NhalGlyphSet&> (*run.glyphs);
      device.set_buffer (1, run.quads);
      device.set_buffer (2, glyphs.curves);
      device.set_buffer (3, glyphs.bands);
      device.draw (6, run.count);
    }
  }

  void ScenePass::draw_world_labels (const render::TextList& text) {
    if (text.empty () || m_shadow.casting () || m_frame.scene_closed ())
      return;
    m_frame.open_scene ();
    Device& device = m_frame.device ();
    // Behind the scene's surfaces faintly, then in front of them.
    m_faint_labels.clear ();
    if (std::ranges::any_of (text.quads (),
                             [] (const auto& q) { return q.glyph[3] == 1; })) {
      m_faint_labels = text.quads ();
      for (render::GlyphQuad& quad : m_faint_labels)
        quad.color[3] *= quad.glyph[3] == 1 ? 0.3f : 0.f;
    }
    for (const bool behind : { true, false }) {
      if (behind && m_faint_labels.empty ())
        continue;
      const std::vector<render::GlyphQuad>& quads =
        behind ? m_faint_labels : text.quads ();
      device.set_pipeline (behind ? m_world_labels_behind : m_world_text);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      m_frame.bind_world_gi (10, 11, 12, 9);
      for (const render::TextList::Run& run : text.runs ()) {
        const auto* glyphs =
          static_cast<const NhalGlyphSet*> (run.glyphs.get ());
        if (!glyphs || !run.count || run.first > quads.size () ||
            run.count > quads.size () - run.first)
          continue;
        device.set_buffer (
          1, device.upload (std::span (quads).subspan (run.first, run.count)));
        device.set_buffer (2, glyphs->curves);
        device.set_buffer (3, glyphs->bands);
        device.draw (6, run.count);
      }
    }
  }

  void ScenePass::draw_hud_dial (const render::Dial& dial) {
    if (dial.radius <= points_t {})
      return;
    Device& device = m_frame.device ();
    const auto& env = m_frame.params ();
    const auto& sun = direction_value (env.sun_dir);
    const auto& sky = direction_value (env.sky_sun_dir);
    const auto day = std::clamp (.53f + sky[1] * 3.8f, 0.f, 1.f);
    const auto fire = env.lamp_reach > meters_t {} ? (1.f - day) : 0.f;
    // A little tint from the world behind the translucent menu.
    const auto key = normalized (
      Vec3 (.35f + .78f * dot (sun, direction_value (env.cam_right)),
            -.72f - .25f * dot (sun, direction_value (env.cam_up)),
            0.f));
    shaders::dial::Dial u {};
    u.projection =
      matrix (Mat4::hud_ortho (m_frame.width_pts (), m_frame.height_pts ()));
    const auto r = points_value (dial.radius);
    u.placement = { points_value (dial.x),
                    points_value (dial.y),
                    r,
                    1.f / (r * m_frame.scale_factor ()) };
    u.relief = { dial.ratio.numerical_value_in (one),
                 dial.taper.numerical_value_in (one),
                 dial.boss.numerical_value_in (one),
                 dial.lift.numerical_value_in (one) };
    const auto a = radians_value (dial.selected);
    u.bearing = { std::cos (a), -std::sin (a), float (dial.divisions), 0.f };
    u.lighting = { key[0], key[1], day, 0.f };
    u.finish = { .72f + .28f * day + .22f * fire,
                 .81f + .19f * day,
                 1.09f - .1f * day - .14f * fire,
                 device.surface_format () == Format::rgba16_float ? 1.f : 0.f };
    device.set_pipeline (m_dial);
    device.set_uniforms (0, u);
    device.draw (6, 1);
  }

  void ScenePass::draw_hud_text (const render::TextList& text) {
    m_hud_text = text;
  }

  void
  ScenePass::draw_hud_curves (const render::CurveList& curves,
                              const std::function<void ()>& ensure_present) {
    if (curves.empty ())
      return;
    if (ensure_present)
      ensure_present ();
    Device& device = m_frame.device ();
    shaders::hud_bezier::Hud hud {};
    hud.projection =
      matrix (Mat4::hud_ortho (m_frame.width_pts (), m_frame.height_pts ()));
    hud.output = { device.surface_format () == Format::rgba16_float ? 1.0f
                                                                    : 0.0f,
                   m_frame.scale_factor (),
                   0,
                   0 };
    device.set_pipeline (m_hud_bezier);
    device.set_uniforms (0, hud);
    const auto& list = curves.curves ();
    // Upload in batches of at most 8192 curves (768 KB) so large 80 km vector
    // layers never exceed a backend's transient upload buffer slice.
    constexpr std::size_t batch = 8192;
    for (std::size_t first = 0; first < list.size (); first += batch) {
      const std::size_t count = std::min (batch, list.size () - first);
      device.set_buffer (
        1, device.upload (std::span (list).subspan (first, count)));
      device.draw (6, std::uint32_t (count));
    }
  }

  void ScenePass::draw_hud (const render::DrawList& list,
                            const std::function<void ()>& ensure_present) {
    if (ensure_present)
      ensure_present ();
    Device& device = m_frame.device ();
    shaders::hud::Hud hud {};
    hud.projection =
      matrix (Mat4::hud_ortho (m_frame.width_pts (), m_frame.height_pts ()));
    hud.output = { device.surface_format () == Format::rgba16_float ? 1.0f
                                                                    : 0.0f,
                   m_frame.scale_factor (),
                   0,
                   0 };
    if (!list.empty ()) {
      device.set_pipeline (m_hud);
      device.set_uniforms (0, hud);
      const auto& verts = list.vertices ();
      const Transient vertices = device.upload (std::span (verts));
      for (const render::DrawList::Run& run : list.runs ()) {
        if (!run.count || run.first > verts.size () ||
            run.count > verts.size () - run.first)
          continue;
        const std::uint32_t first =
          m_frame.first_vertex_counts () ? run.first : 0;
        device.set_buffer (1,
                           advanced (vertices,
                                     std::uint64_t (run.first - first) *
                                       sizeof (render::Vertex)));
        device.set_texture (0, m_frame.texture_or_white (run.texture));
        device.draw (run.count, 1, first);
      }
    }
    if (!m_hud_text.empty ()) {
      device.set_pipeline (m_slug_text);
      device.set_uniforms (0, hud);
      const auto& quads = m_hud_text.quads ();
      for (const render::TextList::Run& run : m_hud_text.runs ()) {
        const auto* glyphs =
          static_cast<const NhalGlyphSet*> (run.glyphs.get ());
        if (!glyphs || !run.count || run.first > quads.size () ||
            run.count > quads.size () - run.first)
          continue;
        // Each run's quads in a slice of their own: Direct3D's instance
        // index does not count from a draw's first instance.
        device.set_buffer (
          1, device.upload (std::span (quads).subspan (run.first, run.count)));
        device.set_buffer (2, glyphs->curves);
        device.set_buffer (3, glyphs->bands);
        device.draw (6, run.count);
      }
      m_hud_text.clear ();
    }
  }

  bool ScenePass::in_scene (position_t centre, meters_t radius) const {
    const float r = meters_value (radius);
    return MeshBounds { centre, displacement (Vec3 (r, r, r)) }.visible (
      m_frame.scene_view_proj ());
  }

  bool ScenePass::in_scene (const NhalMesh& mesh,
                            const render::MeshTransform& model) const {
    // Wind moves vertices outside their baked bounds.
    if (mesh.wind)
      return true;
    const Mat4 local = model.relative_to (m_frame.scene_eye ());
    return mesh.bounds.visible (m_frame.scene_view_proj_rel () * local,
                                { 0, 0, m_frame.width (), m_frame.height () });
  }

  float ScenePass::scene_focal_pixels () const {
    return 0.5f * float (m_frame.scene_height ()) *
           std::abs (m_frame.params ().proj.at (1, 1));
  }

  Pipeline
  ScenePass::uber (const render::DrawState& state, bool mask, bool opaque) {
    const bool enclosed = opaque && state.enclosed;
    const int key = (state.blend ? 1 : 0) | (state.additive ? 2 : 0) |
                    (state.depth_test ? 4 : 0) | (state.depth_write ? 8 : 0) |
                    (state.cull ? 16 : 0) | (mask ? 32 : 0) |
                    (state.raster ? 64 : 0) | (opaque ? 128 : 0) |
                    (enclosed ? 256 : 0);
    // Only the two prewarmed SpriteBatch states share this cache.
    // Keep room clipping, depth masks and other states on the general path.
    const bool sprite = state.sprite && (key == 5 || key == 7) &&
                        m_frame.params ().cutaway.amount <= proportion_t {};
    Pipeline& pipeline = sprite ? m_sprites[state.additive] : m_uber[key];
    if (pipeline)
      return pipeline;
    const WorldShaders& s = m_frame.shaders ();
    RenderPipelineDesc desc;
    if (sprite) {
      desc.program = &shaders::sprite::program;
      desc.vertex = s.sprite[0];
      desc.fragment = s.sprite[1];
      desc.label = "unlit sprites";
    } else if (state.raster) {
      desc.program = &shaders::raster::program;
      desc.vertex = s.raster[0];
      desc.fragment = s.raster[1];
    } else if (enclosed) {
      desc.program = &shaders::enclosed::program;
      desc.vertex = s.enclosed[0];
      desc.fragment = s.enclosed[1];
    } else if (opaque) {
      desc.program = &shaders::opaque_mesh::program;
      desc.vertex = s.opaque_mesh[0];
      desc.fragment = s.opaque_mesh[1];
    } else {
      desc.program = &shaders::uber::program;
      desc.vertex = s.uber[0];
      desc.fragment = s.uber[1];
    }
    desc.color_formats[0] = Format::rgba16_float;
    desc.color_formats[1] = Format::rg16_float;
    desc.color_count = 2;
    desc.blend[0] = state.additive ? Blend::additive
                    : state.blend  ? Blend::alpha
                                   : Blend::none;
    desc.preserve_color[0] = mask;
    desc.preserve_color[1] =
      mask || (!state.depth_write && (state.blend || state.additive));
    desc.depth_format = Format::d32_float;
    desc.depth_compare =
      state.depth_test ? CompareOp::greater_equal : CompareOp::always;
    desc.depth_write = state.depth_write;
    desc.cull = state.cull ? Cull::back : Cull::none;
    pipeline = m_frame.scene_pipeline (desc);
    std::cerr << "moppe: NHAL draw-list pipeline " << key << " (blend "
              << state.blend << ", additive " << state.additive
              << ", depth test " << state.depth_test << ", write "
              << state.depth_write << ", cull " << state.cull << ")"
              << std::endl;
    return pipeline;
  }

  void ScenePass::draw_runs (const Transient& streamed,
                             const NhalMesh* mesh,
                             std::span<const render::DrawList::Run> runs,
                             const render::MeshTransform& model,
                             const render::MeshTransform& previous,
                             Pipeline program,
                             const Transient* streamed_before) {
    Device& device = m_frame.device ();
    shaders::uber::Draw draw {};
    draw.model = matrix (model.relative_to (m_frame.scene_eye ()));
    draw.previous_model =
      matrix (previous.relative_to (m_frame.previous_camera ()));
    // The normal matrix: the inverse transpose of the model's 3x3.
    float m[3][3];
    for (int c = 0; c < 3; ++c)
      for (int r = 0; r < 3; ++r)
        m[c][r] = model.local.at (c, r);
    const float det = m[0][0] * (m[1][1] * m[2][2] - m[2][1] * m[1][2]) -
                      m[1][0] * (m[0][1] * m[2][2] - m[2][1] * m[0][2]) +
                      m[2][0] * (m[0][1] * m[1][2] - m[1][1] * m[0][2]);
    const float inv = std::abs (det) > 1e-12f ? 1.0f / det : 1.0f;
    auto cof = [&] (int c, int r) {
      const int c1 = (c + 1) % 3, c2 = (c + 2) % 3;
      const int r1 = (r + 1) % 3, r2 = (r + 2) % 3;
      return (m[c1][r1] * m[c2][r2] - m[c2][r1] * m[c1][r2]) * inv;
    };
    draw.normal_x = { cof (0, 0), cof (0, 1), cof (0, 2), 0 };
    draw.normal_y = { cof (1, 0), cof (1, 1), cof (1, 2), 0 };
    draw.normal_z = { cof (2, 0), cof (2, 1), cof (2, 2), 0 };
    draw.normal_z[3] = 1.f - model.dissolve.numerical_value_in (one);
    draw.vertex_tint = {
      model.tint.red, model.tint.green, model.tint.blue, 1.f
    };
    draw.normal_x[3] = streamed_before ? 1.0f : 0.0f;
    draw.normal_y[3] = !mesh || mesh->wind ? 1.0f : 0.0f;
    const Transient block = device.allocate (sizeof draw);
    if (!block.data || (mesh && !mesh->indices) ||
        (!streamed.data && (!mesh || !mesh->vertices)))
      return;
    std::memcpy (block.data, &draw, sizeof draw);

    render::DrawState current;
    bool first = true;
    for (const render::DrawList::Run& run : runs) {
      if (!run.count)
        continue;
      if (run.state.glass && !program) {
        const auto* texture = static_cast<const NhalTexture*> (run.texture);
        m_glass.push_back ({ streamed,
                             streamed_before ? *streamed_before : Transient {},
                             mesh ? mesh->shared_from_this () : nullptr,
                             texture ? texture->shared_from_this () : nullptr,
                             run,
                             model,
                             previous });
        continue;
      }
      if (first || run.state != current) {
        // Wind includes all non-material flutter (stippled leaves).
        // A live room section can clip even rigid geometry.
        const bool opaque = mesh && !mesh->wind && run.state.depth_write &&
                            !run.state.blend && !run.state.additive &&
                            !run.state.raster &&
                            m_frame.params ().cutaway.amount <= proportion_t {};
        device.set_pipeline (program ? program
                                     : uber (run.state, false, opaque));
        current = run.state;
        first = false;
      }
      // Each run's vertices from its first: by the draw's first vertex where
      // the shader's index counts from it, and otherwise (Direct3D) by
      // binding the buffer from that vertex.
      const std::uint32_t first_vertex =
        m_frame.first_vertex_counts () ? run.first : 0;
      device.set_buffer (0, m_frame.frame_block ());
      if (streamed.data) {
        // Indexed streams share one vertex array across all runs. The
        // run's first corner offsets only the retained index buffer.
        const std::uint64_t base = mesh ? 0 : run.first - first_vertex;
        const auto now = advanced (streamed, base * sizeof (render::Vertex));
        device.set_buffer (1, now);
        device.set_buffer (
          3,
          streamed_before
            ? advanced (*streamed_before, base * sizeof (MotionStream::Offset))
            : now);
      } else {
        device.set_buffer (1, mesh->vertices);
        device.set_buffer (3, mesh->vertices);
      }
      device.set_buffer (2, block);
      device.set_texture (0, m_frame.texture_or_white (run.texture));
      device.set_texture (8, m_shadow.map ());
      m_frame.bind_cloud_shade (10);
      m_frame.bind_world_gi (10, 11, 12, 9);
      if (mesh)
        device.draw_indexed (
          mesh->indices, mesh->index_type, run.count, 1, run.first);
      else
        device.draw (run.count, 1, first_vertex);
    }
  }

  void ScenePass::advance_motion_history () {
    m_models.advance ();
    m_streams.advance ();
  }

  void ScenePass::reset_motion_history () {
    m_models.clear ();
    m_streams.clear ();
  }
}
