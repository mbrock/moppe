// Moppe's world renderer over NHAL: wires the core engine passes with
// Moppe's terrain, forest, boulders, grass, and water passes.

#include <moppe/parallel.hh>
#include <moppe/render/survey.hh>
#include <moppe/renderer/world/world_renderer.hh>
#include <moppe/site/genesis.hh>

#include <array>
#include <iostream>

namespace moppe::nhal::world {
  WorldRenderer::WorldRenderer (std::unique_ptr<Device> device,
                                const WorldShaders& shaders,
                                float scale,
                                render::IndirectLight indirect)
      : m_frame (std::move (device), shaders, scale, indirect),
        m_shadow (m_frame), m_scene (m_frame, m_shadow),
        m_post (m_frame, m_shadow), m_indirect (m_frame, m_shadow),
        m_capture (m_frame), m_terrain (m_frame, m_shadow),
        m_forest (m_frame, m_shadow), m_boulders (m_frame, m_shadow),
        m_grass (m_frame), m_water (m_frame, m_shadow) {
    std::cerr << "moppe: NHAL renderer on " << m_frame.device ().info ().backend
              << " (" << m_frame.device ().info ().adapter << ")" << std::endl;
  }

  WorldRenderer::~WorldRenderer () {
    finish_frames ();
    clear_cached_resources ();
  }

  render::TexturePtr
  WorldRenderer::create_texture (const render::TextureDesc& desc,
                                 const void* pixels) {
    return core::create_texture (m_frame.device_shared (), desc, pixels);
  }

  render::MeshPtr
  WorldRenderer::create_mesh (const render::DrawList& recorded) {
    return core::create_mesh (
      m_frame.device_shared (), recorded, m_frame.trace_enabled ());
  }

  render::MeshPtr
  WorldRenderer::create_indexed_mesh (const render::IndexedMesh& mesh) {
    return core::create_mesh (
      m_frame.device_shared (), mesh, m_frame.trace_enabled ());
  }

  render::GlyphSetPtr
  WorldRenderer::create_glyph_set (const render::SlugGlyphData& data) {
    return core::create_glyph_set (m_frame.device_shared (), data);
  }

  render::WorldTextPtr
  WorldRenderer::create_world_text (const render::TextList& text) {
    return core::create_world_text (m_frame.device_shared (), text);
  }

  void WorldRenderer::set_terrain (
    const render::TerrainParams& params,
    std::span<const terrain::SurfaceElevation> heights,
    std::span<const terrain::TerrainNormal> normals) {
    m_shadow.invalidate_far_cache ();
    m_terrain.set_terrain (params, heights, normals);
    m_grass.invalidate_habitat ();
  }

  void WorldRenderer::set_ocean (const render::OceanSetup& setup,
                                 const render::TexturePixels& levels) {
    m_water.set_ocean (setup, levels);
  }

  void WorldRenderer::set_water_flow (const render::TexturePixels& flow) {
    m_water.set_water_flow (flow);
  }

  void WorldRenderer::set_shore_surf (const render::TexturePixels& surf) {
    m_water.set_shore_surf (surf);
  }

  void WorldRenderer::set_forest (
    const render::ForestSetup& setup,
    std::span<const render::ForestInstance> instances) {
    m_shadow.invalidate_far_cache ();
    if (m_forest.set_forest (setup, instances)) {
      m_grass.invalidate_habitat ();
      m_terrain.mark_gi_dirty ();
      m_terrain.mark_cache_dirty ();
    }
  }

  void WorldRenderer::set_forest_stand (const render::ForestStandSetup& setup) {
    if (m_forest.set_stand (setup)) {
      m_grass.invalidate_habitat ();
      m_terrain.mark_gi_dirty ();
      m_terrain.mark_cache_dirty ();
    }
  }

  void WorldRenderer::begin_forest_tiles (spatial_extent_t period,
                                          int tiles_x,
                                          int tiles_z) {
    m_shadow.invalidate_far_cache ();
    m_forest.begin_forest_tiles (period, tiles_x, tiles_z);
  }

  void WorldRenderer::set_forest_tile (
    int tx, int tz, std::span<const render::ForestInstance> instances) {
    m_shadow.stream_changed ();
    m_forest.set_forest_tile (tx, tz, instances);
  }

