#include <moppe/game/directions.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/map_vectors.hh>
#include <moppe/game/map_vectors_ink.hh>
#include <moppe/game/navigator.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/texture_mips.hh>
#include <moppe/shared/map_grid.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/world_recipe.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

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

MOPPE_TEST (regional_map_tracks_oblique_shores_across_the_world_seam) {
  // A 5% lakeshore crosses the torus seam. A fixed depth cutoff would
  // displace its bank inland or out to sea by several texels at this scale.
  constexpr auto size = 256;
  constexpr auto spacing = 20.f * u::m;
  constexpr auto span = 200.f * u::m;
  const terrain::TerrainDomain domain (32, 32, spacing, spacing);
  map::SurfaceGeometry surface (domain);
  terrain::WaterSheets water (domain);
  const terrain::TrailNetwork trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };
  auto& ground = spatial::get<terrain::surface_elevation> (surface);
  auto& levels = spatial::get<terrain::surface_elevation> (water);
  const auto sea = terrain::surface_elevation_point (50.f * u::m);
  const auto lake = terrain::surface_elevation_point (80.f * u::m);
  constexpr auto bank = .37f * grade[one];
  for (int z = -16; z < 16; ++z)
    for (int x = -16; x < 16; ++x) {
      const auto i = ((z + 32) % 32) * 32 + ((x + 32) % 32);
      ground[i] = lake + .05f * (x * spacing + .37f * z * spacing);
      levels[i] = lake;
    }
  const terrain::RuntimeWater compact (water, ground);
  const game::MapEcologySampler bare = [] (plan_position_t) {
    return game::MapEcologySample {};
  };
  const auto paint = [&] (terrain::WaterView source, meters_t center) {
    return game::paint_relief_region (surface,
                                      {},
                                      source,
                                      {},
                                      trails,
                                      {},
                                      sea,
                                      plan_position (center, center),
                                      span,
                                      size,
                                      300.f * u::m,
                                      nullptr,
                                      nullptr,
                                      { false, false, false },
                                      &bare);
  };
  const auto sheet = paint (compact, 0.f * u::m);
  MOPPE_CHECK (sheet.rgba == paint (&water, domain.period_x ()).rgba);
  // A partial survey straddles both periodic seams. Paint uneven
  // strips and insist on the complete, uninterrupted image.
  game::RegionalRelief strips (
    plan_position (0.f, 0.f), span, size, 300.f * u::m, nullptr);
  for (int first = 0; first < size; first += 11) {
    auto part = strips.paint_rows (11,
                                   surface,
                                   {},
                                   compact,
                                   {},
                                   trails,
                                   {},
                                   sea,
                                   nullptr,
                                   { false, false, false },
                                   &bare);
    MOPPE_CHECK (part.has_value () == (first + 11 >= size));
    if (part)
      MOPPE_CHECK (part->rgba == sheet.rgba);
  }
  int blended_rows = 0;
  for (int y = 0; y < size; ++y) {
    const auto exact =
      .5f * size - bank.numerical_value_in (one) * (y + .5f - .5f * size);
    auto east = 0;
    bool blended = false;
    for (int x = 0; x < size; ++x) {
      const auto cell = 4 * (y * size + x);
      const int blue = int (sheet.rgba[cell + 2]) - int (sheet.rgba[cell]);
      if (blue > 20)
        east = x + 1;
      if (std::abs (x + .5f - exact) < 2 && blue > -20 && blue < 45)
        blended = true;
    }
    MOPPE_CHECK_NEAR (east, exact, 1.1f);
    if (blended)
      ++blended_rows;
  }
  // A hard threshold would go straight from blue to sand in every row.
  MOPPE_CHECK (blended_rows > size / 3);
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

MOPPE_TEST (map_search_for_flowers_keeps_the_garden_as_the_destination) {
  using Mark = game::MapSheet::Mark;
  const Mark marks[] = {
    { .kind = Mark::Kind::Companion, .name = "Flowers", .in_transit = true },
    { .kind = Mark::Kind::Place, .name = "Flowers from Sörtäppan" },
  };
  game::MapSheet::Search search;
  search.append ("flowers");
  const auto match = search.find (marks);
  MOPPE_CHECK (match && match->count == 1);
  MOPPE_CHECK (match->mark.kind == Mark::Kind::Place);
}

MOPPE_TEST (map_search_finds_the_two_gardens_with_plain_keys) {
  using Mark = game::MapSheet::Mark;
  const Mark marks[] = {
    { .kind = Mark::Kind::Music, .name = "Fukušima" },
    { .kind = Mark::Kind::Garden, .name = "Kalna garden" },
  };
  for (auto spelling : { "FUKUŠIMA", "fukusima", "Fukushima", "Fukush" }) {
    game::MapSheet::Search search;
    search.append (spelling);
    const auto match = search.find (marks);
    MOPPE_CHECK (match && match->count == 1);
    MOPPE_CHECK (match->mark.kind == Mark::Kind::Music);
    MOPPE_CHECK (match->mark.named () && match->mark.badge ());
  }
  game::MapSheet::Search search;
  search.append ("Kalna");
  const auto match = search.find (marks);
  MOPPE_CHECK (match && match->mark.kind == Mark::Kind::Garden);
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
  const Mark neighbours[] = {
    { .kind = Mark::Kind::Place, .name = "Aspkullen" },
    { .kind = Mark::Kind::Place, .name = "Åsberget" },
    { .kind = Mark::Kind::Place, .name = "Äspen" },
  };
  search = {};
  search.append ("Ås");
  match = search.find (neighbours);
  MOPPE_CHECK (match && match->count == 1);
  MOPPE_CHECK (std::string_view (match->mark.name) == "Åsberget");
  search = {};
  search.append ("as");
  match = search.find (neighbours);
  MOPPE_CHECK (match && match->count == 3);
}

namespace {
  // Keep the actual Geomini outlines and metrics. Only the texture and
  // glyph uploads are stand-ins, so these exercise the shipped layout.
  struct LetteringRenderer : test::RecordingRenderer {
    render::GlyphSetPtr face;

    render::TexturePtr create_texture (const render::TextureDesc&,
                                       const void*) override {
      return std::make_shared<render::Texture> ();
    }

    render::GlyphSetPtr
    create_glyph_set (const render::SlugGlyphData&) override {
      face = std::make_shared<render::GlyphSet> ();
      return face;
    }
  };

  struct LetteringSheet {
    LetteringRenderer renderer;
    std::unique_ptr<render::Font> regular =
      render::Font::load (renderer, "fonts/Geomini-Regular.ttf");
    render::GlyphSetPtr regular_face = renderer.face;
    game::MapSheet sheet;

