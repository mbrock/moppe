#include <moppe/game/directions.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/map_vectors.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/texture_mips.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/world_recipe.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>

using namespace moppe;

namespace {
  // A small finished world's sheet, painted as the game paints it.
  game::ReliefMap small_sheet (int size) {
    const terrain::WorldRecipe recipe = terrain::make_world_recipe (
      spatial_extent_in_metres (Vec3 (1200.0f, 320.0f, 1200.0f)),
      65,
      terrain::Seed { 123 },
      50.0f * u::m,
      terrain::TerrainGenerationProfile::Smoke);
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      recipe.resolution (), recipe.resolution (), recipe.extent ()));
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
    map::evolve_terrain (surface, uplift, recipe.evolution ());
    (void)map::form_river_channels (surface, recipe.water_datum ());
    (void)map::form_terrain_trails (surface, recipe.trail_formation ());
    const terrain::TrailNetwork trails =
      terrain::analyze_trail_network (surface, recipe.trail_formation ());
    map::rebuild_geometry (surface);
    const game::Hydrology hydrology = game::analyze_hydrology (surface, recipe);
    const auto [water, readings] =
      game::analyze_surface (surface, recipe, hydrology, trails.use);
    return game::paint_relief_map (
      surface,
      readings,
      water,
      std::get<terrain::RiverNetwork> (hydrology),
      trails,
      terrain::RoadNetwork {},
      terrain::surface_elevation_point (recipe.water_datum ()),
      size);
  }
}

MOPPE_TEST (relief_map_is_an_opaque_square_of_the_whole_world) {
  const game::ReliefMap sheet = small_sheet (96);
  MOPPE_CHECK (sheet.size == 96);
  MOPPE_CHECK (sheet.rgba.size () == 96u * 96u * 4u);
  MOPPE_CHECK (sheet.period == plan_extent (1200.0f * u::m, 1200.0f * u::m));
  bool opaque = true;
  for (std::size_t pixel = 0; pixel < 96u * 96u; ++pixel)
    opaque = opaque && sheet.rgba[pixel * 4 + 3] == 255;
  MOPPE_CHECK (opaque);
}

MOPPE_TEST (relief_map_marks_tops_above_the_sea_inside_the_world) {
  const game::ReliefMap sheet = small_sheet (64);
  MOPPE_CHECK (sheet.highest_above_sea > 0.0f * u::m);
  const meters_t period_x = plan_value (sheet.period).x () * u::m;
  const meters_t period_z = plan_value (sheet.period).z () * u::m;
  for (const game::ReliefMap::Summit& top : sheet.summits) {
    MOPPE_CHECK (top.above_sea >= 30.0f * u::m);
    MOPPE_CHECK (top.above_sea <= sheet.highest_above_sea);
    MOPPE_CHECK (x_of (top.position) >= 0.0f * u::m &&
                 x_of (top.position) < period_x);
    MOPPE_CHECK (z_of (top.position) >= 0.0f * u::m &&
                 z_of (top.position) < period_z);
  }
}

// The picture is the same however many threads paint it.
MOPPE_TEST (relief_map_paints_the_same_sheet_twice) {
  MOPPE_CHECK (small_sheet (64).rgba == small_sheet (64).rgba);
}