  void WorldRenderer::evict_forest_tile (int tx, int tz) {
    m_shadow.stream_changed ();
    m_forest.evict_forest_tile (tx, tz);
  }

  void WorldRenderer::remove_forest_tree (std::uint32_t tree_id) {
    if (m_forest.remove_forest_tree (tree_id))
      m_shadow.invalidate_far_cache ();
  }

  void WorldRenderer::set_roads (const RoadSetup& setup) {
    m_shadow.stream_changed ();
    m_terrain.set_roads (setup);
  }

  void WorldRenderer::set_snow_relief (plan_position_t origin,
                                       meters_t span,
                                       meters_t depth,
                                       int side,
                                       std::span<const std::uint8_t> pixels) {
    m_terrain.set_snow_relief (origin, span, depth, side, pixels);
  }

  void
  WorldRenderer::set_fine_terrain_window (const FineTerrainWindow& window) {
    m_terrain.set_fine_terrain_window (window);
  }

  void WorldRenderer::upload_fine_terrain_tile (
    int slot_x,
    int slot_z,
    int tile_side,
    std::span<const terrain::SurfaceElevation> heights) {
    m_shadow.stream_changed ();
    m_terrain.upload_fine_terrain_tile (slot_x, slot_z, tile_side, heights);
  }

  void WorldRenderer::set_boulders (
    const render::BoulderSetup& setup,
    std::span<const render::BoulderInstance> instances) {
    m_boulders.set_boulders (setup, instances);
  }

  void WorldRenderer::begin_boulder_tiles (spatial_extent_t period,
                                           int tiles_x,
                                           int tiles_z) {
    m_boulders.begin_boulder_tiles (period, tiles_x, tiles_z);
  }

  void WorldRenderer::set_boulder_tile (
    int tx, int tz, std::span<const render::BoulderInstance> instances) {
    m_boulders.set_boulder_tile (tx, tz, instances);
  }

  void WorldRenderer::evict_boulder_tile (int tx, int tz) {
    m_boulders.evict_boulder_tile (tx, tz);
  }

  void WorldRenderer::set_terrain_layer (TerrainLayer layer,
                                         const render::TexturePixels& pixels) {
    m_grass.invalidate_habitat ();
    m_terrain.set_terrain_layer (layer, pixels);
  }

  void WorldRenderer::offer_platform_drawable (void* drawable) {
    m_frame.offer_platform_drawable (drawable);
  }

  bool WorldRenderer::begin_survey_frame (const render::Survey& survey,
                                          const render::FrameParams& play) {
    // Don't cull the half-built world, allocate TAA targets, or touch
    // gameplay history. Take exactly the same frame lease as in play.
    if (!m_frame.queue ().begin ())
      return false;
    m_frame.prepare_temporal_scale (play);
    if (!survey.side) {
      m_frame.open_display (Load::clear);
      return true;
    }
    const auto viewport = m_frame.viewport_pixels ();
    // Scale each region to a 5 km wide model. The contour interval
    // and all source heights remain in world metres.
    constexpr meters_t period = render::Survey::width;
    if (!m_survey || m_survey_side != survey.side) {
      const auto& s = m_frame.shaders ();
      const site::GenesisShaders code { s.genesis_terrain[0],
                                        s.genesis_terrain[1],
                                        s.genesis_sky[0],
                                        s.genesis_sky[1] };
      m_survey = std::make_unique<site::Genesis> (m_frame.device (),
                                                  code,
                                                  int (survey.side),
                                                  period,
                                                  survey.sea_level,
                                                  1);
      m_survey_side = survey.side;
      m_survey_revision = 0;
    }
    if (m_survey_revision != survey.revision || !survey.revision) {
      m_survey->set_heights (terrain::surface_elevation_values (survey.before),
                             terrain::surface_elevation_values (survey.after));
      m_survey_revision = survey.revision;
    }
    const auto relief = survey.relief ();
    site::GenesisView view;
    view.survey = true;
    view.exaggeration = relief.gain;
    view.heading = survey.bearing;
    view.pitch = survey.tilt;
    view.target = survey.target ();
    view.distance = survey.distance;
    view.fov_y = render::Survey::fov;
    view.contour = survey.contour;
    view.seconds = survey.elapsed;
    m_survey->record (view, relief.weight, {}, viewport);
    m_frame.open_display (Load::load);
    return true;
  }

