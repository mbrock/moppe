// The undergrowth: the sward canopy's patches and the grass tiles around
// the camera, culled into indirect draws, and the blades drawn from them.

#include <moppe/renderer/world/grass_pass.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  GrassPass::GrassPass (core::FrameContext& frame) : m_frame (frame) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();

    RenderPipelineDesc grass = scene;
    grass.program = &shaders::grass::program;
    grass.vertex = s.grass[0];
    grass.fragment = s.grass[1];
    grass.cull = Cull::none;
    grass.label = "grass";
    m_blades = device.create_render_pipeline (grass);

    RenderPipelineDesc sward = grass;
    sward.program = &shaders::sward::program;
    sward.vertex = s.sward[0];
    sward.fragment = s.sward[1];
    sward.blend[0] = Blend::alpha;
    sward.depth_write = false;
    sward.label = "sward canopy";
    m_sward = device.create_render_pipeline (sward);

    m_sward_cells_pipeline = device.create_compute_pipeline (
      { &shaders::sward_cells::program, s.sward_cells, "sward cells" });
    m_sward_patches_pipeline = device.create_compute_pipeline (
      { &shaders::sward_patches::program, s.sward_patches, "sward patches" });
    m_tiles_pipeline = device.create_compute_pipeline (
      { &shaders::grass_tiles::program, s.grass_tiles, "grass tiles" });
  }

  void GrassPass::set_sward_texture (render::TexturePtr grain) {
    m_grain = std::move (grain);
  }

  GrassCullJob GrassPass::prepare_cull (const Mat4& view_proj,
                                        const render::FrameParams& params,
                                        const TerrainPass& terrain,
                                        const ForestPass& forest) {
    m_culled = false;
    if (!m_wanted || !terrain.have () || !terrain.landscape () ||
        !terrain.ground ())
      return {};
    Device& device = m_frame.device ();
    constexpr float tile = 0.60f;
    constexpr std::uint32_t shoots = 32, indices_per_shoot = 18;
    const float reach = std::max (meters_value (m_params.reach), 1.0f) * 1.7f;
    const std::uint32_t side = std::min (
      std::uint32_t (std::ceil (2.0f * reach / tile)), grass_window_side);
    if (!m_tiles) {
      // A word a tile, and room in every class for the whole window.
      m_tiles = device.create_buffer (
        { .size = std::uint64_t (grass_classes) * grass_window_side *
                  grass_window_side * 4,
          .usage = buffer_storage_write,
          .label = "grass tiles" });
      m_arguments = device.create_buffer (
        { .size = grass_classes * sizeof (DrawIndexedIndirectArgs),
          .usage = buffer_storage_write | buffer_indirect,
          .label = "grass draw" });
      std::vector<std::uint16_t> indices;
      for (std::uint32_t shoot = 0; shoot < shoots; ++shoot)
        for (std::uint32_t quad = 0; quad < 3; ++quad) {
          const std::uint16_t c = std::uint16_t (shoot * 8 + quad * 2);
          indices.insert (indices.end (),
                          { c,
                            std::uint16_t (c + 1),
                            std::uint16_t (c + 3),
                            c,
                            std::uint16_t (c + 3),
                            std::uint16_t (c + 2) });
        }
      m_indices = device.create_buffer (
        { .size = indices.size () * 2, .label = "grass blades" },
        std::as_bytes (std::span (indices)));

      constexpr std::uint32_t sward_cells =
        sward_window_side * sward_window_side;
      m_sward_marks = device.create_buffer (
        { .size = std::uint64_t (sward_cells + (sward_cells + 63) / 64) * 4,
          .usage = buffer_storage_write,
          .label = "sward cells" });
      m_sward_patches = device.create_buffer (
        { .size = std::uint64_t (sward_window_side) * sward_window_side * 8,
          .usage = buffer_storage_write,
          .label = "sward patches" });
      m_sward_arguments =
        device.create_buffer ({ .size = sizeof (DrawIndexedIndirectArgs),
                                .usage = buffer_storage_write | buffer_indirect,
                                .label = "sward draw" });
      std::vector<std::uint16_t> grid;
      for (std::uint16_t z = 0; z < 4; ++z)
        for (std::uint16_t x = 0; x < 4; ++x) {
          const std::uint16_t a = std::uint16_t (z * 5 + x);
          const std::uint16_t b = std::uint16_t (a + 1);
          const std::uint16_t c = std::uint16_t (a + 5);
          const std::uint16_t d = std::uint16_t (c + 1);
          grid.insert (grid.end (), { a, c, b, b, c, d });
        }
      m_sward_indices = device.create_buffer (
        { .size = grid.size () * 2, .label = "sward patch" },
        std::as_bytes (std::span (grid)));
    }
    const auto& t = terrain.params ();
    const Vec3& camera = position_value (params.camera_pos);
    const render::UndergrowthParams& sward_params = m_params;
    const Vec3& bare_centre = position_value (sward_params.bare_centre);
    const Vec3& bare_along = direction_value (sward_params.bare_along);
    const Vec3& yard_centre = position_value (sward_params.yard_centre);
    const Vec3& yard_along = direction_value (sward_params.yard_along);
    shaders::grass::Grass grass {};
    grass.window = { std::floor ((camera[0] - reach) / tile),
                     std::floor ((camera[2] - reach) / tile),
                     float (side),
                     tile };
    grass.lattice = {
      1.0f / t.scale[0], 1.0f / t.scale[2], t.scale[1], float (t.width)
    };
    const float focal =
      0.5f * float (m_frame.scene_height ()) * std::abs (params.proj.at (1, 1));
    grass.habitat = {
      reach, sward_params.density.numerical_value_in (one), t.tex_scale, focal
    };
    grass.stand_field = forest.stand_field ();
    grass.bare = {
      bare_centre[0], bare_centre[2], bare_along[0], bare_along[2]
    };
    grass.bare_size = { meters_value (sward_params.bare_half_x),
                        meters_value (sward_params.bare_half_z),
                        0.0f,
                        0.0f };
    grass.yard = {
      yard_centre[0], yard_centre[2], yard_along[0], yard_along[2]
    };
    grass.yard_size = { meters_value (sward_params.yard_half_x),
                        meters_value (sward_params.yard_half_z),
                        meters_value (sward_params.yard_margin),
                        0.0f };
    m_block = grass;

    // The canopy's reach follows the projected height of the whole sward,
    // so looking down from the glider asks the same image-space question
    // as riding.
    constexpr float patch = 16.0f;
    const float canopy_reach =
      std::clamp (0.42f * focal / 0.28f, 180.0f, 1200.0f);
    const std::uint32_t patches =
      std::min (std::uint32_t (std::ceil (2.0f * canopy_reach / patch)),
                sward_window_side);
    shaders::grass::Grass sward = grass;
    sward.window = { std::floor ((camera[0] - canopy_reach) / patch),
                     std::floor ((camera[2] - canopy_reach) / patch),
                     float (patches),
                     patch };
    sward.habitat[0] = canopy_reach;
    sward.interaction = {
      core::row_length (view_proj, 0), core::row_length (view_proj, 1), 0, 0
    };
    m_sward_block = sward;

    std::array<DrawIndexedIndirectArgs, grass_classes> reset {};
    for (std::uint32_t c = 0; c < grass_classes; ++c)
      reset[c] = { (1u << c) * indices_per_shoot, 0, 0, 0, 0 };
    constexpr Stage cull_wait = Stage::vertex | Stage::compute | Stage::copy;
    device.copy_to_buffer (
      m_arguments,
      0,
      device.upload (std::span<const DrawIndexedIndirectArgs> (reset)),
      cull_wait);
    const DrawIndexedIndirectArgs sward_reset { 96, 0, 0, 0, 0 };
    device.copy_to_buffer (
      m_sward_arguments,
      0,
      device.upload (
        std::span<const DrawIndexedIndirectArgs> (&sward_reset, 1)),
      cull_wait);
    m_culled = true;
    return { (side * side + 63) / 64, (patches * patches + 63) / 64, true };
  }

  void GrassPass::dispatch_wave0 (const GrassCullJob& job,
                                  TerrainPass& terrain,
                                  ForestPass& forest,
                                  const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    const TerrainStandInfo stand = forest.stand_info ();
    device.set_pipeline (m_tiles_pipeline);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, m_block);
    device.set_buffer (2, m_tiles);
    device.set_buffer (3, m_arguments);
    device.set_uniforms (4, terrain.terrain_block (stand, water));
    terrain.bind_roads (5);
    device.set_texture (0, terrain.heights ());
    device.set_texture (1, terrain.normals ());
    device.set_texture (2, terrain.fine_heights ());
    device.set_texture (6, terrain.landscape ());
    device.set_texture (7, terrain.ground ());
    device.set_texture (
      5, terrain.plants () ? terrain.plants () : m_frame.clear ());
    device.set_texture (
      4, terrain.more_plants () ? terrain.more_plants () : m_frame.clear ());
    device.set_texture (11,
                        terrain.scars () ? terrain.scars () : m_frame.clear ());
    device.set_texture (
      12, terrain.bedrock () ? terrain.bedrock () : m_frame.clear ());
    forest.bind_stand ();
    device.dispatch (job.tile_groups);

    device.set_pipeline (m_sward_cells_pipeline);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, m_sward_block);
    device.set_buffer (2, m_sward_marks);
    device.set_buffer (3, m_sward_arguments);
    device.set_texture (0, terrain.heights ());
    device.dispatch (job.sward_groups);
  }

  void GrassPass::dispatch_wave1 (const GrassCullJob& job) {
    Device& device = m_frame.device ();
    device.set_pipeline (m_sward_patches_pipeline);
    device.set_uniforms (1, m_sward_block);
    device.set_buffer (2, m_sward_marks);
    device.set_buffer (3, m_sward_patches);
    device.dispatch (job.sward_groups);
  }

  void GrassPass::draw_undergrowth (const render::UndergrowthParams& params,
                                    TerrainPass& terrain,
                                    const TerrainStandInfo& stand,
                                    const TerrainWaterInfo& water) {
    // This frame draws the tiles begin_frame chose with the last
    // parameters; the next frame's cull takes these.
    m_params = params;
    m_wanted = true;
    if (!m_culled)
      return;
    m_frame.open_scene ();
    // The canopy first: translucent, it blends over the ground it sits on,
    // and the blades it hands over to stand in it.
    draw_sward (terrain, stand, water);
    draw_blades (params, terrain, stand, water);
  }

  void GrassPass::draw_sward (TerrainPass& terrain,
                              const TerrainStandInfo& stand,
                              const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    device.set_pipeline (m_sward);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, m_sward_block);
    device.set_buffer (2, m_sward_patches);
    device.set_uniforms (4, terrain.terrain_block (stand, water));
    terrain.bind_roads (5);
    device.set_texture (2, m_frame.texture_or_white (m_grain));
    terrain.bind_ground_textures (stand);
    m_frame.bind_world_gi (13, 14, 15);
    device.draw_indexed_indirect (
      m_sward_indices, IndexType::uint16, m_sward_arguments);
  }

  void GrassPass::draw_blades (const render::UndergrowthParams& params,
                               TerrainPass& terrain,
                               const TerrainStandInfo& stand,
                               const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    shaders::grass::Grass grass = m_block;
    grass.interaction =
      core::lanes (position_value (params.interaction_position),
                   meters_value (params.interaction_radius));
    device.set_pipeline (m_blades);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, grass);
    device.set_buffer (2, m_tiles);
    device.set_uniforms (4, terrain.terrain_block (stand, water));
    terrain.bind_ground_textures (stand);
    device.set_texture (2, terrain.fine_heights ());
    m_frame.bind_world_gi (13, 14, 15);
    const float tiles = grass.window[2] * grass.window[2];
    for (std::uint32_t c = 0; c < grass_classes; ++c) {
      shaders::grass::Draw draw {};
      draw.class_ = { float (c) * tiles, 0, 0, 0 };
      device.set_uniforms (3, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_arguments,
                                    c * sizeof (DrawIndexedIndirectArgs));
    }
  }
}