MOPPE_TEST (base_relief_reuses_only_complete_pixels_of_the_same_fields) {
  namespace fs = std::filesystem;
  const auto file = fs::temp_directory_path () / "moppe-relief-test.bin";
  const auto bundle = fs::temp_directory_path () / "moppe-relief-baked.bin";
  fs::remove (file);
  fs::remove (bundle);
  const terrain::TerrainDomain domain (16, 16, 10.0f * u::m, 10.0f * u::m);
  map::SurfaceGeometry surface (domain);
  map::SurfaceReadings readings (domain);
  terrain::WaterSheets water (domain);
  const terrain::TrailNetwork trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };
  auto& heights = spatial::get<terrain::surface_elevation> (surface);
  const auto land = terrain::surface_elevation_point (80.0f * u::m);
  std::ranges::fill (heights, land);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water), land);
  const auto paint = [&] (bool cached, bool vectors = false) {
    return game::paint_relief_map (
      surface,
      readings,
      water,
      terrain::RiverNetwork {},
      trails,
      terrain::RoadNetwork {},
      terrain::surface_elevation_point (50.0f * u::m),
      64,
      nullptr,
      { .include_vectors = vectors, .include_grid = false },
      cached ? game::RasterFiles { file.string (), bundle.string () }
             : game::RasterFiles {});
  };
  const auto first = paint (true);
  const auto size = fs::file_size (file);
  MOPPE_CHECK (size > first.rgba.size ());
  fs::last_write_time (file,
                       fs::last_write_time (file) - std::chrono::hours (1));
  const auto written = fs::last_write_time (file);
  const auto again = paint (true);
  MOPPE_CHECK (again.rgba == first.rgba);
  MOPPE_CHECK (again.highest_above_sea == first.highest_above_sea);
  MOPPE_CHECK (again.contour_interval == first.contour_interval);
  MOPPE_CHECK (fs::last_write_time (file) == written);

  // Simulate the read-only app package. A hit needs no local copy.
  fs::rename (file, bundle);
  MOPPE_CHECK (paint (true).rgba == first.rgba);
  MOPPE_CHECK (!fs::exists (file));

  heights[120] = terrain::surface_elevation_point (660.0f * u::m);
  const auto hill = paint (false);
  MOPPE_CHECK (first.rgba != hill.rgba);
  MOPPE_CHECK (paint (true, true).rgba == paint (false, true).rgba);
  MOPPE_CHECK (!fs::exists (file));
  MOPPE_CHECK (paint (true).rgba == hill.rgba);
  MOPPE_CHECK (paint (true).summits.size () == hill.summits.size ());
  {
    std::fstream corrupt (file,
                          std::ios::in | std::ios::out | std::ios::binary);
    corrupt.seekg (size / 2);
    const int pixel = corrupt.get ();
    corrupt.seekp (size / 2);
    corrupt.put (static_cast<char> (pixel ^ 1));
  }
  MOPPE_CHECK (paint (true).rgba == hill.rgba);
  fs::resize_file (file, size / 2);
  MOPPE_CHECK (paint (true).rgba == hill.rgba);
  MOPPE_CHECK (fs::file_size (file) == size);
  MOPPE_CHECK (fs::last_write_time (bundle) == written);
  fs::remove (file);
  fs::remove (bundle);
}

MOPPE_TEST (relief_map_scales_stream_ink_threshold_on_macro_sheets) {
  // Flat dry plain with one hairline brook (0.25 km^2) across the northern
  // half and one major trunk river (30 km^2) across the southern half.
  const auto paint_with_extent = [] (meters_t side) {
    const terrain::TerrainDomain domain (16, 16, side / 16.0f, side / 16.0f);
    map::SurfaceGeometry surface (domain);
    map::SurfaceReadings readings (domain);
    const terrain::SurfaceElevation land =
      terrain::surface_elevation_point (80.0f * u::m);
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (50.0f * u::m);
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       land);
    terrain::WaterSheets water (domain);
    std::ranges::fill (spatial::get<terrain::surface_elevation> (water), land);
    terrain::RiverNetwork rivers;
    rivers.minimum_area = terrain::visible_river_minimum_area ();
    const auto make_reach =
      [&] (terrain::RiverReachId id, meters_t z, square_meters_t area) {
        terrain::RiverReach reach;
        reach.id = id;
        reach.upstream_area = area;
        reach.downstream_area = area;
        reach.alignment.points = {
          { .place = plan_position (0.25f * side, z),
            .distance = 0.0f * u::m,
            .contributing_area = area },
          { .place = plan_position (0.70f * side, z),
            .distance = 0.45f * side,
            .contributing_area = area },
        };
        return reach;
      };
    rivers.reaches.push_back (
      make_reach (0, (73.5f / 256.0f) * side, 0.25e6f * u::m2));
    rivers.reaches.push_back (
      make_reach (1, (188.5f / 256.0f) * side, 30.0e6f * u::m2));
    terrain::TrailNetwork empty_trails { .domain = domain,
                                         .use = terrain::TrailUseMap (domain) };
    return game::paint_relief_map (surface,
                                   readings,
                                   water,
                                   rivers,
                                   empty_trails,
                                   terrain::RoadNetwork {},
                                   sea,
                                   256);
  };
  const auto peak_blue_over_red = [] (const game::ReliefMap& sheet, int y) {
    int best = -255;
    for (int dy = -1; dy <= 1; ++dy) {
      const std::size_t idx = (static_cast<std::size_t> (y + dy) *
                                 static_cast<std::size_t> (sheet.size) +
                               static_cast<std::size_t> (sheet.size / 2 + 5)) *
                              4u;
      best = std::max (best,
                       static_cast<int> (sheet.rgba[idx + 2]) -
                         static_cast<int> (sheet.rgba[idx]));
    }
    return best;
  };

  const game::ReliefMap ordinary = paint_with_extent (10000.0f * u::m);
  const game::ReliefMap macro = paint_with_extent (40000.0f * u::m);
  // At 10 km both the 0.25 km^2 brook (~row 73) and 30 km^2 trunk (~row 188)
  // are inked in blue.
  MOPPE_CHECK (peak_blue_over_red (ordinary, 73) > 20);
  MOPPE_CHECK (peak_blue_over_red (ordinary, 188) > 40);
  // At 40 km the 0.25 km^2 brook is below the scaled cartographic cutoff
  // (~2.78 km^2), leaving the northern paper clean while the 30 km^2 trunk
  // still strokes crisply in blue.
  MOPPE_CHECK (peak_blue_over_red (macro, 73) < 0);
  MOPPE_CHECK (peak_blue_over_red (macro, 188) > 40);
}