  bool WorldRenderer::begin_frame (const render::FrameParams& params) {
    m_survey.reset ();
    m_terrain.follow_canopy (m_forest.near_canopy (), params.camera_pos);
    const core::WorldLighting lighting =
      m_terrain.world_lighting (m_forest.closure ());
    if (!m_frame.begin_frame (
          params,
          lighting,
          [this] { m_post.on_drawable_resize (); },
          [this] {
            m_post.on_scene_resize ();
            m_indirect.on_scene_resize ();
            m_water.on_scene_resize ();
          }))
      return false;

    m_post.update_half_dimensions ();
    m_terrain.clear_chunks ();
    m_terrain.flush_fine_tiles ();
    // A cut resets the frame number. Clear any geometry retained by the
    // last shadow pass even if the new frame will skip its cascades.
    m_shadow.clear_casters ();
    m_forest.begin_frame ();
    m_boulders.begin_frame ();
    m_terrain.prepare_contacts (
      params, m_boulders.stones (), m_forest.root_fields ());
    m_terrain.update_gi (m_forest.closure ());
    m_frame.set_world_lighting (m_terrain.world_lighting (m_forest.closure ()));
    m_terrain.update_cache (m_forest.stand_info (), m_water.water_info ());
    m_scene.bake_cloud_shadow ();

    const Mat4& view_proj = m_frame.scene_view_proj ();
    const position_t& camera = params.camera_pos;
    const ForestCullJob trees = m_forest.prepare_cull (
      view_proj, camera, m_frame.scene_lod ().height (), false);
    const StandCullJob stand_bricks =
      m_terrain.have () ? m_forest.prepare_stand_cull (view_proj, camera)
                        : StandCullJob {};
    const GrassCullJob grass =
      m_grass.prepare_cull (view_proj, params, m_terrain, m_forest);
    const auto silhouette = m_frame.scene_lod ().silhouette_height (
      float (m_frame.height ()) * u::px);
    const RockCullJob rocks =
      m_boulders.prepare_cull (view_proj, camera, silhouette);
    const bool ways = m_terrain.prepare_ways ();
    if (trees.active || stand_bricks.active || grass.active || rocks.active ||
        ways) {
      Device& device = m_frame.device ();
      device.begin_compute_pass ("visibility culling");
      if (ways)
        m_terrain.survey_ways (m_forest.stand_info (), m_water.water_info ());
      if (trees.active)
        m_forest.dispatch_cull_pass (trees, 0);
      if (stand_bricks.active)
        m_forest.dispatch_stand_cull (
          stand_bricks, m_terrain, m_water.water_info ());
      if (grass.active)
        m_grass.dispatch_wave0 (
          grass, m_terrain, m_forest, m_water.water_info ());
      if (rocks.active) {
        m_boulders.dispatch_cull (rocks);
        if (m_terrain.have ())
          m_boulders.dispatch_scree (
            rocks, m_terrain, m_forest.stand_info (), m_water.water_info ());
      }
      if (trees.active)
        m_forest.dispatch_cull_pass (trees, 1);
      if (grass.active)
        m_grass.dispatch_wave1 (
          grass, m_terrain, m_forest, m_water.water_info ());
      if (trees.active)
        m_forest.dispatch_cull_pass (trees, 2);
      device.end_compute_pass ();
    }
    return true;
  }

  render::TrunkCasters* WorldRenderer::begin_shadow_casters () {
    return m_shadow.begin_shadow_casters ();
  }

  render::DeformedCaster* WorldRenderer::deformed_caster (position_t centre) {
    // Only a magnified inset resolves individual straps and the bill of
    // a cap. Keep the cheap articulated shape elsewhere, including for
    // distant companions in the same frame.
    if (!m_shadow.casting () ||
        !core::fine_shadow_caster (m_frame.params (), centre))
      return nullptr;
    return this;
  }

  bool WorldRenderer::silhouette (const render::ShadowSkin& skin) {
    if (!skin.indices.empty () && !skin.positions.empty ())
      m_shadow.record_skin (skin, deforming_indices (skin.indices));
    return m_frame.trace_enabled ();
  }

