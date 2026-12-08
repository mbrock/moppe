#include <moppe/game/boulders.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/scan.hh>
#include <moppe/map/surface.hh>

#include <tests/recording_renderer.hh>
#include <tests/surface_fixture.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

namespace {
  MushroomSite mushroom_at (float x, float z, MushroomKind kind) {
    MushroomSite site;
    site.base = terrain::torus_position (Vec3 (x, 10.0f, z));
    site.kind = kind;
    return site;
  }

  // A chanterelle ahead of a walker at (100, 100) facing +z, a porcini
  // behind, and a fly agaric far off.
  MushroomPatch mushroom_test_patch () {
    MushroomPlan plan;
    plan.sites.push_back (
      mushroom_at (100.0f, 101.5f, MushroomKind::chanterelle));
    plan.sites.push_back (mushroom_at (100.0f, 98.5f, MushroomKind::porcini));
    plan.sites.push_back (
      mushroom_at (140.0f, 100.0f, MushroomKind::fly_agaric));
    MushroomPatch patch;
    patch.rebuild (std::move (plan));
    return patch;
  }
}

MOPPE_TEST (a_walker_reaches_for_the_mushroom_in_front) {
  const MushroomPatch patch = mushroom_test_patch ();
  const position_t feet = position (Vec3 (100.0f, 10.0f, 100.0f));
  const direction_t ahead = unit_direction (Vec3 (0, 0, 1));
  const direction_t behind = unit_direction (Vec3 (0, 0, -1));
  MOPPE_CHECK (patch.within_reach (feet, ahead) == 0u);
  MOPPE_CHECK (patch.within_reach (feet, behind) == 1u);
  MOPPE_CHECK (
    !patch.within_reach (position (Vec3 (120.0f, 10.0f, 100.0f)), ahead));
  MOPPE_CHECK (patch.nearest (position (Vec3 (130.0f, 10.0f, 100.0f)),
                              20.0f * u::m) == 2u);
}

MOPPE_TEST (mushrooms_past_the_worlds_seam_are_reached_from_beyond_it) {
  MushroomPlan plan;
  plan.period = spatial_extent_in_metres (Vec3 (200.0f, 0.0f, 200.0f));
  plan.sites.push_back (mushroom_at (199.0f, 1.0f, MushroomKind::chanterelle));
  MushroomPatch patch;
  patch.rebuild (std::move (plan));
  // A walker is never wrapped back into the world, so this one stands a
  // lap on from the mushroom, a step and a half away.
  const position_t feet = position (Vec3 (400.5f, 10.0f, 200.5f));
  const direction_t west = unit_direction (Vec3 (-1, 0, 0));
  MOPPE_CHECK (patch.within_reach (feet, west) == 0u);
  MOPPE_CHECK (patch.nearest (feet, 5.0f * u::m) == 0u);
  MOPPE_CHECK (patch.within (feet, 5.0f * u::m).size () == 1u);
  MOPPE_CHECK (
    std::abs (position_value (patch.base_near (0, feet))[0] - 399.0f) < 1e-3f);
  MOPPE_CHECK (
    !patch.within_reach (position (Vec3 (100.0f, 10.0f, 100.0f)), west));
}

MOPPE_TEST (picked_mushrooms_leave_the_ground_and_regrow_on_restore) {
  MushroomPatch patch = mushroom_test_patch ();
  const position_t feet = position (Vec3 (100.0f, 10.0f, 100.0f));
  const direction_t ahead = unit_direction (Vec3 (0, 0, 1));
  const direction_t behind = unit_direction (Vec3 (0, 0, -1));
  Basket basket;
  basket.picked.push_back (0);
  patch.follow (basket);
  // With the one ahead gone, nothing is in front; the one behind is
  // reached by turning round.
  MOPPE_CHECK (!patch.within_reach (feet, ahead));
  MOPPE_CHECK (patch.within_reach (feet, behind) == 1u);
  MOPPE_CHECK (
    patch.nearest (feet, 5.0f * u::m, std::array<std::uint32_t, 1> { 1 })
      .has_value () == false);

  // An earlier, empty basket brings everything back.
  patch.follow (Basket {});
  MOPPE_CHECK (patch.within_reach (feet, ahead) == 0u);
}

