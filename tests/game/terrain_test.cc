#include <moppe/environment.hh>
#include <moppe/game/terrain.hh>
#include <moppe/renderer/core/shadow_inset.hh>
#include <moppe/renderer/world/fine_uploads.hh>
#include <moppe/renderer/world/portal_patches.hh>
#include <moppe/renderer/world/terrain_grid.hh>
#include <moppe/renderer/world/terrain_shadow.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace moppe;

MOPPE_TEST (opening_keeps_the_fine_neighbours_in_the_first_upload) {
  using namespace nhal::world;
  std::vector<PendingFineTile> pending;
  const std::array old_tile { terrain::surface_elevation_point (6.f * u::m) };
  const std::array new_tile { terrain::surface_elevation_point (8.f * u::m) };
  // The actual slot pattern at spawn and on the limestone cut.
  for (int z : { 3, 4, 5 })
    for (int x : { 4, 5, 6 })
      queue_fine_tile (pending, x, z, 1, old_tile);
  for (int z : { 2, 1, 3 })
    for (int x : { 0, 1, 7 })
      queue_fine_tile (pending, x, z, 1, new_tile);
  MOPPE_CHECK (pending.size () == 18);
  render::Renderer::FineTerrainWindow window {
    .window_side = 8, .valid_mask = { 0x8300, 0x8383, 0, 0 }
  };
  retain_fine_tiles (pending, window);
  MOPPE_CHECK (pending.size () == 9);
  for (const auto& tile : pending)
    MOPPE_CHECK (tile.heights[0] == 8.f);
  MOPPE_CHECK (pending.front ().slot_x == 0 && pending.front ().slot_z == 2);
  // A second move retains the last column but replaces one slot.
  queue_fine_tile (pending, 7, 3, 1, old_tile);
  queue_fine_tile (pending, 7, 7, 1, new_tile);
  window.valid_mask = { 0x8000, 0x8080, 0, 0x8000 };
  retain_fine_tiles (pending, window);
  MOPPE_CHECK (pending.size () == 4);
  MOPPE_CHECK (pending[2].heights[0] == 6.f);
  MOPPE_CHECK (pending.back ().slot_z == 7);
  retain_fine_tiles (pending, {});
  MOPPE_CHECK (pending.empty ());
}

MOPPE_TEST (terrain_local_shadow_keeps_a_typed_bounded_focus) {
  game::Terrain terrain;
  test::RecordingRenderer renderer;
  const position_t camera = position (Vec3 (100.0f, 20.0f, 200.0f));

  renderer.render_local_shadow (
    terrain.local_shadow (camera,
                          unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
                          unit_direction (normalized (Vec3 (0.7f, 0.7f, 0.2f))),
                          unit_direction (Vec3 (0.0f, 0.866f, -0.5f))));

  MOPPE_CHECK (renderer.local_shadow.has_value ());
  const render::LocalShadowParams& shadow = *renderer.local_shadow;
  const render::ShadowCascade& near =
    shadow.cascades[render::LocalShadowParams::near];
  MOPPE_CHECK_NEAR (near.radius.numerical_value_in (u::m), 160.0f, 1e-6f);
  const Vec3 focus = position_value (near.focus);
  const float texel = 320.0f / 2048.0f;
  MOPPE_CHECK (std::fabs (focus[0] - 100.0f) <= texel);
  MOPPE_CHECK (std::fabs (focus[1] - 20.0f) <= texel);
  MOPPE_CHECK (std::fabs (focus[2] - 248.0f) <= texel);
  // The far cascade reaches well past the near one, mostly ahead.
  const render::ShadowCascade& far =
    shadow.cascades[render::LocalShadowParams::far];
  MOPPE_CHECK (far.radius > 5.0f * near.radius);
  MOPPE_CHECK (position_value (far.focus)[2] > focus[2]);
  for (const render::ShadowCascade& cascade : shadow.cascades)
    for (int element = 0; element < 16; ++element)
      MOPPE_CHECK (std::isfinite (cascade.light_view_proj.element (element)));
}

