// The undergrowth: the sward canopy's patches and the grass tiles around
// the camera, culled into indirect draws, and the blades drawn from them.

#include <moppe/nhal/shader_units.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/world/grass_pass.hh>
#include <moppe/renderer/world/sward_window.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace moppe::nhal::world {
  namespace {
    using Quad = std::array<std::uint16_t, 6>;
    constexpr std::uint32_t shoots = 64, indices_per_shoot = 24;

    // Both templates address the same ten vertices. The second follows
    // the base, bend and tip after the other rows have collapsed.
    constexpr auto blade_indices = [] {
      std::array<Quad, shoots * (4 + 2)> quads {};
      auto out = quads.begin ();
      for (std::uint32_t step : { 2u, 4u })
        for (std::uint32_t shoot = 0; shoot < shoots; ++shoot)
          for (std::uint32_t row = 0; row < 8; row += step) {
            const auto a = std::uint16_t (shoot * 10 + row);
            const auto b = std::uint16_t (a + 1);
            const auto c = std::uint16_t (a + step);
            const auto d = std::uint16_t (c + 1);
            *out++ = { a, b, d, a, d, c };
          }
      return quads;
    }();

    constexpr auto patch_indices = [] {
      std::array<Quad, 4 * 4> quads {};
      auto out = quads.begin ();
      for (std::uint16_t z = 0; z < 4; ++z)
        for (std::uint16_t x = 0; x < 4; ++x) {
          const auto a = std::uint16_t (z * 5 + x);
          const auto b = std::uint16_t (a + 1);
          const auto c = std::uint16_t (a + 5);
          const auto d = std::uint16_t (c + 1);
          *out++ = { a, c, b, b, c, d };
        }
      return quads;
    }();

    // All indirect commands followed by one allocation counter per
    // slice. A saturated slice cannot overrun a draw or the next species.
    static_assert (render::woodland_start == 16);
    static_assert (render::fallen_start == 30);
    static_assert (render::crown_start == 32);
    static_assert (render::botanical_slice_count == 39);
    static_assert (render::ShrubWindow::side == 1024);
    static_assert (flower_species_max_instances == 8192);
    static_assert (crown_max_instances == 32768);

    // The local shadow map uses one folded caster per plant even while
    // the camera crossfades two silhouettes. These last five draws have
    // the usual (short range) reservation, and share the crown indices.
    constexpr auto caster_start = render::botanical_slice_count;
    constexpr auto botanical_draws = caster_start + render::tall_count;
    static_assert (botanical_draws == 44);
    struct FlowerDraws {
      std::array<DrawIndexedIndirectArgs, botanical_draws> draws {};
      std::array<std::uint32_t, botanical_draws> reserved {};
    };
    static_assert (sizeof (FlowerDraws) ==
                   6 * botanical_draws * sizeof (std::uint32_t));
  }

  GrassPass::GrassPass (core::FrameContext& frame) : m_frame (frame) {
    Device& device = m_frame.device ();
    const WorldShaders& s = m_frame.shaders ();
    const RenderPipelineDesc scene = core::scene_target ();

    RenderPipelineDesc grass = scene;
    grass.program = &shaders::grass::program;
    grass.vertex = s.grass[0];
    grass.fragment = s.grass[1];
    grass.cull = Cull::none;
    // Thin strips cover a fraction of a pixel. Use that fraction for
    // the motion field too, or a passing tip drags the ground with it.
    grass.blend[0] = Blend::alpha;
    grass.blend[1] = Blend::alpha;
    grass.label = "grass";
    m_blades = m_frame.scene_pipeline (grass);

    RenderPipelineDesc cutouts = grass;
    cutouts.program = &shaders::grass_fern::program;
    cutouts.vertex = s.grass_fern[0];
    cutouts.fragment = s.grass_fern[1];
    cutouts.label = "ferns and flowering shoots";
    m_cutouts = m_frame.scene_pipeline (cutouts);

    RenderPipelineDesc sward = grass;
    sward.program = &shaders::sward::program;
    sward.vertex = s.sward[0];
    sward.fragment = s.sward[1];
    sward.depth_write = false;
    sward.label = "sward canopy";
    m_sward = m_frame.scene_pipeline (sward);

    m_sward_cells_pipeline = device.create_compute_pipeline (
      { &shaders::sward_cells::program, s.sward_cells, "sward cells" });
    m_sward_patches_pipeline = device.create_compute_pipeline (
      { &shaders::sward_patches::program, s.sward_patches, "sward patches" });
    m_tiles_pipeline = device.create_compute_pipeline (
      { &shaders::grass_tiles::program, s.grass_tiles, "grass tiles" });
    m_flower_cull_pipeline = device.create_compute_pipeline (
      { &shaders::flower_cull::program, s.flower_cull, "flower cull" });

    m_seed_pipeline = device.create_compute_pipeline (
      { &shaders::shrub_seed::program, s.shrub_seed, "plant shrub beds" });
    m_shrub_pipeline = device.create_compute_pipeline (
      { &shaders::shrub_cull::program, s.shrub_cull, "shrub cull" });
    m_bank_pipeline = device.create_compute_pipeline (
      { &shaders::water_plants::program, s.water_plants, "water plants" });

    RenderPipelineDesc caster = core::shadow_caster ();
    caster.program = &shaders::shrub_shadow::program;
    caster.vertex = s.shrub_shadow[0];
    caster.cull = Cull::none;
    caster.label = "shrub shadows";
    m_shrub_shadow = device.create_render_pipeline (caster);

    RenderPipelineDesc flowers = scene;
    flowers.program = &shaders::flowers::program;
    flowers.vertex = s.flowers[0];
    flowers.fragment = s.flowers[1];
    flowers.cull = Cull::none;
    flowers.label = "botanical flowers";
    m_flowers = m_frame.scene_pipeline (flowers);
  }

  GrassCullJob GrassPass::prepare_cull (const Mat4& view_proj,
                                        const render::FrameParams& params,
                                        const TerrainPass& terrain,
                                        const ForestPass& forest) {
    m_culled = false;
    if (!params.undergrowth || !terrain.have () || !terrain.landscape () ||
        !terrain.ground ())
      return {};
    Device& device = m_frame.device ();
    constexpr meters_t tile_m = 0.44f * u::m;
    const auto cell_count = [] (meters_t radius, meters_t cell) {
      return std::uint32_t (
        std::ceil ((2.0f * radius / cell).numerical_value_in (one)));
    };
    const pixels_t focal = m_frame.scene_lod ().focal ();
    constexpr meters_t minimum = 1.0f * u::m;
    const auto& sward_params = *params.undergrowth;
    const meters_t reach = (std::isfinite (meters_value (sward_params.reach))
                              ? std::max (sward_params.reach, minimum)
                              : minimum) *
                           1.7f;
    // Match fern-detail and shoot-detail. The last fern fans reach
    // 0.048 / 0.35 metres per focal pixel, a little farther than
    // flowering shoots (0.018 * 1.53 / 0.225). Include the edge tile.
    // The physical budget fade in habitat.x still uses the full reach.
    const meters_t radius =
      std::min (reach, 0.14f * u::m * pixels_value (focal) + tile_m);
    const auto side =
      std::min (grass_window_side, 2u + cell_count (radius, tile_m));
    if (!m_tiles) {
      // Opaque draws index tiles. Each live tile can emit up to three
      // rosettes and one tile of flowering shoots to the cutout draws.
      constexpr auto entries =
        (grass_classes + grass_fern_fans + 1) * grass_max_live_tiles;
      m_tiles =
        device.create_buffer ({ .size = entries * sizeof (std::uint32_t),
                                .usage = buffer_storage_write,
                                .label = "grass tiles" });
      m_tile_data = device.create_buffer (
        { .size = std::uint64_t (grass_max_live_tiles) * 5 * 16,
          .usage = buffer_storage_write,
          .label = "grass tile data" });
      // Draws followed by the live tile pool counter, padded to four words.
      m_arguments = device.create_buffer (
        { .size = grass_total_buckets * sizeof (DrawIndexedIndirectArgs) + 16,
          .usage = buffer_storage_write | buffer_indirect,
          .label = "grass draw" });
      m_indices = device.create_buffer (
        { .size = sizeof blade_indices, .label = "grass blades" },
        std::as_bytes (std::span (blade_indices)));

      constexpr std::uint32_t sward_cells =
        sward_window_side * sward_window_side;
      m_sward_marks = device.create_buffer (
        { .size = std::uint64_t (sward_cells + (sward_cells + 63) / 64) * 4,
          .usage = buffer_storage_write,
          .label = "sward cells" });
      m_sward_patches = device.create_buffer (
        { .size = std::uint64_t (sward_window_side) * sward_window_side *
                  sward_patch_words * 4,
          .usage = buffer_storage_write,
          .label = "sward patches" });
      m_sward_arguments =
        device.create_buffer ({ .size = sizeof (DrawIndexedIndirectArgs),
                                .usage = buffer_storage_write | buffer_indirect,
                                .label = "sward draw" });
      m_sward_indices = device.create_buffer (
        { .size = sizeof patch_indices, .label = "sward patch" },
        std::as_bytes (std::span (patch_indices)));

      const render::FlowerMeshLibrary flower_lib =
        render::build_flower_meshes ();
      m_flower_slices = flower_lib.slices;
      m_flower_vertices = device.create_buffer (
        { .size = flower_lib.vertices.size () * sizeof (render::FlowerVertex),
          .label = "botanical flower vertices" },
        std::as_bytes (std::span (flower_lib.vertices)));
      m_flower_indices = device.create_buffer (
        { .size = flower_lib.indices.size () * sizeof (std::uint32_t),
          .label = "botanical flower indices" },
        std::as_bytes (std::span (flower_lib.indices)));
      constexpr auto side_cells = render::ShrubWindow::side;
      m_shrub_sites = device.create_buffer (
        { .size = side_cells * side_cells * sizeof (float),
          .usage = buffer_storage_write,
          .label = "woody understorey sites" });
      constexpr std::uint64_t slots =
        (render::crown_start + render::tall_count) *
          flower_species_max_instances +
        render::shrub_count * crown_max_instances;
      m_flower_instances =
        device.create_buffer ({ .size = slots * 32u,
                                .usage = buffer_storage_write,
                                .label = "botanical flower instances" });
      m_flower_arguments =
        device.create_buffer ({ .size = sizeof (FlowerDraws),
                                .usage = buffer_storage_write | buffer_indirect,
                                .label = "botanical flower draws" });
    }
    const auto& t = terrain.params ();
    if (t.scale[0] <= 0.0f || t.scale[2] <= 0.0f)
      return {};
    const auto window = [&] (
                          meters_t reach, meters_t cell, std::uint32_t side) {
      const auto first = [&] (meters_t centre) {
        return std::floor (((centre - reach) / cell).numerical_value_in (one));
      };
      return std::array { first (x_of (params.camera_pos)),
                          first (z_of (params.camera_pos)),
                          float (side),
                          meters_value (cell) };
    };
    shaders::grass::Grass grass {};
    grass.window = window (radius, tile_m, side);
    grass.lattice = {
      1.0f / t.scale[0], 1.0f / t.scale[2], t.scale[1], float (t.width)
    };
    grass.habitat = { meters_value (reach),
                      sward_params.density.numerical_value_in (one),
                      0,
                      pixels_value (focal) };
    grass.stand_field = forest.stand_field ();
    const auto axes = [] (const render::UndergrowthParams::Floor& floor) {
      const auto& centre = position_value (floor.centre);
      const auto& along = direction_value (floor.along);
      return std::array { centre[0], centre[2], along[0], along[2] };
    };
    const auto& [a, b, c] = sward_params.floors;
    grass.floor_a = axes (a);
    grass.floor_b = axes (b);
    grass.floor_c = axes (c);
    grass.set_size_a (a.half_x, a.half_z, a.margin);
    grass.set_size_b (b.half_x, b.half_z, b.margin);
    grass.set_size_c (c.half_x, c.half_z, c.margin);
    grass.hearth = core::lanes (position_value (sward_params.hearth),
                                meters_value (sward_params.hearth_radius));
    // The culls reuse the mover lanes for the side-plane margins.
    // Only the draw calls displace the plants around the mover.
    const auto [pad_x, pad_y] = core::frustum_radius_scale (view_proj);
    grass.interaction = {
      pad_x.numerical_value_in (one), pad_y.numerical_value_in (one), 0, 0
    };
    m_block = grass;

    // The canopy's reach follows the projected height of the whole sward,
    // so looking down from the glider asks the same image-space question
    // as riding.
    // Cover the frustum with aligned patches. In the 80 km world
    // this puts every corner on the same 4.8828125 m triangle lattice as
    // a blade's sward-plane. An unrelated 4 m grid cuts through the hill.
    const meters_t patch = sward_patch_size (t.scale[0] * u::m);
    const meters_t canopy_reach = std::clamp (
      0.42f * u::m * pixels_value (focal) / 0.28f, 180.0f * u::m, sward_reach);
    const std::uint32_t patches =
      std::min (1u + cell_count (canopy_reach, patch), sward_window_side);
    shaders::grass::Grass sward = grass;
    sward.window = window (canopy_reach, patch, patches);
    sward.habitat[0] = meters_value (canopy_reach);
    sward.habitat[2] = meters_value (reach);
    const auto grade = sward_grading (std::max (t.scale[0], t.scale[2]) * u::m);
    sward.interaction[2] = meters_value (grade.start);
    sward.interaction[3] = meters_value (grade.end);
    m_sward_block = sward;

    std::array<std::uint32_t, grass_total_buckets * 5 + 4> reset {};
    for (std::uint32_t c = 0; c < grass_classes; ++c) {
      const auto count = (1u << c) * indices_per_shoot;
      reset[c * 5] = count;
      const auto short_draw = (c + grass_classes) * 5;
      reset[short_draw] = count / 2;
      reset[short_draw + 2] = shoots * indices_per_shoot;
    }
    reset[grass_opaque * 5] = 5 * indices_per_shoot;
    reset[(grass_opaque + 1) * 5] = shoots * indices_per_shoot;
    device.copy_to_buffer (
      m_arguments, 0, device.upload (std::span<const std::uint32_t> (reset)));
    const DrawIndexedIndirectArgs sward_reset {
      patch_indices.size () * 6, 0, 0, 0, 0
    };
    device.copy_to_buffer (
      m_sward_arguments,
      0,
      device.upload (
        std::span<const DrawIndexedIndirectArgs> (&sward_reset, 1)));

    constexpr auto flower_tile = render::ShrubWindow::pitch;
    // Berry canes outlast a flower head. The last folded canes fill
    // about two pixels at the rim, unless the meadow budget wins.
    const meters_t flower_reach =
      std::clamp (0.18f * pixels_value (focal), 24.0f, 60.0f) * u::m;
    const auto flower_side = std::min (
      flower_window_side, 2u + cell_count (flower_reach, flower_tile));
    shaders::grass::Grass flowers = grass;
    flowers.window = window (flower_reach, flower_tile, flower_side);
    flowers.habitat[0] = meters_value (flower_reach);
    m_flower_block = flowers;

    // Output resolution still resolves a bush across a road when a
    // reduced scene no longer resolves its leaves. Respect the lens,
    // with a stable minimum sampling rate for the silhouette.
    const auto crown_focal =
      m_frame.scene_lod ().silhouette_focal (float (m_frame.height ()) * u::px);
    const auto shrub_reach = std::clamp (.65f * (u::m / u::px) * crown_focal,
                                         190.f * u::m,
                                         render::ShrubWindow::reach);
    const auto shrub_side = 2u + cell_count (shrub_reach, flower_tile);
    m_shrub_block = flowers;
    m_shrub_block.window = window (shrub_reach, flower_tile, shrub_side);
    m_shrub_block.habitat[0] = meters_value (shrub_reach);
    m_shrub_block.habitat[2] = pixels_value (crown_focal);
    m_shrub_block.interaction[2] = t.shadow_strength;
    // A telephoto view sees a narrower wedge of land. Spend the saved
    // area on branch detail. At double the magnification the wedge
    // covers roughly half the ground, buying sqrt(2) times the radius.
    const auto zoom = std::abs (params.proj.at (1, 1)) / 1.73205f;
    m_shrub_block.interaction[3] = std::sqrt (std::clamp (zoom, 1.f, 4.f));

    // A group of reeds is still legible after the last meadow
    // flower merges. Bound the lake window to 256 squared cells.
    constexpr meters_t bank_tile = 0.80f * u::m;
    const meters_t bank_reach =
      std::clamp (0.147f * pixels_value (focal), 20.0f, 90.0f) * u::m;
    const auto bank_side = 2u + cell_count (bank_reach, bank_tile);
    m_bank_block = grass;
    m_bank_block.window = window (bank_reach, bank_tile, bank_side);
    m_bank_block.habitat[0] = meters_value (bank_reach);

    FlowerDraws flower_reset;
    for (std::uint32_t sp = 0; sp < render::botanical_slice_count; ++sp)
      flower_reset.draws[sp] = { m_flower_slices[sp].index_count,
                                 0,
                                 m_flower_slices[sp].first_index,
                                 0,
                                 0 };
    for (auto i = 0u; i < render::tall_count; ++i)
      flower_reset.draws[caster_start + i] =
        flower_reset.draws[render::crown_start + render::first_tall + i];
    device.copy_to_buffer (
      m_flower_arguments,
      0,
      device.upload (std::span<const FlowerDraws> (&flower_reset, 1)));

    m_culled = true;
    const std::uint32_t flower_cells = flower_side * flower_side;
    return { (side * side + 63) / 64,
             (patches * patches + 63) / 64,
             (flower_cells + 63) / 64,
             (bank_side * bank_side + 63) / 64,
             (shrub_side * shrub_side + 63) / 64,
             true };
  }

  void GrassPass::dispatch_wave0 (const GrassCullJob& job,
                                  TerrainPass& terrain,
                                  ForestPass& forest,
                                  const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    const TerrainStandInfo stand = forest.stand_info ();
    const auto bind_habitat = [&] {
      device.set_texture (0, terrain.heights ());
      device.set_texture (1, terrain.normals ());
      device.set_texture (3, terrain.detail ());
      device.set_texture (6, terrain.landscape ());
      device.set_texture (7, terrain.ground ());
      device.set_texture (
        5, terrain.plants () ? terrain.plants () : m_frame.clear ());
      device.set_texture (
        4, terrain.more_plants () ? terrain.more_plants () : m_frame.clear ());
      device.set_texture (
        11, terrain.scars () ? terrain.scars () : m_frame.clear ());
      device.set_texture (
        12, terrain.bedrock () ? terrain.bedrock () : m_frame.clear ());
      forest.bind_stand ();
    };
    // Soil and canopy are permanent until the world changes. Fill the
    // entering strips before either the flowers or shrubs read them.
    const auto& frame = m_frame.params ();
    for (const auto& strip :
         m_shrub_window.move (frame.camera_pos, frame.undergrowth->density)) {
      if (!strip.cells ())
        continue;
      auto seeds = m_shrub_block;
      seeds.window = { float (strip.x),
                       float (strip.z),
                       float (strip.width),
                       float (strip.height) };
      seeds.habitat[2] = meters_value (render::ShrubWindow::pitch);
      device.set_pipeline (m_seed_pipeline);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, seeds);
      device.set_buffer (2, m_shrub_sites);
      bind_habitat ();
      device.dispatch ((strip.cells () + 63) / 64);
    }

    device.set_pipeline (m_tiles_pipeline);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, m_block);
    device.set_buffer (2, m_tiles);
    device.set_buffer (3, m_arguments);
    device.set_uniforms (4, terrain.terrain_block (stand, water));
    terrain.bind_roads (5);
    device.set_buffer (7, m_tile_data);
    bind_habitat ();
    device.set_texture (2, terrain.fine_heights ());
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    if (job.tile_groups > 0)
      device.dispatch (job.tile_groups);

    if (job.sward_groups > 0) {
      device.set_pipeline (m_sward_cells_pipeline);
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, m_sward_block);
      device.set_buffer (2, m_sward_marks);
      device.set_buffer (3, m_sward_arguments);
      device.set_texture (0, terrain.heights ());
      device.dispatch (job.sward_groups);
    }

    if (job.flower_groups > 0 && m_flower_instances && m_flower_arguments) {
      device.set_pipeline (m_flower_cull_pipeline);
      device.set_buffer (8, m_frame.weather_block ());
      device.set_buffer (0, m_frame.frame_block ());
      device.set_uniforms (1, m_flower_block);
      device.set_buffer (2, m_flower_instances);
      device.set_buffer (3, m_flower_arguments);
      device.set_uniforms (4, terrain.terrain_block (stand, water));
      terrain.bind_roads (5);
      terrain.bind_contacts ();
      device.set_buffer (7, m_shrub_sites);
      bind_habitat ();
      device.set_texture (2, terrain.fine_heights ());
      device.set_texture (14, water.levels ? water.levels : m_frame.black ());
      device.dispatch (job.flower_groups);
      if (water.levels && water.flow && job.bank_groups) {
        device.set_pipeline (m_bank_pipeline);
        device.set_buffer (0, m_frame.frame_block ());
        device.set_uniforms (1, m_bank_block);
        device.set_buffer (2, m_flower_instances);
        device.set_buffer (3, m_flower_arguments);
        device.set_uniforms (4, terrain.terrain_block (stand, water));
        terrain.bind_roads (5);
        terrain.bind_contacts ();
        device.set_texture (0, terrain.heights ());
        device.set_texture (2, terrain.fine_heights ());
        device.set_texture (11, water.levels);
        device.set_texture (12, water.flow);
        device.dispatch (job.bank_groups);
      }
    }
  }

  void GrassPass::dispatch_wave1 (const GrassCullJob& job,
                                  TerrainPass& terrain,
                                  ForestPass& forest,
                                  const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    if (job.sward_groups > 0) {
      device.set_pipeline (m_sward_patches_pipeline);
      device.set_buffer (0, m_frame.frame_block ());
      terrain.bind_roads (5);
      device.set_uniforms (4,
                           terrain.terrain_block (forest.stand_info (), water));
      device.set_uniforms (1, m_sward_block);
      device.set_buffer (2, m_sward_marks);
      device.set_buffer (3, m_sward_patches);
      device.set_texture (0, terrain.heights ());
      device.set_texture (2, terrain.fine_heights ());
      device.dispatch (job.sward_groups);
    }

    if (!job.shrub_groups)
      return;
    device.set_pipeline (m_shrub_pipeline);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, m_shrub_block);
    device.set_buffer (2, m_flower_instances);
    device.set_buffer (3, m_flower_arguments);
    device.set_uniforms (4,
                         terrain.terrain_block (forest.stand_info (), water));
    terrain.bind_roads (5);
    terrain.bind_contacts ();
    device.set_buffer (7, m_shrub_sites);
    device.set_buffer (8, terrain.scatter_grid ());
    device.set_texture (0, terrain.heights ());
    device.set_texture (1, terrain.normals ());
    device.set_texture (2, terrain.fine_heights ());
    device.set_texture (14, water.levels ? water.levels : m_frame.black ());
    device.dispatch (job.shrub_groups);
  }

  void GrassPass::draw_undergrowth (TerrainPass& terrain,
                                    const TerrainStandInfo& stand,
                                    const TerrainWaterInfo& water) {
    if (!m_culled)
      return;
    const auto& params = *m_frame.params ().undergrowth;
    m_frame.open_scene ();
    // The canopy first: translucent, it blends over the ground it sits on,
    // and the blades it hands over to stand in it.
    m_frame.split_scene_pass ("undergrowth: sward");
    draw_sward (terrain, stand, water);
    m_frame.split_scene_pass ("undergrowth: blades");
    draw_blades (params, terrain, stand);
    m_frame.split_scene_pass ("undergrowth: flowers");
    draw_flowers (params, terrain, stand);
  }

  void GrassPass::draw_sward (TerrainPass& terrain,
                              const TerrainStandInfo& stand,
                              const TerrainWaterInfo& water) {
    Device& device = m_frame.device ();
    device.set_pipeline (m_sward);
    device.set_buffer (8, m_frame.weather_block ());
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, m_sward_block);
    device.set_buffer (2, m_sward_patches);
    device.set_uniforms (4, terrain.terrain_block (stand, water));
    terrain.bind_roads (5);
    terrain.bind_contacts ();
    terrain.bind_ground_textures (stand);
    device.set_texture (2, water.levels ? water.levels : m_frame.black ());
    m_frame.bind_world_gi (13, 14, 15);
    device.draw_indexed_indirect (
      m_sward_indices, IndexType::uint16, m_sward_arguments);
  }

  void GrassPass::draw_blades (const render::UndergrowthParams& params,
                               TerrainPass& terrain,
                               const TerrainStandInfo& stand) {
    Device& device = m_frame.device ();
    shaders::grass::Grass grass = m_block;
    grass.interaction =
      core::lanes (position_value (params.interaction_position),
                   meters_value (params.interaction_radius));
    device.set_pipeline (m_blades);
    device.set_buffer (8, m_frame.weather_block ());
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, grass);
    device.set_buffer (2, m_tiles);
    device.set_buffer (5, m_tile_data);
    terrain.bind_contacts ();
    terrain.bind_ground_textures (stand);
    m_frame.bind_world_gi (13, 14, 15);
    for (std::uint32_t c = 0; c < grass_opaque; ++c) {
      shaders::grass::Draw draw {};
      draw.class_ = { float ((c % grass_classes) * grass_max_live_tiles),
                      0,
                      c >= grass_classes ? 1.f : 0.f,
                      0 };
      device.set_uniforms (3, draw);
      device.draw_indexed_indirect (m_indices,
                                    IndexType::uint16,
                                    m_arguments,
                                    c * sizeof (DrawIndexedIndirectArgs));
    }
    device.set_pipeline (m_cutouts);
    device.set_buffer (8, m_frame.weather_block ());
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, grass);
    device.set_buffer (2, m_tiles);
    device.set_buffer (5, m_tile_data);
    terrain.bind_contacts ();
    terrain.bind_ground_textures (stand);
    m_frame.bind_world_gi (13, 14, 15);
    shaders::grass_fern::Draw fern_draw {};
    fern_draw.class_ = {
      float (grass_classes * grass_max_live_tiles), 1.0f, 0, 0
    };
    device.set_uniforms (3, fern_draw);
    device.draw_indexed_indirect (m_indices,
                                  IndexType::uint16,
                                  m_arguments,
                                  grass_opaque *
                                    sizeof (DrawIndexedIndirectArgs));
    // Same root and wind as the opaque draw. Only the fragment
    // silhouette resolves additional detail.
    shaders::grass_fern::Draw heath_draw {};
    heath_draw.class_ = {
      float ((grass_classes + grass_fern_fans) * grass_max_live_tiles), 0, 0, 0
    };
    device.set_uniforms (3, heath_draw);
    device.draw_indexed_indirect (m_indices,
                                  IndexType::uint16,
                                  m_arguments,
                                  (grass_opaque + 1) *
                                    sizeof (DrawIndexedIndirectArgs));
  }

  void GrassPass::draw_shrub_shadows (const Transient& caster) {
    if (!m_culled || m_shrub_block.interaction[2] <= 0.f)
      return;
    Device& device = m_frame.device ();
    device.set_pipeline (m_shrub_shadow);
    device.set_buffer (0, caster);
    device.set_buffer (2, m_flower_instances);
    device.set_buffer (5, m_flower_vertices);
    for (auto i = 0u; i < render::tall_count; ++i) {
      shaders::shrub_shadow::Draw draw {};
      draw.class_ = { float (caster_start + i), 0, 0, 0 };
      device.set_uniforms (3, draw);
      device.draw_indexed_indirect (m_flower_indices,
                                    IndexType::uint32,
                                    m_flower_arguments,
                                    (caster_start + i) *
                                      sizeof (DrawIndexedIndirectArgs));
    }
  }

  void GrassPass::draw_flowers (const render::UndergrowthParams& params,
                                TerrainPass& terrain,
                                const TerrainStandInfo& stand) {
    if (!m_flower_indices || !m_flower_instances || !m_flower_arguments)
      return;
    Device& device = m_frame.device ();
    shaders::grass::Grass flowers = m_flower_block;
    flowers.interaction =
      core::lanes (position_value (params.interaction_position),
                   meters_value (params.interaction_radius));
    device.set_pipeline (m_flowers);
    device.set_buffer (0, m_frame.frame_block ());
    device.set_uniforms (1, flowers);
    device.set_buffer (2, m_flower_instances);
    device.set_buffer (5, m_flower_vertices);
    terrain.bind_ground_textures (stand);
    m_frame.bind_world_gi (13, 14, 15);
    for (std::uint32_t sp = 0; sp < render::botanical_slice_count; ++sp) {
      shaders::flowers::Draw draw {};
      const bool floating =
        sp >= render::flower_slice_count && sp < render::woodland_start &&
        (sp - render::flower_slice_count) % render::water_plant_count !=
          std::uint32_t (render::WaterPlant::Reeds);
      draw.class_ = { float (sp), float (floating), 0, 0 };
      device.set_uniforms (3, draw);
      device.draw_indexed_indirect (m_flower_indices,
                                    IndexType::uint32,
                                    m_flower_arguments,
                                    sp * sizeof (DrawIndexedIndirectArgs));
    }
  }
}