MOPPE_TEST (relief_map_paints_structure_footprints_deterministically) {
  const meters_t side = 1000.0f * u::m;
  const terrain::TerrainDomain domain (16, 16, side / 16.0f, side / 16.0f);
  map::SurfaceGeometry surface (domain);
  map::SurfaceReadings readings (domain);
  const terrain::SurfaceElevation land =
    terrain::surface_elevation_point (80.0f * u::m);
  const terrain::SurfaceElevation sea =
    terrain::surface_elevation_point (50.0f * u::m);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface), land);
  terrain::WaterSheets water (domain);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water), land);
  terrain::RiverNetwork rivers;
  terrain::TrailNetwork empty_trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };

  game::MapStructures structures;
  structures.footprints.push_back ({
    .center = plan_position (500.0f, 500.0f),
    .forward = plan_unit_direction (Vec2 (0.0f, 1.0f)),
    .half_width = 18.0f * u::m,
    .half_length = 45.0f * u::m,
    .kind = game::MapStructures::Footprint::Kind::Building,
  });
  structures.footprints.push_back ({
    .center = plan_position (250.0f, 500.0f),
    .forward = plan_unit_direction (Vec2 (1.0f, 0.0f)),
    .half_width = 14.0f * u::m,
    .half_length = 60.0f * u::m,
    .kind = game::MapStructures::Footprint::Kind::Runway,
  });

  const game::ReliefMap plain = game::paint_relief_map (surface,
                                                        readings,
                                                        water,
                                                        rivers,
                                                        empty_trails,
                                                        terrain::RoadNetwork {},
                                                        sea,
                                                        128);
  const game::ReliefMap built = game::paint_relief_map (surface,
                                                        readings,
                                                        water,
                                                        rivers,
                                                        empty_trails,
                                                        terrain::RoadNetwork {},
                                                        sea,
                                                        128,
                                                        &structures);
  const game::ReliefMap built_again =
    game::paint_relief_map (surface,
                            readings,
                            water,
                            rivers,
                            empty_trails,
                            terrain::RoadNetwork {},
                            sea,
                            128,
                            &structures);
  MOPPE_CHECK (built.rgba == built_again.rgba);
  // The building at the centre paints its roof tint over the plain ground.
  const std::size_t mid = (64u * 128u + 64u) * 4u;
  MOPPE_CHECK (built.rgba[mid] != plain.rgba[mid] ||
               built.rgba[mid + 1] != plain.rgba[mid + 1]);
  // The tarmac runway west of centre darkens the ground there too.
  const std::size_t rw = (64u * 128u + 32u) * 4u;
  MOPPE_CHECK (built.rgba[rw + 1] < plain.rgba[rw + 1]);
}

