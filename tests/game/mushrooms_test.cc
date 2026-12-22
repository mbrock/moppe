#include <moppe/game/boulders.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/scan.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>
#include <tests/surface_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <map>
#include <tuple>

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

MOPPE_TEST (a_warning_does_not_hide_an_edible_cap_in_reach) {
  MushroomPlan plan;
  plan.sites.push_back (mushroom_at (100, 100.1f, MushroomKind::fly_agaric));
  plan.sites.push_back (mushroom_at (100, 101.8f, MushroomKind::porcini));
  MushroomPatch patch;
  patch.rebuild (std::move (plan));
  const auto feet = position (Vec3 (100, 10, 100));
  const auto ahead = unit_direction (Vec3 (0, 0, 1));
  MOPPE_CHECK (patch.within_reach (feet, ahead) == 1u);
  patch.take (1);
  MOPPE_CHECK (patch.within_reach (feet, ahead) == 0u);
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

MOPPE_TEST (mushroom_contact_follows_the_stem_and_the_basket) {
  MushroomPatch patch = mushroom_test_patch ();
  const auto eye = position (Vec3 (100, 12, 100));
  std::vector<render::GroundContact> feet;
  patch.ground_contacts (feet, eye);
  MOPPE_CHECK (feet.size () == 2);
  patch.take (0);
  feet.clear ();
  patch.ground_contacts (feet, eye);
  MOPPE_CHECK (feet.size () == 1);
  MOPPE_CHECK (feet.front ().kind == render::GroundContact::Kind::stem);
  MOPPE_CHECK (feet.front ().at == patch.base_near (1, eye));
  MOPPE_CHECK (feet.front ().radius > .02f * u::m);
  MOPPE_CHECK (feet.front ().radius < .07f * u::m);
}

MOPPE_TEST (mushroom_caps_cast_from_the_same_occluded_mesh_as_the_view) {
  MushroomPlan plan;
  plan.sites.push_back (mushroom_at (8, 8, MushroomKind::chanterelle));
  MushroomPatch patch;
  patch.rebuild (std::move (plan));
  struct Recorder : test::RecordingRenderer {
    render::MeshPtr create_mesh (const render::DrawList& list) override {
      const auto vertices = list.vertices ();
      MOPPE_CHECK (!vertices.empty ());
      MOPPE_CHECK ((vertices.front ().surface.a & 128) != 0);
      // The first ring meets the soil. The broad rim sees the sky.
      MOPPE_CHECK (vertices.front ().wind > 170);
      MOPPE_CHECK (std::ranges::any_of (
        vertices, [] (const auto& v) { return v.wind < 10; }));
      return RecordingRenderer::create_mesh (list);
    }
  } renderer;
  const auto eye = position (Vec3 (8, 12, 8));
  patch.draw (renderer, eye, true);
  patch.draw (renderer, eye);
  MOPPE_CHECK (renderer.meshes_drawn == 2);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == 1);
  patch.take (0);
  patch.draw (renderer, eye, true);
  MOPPE_CHECK (renderer.meshes_drawn == 2);
}

MOPPE_TEST (a_cold_mushroom_patch_builds_nearest_first_over_several_frames) {
  MushroomPlan plan;
  for (int i = 0; i < 11; ++i)
    plan.sites.push_back (
      mushroom_at (8.0f + i * 16.0f, 8.0f, MushroomKind::chanterelle));
  MushroomPatch patch;
  patch.rebuild (std::move (plan));
  const auto eye = position (Vec3 (88.0f, 12.0f, 8.0f));
  struct Recorder : test::RecordingRenderer {
    std::vector<meters_t> x;
    render::MeshPtr create_mesh (const render::DrawList& list) override {
      x.push_back (list.vertices ().front ().px * u::m);
      return RecordingRenderer::create_mesh (list);
    }
  } renderer;
  patch.draw (renderer, eye);
  MOPPE_CHECK (renderer.x.size () == 4u);
  MOPPE_CHECK (renderer.x.front () > 87.0f * u::m &&
               renderer.x.front () < 89.0f * u::m);

  // Pick one already drawn and one still queued. Only the other nine
  // should remain visible once the backlog clears.
  patch.take (5);
  patch.take (0);
  for (int frame = 0; frame < 5; ++frame) {
    renderer.meshes_drawn = 0;
    const auto baked = renderer.x.size ();
    patch.draw (renderer, eye);
    MOPPE_CHECK (renderer.x.size () - baked <= 4u);
  }
  MOPPE_CHECK (renderer.meshes_drawn == 9u);
  MOPPE_CHECK (renderer.x.size () == 10u);
}