    LetteringSheet () {
      game::ReliefMap data;
      data.size = 16;
      data.rgba.assign (16u * 16u * 4u, 255u);
      data.period = plan_extent (80000.f * u::m, 80000.f * u::m);
      data.highest_above_sea = 300.f * u::m;
      sheet.set (renderer, std::move (data));
      sheet.show (game::MapSheet::View::Whole);
    }
  };
}

MOPPE_TEST (visible_place_names_are_real_targets_even_across_a_seam) {
  LetteringSheet page;
  using Mark = game::MapSheet::Mark;
  const auto point = terrain::torus_position (Vec3 (32, 0, 40000));
  auto name = std::string { "Sundköpings centralstation" };
  const Mark marks[] = {
    { .kind = Mark::Kind::Walker,
      .position = terrain::torus_position (Vec3 (79843, 0, 40000)) },
    { .kind = Mark::Kind::Station, .position = point, .name = name.c_str () },
    { .kind = Mark::Kind::Bus, .position = point, .name = "Bus" }
  };
  page.sheet.focus (plan_position (79980, 40000), 1360.f * u::m);
  render::DrawList dl;
  render::TextList text;
  game::Navigator nav;
  const auto w = 1200.f * u::pt, h = 860.f * u::pt;
  const auto view = page.sheet.draw_base (dl, marks, w, h);
  MOPPE_CHECK (view.has_value ());
  page.sheet.draw_overlay (
    dl, text, page.regular.get (), marks, {}, "Atlas", w, h, {}, &nav.targets);
  nav.atlas (
    dl, text, *page.regular, *view, plan_position (79843, 40000), false);
  // Symbol and label only. A bus passing the same spot is not a
  // destination, and the frame may outlive the string behind Mark.
  MOPPE_CHECK (nav.targets.visible.size () == 2);
  name.clear ();
  const auto& box = nav.targets.visible.back ().box;
  const auto x = box.right - 4.f * u::pt;
  const auto y = box.y ();
  const auto click = nav.pick (page.sheet, x, y);
  MOPPE_CHECK (click && click->name == "Sundköpings centralstation");
  MOPPE_CHECK_NEAR (meters_value (x_of (click->at)), 80032.f, .01f);
  MOPPE_CHECK_NEAR (meters_value (z_of (click->at)), 40000.f, .01f);
  MOPPE_CHECK (!nav.pick (page.sheet, {}, {}));
  page.sheet.set_waypoint (click->at, click->name);
  const auto pin = view->project (click->at);
  const auto second = nav.pick (page.sheet, pin.x, pin.y);
  MOPPE_CHECK (second && second->remove);
  page.sheet.draw_overlay (
    dl, text, page.regular.get (), {}, {}, "Atlas", w, h, {}, &nav.targets);
  MOPPE_CHECK (nav.targets.visible.empty ());
}

MOPPE_TEST (map_sheet_town_survives_duplicate_stops_and_passing_fleet) {
  LetteringSheet page;
  using Mark = game::MapSheet::Mark;
  const auto here = terrain::torus_position (Vec3 (40000, 0, 40000));
  const Mark marks[] = {
    { .kind = Mark::Kind::Station, .position = here, .name = "Ås Central" },
    { .kind = Mark::Kind::RoutePlace, .position = here, .name = "Ås" },
    { .kind = Mark::Kind::BusStop, .position = here, .name = "Ås" },
    { .kind = Mark::Kind::Bus, .position = here, .name = "Bus" },
    { .kind = Mark::Kind::Bike, .position = here, .name = "Bike" }
  };
  const auto outline = [&] (std::size_t count) {
    render::DrawList dl;
    render::TextList text;
    page.sheet.draw_overlay (dl,
                             text,
                             page.regular.get (),
                             std::span (marks).first (count),
                             {},
                             "Atlas",
                             960.f * u::pt,
                             540.f * u::pt);
    std::vector<std::pair<float, float>> halo;
    for (const auto& run : text.runs ())
      for (const auto& q :
           std::span (text.quads ()).subspan (run.first, run.count))
        if (q.origin[3] > 1.f) {
          MOPPE_CHECK (run.glyphs != page.regular_face);
          halo.emplace_back (q.origin[0], q.origin[1]);
        }
    return halo;
  };
  const auto alone = outline (1);
  MOPPE_CHECK (!alone.empty ());
  MOPPE_CHECK (outline (std::size (marks)) == alone);
  // On the local sheet the station name is spelled out in full.
  page.sheet.show (game::MapSheet::View::Near);
  MOPPE_CHECK (outline (1).size () > alone.size ());
}

MOPPE_TEST (map_sheet_search_hover_and_long_names_fit_narrow_displays) {
  LetteringSheet page;
  using Mark = game::MapSheet::Mark;
  const Mark marks[] = {
    { .kind = Mark::Kind::Walker },
    { .kind = Mark::Kind::Station,
      .position = terrain::torus_position (Vec3 (68000, 0, 68000)),
      .name = "Östergårdens fjällstation långt norr om Åsberget" }
  };
  constexpr auto title = "ÅNGERMANLAND   ·   TOPOGRAFISK KARTA   123456789";
  for (const auto& [w, h] : { std::pair { 192, 270 },
                              { 320, 640 },
                              { 426, 780 },
                              { 960, 540 },
                              { 1280, 720 } }) {
    const auto width = float (w) * u::pt;
    const auto height = float (h) * u::pt;
    const game::MapSheet::Hover cursor {
      .x = .5f * width,
      .y = .5f * height,
      .note = "Östergårdens fjällstation  ·  1234 m   98.6 km away"
    };
    for (int i = 0; i < 4; ++i) {
      page.sheet.show (i < 2 ? game::MapSheet::View::Whole
                             : game::MapSheet::View::Near);
      page.sheet.search.reset ();
      if (i >= 2) {
        page.sheet.search = game::MapSheet::Search {};
        page.sheet.search->append (
          i == 2 ? "Öster" : "ÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖÅäÖ");
      }
      render::DrawList dl;
      render::TextList text;
      page.sheet.draw_overlay (dl,
                               text,
                               page.regular.get (),
                               marks,
                               {},
                               title,
                               width,
                               height,
                               i == 1 ? std::optional (cursor) : std::nullopt);
      MOPPE_CHECK (!text.empty ());
      for (const auto& q : text.quads ())
        for (auto u : { q.bounds[0], q.bounds[2] })
          for (auto v : { q.bounds[1], q.bounds[3] }) {
            const auto corner = [&] (int axis) {
              return q.origin[axis] + q.axis_x[axis] * u + q.axis_y[axis] * v;
            };
            MOPPE_CHECK (corner (0) >= 0 && corner (0) <= w);
            MOPPE_CHECK (corner (1) >= 0 && corner (1) <= h);
          }
    }
  }
  render::DrawList dl;
  render::TextList text;
  page.sheet.draw_overlay (
    dl, text, nullptr, marks, {}, title, 320.f * u::pt, 640.f * u::pt);
  MOPPE_CHECK (text.empty () && !dl.state ().blend && dl.state ().depth_test);
}