MOPPE_TEST (mushroom_tiles_mesh_near_the_camera_only) {
  MushroomPatch patch = mushroom_test_patch ();
  test::RecordingRenderer renderer;
  patch.draw (renderer, position (Vec3 (100.0f, 12.0f, 100.0f)));
  MOPPE_CHECK (renderer.meshes_drawn >= 2);
  const std::size_t baked = renderer.baked_vertex_counts.size ();

  // Just out of drawing reach, the meshes are kept for the walk back.
  renderer.meshes_drawn = 0;
  patch.draw (renderer, position (Vec3 (120.0f, 12.0f, 230.0f)));
  MOPPE_CHECK (renderer.meshes_drawn == 0);
  patch.draw (renderer, position (Vec3 (100.0f, 12.0f, 100.0f)));
  MOPPE_CHECK (renderer.meshes_drawn >= 2);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == baked);

  // A longer trip retires them; returning rebuilds the same geometry.
  renderer.meshes_drawn = 0;
  patch.draw (renderer, position (Vec3 (900.0f, 12.0f, 900.0f)));
  MOPPE_CHECK (renderer.meshes_drawn == 0);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == baked);
  patch.draw (renderer, position (Vec3 (100.0f, 12.0f, 100.0f)));
  MOPPE_CHECK (renderer.meshes_drawn >= 2);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == 2 * baked);
}

MOPPE_TEST (mushroom_meshes_follow_picking_restore_and_rebuild) {
  MushroomPlan plan;
  plan.sites = {
    mushroom_at (100.0f, 100.0f, MushroomKind::chanterelle),
    mushroom_at (101.0f, 100.0f, MushroomKind::chanterelle),
  };
  MushroomPatch patch;
  patch.rebuild (plan);
  test::RecordingRenderer renderer;
  const position_t near = position (Vec3 (100.0f, 12.0f, 100.0f));
  const position_t far = position (Vec3 (900.0f, 12.0f, 900.0f));
  const auto draw_near = [&] {
    renderer.meshes_drawn = 0;
    patch.draw (renderer, near);
    return renderer.meshes_drawn;
  };

  MOPPE_CHECK (draw_near () == 1);
  const std::size_t full = renderer.baked_vertex_counts.back ();
  Basket basket;
  basket.picked = { 0 };
  patch.follow (basket);
  MOPPE_CHECK (draw_near () == 1);
  const std::size_t single = renderer.baked_vertex_counts.back ();
  MOPPE_CHECK (single > 0 && single < full);

  // A restored basket as long as the last but holding another regrows
  // what it does not hold.
  Basket other;
  other.picked = { 1 };
  patch.follow (other);
  MOPPE_CHECK (draw_near () == 1);
  MOPPE_CHECK (renderer.baked_vertex_counts.back () == single);
  patch.follow (basket);

  // The other player takes the last one. Restoring the basket regrows
  // both, even though their tile had become empty.
  patch.take (1);
  MOPPE_CHECK (draw_near () == 0);
  patch.follow (Basket {});
  MOPPE_CHECK (draw_near () == 1);
  MOPPE_CHECK (renderer.baked_vertex_counts.back () == full);

  // Picks and restores must also reach mushrooms whose meshes retired.
  patch.draw (renderer, far);
  patch.take (0);
  basket.picked = { 1 };
  patch.follow (basket);
  MOPPE_CHECK (draw_near () == 0);
  patch.draw (renderer, far);
  patch.follow (Basket {});
  MOPPE_CHECK (draw_near () == 1);
  MOPPE_CHECK (renderer.baked_vertex_counts.back () == full);

  // A replacement plan at the same coordinates must not draw old meshes.
  plan.sites.resize (1);
  patch.rebuild (plan);
  MOPPE_CHECK (draw_near () == 1);
  MOPPE_CHECK (renderer.baked_vertex_counts.back () == single);
  patch.rebuild ({});
  MOPPE_CHECK (draw_near () == 0);
}

MOPPE_TEST (fly_agaric_is_left_growing) {
  MOPPE_CHECK (!mushroom_edible (MushroomKind::fly_agaric));
  MOPPE_CHECK (mushroom_edible (MushroomKind::chanterelle));
  MOPPE_CHECK (mushroom_edible (MushroomKind::funnel_chanterelle));
  MOPPE_CHECK (mushroom_edible (MushroomKind::porcini));
}