MOPPE_TEST (flying_over_mushrooms_skips_meshes_until_the_descent) {
  MushroomPlan plan;
  plan.sites.push_back (mushroom_at (8.0f, 8.0f, MushroomKind::chanterelle));
  MushroomPatch patch;
  patch.rebuild (plan);
  test::RecordingRenderer renderer;
  const auto fly_at = [&] (meters_t height) {
    renderer.meshes_drawn = 0;
    patch.draw (renderer,
                at_height (plan_position (8 * u::m, 8 * u::m), height));
    return renderer.meshes_drawn;
  };
  MOPPE_CHECK (fly_at (250 * u::m) == 0);
  MOPPE_CHECK (renderer.baked_vertex_counts.empty ());
  MOPPE_CHECK (fly_at (30 * u::m) == 1);
  MOPPE_CHECK (fly_at (250 * u::m) == 0);
  MOPPE_CHECK (fly_at (30 * u::m) == 1);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == 1);

  // A tile can straddle a steep drop. Test the full range of heights.
  auto high = plan.sites.front ();
  high.base = terrain::torus_position (Vec3 (9.0f, 140.0f, 8.0f));
  plan.sites.push_back (high);
  patch.rebuild (plan);
  MOPPE_CHECK (fly_at (200 * u::m) == 1);
  MOPPE_CHECK (fly_at (20 * u::m) == 1);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == 2);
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

  // Another player can pick while a label is visible. Keep the identity
  // of the next reachable cap and retire the last of the group.
  patch.take (0);
  scan.refresh (patch);
  MOPPE_CHECK (scan.finds ().size () == 3);
  int remaining = 0;
  for (const ScanFind& f : scan.finds ()) {
    if (f.count != 2)
      continue;
    ++remaining;
    MOPPE_CHECK (f.sites.size () == 2);
    MOPPE_CHECK (f.sites[0] == 2);
    MOPPE_CHECK (f.sites[1] == 1);
  }
  MOPPE_CHECK (remaining == 1);
  patch.take (1);
  patch.take (2);
  scan.refresh (patch);
  MOPPE_CHECK (scan.finds ().size () == 2);
  for (const ScanFind& f : scan.finds ())
    MOPPE_CHECK (f.sites.size () == 1 && f.sites[0] >= 3);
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

  // Capture the streamed instances. No river steps in this dry survey.
  struct Rocks : test::RecordingRenderer {
    void set_boulder_tile (
      int, int, std::span<const render::BoulderInstance> rocks) override {
      boulder_instances.insert (
        boulder_instances.end (), rocks.begin (), rocks.end ());
    }
  } renderer;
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
  MOPPE_CHECK (!renderer.boulder_instances.empty ());
  for (const auto& rock : renderer.boulder_instances) {
    const auto bank = mov::mesh_triangle (generated.surface (),
                                          plan (rock.centre),
                                          nullptr,
                                          &generated.road_surface ());
    const auto bottom =
      y_of (rock.centre) - meters_t (boulder_squash * rock.radius);
    MOPPE_CHECK (bottom <= bank.height - .29f * rock.radius + .001f * u::m);
  }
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

MOPPE_TEST (scan_glow_feathers_on_both_sides_of_the_reveal_radius) {
  const auto at = position (Vec3 (77512, 110, 53078));
  // The scan's nearest image is at (72, 598). Raise the road one metre
  // above the bare field so a ring sampling that field would be buried.
  terrain::RoadNetwork roads;
  const auto height = terrain::surface_elevation_point (111.f * u::m);
  roads.roads.push_back (
    { .points = { plan_position (25.f, 598.f), plan_position (125.f, 598.f) },
      .heights = { height, height },
      .tier = terrain::WayTier::Highway });
  test::RoadFixture world ([] (float, float) { return 110.f * u::m; },
                           640.f * u::m,
                           64,
                           50.f * u::m,
                           100.f * u::m,
                           std::move (roads));
  mov::attach_roads (world.generated.surface (),
                     &world.generated.road_surface ());
  Scan scan;
  scan.start (at, play_time (0), {});
  render::DrawList dl;
  dl.clear (at);
  draw_scan_glow (dl, scan, play_time (1), at, world.ground ());
  mov::attach_roads (world.generated.surface (), nullptr);
  bool inner = false, outer = false, crest = false, tread = false;
  for (const auto& v : dl.vertices ()) {
    const auto r = std::hypot (v.px, v.pz) * u::m;
    MOPPE_CHECK (v.color.a < 100);
    if (r < 22.f * u::m) {
      inner = true;
      MOPPE_CHECK (v.color.a == 0);
    } else if (r > 24.3f * u::m) {
      outer = true;
      MOPPE_CHECK (v.color.a == 0);
    } else if (abs (r - 24.f * u::m) < .01f * u::m) {
      crest = true;
      MOPPE_CHECK (v.color.a > 60);
      if (std::abs (v.pz) < .1f) {
        tread = true;
        MOPPE_CHECK (v.py > 1.f && v.py < 1.4f);
      }
      if (std::abs (v.pz) > 20.f)
        MOPPE_CHECK (v.py > .04f && v.py < .12f);
    }
  }
  MOPPE_CHECK (inner && outer && crest && tread);
}