MOPPE_TEST (map_sheet_inclined_grid_meets_its_graduations_on_each_edge) {
  game::MapViewTransform view;
  view.center = plan_position (79980, 30025);
  view.period = plan_extent (80000.f * u::m, 80000.f * u::m);
  view.span_x = view.span_z = 368.f * u::m;
  view.screen_cx = view.screen_cy = 200.f * u::pt;
  view.right_x = view.down_z = view.scale = 400.f * u::pt / view.span_x;
  view.tilt (.62f * inclination[si::radian]);
  int eastings = 0, northings = 0;
  game::map_grid::each_line (
    view,
    [&] (bool east,
         int i,
         meters_t step,
         const game::map_grid::Line& line,
         const game::map_grid::Line& next) {
      if (east) {
        MOPPE_CHECK_NEAR (points_value (line.a.y), 0.f, .01f);
        MOPPE_CHECK_NEAR (points_value (line.b.y), 400.f, .01f);
        MOPPE_CHECK (next.a.x - line.a.x < next.b.x - line.b.x);
        ++eastings;
      } else {
        MOPPE_CHECK_NEAR (points_value (line.a.y - line.b.y), 0.f, .01f);
        ++northings;
      }
      for (const auto point : { line.a, line.b }) {
        const auto place = view.pick (point.x, point.y);
        const auto value = east ? x_of (place) : z_of (place);
        MOPPE_CHECK_NEAR (meters_value (value - i * step), 0.f, .02f);
      }
    });
  MOPPE_CHECK (eastings >= 4 && northings >= 4);
}

MOPPE_TEST (map_sheet_fits_and_picks_a_local_nonperiodic_plot) {
  using u::m;
  using u::pt;
  auto center = plan_position (226, -57);
  const auto span = plan_extent (12.f * m, 30.f * m);
  const render::ScreenRect area {
    50.f * pt, 80.f * pt, 600.f * pt, 300.f * pt
  };
  auto view = game::MapViewTransform::north_up (center, span, area);
  MOPPE_CHECK (view.scale == 10.f * pt / m);
  MOPPE_CHECK (view.inside_clip (50.f * pt, 80.f * pt));
  MOPPE_CHECK (!view.inside_clip (50.f * pt, 80.f * pt, 1.f * pt));
  auto dial = view;
  dial.clip = render::CurveClip::circle (120, 120, 12);
  MOPPE_CHECK (dial.inside_clip (120.f * pt, 130.f * pt));
  MOPPE_CHECK (!dial.inside_clip (120.f * pt, 130.f * pt, 3.f * pt));
  const auto corner = view.project (plan_position (220, -72));
  MOPPE_CHECK (corner.x == 290.f * pt && corner.y == 80.f * pt);
  for (auto p : { center, plan_position (232, -42), plan_position (17, -19) }) {
    auto pixel = view.project (p);
    MOPPE_CHECK (view.pick (pixel.x, pixel.y) == p);
  }
  int rows = 0, columns = 0;
  game::map_grid::each_line (
    view, 2.f * m, [&] (bool x, int, meters_t step, auto line, auto) {
      MOPPE_CHECK (step == 2.f * m);
      if (x) {
        MOPPE_CHECK (line.a.x == line.b.x);
        ++columns;
      } else {
        MOPPE_CHECK (line.a.y == line.b.y);
        ++rows;
      }
    });
  MOPPE_CHECK (columns == 7 && rows == 16);
  view.center_on (center, corner.x, corner.y);
  MOPPE_CHECK (view.pick (corner.x, corner.y) == center);
  auto empty = game::MapViewTransform::north_up (center, {}, area);
  MOPPE_CHECK (empty.scale == game::points_per_metre_t {});
}

MOPPE_TEST (map_sheet_projection_cache_tracks_panning_and_ground_coverage) {
  LetteringSheet page;
  for (auto span : { 165.f, 820.f, 1800.f, 5400.f }) {
    page.sheet.focus (plan_position (22100, 39100), span * u::m);
    render::DrawList dl;
    const auto view =
      page.sheet.draw_base (dl, {}, 426.f * u::pt, 780.f * u::pt);
    MOPPE_CHECK (view.has_value ());
    MOPPE_CHECK_NEAR (meters_value (game::MapSheet::atlas_reach (span * u::m)),
                      meters_value (view->reach ()),
                      .005f);
    auto other = *view;
    MOPPE_CHECK (other.same_projection (*view));
    other.center += plan_displacement (.01f * u::m, 0.f * u::m);
    MOPPE_CHECK (!other.same_projection (*view));
    other = *view;
    other.clip.v[3] -= 1.f;
    MOPPE_CHECK (!other.same_projection (*view));
    other = *view;
    other.relief = std::make_shared<game::MapRelief> ();
    MOPPE_CHECK (!other.same_projection (*view));
  }
}

