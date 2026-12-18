// The water: its levels, current, and coastal surf on the terrain grid,
// the sea's waves, the opaque scene copied out for it to read, the water
// sheet over the terrain's wet chunks, waterfall curtains, and underwater
// submersion shading.

#include <moppe/nhal/shader_units.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/world/field_texture.hh>
#include <moppe/renderer/world/water_pass.hh>
#include <moppe/terrain/sea_waves.hh>

#include <algorithm>
#include <bit>
#include <cmath>
#include <span>

namespace moppe::nhal::world {
  WaterPass::WaterPass (core::FrameContext& frame, core::ShadowPass& shadow)
      : m_frame (frame), m_shadow (shadow) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();

    RenderPipelineDesc water = scene;
    water.program = &shaders::water::program;
    water.vertex = s.water[0];
    water.fragment = s.water[1];
    water.topology = Topology::triangle_strip;
    water.blend[0] = Blend::premultiplied;
    water.depth_write = false;
    water.cull = Cull::none;
    water.label = "water";
    m_draw = m_frame.scene_pipeline (water);

    RenderPipelineDesc waterfall = scene;
    waterfall.program = &shaders::waterfall::program;
    waterfall.vertex = s.waterfall[0];
    waterfall.fragment = s.waterfall[1];
    waterfall.blend[0] = Blend::alpha;
    waterfall.depth_write = false;
    waterfall.cull = Cull::none;
    waterfall.label = "waterfalls";
    m_waterfall = m_frame.scene_pipeline (waterfall);

    RenderPipelineDesc copy;
    copy.program = &shaders::scene_copy::program;
    copy.vertex = s.scene_copy[0];
    copy.fragment = s.scene_copy[1];
    copy.color_count = 2;
    copy.color_formats[0] = Format::rgba16_float;
    copy.color_formats[1] = Format::r32_float;
    m_scene_copy = device.create_render_pipeline (copy);

    RenderPipelineDesc underwater;
    underwater.program = &shaders::underwater::program;
    underwater.vertex = s.underwater[0];
    underwater.fragment = s.underwater[1];
    underwater.color_formats[0] = Format::rgba16_float;
    underwater.label = "underwater";
    m_underwater = device.create_render_pipeline (underwater);