MOPPE_TEST (the_shadow_lattice_turns_about_the_camera_not_the_origin) {
  // The map's texels are a lattice in the world. When the sun moves the
  // lattice must turn, and about the eye: a point beside the camera keeps
  // very nearly its texel, however far from the world's origin they stand.
  game::Terrain terrain;
  test::RecordingRenderer renderer;
  const position_t camera = position (Vec3 (4200.0f, 70.0f, 3100.0f));
  const Vec3 probe (4203.0f, 71.0f, 3149.0f);
  const Vec3 pole = normalized (Vec3 (0.0f, 0.866f, -0.5f));
  // The equinox sun, square to the pole, a frame apart on a 48-minute day.
  const auto sun_at = [&] (float turn) {
    const Vec3 east (1, 0, 0);
    const Vec3 noon = cross (pole, east);
    return normalized (east * std::cos (turn) + noon * std::sin (turn));
  };
  const auto probe_texel = [&] (float turn, int axis) {
    renderer.render_local_shadow (
      terrain.local_shadow (camera,
                            unit_direction (Vec3 (0, 0, 1)),
                            unit_direction (sun_at (turn)),
                            unit_direction (pole)));
    const Mat4& map =
      renderer.local_shadow->cascades[render::LocalShadowParams::near]
        .light_view_proj;
    return 1024.0f * map.transform_point (probe)[axis];
  };
  const float turn = 0.9f, frame = 3.6e-5f;
  for (int axis = 0; axis < 2; ++axis) {
    const float before = probe_texel (turn, axis);
    const float after = probe_texel (turn + frame, axis);
    // Pivoting on the origin slid it most of a texel every frame.
    MOPPE_CHECK_NEAR (after, before, 0.05f);
  }
  // Travel moves the lattice only by whole texels.
  const float before = probe_texel (turn, 0);
  renderer.render_local_shadow (
    terrain.local_shadow (position (Vec3 (4207.3f, 70.4f, 3111.9f)),
                          unit_direction (Vec3 (0, 0, 1)),
                          unit_direction (sun_at (turn)),
                          unit_direction (pole)));
  const float after =
    1024.0f * renderer.local_shadow->cascades[render::LocalShadowParams::near]
                .light_view_proj.transform_point (probe)[0];
  const float moved = after - before;
  MOPPE_CHECK_NEAR (moved, std::round (moved), 0.02f);
}

MOPPE_TEST (a_close_shadow_stays_registered_through_a_large_world_orbit) {
  // An orbit shifts the near cascade's 48 m lead very substantially.
  // At this scale a 79 km float step would move the light almost two
  // texels. A stationary point should only cross *whole* texels.
  game::Terrain terrain;
  const auto subject = position (Vec3 (79000, 82, 70560));
  const auto sun = unit_direction (normalized (Vec3 (-.8f, .18f, .38f)));
  const auto pole = unit_direction (normalized (Vec3 (0, .866f, -.5f)));
  render::FrameParams frame {};
  frame.proj = Mat4::scaling (Vec3 (6, 12.7f, 1));
  frame.subject_distance = 2.45f * u::m;
  std::array<float, 2> reference {};
  for (int i = 0; i < 300; ++i) {
    const auto angle = i * .011f * u::rad;
    frame.cam_forward =
      unit_direction (Vec3 (libm::sin (angle), 0, libm::cos (angle)));
    frame.camera_pos = subject - quantity_cast<isq::position_vector> (
                                   along (frame.cam_forward, 2.45f * u::m));
    const auto params =
      terrain.local_shadow (frame.camera_pos, frame.cam_forward, sun, pole);
    const auto& near = params.cascades[render::LocalShadowParams::near];
    const auto crop = nhal::core::portrait_inset (near, frame);
    const auto clip = crop.clip * near.focus_light_view_proj;
    const auto p =
      clip.transform_point (displacement_value (subject - near.focus));
    for (int axis = 0; axis < 2; ++axis) {
      const auto texel = p[axis] * (axis ? 1024.f : 512.f);
      if (i == 0)
        reference[axis] = texel;
      const auto phase = texel - reference[axis];
      MOPPE_CHECK_NEAR (phase, std::round (phase), .055f);
    }
  }
}