  void WorldRenderer::ray_proxy (const render::Mesh& mesh,
                                 const render::MeshTransform& transform) {
    m_shadow.record_proxy (static_cast<const core::NhalMesh&> (mesh).rays,
                           transform);
  }

  void WorldRenderer::end_shadow_casters () {
    m_boulders.record_ray_casters ();
    m_shadow.end_shadow_casters ();
  }

  void WorldRenderer::render_local_shadow (
    const render::LocalShadowParams& supplied) {
    if (m_frame.scene_open () || m_frame.scene_closed ()) {
      m_shadow.clear_casters ();
      return;
    }
    using Shadow = render::LocalShadowParams;
    auto params = supplied;
    const auto& frame = m_frame.params ();
    if (m_frame.limit_detail () && m_terrain.have () &&
        core::shadow_detail_level (frame) == 1) {
      auto& near = params.cascades[Shadow::near];
      near = core::crop_near_shadow (near, frame.camera_pos);
    }
    const bool trees = m_forest.has_trees ();
    const bool rocks = m_boulders.has_boulders ();
    const bool refresh = m_shadow.needs_far_refresh (params);
    const std::size_t cascades = refresh ? 2 : 1;

    const render::ShadowCascade& near = params.cascades[Shadow::near];
    const auto crop = core::portrait_inset (near, m_frame.params ());
    // A survey can supply both ground and buildings as ordinary meshes.
    // The core pass draws the recorded casters without any terrain jobs.
    if (!m_terrain.have ()) {
      m_shadow.render_cascades (
        params,
        crop,
        .86f * proportion[one],
        refresh,
        [] (const render::ShadowCascade&, std::size_t, const Transient&, bool) {
        });
      return;
    }
    std::array<ForestCullJob, 2> tree_jobs {};
    for (std::size_t c = 0; c < cascades; ++c) {
      const render::ShadowCascade& cascade = params.cascades[c];
      if (trees)
        tree_jobs[c] = m_forest.prepare_cull (
          cascade.light_view_proj, cascade.focus, 1.0f * u::px, true, c, crop);
    }
    const RockCullJob rock_job =
      rocks ? m_boulders.prepare_cull (near.light_view_proj,
                                       near.focus,
                                       float (core::shadow_size) * u::px,
                                       &crop)
            : RockCullJob {};
    if (tree_jobs[0].active || tree_jobs[1].active || rock_job.active) {
      Device& device = m_frame.device ();
      device.begin_compute_pass ("shadow culling");
      if (tree_jobs[0].active)
        m_forest.dispatch_cull_pass (tree_jobs[0], 0);
      if (rock_job.active)
        m_boulders.dispatch_cull (rock_job);
      if (tree_jobs[0].active) {
        m_forest.dispatch_cull_pass (tree_jobs[0], 1);
        m_forest.dispatch_cull_pass (tree_jobs[0], 2);
      }
      if (tree_jobs[1].active) {
        m_forest.dispatch_cull_pass (tree_jobs[1], 0);
        m_forest.dispatch_cull_pass (tree_jobs[1], 1);
        m_forest.dispatch_cull_pass (tree_jobs[1], 2);
      }
      device.end_compute_pass ();
    }

    const TerrainStandInfo stand = m_forest.stand_info ();
    const TerrainWaterInfo water = m_water.water_info ();
    m_shadow.render_cascades (
      params,
      crop,
      m_terrain.params ().shadow_strength * proportion[one],
      refresh,
      [&] (const render::ShadowCascade& cascade,
           std::size_t index,
           const Transient& caster_block,
           bool inset) {
        m_terrain.draw_shadow_cascade (
          cascade, index, caster_block, stand, water);
        if (trees)
          m_forest.draw_shadow_cascade (index, caster_block, inset);
        if (index == Shadow::near)
          m_grass.draw_shrub_shadows (caster_block);
        if (rocks && index == Shadow::near)
          m_boulders.draw_shadow_cascade (
            caster_block, inset, m_terrain.ground ());
      });
  }

  void WorldRenderer::draw_terrain (const render::ChunkDraw* chunks,
                                    int count) {
    m_frame.split_scene_pass ("scene: terrain");
    m_terrain.draw_terrain (
      chunks, count, m_forest.stand_info (), m_water.water_info ());
    m_frame.split_scene_pass ("scene: other");
  }