    // No current at all, for water drawn before (or without) a flow.
    const std::uint16_t still[4] = { 0, 0, 0, 0 };
    m_still = device.create_texture (
      { 1, 1, Format::rgba16_float, usage_sampled, 1, "still water" });
    device.write_texture (m_still, std::as_bytes (std::span (still)));
  }

  void WaterPass::on_scene_resize () {
    Device& device = m_frame.device ();
    for (Texture t : { m_beneath, m_beneath_depth, m_submerged })
      if (t)
        device.destroy (t);
    m_submerged = {};
    m_beneath = device.create_texture ({ m_frame.scene_cap_w (),
                                         m_frame.scene_cap_h (),
                                         Format::rgba16_float,
                                         usage_render_target | usage_sampled,
                                         1,
                                         "scene beneath water" });
    m_beneath_depth =
      device.create_texture ({ m_frame.scene_cap_w (),
                               m_frame.scene_cap_h (),
                               Format::r32_float,
                               usage_render_target | usage_sampled,
                               1,
                               "scene depth beneath water" });
  }

  void WaterPass::set_ocean (const render::OceanSetup& setup,
                             const render::TexturePixels& levels) {
    Device& device = m_frame.device ();
    if (m_levels)
      device.destroy (m_levels);
    m_levels = {};
    m_wet_patches = setup.wet_patches;
    if (levels.empty () || levels.format () != render::PixelFormat::rg32f)
      return;
    m_levels = device.create_texture ({ std::uint32_t (levels.width ()),
                                        std::uint32_t (levels.height ()),
                                        Format::rg32_float,
                                        usage_sampled,
                                        1,
                                        "water levels" });
    spatial::LargeVector<std::byte> bytes (levels.byte_size ());
    levels.write_into (bytes.data ());
    device.write_texture (m_levels, bytes);
  }

  void WaterPass::set_water_flow (const render::TexturePixels& flow) {
    Device& device = m_frame.device ();
    if (m_flow)
      device.destroy (m_flow);
    m_flow = {};
    if (flow.empty () || flow.format () != render::PixelFormat::rgba16f)
      return;
    m_flow =
      detail::field_texture (device, flow, Format::rgba16_float, "water flow");
  }

  void WaterPass::set_shore_surf (const render::TexturePixels& surf) {
    Device& device = m_frame.device ();
    if (m_shore_surf)
      device.destroy (m_shore_surf);
    m_shore_surf = {};
    m_shore_size = {};
    if (surf.empty () || surf.format () != render::PixelFormat::rgba16f)
      return;
    m_shore_size = { float (surf.width ()), float (surf.height ()) };
    m_shore_surf = device.create_texture ({ std::uint32_t (surf.width ()),
                                            std::uint32_t (surf.height ()),
                                            Format::rgba16_float,
                                            usage_sampled,
                                            1,
                                            "coastal surf" });
    spatial::LargeVector<std::byte> bytes (surf.byte_size ());
    surf.write_into (bytes.data ());
    device.write_texture (m_shore_surf, bytes);
  }

  TerrainWaterInfo WaterPass::water_info () const {
    return {
      m_levels, m_shore_surf, m_still, m_shore_size, m_flow ? m_flow : m_still
    };
  }

  shaders::water::Sea WaterPass::sea_block (duration_t time) {
    using namespace terrain;
    shaders::water::Sea sea {};
    auto pack_lane = [&] (const SeaWaveTrain& t,
                          std::array<float, 4>& train_out,
                          std::array<float, 4>& pace_out) {
      const radians_t heading = sea_wind_heading + t.heading;
      const per_metre_t k = sea_wave_number (t);
      const std::array<per_metre_t, 2> k_vec {
        k * libm::cos (heading),
        k * libm::sin (heading),
      };
      const meters_t excursion =
        quantity_cast<isq::length> (t.amplitude * sea_wave_lean);
      train_out = shaders::water::Sea::pack_sea_train_0 (
        k_vec, t.amplitude, sea_wave_phase (t, time));
      pace_out = shaders::water::Sea::pack_sea_pace_0 (
        sea_wave_frequency (t), excursion, t.wavelength, k);
    };
    pack_lane (sea_wave_trains[0], sea.sea_train_0, sea.sea_pace_0);
    pack_lane (sea_wave_trains[1], sea.sea_train_1, sea.sea_pace_1);
    pack_lane (sea_wave_trains[2], sea.sea_train_2, sea.sea_pace_2);
    pack_lane (sea_wave_trains[3], sea.sea_train_3, sea.sea_pace_3);
    pack_lane (sea_wave_trains[4], sea.sea_train_4, sea.sea_pace_4);
    pack_lane (sea_wave_trains[5], sea.sea_train_5, sea.sea_pace_5);
    return sea;
  }

  void WaterPass::copy_beneath_water () {
    if (!m_beneath || !m_beneath_depth)
      return;
    m_frame.pause_scene ();
    Device& device = m_frame.device ();
    RenderPassDesc pass;
    pass.label = "scene beneath water";
    pass.color_count = 2;
    pass.colors[0] = { m_beneath, Load::discard, Store::store };
    pass.colors[1] = { m_beneath_depth, Load::discard, Store::store };
    device.begin_render_pass (pass);
    device.set_viewport (0.0f,
                         0.0f,
                         float (m_frame.scene_width ()),
                         float (m_frame.scene_height ()));
    device.set_pipeline (m_scene_copy);
    device.set_texture (0, m_frame.scene_color ());
    device.set_texture (1, m_frame.scene_depth ());
    device.draw (3);
    device.end_render_pass ();
    // The water draws use the scene encoder resumed after the copy.
    if (!m_frame.split_scene_pass ("scene: ocean"))
      m_frame.open_scene ();
  }

  void WaterPass::collect_water_patches (const TerrainPass& terrain) {
    constexpr int patch = render::terrain_patch_cells;
    const int across = terrain.params ().width / patch;
    const int down = terrain.params ().height / patch;
    const bool masked = across > 0 && down > 0 &&
                        m_wet_patches.size () == std::size_t (across) * down;
    const core::PlanFrustum view (m_frame.scene_view_proj_rel ());
    const auto& eye = m_frame.params ().camera_pos;
    const auto& scale = terrain.params ().scale;
    constexpr meters_t surge = [] {
      meters_t reach {};
      for (const auto& train : terrain::sea_wave_trains)
        reach +=
          train.amplitude * terrain::sea_wave_lean.numerical_value_in (one);
      return reach;
    }();
    m_patches.clear ();
    m_batches.clear ();
    for (const render::ChunkDraw& c : terrain.chunks ()) {
      const int lod = std::clamp (int (c.lod), 0, lod_count - 1);
      for (int z = c.z0; z < c.z0 + c.cells; z += patch)
        for (int x = c.x0; x < c.x0 + c.cells; x += patch) {
          using Ocean = render::OceanSetup;
          const int pz = z / patch, px = x / patch;
          const auto wet =
            masked
              ? m_wet_patches[std::size_t (pz % down) * across + px % across]
              : Ocean::Mask (0xffff);
          if (!wet)
            continue;
          const auto emit = [&] (int grid, int ox, int oz) {
            const auto half = 0.5f * (grid == lod ? patch : Ocean::tile_cells);
            const meters_t dx =
              ((x + ox + half) * scale[0] + c.offset_x) * u::m - x_of (eye);
            const meters_t dz =
              ((z + oz + half) * scale[2] + c.offset_z) * u::m - z_of (eye);
            if (!view.admits (dx,
                              dz,
                              half * scale[0] * u::m + surge,
                              half * scale[2] * u::m + surge))
              return;
            if (m_batches.empty () || m_batches.back ().lod != lod ||
                m_batches.back ().grid != grid)
              m_batches.push_back ({ lod, grid, m_patches.size () });
            m_patches.push_back (
              { float (x + ox), float (z + oz), c.offset_x, c.offset_z });
          };
          // Reuse a smaller index template without changing the stride,
          // diagonal or world position of a single water vertex. A nearly
          // full patch is cheaper whole, as are the two coarsest grids.
          constexpr int grids[] = { 1, 3, 4 };
          static_assert (Ocean::tile_cells == 8);
          if (lod >= 3 || std::popcount (wet) > 10) {
            emit (lod, 0, 0);
            continue;
          }
          for (auto bits = wet; bits; bits &= bits - 1) {
            const int i = std::countr_zero (bits);
            emit (grids[lod],
                  (i % Ocean::tiles) * Ocean::tile_cells,
                  (i / Ocean::tiles) * Ocean::tile_cells);
          }
        }
    }
  }

  void WaterPass::draw_ocean (const render::OceanParams& params,
                              const TerrainPass& terrain,
                              const TerrainStandInfo& stand) {
    if (!terrain.have () || !m_levels || m_frame.scene_closed ())
      return;
    // A view of dry land needs neither the copy nor the pass's break.
    collect_water_patches (terrain);
    if (m_patches.empty ())
      return;
    copy_beneath_water ();
    Device& device = m_frame.device ();
    device.set_pipeline (m_draw);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain.terrain_block (stand, water_info ()));
    device.set_uniforms (3, sea_block (m_frame.params ().elapsed));
    device.set_texture (0, terrain.heights ());
    device.set_texture (2, terrain.fine_heights ());
    device.set_texture (8, m_shadow.map ());
    m_frame.bind_cloud_shade (10);
    m_frame.bind_world_gi (10, 5, 6, 9);
    device.set_texture (11, m_levels);
    device.set_texture (12, m_flow ? m_flow : m_still);
    device.set_texture (13, m_beneath);
    device.set_texture (14, m_beneath_depth);
    device.set_texture (15, m_shore_surf ? m_shore_surf : m_still);
    const auto patches = std::span<const std::array<float, 4>> (m_patches);
    for (std::size_t i = 0; i < m_batches.size (); ++i) {
      const auto [lod, grid, first] = m_batches[i];
      const auto end =
        i + 1 < m_batches.size () ? m_batches[i + 1].first : patches.size ();
      shaders::water::Chunk chunk {};
      chunk.placement = { 0, 0, lod_step[lod], float (patch_verts (grid)) };
      device.set_uniforms (2, chunk);
      device.set_buffer (4,
                         device.upload (patches.subspan (first, end - first)));
      device.draw_indexed (terrain.patch_indices (grid),
                           IndexType::uint32,
                           terrain.patch_index_count (grid),
                           std::uint32_t (end - first));
    }
    m_frame.split_scene_pass ("scene: other");
  }

  void WaterPass::draw_waterfalls (const render::Mesh& mesh,
                                   const Mat4& model,
                                   core::ScenePass& scene) {
    const auto& m = static_cast<const core::NhalMesh&> (mesh);
    if (!m.vertices || m_frame.scene_closed () ||
        !scene.in_scene (m, { model }))
      return;
    m_frame.open_scene ();
    scene.draw_runs ({}, &m, m.runs, { model }, { model }, m_waterfall);
  }

  void WaterPass::apply_underwater (const render::UnderwaterParams& params,
                                    const TerrainPass& terrain,
                                    const TerrainStandInfo& stand,
                                    const std::function<void ()>& close_scene) {
    if (m_frame.resolved () || !m_levels || !terrain.have () ||
        !m_frame.scene_cap_w () || !m_frame.scene_cap_h ())
      return;
    if (close_scene)
      close_scene ();
    Device& device = m_frame.device ();
    if (!m_submerged)
      m_submerged =
        device.create_texture ({ m_frame.scene_cap_w (),
                                 m_frame.scene_cap_h (),
                                 Format::rgba16_float,
                                 usage_render_target | usage_sampled,
                                 1,
                                 "submerged scene" });
    shaders::underwater::Submersion below {};
    below.set_surface (params.water_level, params.near_plane, params.far_plane);
    RenderPassDesc pass;
    pass.label = "underwater";
    pass.color_count = 1;
    pass.colors[0] = { m_submerged, Load::discard, Store::store };
    device.begin_render_pass (pass);
    device.set_viewport (0.0f,
                         0.0f,
                         float (m_frame.scene_width ()),
                         float (m_frame.scene_height ()));
    device.set_pipeline (m_underwater);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, terrain.terrain_block (stand, water_info ()));
    device.set_uniforms (2, below);
    device.set_uniforms (3, sea_block (m_frame.params ().elapsed));
    device.set_texture (0, m_frame.scene_color ());
    device.set_texture (1, m_frame.scene_depth ());
    device.set_texture (2, terrain.heights ());
    device.set_texture (3, terrain.fine_heights ());
    device.set_texture (11, m_levels);
    device.set_texture (12, m_flow ? m_flow : m_still);
    device.draw (3);
    device.end_render_pass ();
    m_frame.swap_scene_color (m_submerged);
  }
}