MOPPE_TEST (map_sheet_zoom_in_out_and_drag_keep_an_off_centre_hill) {
  // The target lies well above and to the right of the lens centre.
  // Its elevation changes between coarse and fine relief meshes.
  const auto lap = 8000.f * u::m;
  const terrain::TerrainDomain domain (128, 128, lap / 128.f, lap / 128.f);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  for (int j = 0; j < 128; ++j)
    for (int i = 0; i < 128; ++i) {
      const auto dx = (i - 80) / 8.f;
      const auto dz = (j - 50) / 8.f;
      elev[j * 128 + i] = terrain::surface_elevation_point (
        180.f * std::exp (-(dx * dx + dz * dz)) * u::m);
    }

  LetteringRenderer renderer;
  game::ReliefMap data;
  data.size = 16;
  data.rgba.assign (16u * 16u * 4u, 255u);
  data.period = plan_extent (lap, lap);
  game::MapSheet sheet;
  sheet.set (renderer, std::move (data));
  const auto ref = position (Vec3 (4000, 0, 4000));
  sheet.focus (plan (ref), 3800.f * u::m);
  const auto w = 1280.f * u::pt, h = 800.f * u::pt;
  auto x = 820.f * u::pt, y = 158.f * u::pt;
  const auto pin = sheet.pick (x, y, w, h, ref);
  MOPPE_CHECK (pin.has_value ());
  const auto check_anchor = [&] {
    sheet.prepare_relief (surface, {}, {}, plan (ref));
    render::DrawList dl;
    const auto camera = sheet.draw_base (dl, {}, w, h);
    MOPPE_CHECK (camera.has_value ());
    const auto p = camera->project (*pin);
    MOPPE_CHECK_NEAR (points_value (p.x - x), 0.f, .15f);
    MOPPE_CHECK_NEAR (points_value (p.y - y), 0.f, .15f);
    const auto picked = sheet.pick (x, y, w, h, ref);
    MOPPE_CHECK (picked.has_value () && length (*pin - *picked) < .1f * u::m);
  };
  for (const auto delta : { 4.f, 4.f, 4.f, 3.f, -3.f, -4.f, -4.f, -4.f }) {
    sheet.zoom_at (x, y, w, h, ref, delta * wheel_travel[one]);
    check_anchor ();
    if (delta == 3.f) {
      const auto dx = -74.f * u::pt, dy = 118.f * u::pt;
      x += dx;
      y += dy;
      sheet.drag_at (x, y, dx, dy, w, h, ref);
      check_anchor ();
    }
  }
}

MOPPE_TEST (the_corner_chart_distinguishes_a_bearing_from_a_landing) {
  using namespace game;
  Navigator nav;
  MapSheet sheet;
  MapPen pen;
  render::CurveList curves;
  const Navigator::Frame frame {
    .width = 960.f * u::pt,
    .height = 540.f * u::pt,
    .here = plan_position (79980, 41000),
    .dt = .1f * u::s,
    .driving = true,
    .expanded = true,
  };
  const auto lap = plan_extent (80000.f * u::m, 80000.f * u::m);
  const auto paint = [&] {
    curves.clear ();
    MOPPE_CHECK (nav.frame (frame, lap));
    nav.ink (curves, sheet, frame, pen);
  };
  for (int i = 0; i < 12; ++i)
    paint ();
  // Across the seam to the east. Do not put an actionable pin in
  // a nearby field or allow a tap on the bearing to drop a new one.
  const auto goal = plan_position (4115, 41000);
  sheet.set_waypoint (goal, "Sundköping");
  paint ();
  const auto& ink = curves.curves ();
  MOPPE_CHECK (ink.size () == 2);
  const auto x = ink.front ().p2w[0] * u::pt;
  const auto y = ink.front ().p2w[1] * u::pt;
  MOPPE_CHECK (x > nav.bounds ().right - 20.f * u::pt);
  MOPPE_CHECK (nav.hit (x, y) == Navigator::Hit::locate);
  nav.locate (*sheet.waypoint ());
  paint ();
  const auto tip = nav.view ().project (goal);
  MOPPE_CHECK (ink.size () == 3);
  MOPPE_CHECK_NEAR (ink.front ().p01[0], points_value (tip.x), .001f);
  MOPPE_CHECK_NEAR (ink.front ().p01[1], points_value (tip.y), .001f);
  MOPPE_CHECK (nav.hit (x, y) == Navigator::Hit::ground);
  const auto found = nav.pick (sheet, tip.x, tip.y);
  MOPPE_CHECK (found && found->remove);
  nav.follow ();
  paint ();
  MOPPE_CHECK (nav.hit (x, y) == Navigator::Hit::locate);
  sheet.clear_waypoint ();
  paint ();
  MOPPE_CHECK (nav.hit (x, y) == Navigator::Hit::ground);
}

MOPPE_TEST (a_fire_beyond_the_chart_rim_selects_the_real_stand) {
  LetteringSheet page;
  using Mark = game::MapSheet::Mark;
  const auto lap = plan_extent (10000.f * u::m, 10000.f * u::m);
  for (const bool phone : { false, true }) {
    const game::Navigator::Frame frame { .width = 844.f * u::pt,
                                         .height = 390.f * u::pt,
                                         .here = plan_position (9980, 620),
                                         .dt = .1f * u::s,
                                         .driving = true,
                                         .expanded = true,
                                         .touch = phone };
    game::Navigator nav;
    for (int i = 0; i < 10; ++i)
      MOPPE_CHECK (nav.frame (frame, lap));
    const auto player = nav.view ().project (frame.here);
    for (const auto& here : { Vec3 (2900, 0, 600),
                              Vec3 (9900, 0, 3900),
                              Vec3 (7300, 0, 500),
                              Vec3 (80, 0, 7000),
                              Vec3 (3100, 0, 7200) }) {
      const Mark marks[] = { { .kind = Mark::Kind::Wildfire,
                               .position = terrain::torus_position (here),
                               .name = "Forest fire",
                               .keep_bearing = true } };
      game::MapSheet::Search search;
      search.append ("fire");
      const auto match = search.find (marks);
      MOPPE_CHECK (match && match->mark.named () && match->mark.badge ());
      render::DrawList dl;
      render::TextList text;
      nav.overlay (dl, text, *page.regular, page.sheet, frame, marks);
      MOPPE_CHECK (nav.targets.visible.size () == 1);
      MOPPE_CHECK (!nav.targets.find (player.x, player.y));
      const auto& box = nav.targets.visible.front ().box;
      const auto x = box.x (), y = box.y ();
      MOPPE_CHECK (nav.hit (x, y) == game::Navigator::Hit::ground);
      const auto tap = nav.pick (page.sheet, x, y);
      MOPPE_CHECK (tap && tap->name == "Forest fire");
      const auto expected =
        terrain::nearest_image (plan (position (here)), frame.here, lap);
      MOPPE_CHECK (length (tap->at - expected) < .01f * u::m);
    }
  }
}

MOPPE_TEST (the_sauna_stays_tappable_beside_the_walker_on_a_phone) {
  LetteringSheet page;
  using Mark = game::MapSheet::Mark;
  const game::Navigator::Frame frame {
    .width = 844.f * u::pt,
    .height = 390.f * u::pt,
    .here = plan_position (9980, 620),
    .dt = .1f * u::s,
    .expanded = true,
    .touch = true,
  };
  game::Navigator nav;
  const auto lap = plan_extent (10000.f * u::m, 10000.f * u::m);
  MOPPE_CHECK (nav.frame (frame, lap));
  const auto player = nav.view ().project (frame.here);
  for (const auto& [hut, expected] :
       { std::pair { Vec3 (10, 0, 600), plan_position (10010, 600) },
         std::pair { Vec3 (9980, 0, 674), plan_position (9980, 674) } }) {
    const Mark marks[] = { { .kind = Mark::Kind::Sauna,
                             .position = terrain::torus_position (hut),
                             .name = "Sauna" } };
    render::DrawList dl;
    render::TextList text;
    nav.overlay (dl, text, *page.regular, page.sheet, frame, marks);
    MOPPE_CHECK (nav.targets.visible.size () == 1);
    MOPPE_CHECK (!nav.targets.find (player.x, player.y));
    const auto& box = nav.targets.visible.front ().box;
    MOPPE_CHECK (box.height () >= 41.f * u::pt);
    const auto tap = nav.pick (page.sheet, box.x (), box.top + 4.f * u::pt);
    MOPPE_CHECK (tap && tap->name == "Sauna");
    // The displaced badge still selects the real building, even across
    // the seam, not an arbitrary patch of ground in front of it.
    MOPPE_CHECK (length (tap->at - expected) < .01f * u::m);
  }
}