MOPPE_TEST (map_contour_cache_extracts_analytic_beziers_on_hill) {
  // Verify adaptive contour intervals across zoom spans.
  MOPPE_CHECK (game::MapContourCache::interval_for_span (
                 700.0f * u::m, 400.0f * u::m) == 5.0f * u::m);
  MOPPE_CHECK (game::MapContourCache::interval_for_span (
                 1800.0f * u::m, 400.0f * u::m) == 10.0f * u::m);
  MOPPE_CHECK (game::MapContourCache::interval_for_span (
                 5000.0f * u::m, 400.0f * u::m) == 20.0f * u::m);
  MOPPE_CHECK (game::MapContourCache::interval_for_span (
                 20000.0f * u::m, 1400.0f * u::m) == 25.0f * u::m);

  // Smooth Gaussian hill rising 140 m above sea level with dry water sheet.
  const meters_t side = 2000.0f * u::m;
  const terrain::TerrainDomain domain (64, 64, side / 64.0f, side / 64.0f);
  map::SurfaceGeometry surface (domain);
  terrain::WaterSheets water (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  auto& w_elev = spatial::get<terrain::surface_elevation> (water);
  const terrain::SurfaceElevation sea =
    terrain::surface_elevation_point (50.0f * u::m);
  for (std::size_t z = 0; z < 64; ++z) {
    for (std::size_t x = 0; x < 64; ++x) {
      const float dx = (static_cast<float> (x) - 32.0f) / 14.0f;
      const float dz = (static_cast<float> (z) - 32.0f) / 14.0f;
      const float h = 50.0f + 140.0f * std::exp (-(dx * dx + dz * dz));
      const std::size_t idx = z * 64 + x;
      elev[idx] = terrain::surface_elevation_point (h * u::m);
      w_elev[idx] = elev[idx];
    }
  }
  const terrain::WaterView water_view (&water);

  game::MapViewTransform view {};
  view.center = plan_position (1000.0f * u::m, 1000.0f * u::m);
  view.period = plan_extent (side, side);
  view.span_x = 1800.0f * u::m;
  view.span_z = 1800.0f * u::m;
  view.screen_cx = 400.0f * u::pt;
  view.screen_cy = 400.0f * u::pt;
  const auto scale = (600.0f * u::pt) / view.span_x;
  view.right_x = scale;
  view.down_z = scale;
  view.scale = scale;
  view.clip = render::CurveClip::rect (100.0f, 100.0f, 700.0f, 700.0f);

  game::MapContourCache cache;
  render::CurveList curves;
  std::vector<game::ContourLabel> labels;
  cache.emit (curves, labels, view, surface, water_view, sea, 140.0f * u::m);
  MOPPE_CHECK (!curves.empty ());
  MOPPE_CHECK (!labels.empty ());
  // Re-emitting at the same view hits the cache and emits identical curves.
  render::CurveList curves_cached;
  std::vector<game::ContourLabel> labels_cached;
  cache.emit (curves_cached,
              labels_cached,
              view,
              surface,
              water_view,
              sea,
              140.0f * u::m);
  MOPPE_CHECK (curves_cached.size () == curves.size ());
  MOPPE_CHECK (labels_cached.size () == labels.size ());
}

MOPPE_TEST (map_search_ranks_names_and_cycles_through_matches) {
  using Mark = game::MapSheet::Mark;
  const Mark marks[] = {
    { .kind = Mark::Kind::Place, .name = "Norra Ås" },
    { .kind = Mark::Kind::RoutePlace, .name = "Åsberget" },
    { .kind = Mark::Kind::BusStop, .name = "Ås" },
    { .kind = Mark::Kind::BusStop, .name = "" },
    { .kind = Mark::Kind::Station, .name = "Sundköping Central" },
  };
  game::MapSheet::Search search;
  MOPPE_CHECK (!search.find (marks));
  search.append ("  aS");
  auto match = search.find (marks);
  MOPPE_CHECK (match && match->count == 3 && match->number == 1);
  MOPPE_CHECK (std::string_view (match->mark.name) == "Ås");
  search.choice = -1;
  match = search.find (marks);
  MOPPE_CHECK (match && match->number == 3);
  MOPPE_CHECK (std::string_view (match->mark.name) == "Norra Ås");
  search.choice = 4;
  match = search.find (marks);
  MOPPE_CHECK (match && match->number == 2);
  MOPPE_CHECK (std::string_view (match->mark.name) == "Åsberget");
  search.append ("ö");
  MOPPE_CHECK (!search.find (marks));
  search.backspace ();
  MOPPE_CHECK (search.query == "aS" && search.choice == 0);
  search.append ("ber");
  match = search.find (marks);
  MOPPE_CHECK (match && match->count == 1);
  search = {};
  search.append ("sundkoping");
  match = search.find (marks);
  MOPPE_CHECK (match && match->mark.kind == Mark::Kind::Station);
}

MOPPE_TEST (map_sheet_zoom_pan_and_waypoint_controls) {
  struct TextureRenderer : test::RecordingRenderer {
    render::TexturePtr create_texture (const render::TextureDesc&,
                                       const void*) override {
      return std::make_shared<render::Texture> ();
    }
  } renderer;
  game::MapSheet sheet;
  game::ReliefMap data;
  data.size = 16;
  data.rgba.assign (16u * 16u * 4u, 255u);
  data.period = plan_extent (10000.0f * u::m, 10000.0f * u::m);
  data.highest_above_sea = 300.0f * u::m;
  sheet.set (renderer, std::move (data));
  sheet.show (game::MapSheet::View::Whole);

  const position_t ref = position (Vec3 (5000.0f, 0.0f, 5000.0f));
  const points_t w = 1280.0f * u::pt;
  const points_t h = 800.0f * u::pt;
  const auto [c0, span0] =
    sheet.active_region (plan_position (5000.0f * u::m, 5000.0f * u::m));
  MOPPE_CHECK (span0 == 1800.0f * u::m);
  (void)c0;

  // Zooming in around screen centre reduces the active region span.
  sheet.zoom_at (w * 0.5f, h * 0.5f, w, h, ref, 3.0f);
  const auto [c1, span1] =
    sheet.active_region (plan_position (5000.0f * u::m, 5000.0f * u::m));
  MOPPE_CHECK (span1 < 10000.0f * u::m);
  MOPPE_CHECK (span1 >= 500.0f * u::m);

  // Panning shifts the active center smoothly.
  sheet.pan_by (80.0f * u::pt, -40.0f * u::pt, w, h, ref);
  const auto [c2, span2] =
    sheet.active_region (plan_position (5000.0f * u::m, 5000.0f * u::m));
  MOPPE_CHECK (span2 == span1);
  MOPPE_CHECK (x_of (c2) != x_of (c1) || z_of (c2) != z_of (c1));

  // Waypoint sets, moves on distant click, and clears on nearby click.
  MOPPE_CHECK (!sheet.waypoint ().has_value ());
  sheet.toggle_waypoint (plan_position (2000.0f * u::m, 3000.0f * u::m),
                         150.0f * u::m);
  MOPPE_CHECK (sheet.waypoint ().has_value ());
  sheet.toggle_waypoint (plan_position (4000.0f * u::m, 3000.0f * u::m),
                         150.0f * u::m);
  MOPPE_CHECK (sheet.waypoint ().has_value ());
  MOPPE_CHECK (x_of (*sheet.waypoint ()) == 4000.0f * u::m);
  sheet.toggle_waypoint (plan_position (4050.0f * u::m, 3000.0f * u::m),
                         150.0f * u::m);
  MOPPE_CHECK (!sheet.waypoint ().has_value ());

  // Waypoint clearing must work across multi-lap torus offsets too.
  sheet.toggle_waypoint (plan_position (4000.0f * u::m, 3000.0f * u::m),
                         150.0f * u::m);
  MOPPE_CHECK (sheet.waypoint ().has_value ());
  sheet.toggle_waypoint (plan_position (24050.0f * u::m, -27000.0f * u::m),
                         150.0f * u::m);
  MOPPE_CHECK (!sheet.waypoint ().has_value ());

  // A short ride across the seam fits on one near sheet.
  const auto route = std::make_shared<game::PostedRoute> ();
  route->line.points = { plan_position (9800, 1000),
                         plan_position (10200, 1100) };
  route->place = plan_position (200, 1100);
  sheet.set_route (route);
  sheet.show_route (plan_position (9780, 1000));
  const auto [middle, span] = sheet.active_region (plan_position (10, 10));
  MOPPE_CHECK_NEAR (meters_value (span), 554.4f, .05f);
  MOPPE_CHECK_NEAR (meters_value (x_of (middle)), 9990.f, .05f);
  MOPPE_CHECK_NEAR (meters_value (z_of (middle)), 1050.f, .05f);
  sheet.toggle_waypoint (route->place, 2.f * u::m);
  MOPPE_CHECK (!sheet.route () && !sheet.waypoint ());

  // draw_base must restore DrawList state cleanly on exit.
  render::DrawList dl;
  const auto view = sheet.draw_base (dl, {}, w, h);
  MOPPE_CHECK (view.has_value ());
  MOPPE_CHECK (!dl.state ().blend);
  MOPPE_CHECK (dl.state ().depth_test);
}

MOPPE_TEST (map_vectors_break_antipodal_seam_and_guard_sightlines) {
  const meters_t period = 10000.0f * u::m;
  game::MapViewTransform view {};
  view.center = plan_position (5000.0f * u::m, 5000.0f * u::m);
  view.period = plan_extent (period, period);
  // Slightly zoomed below the world period so both sides of the antipode
  // (x = 0 / 10000) fall within the padded visibility window.
  view.span_x = 9500.0f * u::m;
  view.span_z = 9500.0f * u::m;
  view.screen_cx = 400.0f * u::pt;
  view.screen_cy = 400.0f * u::pt;
  const auto scale = (600.0f * u::pt) / view.span_x;
  view.right_x = scale;
  view.down_z = scale;
  view.scale = scale;
  view.whole_world = false;
  view.clip = render::CurveClip::rect (100.0f, 100.0f, 700.0f, 700.0f);

  terrain::RoadNetwork roads;
  terrain::Road seam_road;
  seam_road.kind = terrain::Road::Kind::Road;
  seam_road.points = {
    plan_position (9850.0f * u::m, 5000.0f * u::m),
    plan_position (9950.0f * u::m, 5000.0f * u::m),
    plan_position (50.0f * u::m, 5000.0f * u::m),
    plan_position (150.0f * u::m, 5000.0f * u::m),
  };
  roads.roads.push_back (std::move (seam_road));
  // Out-of-bounds sightline index must be ignored cleanly.
  roads.sightlines.emplace_back (0u, 99u);

  const terrain::TerrainDomain domain (16, 16, period / 16.0f, period / 16.0f);
  const terrain::RiverNetwork rivers {};
  const terrain::TrailNetwork trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };
  render::CurveList curves;
  game::emit_map_curves (curves, view, rivers, trails, roads, false, true);
  MOPPE_CHECK (!curves.empty ());
  for (const render::BezierCurve& c : curves.curves ()) {
    const points_t span =
      hypot ((c.p2w[0] - c.p01[0]) * u::pt, (c.p2w[1] - c.p01[1]) * u::pt);
    MOPPE_CHECK (span < 120.0f * u::pt);
  }
}