MOPPE_TEST (a_portrait_shadow_pivots_at_the_eye_as_the_sun_tracks) {
  game::Terrain terrain;
  render::FrameParams frame {};
  frame.camera_pos = position (Vec3 (79000, 82, 70560));
  frame.cam_forward = unit_direction (Vec3 (1, 0, 0));
  frame.proj = Mat4::scaling (Vec3 (6, 12.7f, 1));
  frame.subject_distance = 2.f * u::m;
  const auto subject =
    frame.camera_pos +
    quantity_cast<isq::position_vector> (along (frame.cam_forward, 2.f * u::m));
  const auto pole = normalized (Vec3 (0, .866f, -.5f));
  const auto east = Vec3 (1, 0, 0);
  std::array<float, 2> previous {};
  for (int i = 0; i < 300; ++i) {
    // At 30 frames per second with a 48 minute day.
    const auto angle = (.5f + i * 7.3e-5f) * u::rad;
    const auto sun = unit_direction (east * libm::cos (angle) +
                                     cross (pole, east) * libm::sin (angle));
    const auto params = terrain.local_shadow (
      frame.camera_pos, frame.cam_forward, sun, unit_direction (pole));
    const auto& near = params.cascades[render::LocalShadowParams::near];
    const auto crop = nhal::core::portrait_inset (near, frame);
    const auto clip = crop.clip * near.focus_light_view_proj;
    const auto p =
      clip.transform_point (displacement_value (subject - near.focus));
    for (int axis = 0; axis < 2; ++axis) {
      const auto texel = p[axis] * (axis ? 1024.f : 512.f);
      const auto shift = texel - previous[axis];
      if (i > 0)
        MOPPE_CHECK_NEAR (shift, std::round (shift), .15f);
      previous[axis] = texel;
    }
  }
}

MOPPE_TEST (the_sun_inset_reuses_near_depth_and_tracks_whole_texels) {
  game::Terrain terrain;
  const position_t camera = position (Vec3 (55431, 82, 76901));
  const auto params = terrain.local_shadow (
    camera,
    unit_direction (Vec3 (0, 0, 1)),
    unit_direction (normalized (Vec3 (-0.8f, 0.18f, 0.3f))),
    unit_direction (Vec3 (0, 0.866f, -0.5f)));
  const auto& near = params.cascades[render::LocalShadowParams::near];
  const auto inset = nhal::core::shadow_inset (near, camera);
  const Mat4& coarse = near.focus_light_view_proj;
  const Mat4 detail = inset.clip * coarse;
  const displacement_t eye = camera - near.focus;
  const auto origin = detail.transform_point (displacement_value (eye));
  MOPPE_CHECK (std::abs (origin[0]) <= 6.01f / 1024);
  MOPPE_CHECK (std::abs (origin[1]) <= 6.01f / 2048);
  const auto& uv = inset.window;
  // The fragment shader crops the existing texture coordinates. The
  // caster crops in clip space with the other vertical convention.
  for (const displacement_t p : { eye,
                                  eye + displacement (Vec3 (-3, 5, 6)),
                                  eye + displacement (Vec3 (2, -2, 1)) }) {
    const auto a = coarse.transform_point (displacement_value (p));
    const auto b = detail.transform_point (displacement_value (p));
    MOPPE_CHECK_NEAR ((0.5f * a[0] + 0.5f - uv[0]) * uv[2], 0.5f * b[0], 1e-6f);
    MOPPE_CHECK_NEAR (
      (0.5f - 0.5f * a[1] - uv[1]) * uv[3], -0.5f * b[1], 1e-6f);
    MOPPE_CHECK_NEAR (b[2], a[2], 1e-7f);
  }
  const auto walked = nhal::core::shadow_inset (
    near, position (Vec3 (55436.7f, 85.25f, 76902.4f)));
  for (int i = 0; i < 2; ++i) {
    const pixels_t steps =
      (walked.window[i] - uv[i]) * nhal::core::shadow_size * u::px;
    MOPPE_CHECK_NEAR (
      pixels_value (steps), std::round (pixels_value (steps)), 1e-6f);
  }
}