MOPPE_TEST (map_navigator_frames_the_camp_path_until_the_walker_zooms) {
  const game::Navigator::Frame frame {
    .width = 844.f * u::pt,
    .height = 390.f * u::pt,
    .here = plan_position (9980, 620),
    .dt = .1f * u::s,
    .expanded = true,
    .touch = true,
  };
  const auto lap = plan_extent (10000.f * u::m, 10000.f * u::m);
  auto path = std::make_shared<game::PostedRoute> ();
  path->place = plan_position (22, 645);
  path->line.points = { frame.here, plan_position (10022, 645) };
  path->line.kind = terrain::Road::Kind::Footpath;
  path->trail = true;
  game::Navigator nav;
  MOPPE_CHECK (nav.frame (frame, lap));
  nav.draft = std::make_shared<game::Destination> (
    game::Destination { .at = path->place, .from = frame.here, .walk = path });
  for (int i = 0; i < 16; ++i)
    MOPPE_CHECK (nav.frame (frame, lap));
  const auto a = nav.view ().project (frame.here);
  const auto b = nav.view ().project (path->place);
  MOPPE_CHECK (b.x > a.x + 45.f * u::pt && b.x < a.x + 130.f * u::pt);
  const auto fit = nav.view ().span_x;
  nav.scroll (
    nav.view ().screen_cx, nav.view ().screen_cy, -3.f * wheel_travel[one]);
  for (int i = 0; i < 16; ++i)
    MOPPE_CHECK (nav.frame (frame, lap));
  MOPPE_CHECK (nav.view ().span_x > fit * 1.2f);
}

MOPPE_TEST (map_navigator_off_centre_zoom_turns_and_tilts_under_the_pointer) {
  game::Navigator nav;
  const game::Navigator::Frame frame {
    .width = 1280.f * u::pt,
    .height = 800.f * u::pt,
    .here = plan_position (79980, 41000),
    .ahead = plan_unit_direction (Vec2 (.6f, -.8f)),
    .dt = .1f * u::s,
    .driving = true,
    .expanded = true,
  };
  const auto lap = plan_extent (80000.f * u::m, 80000.f * u::m);
  for (int i = 0; i < 16; ++i)
    MOPPE_CHECK (nav.frame (frame, lap));
  const auto x = nav.view ().screen_cx + 124.f * u::pt;
  const auto y = nav.view ().screen_cy - 115.f * u::pt;
  const auto at = nav.view ().pick (x, y);
  const auto span = nav.view ().span_x;
  for (const int step : { -1, 1 }) {
    // One gesture can include several events before drawing.
    nav.scroll (x, y, 4.f * step * wheel_travel[one]);
    nav.scroll (x, y, 4.f * step * wheel_travel[one]);
    MOPPE_CHECK (nav.frame (frame, lap));
    MOPPE_CHECK ((nav.view ().focus > meters_t {}) == (step > 0));
    const auto point = nav.view ().project (at);
    MOPPE_CHECK_NEAR (points_value (point.x - x), 0.f, .05f);
    MOPPE_CHECK_NEAR (points_value (point.y - y), 0.f, .05f);
  }
  MOPPE_CHECK_NEAR (meters_value (nav.view ().span_x - span), 0.f, .01f);
  const auto dx = 12.f * u::pt, dy = 20.f * u::pt;
  nav.drag (x + dx, y + dy, dx, dy);
  nav.drag (x + 2 * dx, y + 2 * dy, dx, dy);
  MOPPE_CHECK (nav.frame (frame, lap));
  const auto dragged = nav.view ().project (at);
  MOPPE_CHECK_NEAR (points_value (dragged.x - x - 2 * dx), 0.f, .05f);
  MOPPE_CHECK_NEAR (points_value (dragged.y - y - 2 * dy), 0.f, .05f);
}

MOPPE_TEST (map_camera_resolves_a_ray_across_a_steep_bank) {
  game::MapViewTransform view;
  view.center = plan_position (9950, 5000);
  view.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  view.span_x = view.span_z = 200.f * u::m;
  view.screen_cx = view.screen_cy = 200.f * u::pt;
  view.right_x = view.down_z = view.scale = 2.f * u::pt / u::m;
  auto relief = std::make_shared<game::MapRelief> ();
  relief->center = view.center;
  relief->period = view.period;
  relief->cell = 5.f * u::m;
  for (int i = 0; i < relief->side * relief->side; ++i)
    relief->heights[i] = (32 - i / relief->side) * 9.f * u::m;
  view.tilt (.62f * inclination[si::radian], relief);
  const auto place = view.pick (310.f * u::pt, 173.f * u::pt);
  const auto hit = view.project (place);
  MOPPE_CHECK_NEAR (points_value (hit.x), 310.f, .03f);
  MOPPE_CHECK_NEAR (points_value (hit.y), 173.f, .03f);
  view.center_on (place, 300.f * u::pt, 231.f * u::pt);
  const auto moved = view.project (place);
  MOPPE_CHECK_NEAR (points_value (moved.x), 300.f, .03f);
  MOPPE_CHECK_NEAR (points_value (moved.y), 231.f, .03f);
}