MOPPE_TEST (map_bounds_preserve_local_curves_across_wraps) {
  const auto lap = 10000.f * u::m;
  const terrain::TerrainDomain domain (16, 16, lap / 16.f, lap / 16.f);
  const terrain::TrailNetwork trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };
  terrain::RoadNetwork roads;
  terrain::RiverNetwork rivers {};
  for (const float x : { 0.f, 5000.f }) {
    auto& road = roads.roads.emplace_back ();
    road.points = { plan_position (x - 80.f, 0.f),
                    plan_position (x + 80.f, 0.f) };
    auto& reach = rivers.reaches.emplace_back ();
    for (auto at : road.points)
      reach.alignment.points.push_back (
        { .place = at, .contributing_area = 100.f * u::m2 });
  }
  // This segment takes the short way across the seam.
  roads.roads.emplace_back ().points = { plan_position (9900.f, 50.f),
                                         plan_position (100.f, 50.f) };
  game::MapCurveBounds bounds;
  bounds.build (rivers, roads);
  game::MapViewTransform view {};
  view.period = plan_extent (lap, lap);
  view.span_x = view.span_z = 600.f * u::m;
  view.right_x = view.down_z = (300.f * u::pt) / view.span_x;
  MOPPE_CHECK (bounds.ways[1].outside (view));
  MOPPE_CHECK (bounds.reaches[1].outside (view));
  for (const float x : { 0.f, 5000.f, 10010.f }) {
    view.center = plan_position (x, 0.f);
    render::CurveList all, local;
    game::emit_map_curves (all, view, rivers, trails, roads, false, false);
    game::emit_map_curves (
      local, view, rivers, trails, roads, false, false, &bounds);
    MOPPE_CHECK (!all.empty ());
    MOPPE_CHECK (all.size () == local.size ());
    MOPPE_CHECK (std::memcmp (all.curves ().data (),
                              local.curves ().data (),
                              all.size () * sizeof (render::BezierCurve)) == 0);
  }
}