MOPPE_TEST (the_scan_groups_mushrooms_and_lights_them_as_the_ring_passes) {
  // Three chanterelles together and a fly agaric among them, and one
  // chanterelle 40 m off: a group of three, the poisonous one alone, and
  // the far one alone.
  MushroomPlan plan;
  plan.sites = {
    mushroom_at (110.0f, 100.0f, MushroomKind::chanterelle),
    mushroom_at (111.0f, 100.5f, MushroomKind::chanterelle),
    mushroom_at (110.5f, 101.5f, MushroomKind::chanterelle),
    mushroom_at (110.5f, 100.8f, MushroomKind::fly_agaric),
    mushroom_at (100.0f, 140.0f, MushroomKind::chanterelle),
  };
  MushroomPatch patch;
  patch.rebuild (plan);
  const Vec3 origin (100.0f, 10.0f, 100.0f);
  const std::vector<ScanFind> finds = scan_mushrooms (patch, position (origin));
  MOPPE_CHECK (finds.size () == 3);
  int groups = 0, poisonous = 0, single = 0;
  const ScanFind* far = nullptr;
  for (const ScanFind& f : finds) {
    if (f.kind == ScanFind::Kind::poisonous)
      ++poisonous;
    else if (f.count == 3)
      ++groups;
    else if (f.count == 1) {
      ++single;
      far = &f;
    }
  }
  MOPPE_CHECK (groups == 1 && poisonous == 1 && single == 1);

  // The ring goes 24 m a second: at one second it has not reached the
  // chanterelle 40 m off, at two it has.
  Scan scan;
  scan.start (position (origin), play_time (50.0), finds);
  MOPPE_CHECK (far != nullptr);
  const ScanFind& lone = scan.finds ()[far - finds.data ()];
  MOPPE_CHECK (scan.shown (lone, play_time (51.0)) == 0.0f * proportion[one]);
  MOPPE_CHECK (scan.shown (lone, play_time (52.0)) > 0.5f * proportion[one]);
  // And it fades once its time is up.
  MOPPE_CHECK (scan.shown (lone, play_time (52.0) + scan_lit + scan_fade) ==
               0.0f * proportion[one]);
  MOPPE_CHECK (!scan.showing (play_time (50.0 + 60.0)));
}