MOPPE_TEST (map_culling_preserves_the_phase_of_a_clipped_trail) {
  constexpr auto lap = 10000.f * u::m;
  const terrain::TerrainDomain domain (16, 16, lap / 16.f, lap / 16.f);
  const terrain::TrailNetwork trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };
  terrain::RoadNetwork roads;
  auto& road = roads.roads.emplace_back ();
  road.kind = terrain::Road::Kind::Footpath;
  road.tier = terrain::WayTier::Trail;
  for (int i = 0; i <= 20; ++i)
    road.points.push_back (plan_position (50.f * i, 500.f));
  game::MapViewTransform view {};
  view.center = plan_position (500, 500);
  view.period = plan_extent (lap, lap);
  view.span_x = view.span_z = 1000.f * u::m;
  view.screen_cx = view.screen_cy = 500.f * u::pt;
  view.right_x = view.down_z = view.scale = 1.f * u::pt / u::m;
  render::CurveList all, part;
  view.clip = render::CurveClip::rect (0, 0, 1000, 1000);
  game::MapPen {}.networks (all, view, {}, trails, roads, false, false);
  view.clip = render::CurveClip::circle (500, 500, 100);
  game::MapPen {}.networks (part, view, {}, trails, roads, false, false);
  MOPPE_CHECK (!part.empty () && part.size () < all.size () / 2);
  for (const auto& stroke : part.curves ()) {
    MOPPE_CHECK (stroke.style[1] > 0.f && stroke.style[3] > 0.f);
    MOPPE_CHECK (std::ranges::any_of (all.curves (), [&] (const auto& full) {
      return full.p01[0] == stroke.p01[0] && full.style[3] == stroke.style[3];
    }));
  }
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
  sheet.turn ();
  MOPPE_CHECK (sheet.expanded () && !sheet.open ());
  sheet.turn ();
  MOPPE_CHECK (!sheet.expanded () && !sheet.open ());
  sheet.show (game::MapSheet::View::Whole);
  sheet.turn ();
  MOPPE_CHECK (sheet.expanded () && !sheet.open ());
  sheet.show (game::MapSheet::View::Whole);

  const position_t ref = position (Vec3 (5000.0f, 0.0f, 5000.0f));
  const points_t w = 1280.0f * u::pt;
  const points_t h = 800.0f * u::pt;
  const auto [c0, span0] =
    sheet.active_region (plan_position (5000.0f * u::m, 5000.0f * u::m));
  MOPPE_CHECK (span0 == 10000.0f * u::m);
  (void)c0;

  // Zooming in around screen centre reduces the active region span.
  sheet.zoom_at (w * 0.5f, h * 0.5f, w, h, ref, 3.0f * wheel_travel[one]);
  const auto [c1, span1] =
    sheet.active_region (plan_position (5000.0f * u::m, 5000.0f * u::m));
  MOPPE_CHECK (span1 < 10000.0f * u::m);
  MOPPE_CHECK (span1 >= 500.0f * u::m);

  // Panning shifts the active center smoothly.
  sheet.drag_at (w * .5f, h * .5f, 80.f * u::pt, -40.f * u::pt, w, h, ref);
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

MOPPE_TEST (map_structures_clip_at_sheet_edge_without_centre_rejection) {
  game::MapViewTransform view;
  view.center = plan_position (1000, 1000);
  view.period = plan_extent (2000.f * u::m, 2000.f * u::m);
  view.span_x = view.span_z = 200.f * u::m;
  view.screen_cx = 220.f * u::pt;
  view.screen_cy = 230.f * u::pt;
  view.right_x = view.down_z = view.scale = 2.f * u::pt / u::m;
  view.clip = render::CurveClip::rect (20, 30, 420, 430);

  using Kind = game::MapStructures::Footprint::Kind;
  for (const auto kind : { Kind::Building,
                           Kind::Town,
                           Kind::Paving,
                           Kind::Pier,
                           Kind::Runway,
                           Kind::Platform,
                           Kind::Pad,
                           Kind::Helipad }) {
    game::MapStructures structures;
    // The centre is ten points off the page. Only the far edge is visible.
    structures.footprints.push_back ({
      .center = plan_position (895, 1000),
      .half_width = 12.f * u::m,
      .half_length = 12.f * u::m,
      .kind = kind,
    });
    render::DrawList dl;
    game::draw_map_structures (dl, view, &structures, {});
    if (kind == Kind::Paving) {
      MOPPE_CHECK (dl.vertices ().empty ());
      game::map_vec::draw_paving (dl, view, structures);
    }
    MOPPE_CHECK (!dl.vertices ().empty ());
    bool touches_frame = false;
    for (const auto& p : dl.vertices ()) {
      MOPPE_CHECK (p.px >= 20.f && p.px <= 36.f);
      MOPPE_CHECK (p.py >= 204.f && p.py <= 256.f);
      touches_frame |= p.px == 20.f;
    }
    MOPPE_CHECK (touches_frame);
  }
  game::MapStructures line;
  line.railway = { plan_position (1095, 1000), plan_position (1107, 1000) };
  render::DrawList dl;
  game::draw_map_structures (dl, view, &line, {});
  MOPPE_CHECK (!dl.vertices ().empty ());
  for (const auto& p : dl.vertices ())
    MOPPE_CHECK (p.px >= 410.f && p.px <= 420.f);
}

MOPPE_TEST (map_structures_keep_both_sides_of_an_overview_rail_crossing) {
  game::MapViewTransform view;
  view.center = plan_position (40000, 40000);
  view.period = plan_extent (80000.f * u::m, 80000.f * u::m);
  view.span_x = view.span_z = 80000.f * u::m;
  view.screen_cx = view.screen_cy = 200.f * u::pt;
  view.right_x = view.down_z = view.scale = 400.f * u::pt / view.span_x;
  view.clip = render::CurveClip::rect (0, 0, 400, 400);
  view.whole_world = true;
  game::MapStructures sites;
  for (int i = 0; i < 16; ++i)
    sites.railway.push_back (plan_position ((79950 + 12 * i) % 80000, 40000));
  // The town at the centre is smaller than a point at country scale.
  sites.footprints.push_back ({
    .center = view.center,
    .half_width = 6.f * u::m,
    .half_length = 5.f * u::m,
    .kind = game::MapStructures::Footprint::Kind::Town,
  });
  render::DrawList dl;
  game::draw_map_structures (dl, view, &sites, {});
  bool left = false, right = false;
  for (const auto& p : dl.vertices ()) {
    MOPPE_CHECK (p.px < 1.f || p.px > 399.f);
    left |= p.px == 0.f;
    right |= p.px == 400.f;
  }
  MOPPE_CHECK (left && right);
  // No triangle stretches across the whole country.
  for (std::size_t i = 0; i + 2 < dl.vertices ().size (); i += 3)
    for (const auto j : { 1, 2 })
      MOPPE_CHECK (std::abs (dl.vertices ()[i].px - dl.vertices ()[i + j].px) <
                   1.f);
}