MOPPE_TEST (the_smaller_near_shadow_keeps_casters_on_the_same_rays) {
  game::Terrain terrain;
  const auto camera = position (Vec3 (55431, 82, 76901));
  const auto view = unit_direction (Vec3 (0, 0, 1));
  const auto pole = unit_direction (Vec3 (0, .866f, -.5f));
  for (auto sun : { Vec3 (-.8f, .18f, .3f), Vec3 (.1f, 1, -.4f) }) {
    const auto levels = terrain.local_shadow (
      camera, view, unit_direction (normalized (sun)), pole);
    const auto& wide = levels.cascades[render::LocalShadowParams::near];
    const auto small = nhal::core::crop_near_shadow (wide, camera);
    const auto inset = nhal::core::shadow_inset (small, camera);
    MOPPE_CHECK (wide.radius == small.radius);
    for (const Vec3 offset :
         { Vec3 (0, 0, 0), Vec3 (-3, 0, 3), Vec3 (0, 0, 80) }) {
      const auto p = displacement_value (camera - wide.focus) + offset;
      const auto a = wide.focus_light_view_proj.transform_point (p);
      const auto b = small.focus_light_view_proj.transform_point (p);
      const auto c = small.light_view_proj.transform_point (
        position_value (camera) + offset);
      const auto fine = inset.clip.transform_point (b);
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK (std::abs (b[i]) < .86f);
        MOPPE_CHECK_NEAR (b[i], c[i], 2e-4f);
        const auto shift =
          (b[i] - 2.f * a[i]) * (.5f * nhal::core::shadow_size);
        MOPPE_CHECK_NEAR (shift, std::round (shift), 1e-4f);
        if (offset[2] < 4)
          MOPPE_CHECK (std::abs (fine[i]) < .82f);
      }
      MOPPE_CHECK_NEAR (b[2], a[2], 1e-7f);
      MOPPE_CHECK_NEAR (fine[2], a[2], 1e-7f);
    }
  }
}

MOPPE_TEST (the_portrait_crop_tracks_the_subject_at_large_coordinates) {
  game::Terrain terrain;
  render::FrameParams frame {};
  frame.camera_pos = position (Vec3 (55431, 82, 76901));
  frame.cam_forward = unit_direction (Vec3 (0, 0, 1));
  const auto params =
    terrain.local_shadow (frame.camera_pos,
                          frame.cam_forward,
                          unit_direction (normalized (Vec3 (-.8f, .18f, .3f))),
                          unit_direction (Vec3 (0, .866f, -.5f)));
  const auto& near = params.cascades[render::LocalShadowParams::near];
  frame.proj = Mat4::scaling (Vec3 (1, 1.5f, 1));
  const auto wide = nhal::core::portrait_inset (near, frame);
  const auto normal = nhal::core::shadow_inset (near, frame.camera_pos);
  MOPPE_CHECK (wide.window == normal.window);
  // A standing full figure at 34 degrees gets the dressed caster and
  // leaves room in the inset for the shadow to reach the ground.
  frame.proj = Mat4::scaling (Vec3 (1.84f, 3.27f, 1));
  const auto standing = nhal::core::portrait_inset (near, frame);
  MOPPE_CHECK (standing.window[3] == 2.f * wide.window[3]);
  frame.proj = Mat4::scaling (Vec3 (6, 10.77f, 1));
  const auto portrait = nhal::core::portrait_inset (near, frame);
  const auto close = portrait.clip * near.focus_light_view_proj;
  MOPPE_CHECK (portrait.window[3] >= 5.f * wide.window[3]);
  // Both shoulders and the backpack are inside the unblended core.
  const auto eye = displacement_value (frame.camera_pos - near.focus);
  for (const auto offset : { Vec3 (-.3f, -.15f, 1.78f),
                             Vec3 (.3f, .1f, 2.45f),
                             Vec3 (0, -.38f, 3.8f) }) {
    const auto p = close.transform_point (eye + offset);
    MOPPE_CHECK (std::abs (p[0]) < .82f && std::abs (p[1]) < .82f);
    MOPPE_CHECK_NEAR (
      p[2],
      near.focus_light_view_proj.transform_point (eye + offset)[2],
      1e-7f);
  }
}