MOPPE_TEST (streaming_mushrooms_and_boulders_preserve_picks_across_eviction) {
  constexpr meters_t period = 2048.0f * u::m;
  const auto extent = spatial_extent_in_metres (
    Vec3 (meters_value (period), 200.0f, meters_value (period)));
  map::SurfaceGeometry surface (terrain::TerrainDomain (65, 65, extent));
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  for (std::size_t z = 0; z < 65; ++z)
    for (std::size_t x = 0; x < 65; ++x) {
      const meters_t ridge =
        80.0f * u::m + 25.0f * u::m * std::sin (static_cast<float> (x) * 0.3f) *
                         std::cos (static_cast<float> (z) * 0.3f);
      elev[z * 65 + x] = terrain::surface_elevation_point (ridge);
    }
  map::rebuild_geometry (surface);
  map::SurfaceReadings readings = test::complete_readings (
    surface,
    { .moisture = test::uniform_moisture (surface.domain (), 0.45f),
      .seed = 0x51515151U });
  std::ranges::fill (spatial::get<map::forest_cover> (readings),
                     0.75f * map::forest_cover[one]);
  std::ranges::fill (spatial::get<map::erosion_exposure> (readings),
                     0.65f * map::erosion_exposure[one]);
  terrain::WaterSheets water = test::dry_water (surface);
  terrain::FloodField flood { .surface = terrain::FloodSurface::unallocated (
                                surface.domain ()) };
  terrain::LakeCensus lakes;
  terrain::DrainageGraph drainage {
    .readings = terrain::DrainageReadings::unallocated (surface.domain ())
  };
  terrain::RiverNetwork rivers;
  terrain::TrailNetwork trails { .domain = surface.domain (),
                                 .use = terrain::TrailUseMap::unallocated (
                                   surface.domain ()) };
  terrain::RoadNetwork roads;
  ForestPlan empty_plan;
  empty_plan.period = extent;
  WorldParams params;
  params.map_size = extent;
  params.resolution = 65;
  params.water_level = 20.0f * u::m;
  terrain::WorldRecipe recipe =
    terrain::make_world_recipe (extent,
                                65,
                                terrain::Seed { 88 },
                                20.0f * u::m,
                                terrain::TerrainGenerationProfile::Fast);
  GeneratedWorld generated (params,
                            recipe,
                            std::move (surface),
                            Hydrology (std::move (flood),
                                       std::move (lakes),
                                       std::move (drainage),
                                       std::move (rivers)),
                            std::move (water),
                            std::move (trails),
                            std::move (readings),
                            std::move (roads),
                            std::move (empty_plan));
  generated.enter_play_fields ();

  const position_t origin = position (Vec3 (128.0f, 80.0f, 128.0f));
  const position_t far_away = position (Vec3 (1152.0f, 80.0f, 1152.0f));

  // Lazy MushroomPatch streams around focus, keeps picked site metadata when
  // its tile evicts, and keeps picked mushrooms absent on reload.
  const ForestStreamContext forest_ctx {
    .generated = &generated,
    .places = nullptr,
    .fine_terrain = nullptr,
    .seed = 0x11223344U,
    .spacing = 5.0f * u::m,
  };
  MushroomPatch patch;
  patch.begin_streaming (forest_ctx, 0x55667788U, 20.0f * u::m, origin, origin);
  MOPPE_CHECK (patch.streaming ());
  const auto first = patch.nearest (origin, 250.0f * u::m);
  MOPPE_CHECK (first.has_value ());
  const MushroomKind picked_kind = patch.site (*first).kind;
  Basket basket;
  basket.picked.push_back (*first);
  patch.follow (basket);
  patch.update_streaming (far_away);
  MOPPE_CHECK (patch.has_site (*first));
  MOPPE_CHECK (patch.site (*first).kind == picked_kind);
  patch.update_streaming (origin);
  const auto again = patch.nearest (origin, 250.0f * u::m);
  MOPPE_CHECK (!again.has_value () || *again != *first);
  if (again) {
    patch.take (*again);
    patch.follow (Basket {});
    const auto restored = patch.nearest (origin, 250.0f * u::m);
    MOPPE_CHECK (restored.has_value () &&
                 (*restored == *first || *restored == *again));
  }

  // Streaming BoulderLandscape primes tiles + physics colliders and updates
  // cleanly across movement.
  test::RecordingRenderer renderer;
  mov::TrunkField trunks;
  trunks.set_trunks ({}, plan_extent (period, period));
  const BoulderStreamContext boulder_ctx {
    .generated = &generated,
    .places = nullptr,
    .fine_terrain = nullptr,
    .seed = 0x99aabbccU,
    .sea_level = terrain::surface_elevation_point (20.0f * u::m),
    .land_relief = 120.0f * u::m,
  };
  BoulderLandscape boulders;
  boulders.begin_streaming (renderer, boulder_ctx, origin, trunks);
  MOPPE_CHECK (boulders.streaming ());
  MOPPE_CHECK (boulders.boulder_count () > 0u);
  boulders.update_streaming (renderer, far_away, far_away, trunks, true);
  MOPPE_CHECK (boulders.boulder_count () > 0u);
}

MOPPE_TEST (mushrooms_within_large_radius_does_not_duplicate_across_wrap) {
  MushroomPlan plan;
  plan.period = spatial_extent_in_metres (Vec3 (48.0f, 0.0f, 48.0f));
  plan.sites.push_back (mushroom_at (10.0f, 10.0f, MushroomKind::chanterelle));
  plan.sites.push_back (mushroom_at (38.0f, 38.0f, MushroomKind::porcini));
  MushroomPatch patch;
  patch.rebuild (std::move (plan));
  const std::vector<std::uint32_t> found =
    patch.within (position (Vec3 (12.0f, 10.0f, 12.0f)), 100.0f * u::m);
  MOPPE_CHECK (found.size () == 2u);
  MOPPE_CHECK (found[0] != found[1]);
}

MOPPE_TEST (scan_stays_hidden_before_start_time_after_rewind) {
  Scan scan;
  scan.start (position (Vec3 (10.0f, 5.0f, 10.0f)), play_time (50.0), {});
  MOPPE_CHECK (!scan.showing (play_time (40.0)));
  MOPPE_CHECK (scan.radius (play_time (40.0)) == 0.0f * u::m);
  MOPPE_CHECK (scan.showing (play_time (50.5)));
  MOPPE_CHECK (scan.radius (play_time (50.5)) > 0.0f * u::m);
}