MOPPE_TEST (scan_stays_hidden_before_start_time_after_rewind) {
  Scan scan;
  scan.start (position (Vec3 (10.0f, 5.0f, 10.0f)), play_time (50.0), {});
  MOPPE_CHECK (!scan.showing (play_time (40.0)));
  MOPPE_CHECK (scan.radius (play_time (40.0)) == 0.0f * u::m);
  MOPPE_CHECK (scan.showing (play_time (50.5)));
  MOPPE_CHECK (scan.radius (play_time (50.5)) > 0.0f * u::m);
}

namespace {
  // Records the streamed tiles as the GPU pools would hold them.
  struct TileRecorder : test::RecordingRenderer {
    std::map<std::pair<int, int>, std::vector<render::ForestInstance>> trees;
    std::map<std::pair<int, int>, std::vector<render::BoulderInstance>> rocks;

    void set_forest_tile (int tx,
                          int tz,
                          std::span<const render::ForestInstance> in) override {
      trees[{ tx, tz }].assign (in.begin (), in.end ());
    }
    void evict_forest_tile (int tx, int tz) override {
      trees.erase ({ tx, tz });
    }
    void set_boulder_tile (
      int tx, int tz, std::span<const render::BoulderInstance> in) override {
      rocks[{ tx, tz }].assign (in.begin (), in.end ());
    }
    void evict_boulder_tile (int tx, int tz) override {
      rocks.erase ({ tx, tz });
    }
  };

  bool same_place (const position_t& a, const position_t& b) {
    const Vec3 d = position_value (a) - position_value (b);
    return std::abs (d[0]) < 1e-3f && std::abs (d[1]) < 1e-3f &&
           std::abs (d[2]) < 1e-3f;
  }

  std::vector<mov::Trunk> sorted_trunks (const mov::TrunkField& field,
                                         const position_t& at,
                                         meters_t reach) {
    std::vector<mov::Trunk> out = field.gather (at, reach);
    std::ranges::sort (out, [] (const mov::Trunk& a, const mov::Trunk& b) {
      const Vec3 pa = position_value (a.root);
      const Vec3 pb = position_value (b.root);
      return std::tuple (a.tree_index, pa[0], pa[2]) <
             std::tuple (b.tree_index, pb[0], pb[2]);
    });
    return out;
  }
}