MOPPE_TEST (a_measured_focus_holds_fine_shadows_through_a_dolly_move) {
  game::Terrain terrain;
  render::FrameParams frame {};
  frame.camera_pos = position (Vec3 (76543, 82, 62910));
  frame.cam_forward = unit_direction (Vec3 (0, 0, 1));
  frame.proj = Mat4::scaling (Vec3 (6, 10.77f, 1));
  const auto params =
    terrain.local_shadow (frame.camera_pos,
                          frame.cam_forward,
                          unit_direction (normalized (Vec3 (-.8f, .18f, .3f))),
                          unit_direction (Vec3 (0, .866f, -.5f)));
  const auto& near = params.cascades[render::LocalShadowParams::near];
  const auto eye = displacement_value (frame.camera_pos - near.focus);
  std::array<float, 4> last {};
  // Pass both six-metre boundaries. The pelvis exits the sphere about
  // the camera before the face that the lens is actually following.
  for (int step = 0; step < 1080; ++step) {
    frame.subject_distance = (1.63f + step * .01f) * u::m;
    const auto inset = nhal::core::portrait_inset (near, frame);
    const auto clip = inset.clip * near.focus_light_view_proj;
    MOPPE_CHECK (inset.window[3] >= 84.f);
    if (step) {
      MOPPE_CHECK (inset.window[3] == last[3]);
      for (int i = 0; i < 2; ++i) {
        const auto move =
          (inset.window[i] - last[i]) * nhal::core::shadow_size * last[3];
        MOPPE_CHECK_NEAR (move, std::round (move), .025f);
        MOPPE_CHECK (std::abs (move) < 18.1f);
      }
    }
    const auto point = eye + Vec3 (0, 0, meters_value (frame.subject_distance));
    const auto actor =
      position (position_value (frame.camera_pos) +
                Vec3 (0, -.8f, meters_value (frame.subject_distance)));
    MOPPE_CHECK (nhal::core::fine_shadow_caster (frame, actor));
    MOPPE_CHECK (!nhal::core::fine_shadow_caster (
      frame, position (position_value (actor) + Vec3 (5, 0, 0))));
    for (const auto side : { -.35f, .35f }) {
      const auto p = clip.transform_point (point + Vec3 (side, -.4f, .12f));
      MOPPE_CHECK (std::abs (p[0]) < .82f && std::abs (p[1]) < .82f);
    }
    last = inset.window;
  }
  frame.subject_distance = meters_t {};
  const auto by_eye = [&] (meters_t range) {
    return frame.camera_pos + quantity_cast<isq::position_vector> (
                                along (frame.cam_forward, range));
  };
  MOPPE_CHECK (nhal::core::fine_shadow_caster (frame, by_eye (5.f * u::m)));
  MOPPE_CHECK (!nhal::core::fine_shadow_caster (frame, by_eye (7.f * u::m)));
  frame.proj = Mat4::scaling (Vec3 (1, 1, 1));
  MOPPE_CHECK (!nhal::core::fine_shadow_caster (frame, by_eye (2.f * u::m)));
}