MOPPE_TEST (map_railway_can_skip_kilometres_without_losing_a_crossing) {
  game::MapViewTransform view;
  view.center = plan_position (9950, 5000);
  view.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  view.span_x = view.span_z = 200.f * u::m;
  view.screen_cx = view.screen_cy = 200.f * u::pt;
  view.right_x = view.down_z = view.scale = 2.f * u::pt / u::m;
  view.clip = render::CurveClip::rect (0, 0, 400, 400);
  // The short and long cuts start on the same pair of rail markings.
  const auto track = [&] (render::DrawList& dl, int count) {
    game::MapStructures line;
    for (int i = -count; i <= count; ++i)
      line.railway.push_back (plan_position ((9950 + i * 12) % 10000, 5000));
    game::map_vec::draw_sites (dl, view, line);
  };
  render::DrawList local, distant;
  track (local, 16);
  track (distant, 368);
  MOPPE_CHECK (!local.vertices ().empty ());
  MOPPE_CHECK (local.vertices ().size () == distant.vertices ().size ());
  for (std::size_t i = 0; i < local.vertices ().size (); ++i) {
    MOPPE_CHECK (local.vertices ()[i].px == distant.vertices ()[i].px);
    MOPPE_CHECK (local.vertices ()[i].py == distant.vertices ()[i].py);
  }
}

MOPPE_TEST (map_structures_share_the_tilted_relief_and_wrap_across_the_seam) {
  game::MapViewTransform view;
  view.center = plan_position (9950, 5000);
  view.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  view.span_x = view.span_z = 200.f * u::m;
  view.screen_cx = view.screen_cy = 200.f * u::pt;
  view.right_x = view.down_z = view.scale = 2.f * u::pt / u::m;
  view.clip = render::CurveClip::rect (0, 0, 400, 400);
  auto relief = std::make_shared<game::MapRelief> ();
  relief->center = view.center;
  relief->period = view.period;
  relief->cell = 5.f * u::m;
  for (int i = 0; i < relief->side * relief->side; ++i)
    relief->heights[i] = (i / relief->side) * .75f * u::m;
  view.tilt (.62f * inclination[si::radian], relief);

  game::MapStructures structures;
  structures.footprints.push_back ({
    .center = plan_position (5, 5030),
    .half_width = 9.f * u::m,
    .half_length = 19.f * u::m,
  });
  render::DrawList dl;
  const auto check_corners = [&] (const game::MapViewTransform& camera) {
    for (int x : { 46, 64 })
      for (int z : { 11, 49 }) {
        const auto corner = camera.project (x * u::m, z * u::m);
        MOPPE_CHECK (std::ranges::any_of (dl.vertices (), [&] (const auto& p) {
          return std::abs (p.px - points_value (corner.x)) < .01f &&
                 std::abs (p.py - points_value (corner.y)) < .01f;
        }));
      }
  };
  game::draw_map_structures (dl, view, &structures, {});
  check_corners (view);

  // The navigator turns the same survey under a heading-up, tilted lens.
  // The paving and the building must still meet at the same four corners.
  auto nav = view;
  nav.navigator = true;
  nav.right_x = nav.down_z = .8f * nav.scale;
  nav.right_z = .6f * nav.scale;
  nav.down_x = -nav.right_z;
  dl.clear ();
  game::map_vec::draw_sites (dl, nav, structures);
  check_corners (nav);
  structures.footprints[0].kind = game::MapStructures::Footprint::Kind::Paving;
  dl.clear ();
  game::map_vec::draw_paving (dl, nav, structures);
  check_corners (nav);

  // This 12 m section appears longer than 13 m at the central scale.
  // It previously disappeared as the camera tilted towards the track.
  dl.clear ();
  structures.footprints.clear ();
  structures.railway = { plan_position (9994, 5075), plan_position (6, 5075) };
  const auto a = view.project (structures.railway[0]);
  const auto b = view.project (structures.railway[1]);
  MOPPE_CHECK (b.x - a.x > 13.f * u::m * view.scale);
  game::draw_map_structures (dl, view, &structures, {});
  MOPPE_CHECK (!dl.vertices ().empty ());
  for (const auto& p : dl.vertices ()) {
    MOPPE_CHECK (p.px >= points_value (a.x) - .01f);
    MOPPE_CHECK (p.px <= points_value (b.x) + .01f);
  }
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
  game::MapPen {}.networks (curves, view, rivers, trails, roads, false, true);
  MOPPE_CHECK (!curves.empty ());
  for (const render::BezierCurve& c : curves.curves ()) {
    const points_t span =
      hypot ((c.p2w[0] - c.p01[0]) * u::pt, (c.p2w[1] - c.p01[1]) * u::pt);
    MOPPE_CHECK (span < 120.0f * u::pt);
  }
}

MOPPE_TEST (map_crossing_keeps_the_highway_readable_above_tributaries) {
  constexpr auto lap = 80000.f * u::m;
  const terrain::TerrainDomain domain (16, 16, lap / 16.f, lap / 16.f);
  const terrain::TrailNetwork trails { .domain = domain,
                                       .use = terrain::TrailUseMap (domain) };
  terrain::RoadNetwork roads;
  auto& road = roads.roads.emplace_back ();
  road.kind = terrain::Road::Kind::Road;
  road.tier = terrain::WayTier::Highway;
  road.points = { plan_position (-300.f, 0.f), plan_position (300.f, 0.f) };
  terrain::RiverNetwork rivers;
  rivers.minimum_area = terrain::visible_river_minimum_area ();
  auto& reach = rivers.reaches.emplace_back ();
  reach.alignment.points = { { .place = plan_position (0.f, -300.f) },
                             { .place = plan_position (0.f, 300.f) } };
  game::MapViewTransform view {};
  view.period = plan_extent (lap, lap);
  view.screen_cx = view.screen_cy = 200.f * u::pt;
  const auto widest = [&] (const terrain::RiverNetwork& streams,
                           const terrain::RoadNetwork& ways) {
    render::CurveList curves;
    game::MapPen {}.networks (
      curves, view, streams, trails, ways, false, false);
    auto width = points_t {};
    for (const auto& stroke : curves.curves ())
      width = std::max (width, std::max (stroke.p2w[2], stroke.p2w[3]) * u::pt);
    return width;
  };
  for (auto span : { 1800.f * u::m, 11000.f * u::m })
    for (bool navigator : { false, true }) {
      view.navigator = navigator;
      view.span_x = view.span_z = span;
      view.right_x = view.down_z = view.scale = 400.f * u::pt / span;
      for (auto& point : reach.alignment.points)
        point.contributing_area = 2.f * rivers.minimum_area;
      const auto brook = widest (rivers, {});
      for (auto& point : reach.alignment.points)
        point.contributing_area = 4096.f * rivers.minimum_area;
      const auto river = widest (rivers, {});
      MOPPE_CHECK (brook > points_t {} && brook < river);
      MOPPE_CHECK (river < widest ({}, roads));
    }
}