// Fine terrain arrives and leaves under tiles that are already resident.
// Once streaming settles, the trees, rocks, their colliders and the
// mushrooms stand where a landscape planned afresh on the same fine
// window puts them, and picked mushrooms stay picked.
MOPPE_TEST (streamed_vegetation_follows_late_fine_terrain) {
  // One metre samples make the 8x8 fine window about 512 m across, so
  // moving the focus 160 m refines ground under resident tiles and drops
  // other ground back to coarse.
  constexpr std::size_t n = 1024;
  constexpr meters_t period = 1024.0f * u::m;
  const auto extent = spatial_extent_in_metres (
    Vec3 (meters_value (period), 200.0f, meters_value (period)));
  map::SurfaceGeometry surface (terrain::TerrainDomain (n, n, extent));
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  constexpr float tau = 6.2831853f;
  for (std::size_t z = 0; z < n; ++z)
    for (std::size_t x = 0; x < n; ++x) {
      const float u = static_cast<float> (x) / n;
      const float v = static_cast<float> (z) / n;
      const meters_t h =
        80.0f * u::m +
        12.0f * u::m * std::sin (tau * 3.0f * u) * std::cos (tau * 2.0f * v) +
        1.5f * u::m * std::sin (tau * 61.0f * u + 2.0f * std::sin (tau * v));
      elev[z * n + x] = terrain::surface_elevation_point (h);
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
  terrain::DrainageGraph drainage {
    .readings = terrain::DrainageReadings::unallocated (surface.domain ())
  };
  terrain::TrailNetwork trails { .domain = surface.domain (),
                                 .use = terrain::TrailUseMap::unallocated (
                                   surface.domain ()) };
  ForestPlan empty_plan;
  empty_plan.period = extent;
  WorldParams params;
  params.map_size = extent;
  params.resolution = static_cast<int> (n);
  params.water_level = 20.0f * u::m;
  terrain::WorldRecipe recipe =
    terrain::make_world_recipe (extent,
                                static_cast<int> (n),
                                terrain::Seed { 88 },
                                20.0f * u::m,
                                terrain::TerrainGenerationProfile::Fast);
  GeneratedWorld generated (params,
                            recipe,
                            std::move (surface),
                            Hydrology (std::move (flood),
                                       terrain::LakeCensus {},
                                       std::move (drainage),
                                       terrain::RiverNetwork {}),
                            std::move (water),
                            std::move (trails),
                            std::move (readings),
                            terrain::RoadNetwork {},
                            std::move (empty_plan));
  generated.enter_play_fields ();

  terrain::TileRefinementParameters refine;
  refine.sea_level = terrain::surface_elevation_point (20.0f * u::m);
  refine.steps = terrain::iteration_count (1);
  terrain::FineTerrainCache fine (
    generated.surface ().domain (),
    spatial::get<terrain::surface_elevation> (generated.surface ()),
    refine);
  MOPPE_CHECK (fine.active ());

  const position_t start = position (Vec3 (300.0f, 80.0f, 300.0f));
  const position_t later = position (Vec3 (460.0f, 80.0f, 300.0f));
  const ForestStreamContext forest_ctx {
    .generated = &generated,
    .places = nullptr,
    .fine_terrain = &fine,
    .seed = 0x11223344U,
    .spacing = 5.0f * u::m,
  };
  const BoulderStreamContext boulder_ctx {
    .generated = &generated,
    .places = nullptr,
    .fine_terrain = &fine,
    .seed = 0x99aabbccU,
    .sea_level = terrain::surface_elevation_point (20.0f * u::m),
    .land_relief = 30.0f * u::m,
  };
  constexpr std::uint32_t mushroom_seed = 0x55667788U;

  fine.prime_around (plan (start), 1);
  fine.wait_idle ();
  TileRecorder renderer;
  mov::TrunkField trunks;
  trunks.set_trunks ({}, plan_extent (period, period));
  ForestLandscape forest;
  forest.begin_streaming (renderer, forest_ctx, start, trunks);
  BoulderLandscape boulders;
  boulders.begin_streaming (renderer, boulder_ctx, start, trunks);
  MushroomPatch patch;
  patch.begin_streaming (
    forest_ctx, mushroom_seed, 20.0f * u::m, start, start, &forest);

  // The collision ring already planned this forest. Reusing the hosts
  // must give precisely the same mushrooms as an independent plan.
  const auto snap = fine.snapshot ();
  const auto ground = fine_ground_signature (snap.get (), 8, 8, 2, 2);
  MOPPE_CHECK (forest.uncut_tile (2, 2, ground) != nullptr);
  MushroomPatch independent;
  independent.begin_streaming (
    forest_ctx, mushroom_seed, 20.0f * u::m, start, start);
  MOPPE_CHECK (patch.mushroom_count () == independent.mushroom_count ());
  for (const auto id : independent.within (start, 600.0f * u::m)) {
    MOPPE_CHECK (patch.has_site (id));
    MOPPE_CHECK (patch.site (id) == independent.site (id));
    const auto at = patch.base_near (id, start);
    const auto bed = mov::mesh_triangle (
      generated.surface (), plan (at), snap.get (), &generated.road_surface ());
    MOPPE_CHECK (abs (y_of (at) + .01f * u::m - bed.height) < .001f * u::m);
  }

  // Pick the mushrooms farthest along the way, on ground still coarse.
  std::vector<std::uint32_t> ahead = patch.within (start, 250.0f * u::m);
  std::ranges::sort (ahead, [&] (std::uint32_t a, std::uint32_t b) {
    return x_of (plan (patch.base_near (a, start))) >
           x_of (plan (patch.base_near (b, start)));
  });
  ahead.resize (std::min<std::size_t> (ahead.size (), 3));
  MOPPE_CHECK (!ahead.empty ());
  Basket basket;
  basket.picked = ahead;
  patch.follow (basket);

  // The fine window follows on; the landscapes stream with it.
  fine.update_focus (plan (later));
  fine.wait_idle ();
  FrameWorkers workers;
  for (int frame = 0; frame < 400; ++frame) {
    FrameWorkers::Batch batch (workers);
    forest.update_streaming (renderer, later, later, trunks, false, &batch);
    boulders.update_streaming (renderer, later, later, trunks, false, &batch);
    patch.update_streaming (later);
    batch.finish ();
  }

  TileRecorder fresh_renderer;
  mov::TrunkField fresh_trunks;
  fresh_trunks.set_trunks ({}, plan_extent (period, period));
  ForestLandscape fresh_forest;
  fresh_forest.begin_streaming (
    fresh_renderer, forest_ctx, later, fresh_trunks);
  BoulderLandscape fresh_boulders;
  fresh_boulders.begin_streaming (
    fresh_renderer, boulder_ctx, later, fresh_trunks);
  MushroomPatch fresh_patch;
  fresh_patch.begin_streaming (
    forest_ctx, mushroom_seed, 20.0f * u::m, start, later);

  std::size_t stale_trees = 0;
  std::size_t stale_rocks = 0;
  for (const auto& [key, want] : fresh_renderer.trees) {
    const auto got = renderer.trees.find (key);
    if (got == renderer.trees.end ())
      continue;
    stale_trees += got->second.size () != want.size ();
    for (std::size_t i = 0; i < std::min (want.size (), got->second.size ());
         ++i)
      stale_trees += !same_place (got->second[i].root, want[i].root);
  }
  for (const auto& [key, want] : fresh_renderer.rocks) {
    const auto got = renderer.rocks.find (key);
    if (got == renderer.rocks.end ())
      continue;
    stale_rocks += got->second.size () != want.size ();
    for (std::size_t i = 0; i < std::min (want.size (), got->second.size ());
         ++i)
      stale_rocks += !same_place (got->second[i].centre, want[i].centre);
  }
  const auto got_trunks = sorted_trunks (trunks, later, 250.0f * u::m);
  const auto want_trunks = sorted_trunks (fresh_trunks, later, 250.0f * u::m);
  std::size_t stale_trunks = got_trunks.size () != want_trunks.size ();
  for (std::size_t i = 0;
       i < std::min (got_trunks.size (), want_trunks.size ());
       ++i)
    stale_trunks += !same_place (got_trunks[i].root, want_trunks[i].root);
  std::vector<std::uint32_t> want_ids =
    fresh_patch.within (later, 250.0f * u::m);
  std::erase_if (want_ids, [&] (std::uint32_t id) {
    return std::ranges::find (ahead, id) != ahead.end ();
  });
  std::vector<std::uint32_t> got_ids = patch.within (later, 250.0f * u::m);
  std::ranges::sort (want_ids);
  std::ranges::sort (got_ids);
  // The patch also keeps tiles a little past its load radius, which a
  // fresh one has not loaded: every fresh mushroom stands in it, where
  // the fresh patch puts it.
  std::size_t stale_mushrooms = 0;
  for (const std::uint32_t id : want_ids)
    stale_mushrooms += !std::ranges::binary_search (got_ids, id) ||
                       !same_place (patch.base_near (id, later),
                                    fresh_patch.base_near (id, later));
  std::cerr << "fine vegetation: " << stale_trees << " stale trees, "
            << stale_rocks << " stale rocks, " << stale_trunks
            << " stale colliders, " << stale_mushrooms << " stale mushrooms of "
            << want_ids.size () << "\n";
  MOPPE_CHECK (stale_trees == 0u);
  MOPPE_CHECK (stale_rocks == 0u);
  MOPPE_CHECK (stale_trunks == 0u);
  MOPPE_CHECK (stale_mushrooms == 0u);
  for (const std::uint32_t id : ahead) {
    MOPPE_CHECK (patch.has_site (id));
    MOPPE_CHECK (!std::ranges::binary_search (got_ids, id));
  }
}