MOPPE_TEST (shadow_patches_cover_the_whole_light_box_and_meshes_its_seam) {
  using namespace moppe::nhal::core;
  // Side-lit ground. The depth extent is nearly horizontal, projects
  // onto x, and is much longer than the width of the window.
  const Mat4 clip =
    Mat4::ortho (-14, 14, -28, 28, 1, 501) *
    Mat4::look_at (Vec3 (350, 0, 40), Vec3 (0, 0, 40), Vec3 (0, 1, 0));
  const auto x = shadow_span (clip, 0);
  const auto z = shadow_span (clip, 2);
  MOPPE_CHECK_NEAR (meters_value (x.from), -151.0f, .001f);
  MOPPE_CHECK_NEAR (meters_value (x.to), 349.0f, .001f);
  MOPPE_CHECK_NEAR (meters_value (z.from), 26.0f, .001f);
  MOPPE_CHECK_NEAR (meters_value (z.to), 54.0f, .001f);
  const displacement_t size =
    displacement (1.0f * u::m, 1.0f * u::m, 1.0f * u::m);
  MOPPE_CHECK (inside_shadow_inset (clip, position (Vec3 (2, 0, 40)), size));
  MOPPE_CHECK (!inside_shadow_inset (clip, position (Vec3 (2, 0, 51)), size));
  MOPPE_CHECK (!inside_shadow_inset (clip, position (Vec3 (2, 22, 40)), size));
}

MOPPE_TEST (terrain_keeps_wet_sheets_in_the_culled_chunk_draws) {
  // Setup reads the authored sward, even with a recording renderer. Keep
  // this independent of CTest's working directory and restore the override.
  struct RestoreAssets {
    std::optional<std::string> previous;
    ~RestoreAssets () {
      set_environment ("MOPPE_ASSETS", previous ? previous->c_str () : nullptr);
    }
  } assets;
  if (const char* previous = environment ("MOPPE_ASSETS"))
    assets.previous = previous;
  set_environment ("MOPPE_ASSETS", MOPPE_TEST_SOURCE_DIR);

  constexpr int cells = render::terrain_chunk_cells;
  map::SurfaceGeometry surface (
    terrain::TerrainDomain (cells, cells, 1.0f * u::m, 1.0f * u::m));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (2.0f * u::m));
  map::rebuild_geometry (surface);
  terrain::WaterSheets lake (surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (lake),
                     terrain::surface_elevation_point (180.0f * u::m));
  std::ranges::fill (spatial::get<terrain::wave_amplitude> (lake),
                     0.1f * terrain::wave_amplitude[one]);
  terrain::WaterSheets dry = lake;
  spatial::get<terrain::surface_elevation> (dry) =
    spatial::get<terrain::surface_elevation> (surface);

  game::WorldParams world;
  world.resolution = cells;
  world.map_size = spatial_extent_in_metres (Vec3 (cells, 200, cells));
  // Even a datum above the eye must not invent a sheet in the dry controls.
  world.water_level = 140.0f * u::m;
  const game::GraphicsSettings graphics = game::high_graphics_settings ();
  game::Terrain terrain;
  test::RecordingRenderer renderer;
  const auto draw_from = [&] (const Vec3& eye, const Mat4& projection) {
    renderer.terrain_chunks.clear ();
    const Mat4 view = Mat4::look_at (eye, eye + Vec3 (0, 1, 0), Vec3 (0, 0, 1));
    terrain.render (renderer, position (eye), projection * view, 256.0f * u::m);
  };
  const auto has_patch = [&] (int x, int z) {
    return std::ranges::any_of (
      renderer.terrain_chunks, [&] (const render::ChunkDraw& draw) {
        return draw.x0 == x && draw.z0 == z && draw.offset_x == 0.0f &&
               draw.offset_z == 0.0f &&
               draw.cells == render::terrain_patch_cells &&
               draw.lod == render::TerrainLod::Subdivided;
      });
  };

  const Vec3 eye (80, 130, 80);
  const Mat4 projection =
    Mat4::perspective_reversed (60.0f * u::deg, 1.0f, 0.5f, 500.0f);
  terrain.setup (renderer, surface, world, graphics, &lake);
  draw_from (eye, projection);
  // The bed is far below this upward view. Both the enclosing chunk and
  // its near patches must survive so NHAL can draw the water on them.
  MOPPE_CHECK (has_patch (64, 64));

  for (const auto* water :
       std::array<const terrain::WaterSheets*, 2> { &dry, nullptr }) {
    terrain.setup (renderer, surface, world, graphics, water);
    draw_from (eye, projection);
    MOPPE_CHECK (renderer.terrain_chunks.empty ());
  }

  // A narrow view begins 1.4 m beyond the chunk's right edge: beyond
  // jitter and a lake's ripples, but within the sea's horizontal excursion.
  const Vec3 edge_eye (cells + 1.5f, 130, 80);
  const Mat4 edge_view = Mat4::ortho (-0.1f, 0.1f, -0.1f, 0.1f, 0.5f, 500.0f);
  terrain.setup (renderer, surface, world, graphics, &lake);
  draw_from (edge_eye, edge_view);
  MOPPE_CHECK (!has_patch (96, 64));
  std::ranges::fill (spatial::get<terrain::wave_amplitude> (lake),
                     1.0f * terrain::wave_amplitude[one]);
  terrain.setup (renderer, surface, world, graphics, &lake);
  draw_from (edge_eye, edge_view);
  MOPPE_CHECK (has_patch (96, 64));
}