MOPPE_TEST (texture_mips_srgb_lut_and_fast_even_path) {
  // 4x4 checkerboard of black (0) and white (255): linear average is 0.5,
  // which encodes in sRGB to ~188 (not linear 128).
  std::vector<std::uint8_t> even_src (4u * 4u * 4u, 255u);
  for (std::uint32_t y = 0; y < 4; ++y) {
    for (std::uint32_t x = 0; x < 4; ++x) {
      const std::uint8_t v = ((x + y) & 1u) ? 255u : 0u;
      const std::size_t i = (y * 4u + x) * 4u;
      even_src[i + 0] = v;
      even_src[i + 1] = v;
      even_src[i + 2] = v;
      even_src[i + 3] = 255u;
    }
  }
  const render::RgbaMipChain srgb_mips =
    render::build_rgba_mips (4, 4, even_src, true);
  MOPPE_CHECK (srgb_mips.size () == 2u);
  MOPPE_CHECK (srgb_mips[0].size () == 2u * 2u * 4u);
  MOPPE_CHECK (srgb_mips[1].size () == 1u * 1u * 4u);
  MOPPE_CHECK (srgb_mips[0][0] >= 186u && srgb_mips[0][0] <= 190u);
  MOPPE_CHECK (srgb_mips[1][0] >= 186u && srgb_mips[1][0] <= 190u);

  const render::RgbaMipChain lin_mips =
    render::build_rgba_mips (4, 4, even_src, false);
  MOPPE_CHECK (lin_mips[0][0] >= 127u && lin_mips[0][0] <= 128u);

  // Odd dimensions also produce a full mip chain cleanly.
  std::vector<std::uint8_t> odd_src (5u * 3u * 4u, 200u);
  const render::RgbaMipChain odd_mips =
    render::build_rgba_mips (5, 3, odd_src, true);
  MOPPE_CHECK (odd_mips.size () == 2u);
  MOPPE_CHECK (odd_mips[0].size () == 2u * 1u * 4u);
  MOPPE_CHECK (odd_mips[1].size () == 1u * 1u * 4u);
  MOPPE_CHECK (odd_mips[0][0] >= 199u && odd_mips[0][0] <= 201u);
}