MOPPE_TEST (map_bounds_preserve_local_curves_across_wraps) {
  const auto lap = 10000.f * u::m;
  const terrain::TerrainDomain domain (16, 16, lap / 16.f, lap / 16.f);
  terrain::TrailNetwork trails { .domain = domain,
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
  // The only visible part of the second trail block is the closing
  // segment, from the last point back to the first. The first block
  // also needs the point at the beginning of the second block.
  constexpr auto block = game::MapCurveBounds::block_size;
  auto& loop = trails.alignment.points;
  loop.assign (block + 1, plan_position (900.f, 900.f));
  loop.front () = plan_position (900.f, 0.f);
  loop.back () = plan_position (-900.f, 0.f);
  // One block entirely outside the small lens, one below the area
  // threshold even inside it. A short final block must still draw.
  auto small = rivers.reaches.front ();
  for (auto& p : small.alignment.points)
    p.contributing_area = 0.f * u::m2;
  const auto far = rivers.reaches.back ();
  rivers.reaches.insert (rivers.reaches.begin (), block, small);
  rivers.reaches.insert (rivers.reaches.begin (), block, far);
  game::MapCurveBounds bounds;
  bounds.build (rivers, roads, trails);
  game::MapPen pen;
  pen.reserve (bounds);
  game::MapViewTransform view {};
  view.period = plan_extent (lap, lap);
  view.span_x = view.span_z = 600.f * u::m;
  view.right_x = view.down_z = (300.f * u::pt) / view.span_x;
  MOPPE_CHECK (bounds.ways[1].outside (view));
  MOPPE_CHECK (bounds.reaches[1].outside (view));
  MOPPE_CHECK (bounds.river_blocks.size () == 3);
  MOPPE_CHECK (bounds.river_blocks.front ().outside (view));
  MOPPE_CHECK (bounds.river_blocks[1].peak_area == square_meters_t {});
  MOPPE_CHECK (bounds.trail_blocks.size () == 2);
  MOPPE_CHECK (!bounds.trail_blocks.back ().outside (view));
  MOPPE_CHECK (bounds.longest_line == loop.size ());
  for (const float x : { 0.f, 5000.f, 10010.f }) {
    view.center = plan_position (x, 0.f);
    render::CurveList all, local;
    game::MapPen {}.networks (all, view, rivers, trails, roads, false, false);
    pen.networks (local, view, rivers, trails, roads, false, false, bounds);
    MOPPE_CHECK (!all.empty ());
    MOPPE_CHECK (all.size () == local.size ());
    MOPPE_CHECK (std::memcmp (all.curves ().data (),
                              local.curves ().data (),
                              all.size () * sizeof (render::BezierCurve)) == 0);
  }
  // With the view centred on the other side, an exactly half-lap
  // segment can run outside either end of its raw bounding box.
  const game::MapCurveBounds::Box opposite {
    plan_position (5000, 0), plan_displacement (2500.f * u::m, 0.f * u::m)
  };
  MOPPE_CHECK (!opposite.outside (view));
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
  MOPPE_CHECK (sheet.route () == way);
  MapViewTransform view {};
  view.center = plan_position (500, 500);
  view.span_x = view.span_z = 1000.f * u::m;
  view.period = plan_extent (view.span_x, view.span_z);
  view.screen_cx = view.screen_cy = 500.f * u::pt;
  view.scale = view.right_x = view.down_z = 1.f * u::pt / u::m;
  view.whole_world = true;
  view.clip = render::CurveClip::rect (0, 0, 1000, 1000);
  render::CurveList curves;
  game::MapPen {}.route (curves, view, *sheet.route ());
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
  game::MapPen {}.route (curves, view, *sheet.route ());
  MOPPE_CHECK (curves.size () == 6);
  for (const auto& stroke : curves.curves ())
    MOPPE_CHECK (stroke.clip[3] < 0 && stroke.clip[2] == 100);
  sheet.set_waypoint (plan_position (5, 5));
  MOPPE_CHECK (!sheet.route ());
  sheet.set_route (way);
  sheet.clear_waypoint ();
  MOPPE_CHECK (!sheet.route () && !sheet.waypoint ());
}

MOPPE_TEST (wheel_zoom_composes_trackpad_ticks_and_limits_spikes) {
  constexpr auto tick = 1.f * wheel_travel[one];
  auto zoom = [] (platform::wheel_travel_t ticks) {
    return platform::wheel_zoom (ticks, .84f * scale_factor[one])
      .numerical_value_in (one);
  };
  MOPPE_CHECK_NEAR (
    zoom (.75f * tick) * zoom (.25f * tick), zoom (tick), 1e-6f);
  MOPPE_CHECK_NEAR (zoom (-4 * tick) * zoom (4 * tick), 1.f, 1e-6f);
  MOPPE_CHECK (zoom (100 * tick) == zoom (6 * tick));
  MOPPE_CHECK (zoom (-100 * tick) == zoom (-6 * tick));
  MOPPE_CHECK (zoom (std::numeric_limits<float>::quiet_NaN () * tick) == 1.f);
}

MOPPE_TEST (market_walk_ink_skips_the_country_sheet_and_crosses_the_seam) {
  using namespace game;
  MapViewTransform view {};
  view.center = plan_position (0, 500);
  view.span_x = view.span_z = 200.f * u::m;
  view.period = plan_extent (8000.f * u::m, 8000.f * u::m);
  view.screen_cx = view.screen_cy = 120.f * u::pt;
  view.scale = view.right_x = view.down_z = 1.f * u::pt / u::m;
  view.clip = render::CurveClip::circle (120, 120, 100);
  const std::array path { plan_position (7960, 510),
                          plan_position (10, 500),
                          plan_position (80, 440) };
  render::CurveList curves;
  MapPen pen;
  pen.footway (curves, view, {});
  MOPPE_CHECK (curves.size () == 0);
  pen.footway (curves, view, path);
  MOPPE_CHECK (curves.size () >= 2);
  for (const auto& stroke : curves.curves ()) {
    MOPPE_CHECK (stroke.clip[3] < 0 && stroke.clip[2] == 100);
    MOPPE_CHECK (stroke.style[1] > 9.f);
    MOPPE_CHECK (std::abs (stroke.p2w[0] - stroke.p01[0]) < 130.f);
  }
  curves.clear ();
  view.span_x = 8000.f * u::m;
  pen.footway (curves, view, path);
  MOPPE_CHECK (curves.size () == 0);
}