MOPPE_TEST (tunnel_apertures_survive_patch_splits_and_world_seams) {
  using namespace nhal::world;
  PortalPatches mask;
  constexpr meters_t step_x = 2.f * u::m;
  constexpr meters_t step_z = 4.f * u::m;
  const render::TerrainParams t {
    .width = 512,
    .height = 256,
    .scale = Vec3 (meters_value (step_x), 1, meters_value (step_z))
  };
  const meters_t period_x = t.width * step_x;
  // The cut touches a patch across x=0 and straddles the z=512 m
  // boundary. A paved road elsewhere must never require discard.
  std::array<std::array<float, 4>, 6> rows {};
  rows[0] = { 9, 504, 24, 510 };
  rows[1][3] = 6;
  rows[3] = { 300, 240, 304, 255 };
  rows[4][3] = 3;
  mask.rebuild (t, rows);
  for (const int z : { 96, 128 }) {
    for (const int x : { 0, 480 }) {
      render::ChunkDraw c {};
      c.x0 = x;
      c.z0 = z;
      c.cells = render::terrain_patch_cells;
      for (int lod = 0; lod < lod_count; ++lod) {
        c.lod = render::TerrainLod (lod);
        c.offset_x = x ? -meters_value (period_x) : 0.f;
        MOPPE_CHECK (mask.intersects (c));
        int parts = 0, cut = 0, cells = 0;
        mask.split (c, [&] (const render::ChunkDraw& q, bool hole) {
          ++parts;
          cut += int (hole);
          cells += q.cells * q.cells;
          MOPPE_CHECK (q.lod == c.lod && q.offset_x == c.offset_x);
          MOPPE_CHECK (q.x0 % q.cells == 0 && q.z0 % q.cells == 0);
          MOPPE_CHECK (terrain_grid (q.cells, lod, 32).quads >= 4);
          // All four sides of the wrapped cut include the shared
          // corner, even at the finest spacing.
          const bool edge_x = x ? q.x0 + q.cells == t.width : q.x0 == 0;
          const bool edge_z = z == 96 ? q.z0 + q.cells == 128 : q.z0 == 128;
          if (edge_x && edge_z)
            MOPPE_CHECK (hole);
        });
        MOPPE_CHECK (parts <= PortalPatches::max_parts && cut > 0);
        MOPPE_CHECK (cells == c.cells * c.cells);
        if (lod == 0)
          MOPPE_CHECK (cut < parts / 4);
      }
      c.cells = chunk_cells;
      c.x0 = x / chunk_cells * chunk_cells;
      c.z0 = z / chunk_cells * chunk_cells;
      MOPPE_CHECK (mask.intersects (c));
    }
  }
  MOPPE_CHECK (!mask.intersects ({ .x0 = 128, .z0 = 0 }));
  MOPPE_CHECK (!mask.intersects ({ .x0 = 32, .z0 = 96, .cells = 32 }));
  mask.rebuild (t, {});
  MOPPE_CHECK (!mask.intersects ({ .x0 = 0, .z0 = 0 }));
}