  void WorldRenderer::draw_forest () {
    const TerrainWaterInfo water = m_water.water_info ();
    m_frame.split_scene_pass ("scene: forest");
    m_forest.draw_forest (m_terrain, water);
    m_frame.split_scene_pass ("scene: far canopy");
    m_forest.draw_far_canopy (m_terrain, water);
    m_frame.split_scene_pass ("scene: other");
  }

  void WorldRenderer::draw_undergrowth () {
    m_frame.split_scene_pass ("scene: undergrowth");
    m_grass.draw_undergrowth (
      m_terrain, m_forest.stand_info (), m_water.water_info ());
    m_frame.split_scene_pass ("scene: other");
  }

  void WorldRenderer::draw_boulders () {
    m_frame.split_scene_pass ("scene: boulders");
    m_boulders.draw_boulders (m_terrain, m_water.water_info ());
    m_frame.split_scene_pass ("scene: other");
  }

  void WorldRenderer::draw_sky (const render::SkyParams& params) {
    m_frame.split_scene_pass ("scene: sky");
    m_scene.draw_sky (params);
    m_frame.split_scene_pass ("scene: other");
  }

  void WorldRenderer::draw_ocean (const render::OceanParams& params) {
    m_water.draw_ocean (params, m_terrain, m_forest.stand_info (), m_boulders);
  }

  void WorldRenderer::draw_falling_leaves () {
    m_frame.split_scene_pass ("scene: leaves");
    m_forest.draw_falling_leaves (m_terrain);
    m_frame.split_scene_pass ("scene: other");
  }

  void WorldRenderer::draw_waterfalls (const render::Mesh& mesh,
                                       const Mat4& model) {
    m_water.draw_waterfalls (mesh, model, m_scene);
  }

  void WorldRenderer::draw_list (const render::DrawList& list,
                                 std::uint64_t motion_id) {
    m_scene.draw_list (list, motion_id);
  }

  const core::NhalMesh*
  WorldRenderer::deforming_indices (std::span<const std::uint16_t> indices) {
    const auto& topology = cached_resource<std::shared_ptr<core::NhalMesh>> (
      indices.data (), [&] (render::Renderer&) {
        auto result = std::make_shared<core::NhalMesh> ();
        result->device = m_frame.device_shared ();
        const auto bytes = std::as_bytes (indices);
        result->indices = m_frame.device ().create_buffer (
          { .size = bytes.size (), .label = "deforming mesh indices" }, bytes);
        result->index_type = IndexType::uint16;
        return result;
      });
    return topology.get ();
  }

  bool WorldRenderer::draw_deformed (const render::DeformedMesh& mesh,
                                     std::uint64_t motion_id) {
    if (mesh.indices.empty () || mesh.vertices.empty () || m_shadow.casting ())
      return true;
    m_scene.draw_stream (mesh, deforming_indices (mesh.indices), motion_id);
    return true;
  }

  void WorldRenderer::draw_world_text (const render::WorldText& text) {
    m_scene.draw_world_text (text);
  }

  void WorldRenderer::draw_world_labels (const render::TextList& text) {
    m_scene.draw_world_labels (text);
  }

  bool WorldRenderer::in_scene (position_t centre, meters_t radius) const {
    return m_scene.in_scene (centre, radius);
  }

  float WorldRenderer::scene_focal_pixels () const {
    return m_scene.scene_focal_pixels ();
  }

  void WorldRenderer::draw_model_glass () {
    m_scene.draw_model_glass ();
  }

  void WorldRenderer::draw_mesh (const render::Mesh& mesh,
                                 const Mat4& model,
                                 std::uint64_t motion_id) {
    m_scene.draw_mesh (mesh, { model }, motion_id);
  }

  void WorldRenderer::draw_mesh_at (const render::Mesh& mesh,
                                    const render::MeshTransform& model,
                                    std::uint64_t motion_id) {
    m_scene.draw_mesh (mesh, model, motion_id);
  }

  void WorldRenderer::close_scene () {
    m_frame.close_scene ([this] { m_scene.flush_deferred_scene_draws (); });
  }