MOPPE_TEST (a_marked_walk_and_ride_cross_the_map_seam_without_a_chord) {
  using namespace game;
  auto way = std::make_shared<PostedRoute> ();
  way->line.points = { plan_position (980, 500),
                       plan_position (1010, 500),
                       plan_position (1070, 440),
                       plan_position (1090, 430) };
  using enum terrain::WayTier;
  way->sections = { { CountryRoad, false, false, false, false },
                    { Trail, true, false, false, false },
                    { FaintPath, true, false, true, false } };
  way->place = plan_position (90, 430);
  MapSheet sheet;
  sheet.set_route (way);
  MOPPE_CHECK (sheet.waypoint () == way->place);
  MOPPE_CHECK (sheet.route () == way.get ());
  MapViewTransform view {};
  view.center = plan_position (500, 500);
  view.span_x = view.span_z = 1000.f * u::m;
  view.period = plan_extent (view.span_x, view.span_z);
  view.screen_cx = view.screen_cy = 500.f * u::pt;
  view.scale = view.right_x = view.down_z = 1.f * u::pt / u::m;
  view.whole_world = true;
  view.clip = render::CurveClip::rect (0, 0, 1000, 1000);
  render::CurveList curves;
  emit_posted_route (curves, view, *sheet.route ());
  MOPPE_CHECK (curves.size () == 8);
  bool road = false, foot = false, gap = false;
  for (const auto& stroke : curves.curves ()) {
    MOPPE_CHECK (std::abs (stroke.p2w[0] - stroke.p01[0]) < 100.f);
    road |= stroke.style[1] == 0.f;
    foot |= stroke.style[1] > 9.f;
    gap |= stroke.style[1] > 0.f && stroke.style[1] < 9.f;
  }
  MOPPE_CHECK (road && foot && gap);
  view.center = plan_position (0, 500);
  view.span_x = view.span_z = 200.f * u::m;
  view.whole_world = false;
  view.clip = render::CurveClip::circle (500, 500, 100);
  curves.clear ();
  emit_posted_route (curves, view, *sheet.route ());
  MOPPE_CHECK (curves.size () == 6);
  for (const auto& stroke : curves.curves ())
    MOPPE_CHECK (stroke.clip[3] < 0 && stroke.clip[2] == 100);
  sheet.set_waypoint (plan_position (5, 5));
  MOPPE_CHECK (!sheet.route ());
  sheet.set_route (way);
  sheet.clear_waypoint ();
  MOPPE_CHECK (!sheet.route () && !sheet.waypoint ());
}