MOPPE_TEST (terrain_strips_cover_the_original_sample_lattice) {
  using namespace nhal::world;
  constexpr int patch = render::terrain_patch_cells;
  for (int lod = 0; lod < lod_count; ++lod) {
    for (int cells : { patch, chunk_cells }) {
      for (int limit : { patch, chunk_cells }) {
        const auto grid = terrain_grid (cells, lod, limit);
        MOPPE_CHECK (grid.quads <= limit);
        MOPPE_CHECK (grid.quads >= water_grid (lod_count - 1).quads);
        MOPPE_CHECK ((1 << grid.strip ()) == grid.quads);
        MOPPE_CHECK (cells % grid.cells == 0);
        const int tiles = cells / grid.cells;
        MOPPE_CHECK (tiles * (grid.row () - 1) * lod_step[lod] == cells);
      }
    }
    MOPPE_CHECK (water_grid (lod).quads * lod_step[lod] == patch);
  }
}

MOPPE_TEST (a_low_sun_keeps_a_ridge_across_the_periodic_seam) {
  // 80 km at 4096 samples. The light ray from the observer hits the
  // corner of the next 2500 m chunk, about 195 m away and 17 m higher.
  // A 160 m horizontal radius lost the chunk on turning away from it.
  const auto sun = unit_direction (normalized (Vec3 (139, 17, 139)));
  const auto pole = unit_direction (normalized (Vec3 (0, .866f, -.5f)));
  constexpr meters_t patch = 625.f * u::m;
  for (const int edge : { -128, 0, 128 }) {
    game::Terrain terrain;
    const float at = meters_value (edge * patch);
    const auto camera = position (Vec3 (at - 138, 100, at - 138));
    const auto ridge = position (Vec3 (at + 1, 117, at + 1));
    for (const float facing : { -1.f, 1.f }) {
      const auto view = unit_direction (normalized (Vec3 (facing, 0, facing)));
      const auto levels = terrain.local_shadow (camera, view, sun, pole);
      auto near = levels.cascades[render::LocalShadowParams::near];
      const auto verify = [&] {
        const auto light = near.focus_light_view_proj.transform_point (
          displacement_value (ridge - near.focus));
        MOPPE_CHECK (std::abs (light[0]) < 1 && std::abs (light[1]) < 1);
        MOPPE_CHECK (light[2] > 0 && light[2] < 1);
        // A 32-cell patch and its four-by-four subdivision must
        // both retain the two sides of the seam. The smaller tiles
        // should submit less of the same quarter-cell lattice.
        const auto covered = [&] (int parts) {
          const meters_t side = patch / parts;
          const int seam = edge * parts;
          int here = 0, beyond = 0, count = 0;
          nhal::world::visit_shadow_tiles (
            near, true, side, side, [&] (int x, int z) {
              here += x == seam - 1 && z == seam - 1;
              beyond += x == seam && z == seam;
              ++count;
            });
          MOPPE_CHECK (here == 1 && beyond == 1);
          return count;
        };
        MOPPE_CHECK (covered (4) < 16 * covered (1));
      };
      verify ();
      const auto crop = nhal::core::shadow_inset (near, camera);
      near.focus_light_view_proj = crop.clip * near.focus_light_view_proj;
      verify ();
    }
  }
}

MOPPE_TEST (the_shadow_inset_avoids_the_empty_corners_of_a_diagonal) {
  render::ShadowCascade map {};
  map.radius = 20.f * u::m;
  map.focus = position (Vec3 (0, 0, 0));
  map.focus_light_view_proj =
    Mat4::ortho (-5, 5, -5, 5, 1, 560) *
    Mat4::look_at (Vec3 (200, 0, 200), Vec3 (0, 0, 0), Vec3 (0, 1, 0));
  for (const bool near : { false, true }) {
    bool ridge = false, centre = false;
    nhal::world::visit_shadow_tiles (
      map, near, 20.f * u::m, 20.f * u::m, [&] (int x, int z) {
        MOPPE_CHECK (std::abs (x - z) <= 1);
        centre |= x == 0 && z == 0;
        ridge |= x == 5 && z == 5;
      });
    MOPPE_CHECK (centre && ridge == near);
  }
}