  void WorldRenderer::open_present () {
    if (m_frame.presented ())
      return;
    m_frame.open_present ([this] { m_scene.flush_deferred_scene_draws (); },
                          m_post.sun_glare (),
                          [this] (const shaders::present::Present& present) {
                            return m_post.bloom (present);
                          },
                          m_post.bloom_texture ());
  }

  void WorldRenderer::reconstruct_scene () {
    m_frame.reconstruct_scene (
      [this] { m_scene.flush_deferred_scene_draws (); }, m_post.sun_glare ());
  }

  void
  WorldRenderer::light_opaque_scene (const render::OpaqueLighting& params) {
    m_post.apply_gtao (params);
    core::GroundLight ground;
    if (params.use_terrain &&
        m_frame.lighting_path ().indirect >= render::IndirectLight::terrain)
      ground = m_terrain.bounce_ground ();
    m_indirect.apply (params, ground);
    m_post.mirror_puddles (params);
  }

  void
  WorldRenderer::apply_light_shafts (const render::LightShaftParams& params) {
    m_post.apply_light_shafts (params, [this] { close_scene (); });
  }

  void
  WorldRenderer::apply_underwater (const render::UnderwaterParams& params) {
    m_water.apply_underwater (
      params, m_terrain, m_forest.stand_info (), [this] { close_scene (); });
  }

  void WorldRenderer::apply_depth_of_field (
    const render::DepthOfFieldParams& params) {
    m_post.apply_depth_of_field (params, [this] { reconstruct_scene (); });
  }

  void WorldRenderer::apply_motion_blur (float strength) {
    m_post.apply_motion_blur (strength, [this] { reconstruct_scene (); });
  }

  void WorldRenderer::draw_hud_text (const render::TextList& text) {
    m_scene.draw_hud_text (text);
  }

  void WorldRenderer::draw_hud_dial (const render::Dial& dial) {
    open_present ();
    m_scene.draw_hud_dial (dial);
  }

  void WorldRenderer::draw_hud_curves (const render::CurveList& curves) {
    m_scene.draw_hud_curves (curves, [this] { open_present (); });
  }

  void WorldRenderer::draw_hud (const render::DrawList& list) {
    m_scene.draw_hud (list, [this] { open_present (); });
  }

  void WorldRenderer::request_screenshot (const std::string& path,
                                          std::string metadata) {
    m_forest.log_cull_lanes ();
    m_capture.request_screenshot (path, std::move (metadata));
  }

  void WorldRenderer::request_frame (
    std::function<void (const render::FramePixels&)> sink) {
    m_capture.request_frame (std::move (sink));
  }

  void WorldRenderer::end_frame () {
    open_present ();
    m_frame.device ().end_render_pass ();
    m_capture.end_device_frame ();
    m_scene.advance_motion_history ();
    m_frame.report_timings ();
  }

  void WorldRenderer::reset_temporal_state () {
    m_frame.reset_temporal_state ();
    m_scene.reset_motion_history ();
  }

  void WorldRenderer::set_aspect_limit (float maximum) {
    m_frame.set_aspect_limit (maximum * aspect_ratio[one]);
  }

  render::Viewport WorldRenderer::viewport_pixels () const {
    return m_frame.viewport_pixels ();
  }

  render::Viewport WorldRenderer::scene_pixels () const {
    return { 0, 0, m_frame.scene_width (), m_frame.scene_height () };
  }

  int WorldRenderer::width_pts () const {
    return m_frame.width_pts ();
  }

  int WorldRenderer::height_pts () const {
    return m_frame.height_pts ();
  }

  float WorldRenderer::scale_factor () const {
    return m_frame.scale_factor ();
  }
}

namespace moppe::nhal {
  std::unique_ptr<SurfaceRenderer>
  create_renderer (std::unique_ptr<Device> device,
                   const WorldShaders& shaders,
                   float scale,
                   render::IndirectLight indirect) {
    Device& gpu = *device;
    gpu.begin_pipeline_batch ();
    auto renderer = std::make_unique<world::WorldRenderer> (
      std::move (device), shaders, scale, indirect);
    // WorldShaders lives through device teardown. The world loader can
    // start while the driver compiles the main scene behind the sky.
    gpu.end_pipeline_batch (parallel_width (), PipelineCompilation::background);
    return renderer;
  }
}
