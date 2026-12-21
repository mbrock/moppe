#include <moppe/game/generated_world.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/game/world_rasters.hh>
#include <moppe/game/world_survey.hh>
#include <moppe/terrain/river.hh>

#include <tests/test.hh>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <thread>
#include <type_traits>
#include <vector>

using namespace moppe;

namespace {
  moppe::terrain::WorldRecipe test_world_recipe (moppe::spatial_extent_t extent,
                                                 int resolution,
                                                 moppe::terrain::Seed seed) {
    using namespace moppe;
    using namespace moppe::terrain;
    return make_world_recipe (
      extent, resolution, seed, 50.0f * u::m, TerrainGenerationProfile::Fast);
  }

  void fill_test_terrain (moppe::map::SurfaceGeometry& surface) {
    for (int y = 0; y < static_cast<int> (surface.domain ().height ()); ++y)
      for (int x = 0; x < static_cast<int> (surface.domain ().width ()); ++x)
        spatial::get<terrain::surface_elevation> (
          surface[terrain::TerrainIndex { static_cast<std::size_t> (x),
                                          static_cast<std::size_t> (y) }]) =
          moppe::terrain::surface_elevation_point (
            (0.25f + 0.01f * static_cast<float> ((x + y) % 7)) * 650.0f *
            mp_units::si::metre);
  }

  // The build order the loading worker runs: evolve a surface, analyze its
  // water, then assemble the world from finished parts.
  std::unique_ptr<moppe::game::GeneratedWorld>
  build_test_world (const moppe::terrain::WorldRecipe& recipe,
                    const moppe::game::WorldParams& params,
                    const moppe::game::HydrologyProgress& progress = {},
                    bool extra_path = false) {
    using namespace moppe;
    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        recipe.resolution (), recipe.resolution (), recipe.extent ()));
    fill_test_terrain (surface);
    map::rebuild_geometry (surface);

    terrain::TrailNetwork trails {
      .domain = surface.domain (),
      .use = terrain::TrailUseMap (surface.domain ()),
    };
    trails.earthwork_delta.resize (surface.domain ().size (),
                                   0.0f * terrain::surface_elevation[u::m]);
    auto [roads, use] = game::form_world_roads (surface, recipe, trails);
    if (extra_path)
      roads.roads.push_back ({
        .kind = terrain::Road::Kind::Footpath,
        .points = { plan_position (10.0f * u::m, 20.0f * u::m),
                    plan_position (40.0f * u::m, 20.0f * u::m) },
        .tier = terrain::WayTier::Trail,
      });
    game::Hydrology hydrology =
      game::analyze_hydrology (surface, recipe, progress);
    auto [water, readings] =
      game::analyze_surface (surface, recipe, hydrology, use);
    const auto& [flood_f, lakes_c, drainage_g, rivers_n] = hydrology;
    terrain::RouteGraph route_graph = terrain::enrich_convivial_route_graph (
      surface.domain (),
      spatial::get<terrain::surface_elevation> (surface),
      flood_f,
      drainage_g,
      rivers_n,
      { .forest_cover = spatial::get<map::forest_cover> (readings),
        .mire = spatial::get<map::sphagnum_abundance> (readings),
        .wetness = spatial::get<terrain::soil_wetness> (readings) },
      roads,
      terrain::visible_river_minimum_area (),
      terrain::surface_elevation_point (recipe.water_datum ()),
      recipe.seed ().value ^ 0x5d1c0a7bU);
    game::ForestPlan forest = game::plan_global_forest (
      surface, readings, water, recipe.seed ().value ^ 0xa34c91e5U);
    return std::make_unique<game::GeneratedWorld> (params,
                                                   recipe,
                                                   std::move (surface),
                                                   std::move (hydrology),
                                                   std::move (water),
                                                   std::move (trails),
                                                   std::move (readings),
                                                   std::move (roads),
                                                   std::move (forest),
                                                   std::move (route_graph));
  }
}

MOPPE_TEST (generated_world_owns_a_complete_named_world) {
  using namespace moppe;
  using namespace moppe::terrain;

  const spatial_extent_t extent =
    spatial_extent_in_metres (Vec3 (640, 650, 640));
  game::WorldParams params;
  params.map_size = extent;
  params.resolution = 17;
  params.water_level = 50.0f * u::m;
  const WorldRecipe recipe = test_world_recipe (extent, 17, Seed { 42 });

  std::vector<game::HydrologyStage> stages;
  const std::unique_ptr<game::GeneratedWorld> world =
    build_test_world (recipe, params, [&stages] (game::HydrologyStage stage) {
      stages.push_back (stage);
    });

  MOPPE_CHECK (world->recipe ().seed () == Seed { 42 });
  MOPPE_CHECK (world->params ().water_level == 50.0f * u::m);
  MOPPE_CHECK (world->surface ().domain ().width () == 17);
  MOPPE_CHECK (stages.size () == 5);
  const auto& [standing_water, lakes, drainage, rivers] = world->hydrology ();
  MOPPE_CHECK (standing_water.width () == 17);
  MOPPE_CHECK (lakes.cell_count () == 17 * 17);
  MOPPE_CHECK (drainage.receiver.size () == 17 * 17);
  MOPPE_CHECK (rivers.body_traversed.size () == lakes.domain ().size ());
  MOPPE_CHECK (world->water_surface ().size () == 17 * 17);
  MOPPE_CHECK (world->readings ().size () == 17 * 17);
  MOPPE_CHECK (world->trails ().domain == world->surface ().domain ());
  MOPPE_CHECK (world->forest ().period ==
               spatial_extent_in_metres (Vec3 (640, 0, 640)));
}

MOPPE_TEST (generated_world_handoffs_move_the_owner_not_the_world) {
  using namespace moppe;
  using namespace moppe::terrain;

  static_assert (!std::is_move_constructible_v<game::GeneratedWorld>);
  static_assert (!std::is_move_assignable_v<game::GeneratedWorld>);

  const spatial_extent_t extent =
    spatial_extent_in_metres (Vec3 (640, 650, 640));
  game::WorldParams params;
  params.map_size = extent;
  params.resolution = 17;
  params.water_level = 50.0f * u::m;
  auto completed =
    build_test_world (test_world_recipe (extent, 17, Seed { 72 }), params);
  const game::GeneratedWorld* address = completed.get ();

  std::unique_ptr<game::GeneratedWorld> active = std::move (completed);

  MOPPE_CHECK (!completed);
  MOPPE_CHECK (active.get () == address);
  MOPPE_CHECK (active->recipe ().seed () == Seed { 72 });
}

MOPPE_TEST (companions_need_matching_trails_even_on_identical_ground) {
  const auto recipe = test_world_recipe (
    spatial_extent_in_metres (Vec3 (640, 650, 640)), 17, terrain::Seed { 91 });
  const auto first = build_test_world (recipe, {});
  const auto other = build_test_world (recipe, {}, {}, true);
  MOPPE_CHECK (spatial::get<terrain::surface_elevation> (first->surface ()) ==
               spatial::get<terrain::surface_elevation> (other->surface ()));
  MOPPE_CHECK (first->world_tag () != other->world_tag ());
}

MOPPE_TEST (surveyed_roads_rebuild_the_same_ground_and_reject_wrong_land) {
  using namespace moppe::terrain;
  std::random_device random;
  const auto file = std::filesystem::temp_directory_path () /
                    ("moppe-" + std::to_string (random ()) + ".arrows.routes");
  const auto path = file.string ();
  constexpr int n = 96;
  const auto extent = spatial_extent_in_metres (Vec3 (20000, 650, 20000));
  const auto recipe = test_world_recipe (extent, n, Seed { 123 });
  const TerrainDomain domain (n, n, extent);
  map::SurfaceGeometry surface (domain);
  fill_test_terrain (surface);
  map::rebuild_geometry (surface);
  MOPPE_CHECK (!game::try_load_route_survey (path, recipe, surface));
  const auto original = game::survey_routes (surface, recipe);
  game::save_route_survey (path, recipe, surface, original);
  const auto other_seed = test_world_recipe (extent, n, Seed { 124 });
  MOPPE_CHECK (!game::try_load_route_survey (path, other_seed, surface));
  auto& elevations = spatial::get<surface_elevation> (surface);
  const auto first = elevations.front ();
  elevations.front () = surface_elevation_point (5.0f * u::m);
  MOPPE_CHECK (!game::try_load_route_survey (path, recipe, surface));
  elevations.front () = first;
  game::SurfaceBuildCache cached;
  cached.survey = game::try_load_route_survey (path, recipe, surface);
  MOPPE_CHECK (cached.survey.has_value ());
  MOPPE_CHECK (cached.survey->routes.places == original.routes.places);
  MOPPE_CHECK (cached.survey->routes.nodes == original.routes.nodes);
  MOPPE_CHECK (cached.survey->routes.ways == original.routes.ways);
  MOPPE_CHECK (cached.survey->routes.incident == original.routes.incident);
  MOPPE_CHECK (cached.survey->trail.circuit == original.trail.circuit);
  MOPPE_CHECK (cached.survey->alignment == original.alignment);

  std::fstream corrupt (path, std::ios::binary | std::ios::in | std::ios::out);
  corrupt.seekg (48);
  const int byte = corrupt.get ();
  corrupt.seekp (48);
  corrupt.put (static_cast<char> (byte ^ 1));
  corrupt.close ();
  MOPPE_CHECK (!game::try_load_route_survey (path, recipe, surface));
  game::save_route_survey (path, recipe, surface, original);
  std::filesystem::resize_file (file, 20);
  MOPPE_CHECK (!game::try_load_route_survey (path, recipe, surface));
  std::filesystem::remove (file);

  map::SurfaceGeometry fresh (domain);
  fill_test_terrain (fresh);
  map::rebuild_geometry (fresh);
  game::SurfaceBuildCache live;
  const auto trails = game::analyze_world_trails (surface, recipe, &cached);
  const auto planned = game::analyze_world_trails (fresh, recipe, &live);
  MOPPE_CHECK (trails.alignment == planned.alignment);
  if (wants_convivial_route_graph (domain)) {
    const auto [roads, use] =
      game::form_world_roads (surface, recipe, trails, &cached);
    MOPPE_CHECK (!cached.survey);
    const auto [expected, expected_use] =
      game::form_world_roads (fresh, recipe, planned, &live);
    MOPPE_CHECK (!roads.roads.empty ());
    MOPPE_CHECK (roads == expected);
    MOPPE_CHECK (spatial::get<map::trail_influence> (use) ==
                 spatial::get<map::trail_influence> (expected_use));
    MOPPE_CHECK (spatial::get<surface_elevation> (surface) ==
                 spatial::get<surface_elevation> (fresh));
  }
}

MOPPE_TEST (finished_world_cache_round_trips_every_owned_artifact) {
  using namespace moppe;
  using namespace moppe::terrain;

  const std::filesystem::path cache =
    std::filesystem::temp_directory_path () / "moppe-world-cache-test.world";
  std::filesystem::remove_all (cache);
  const spatial_extent_t extent =
    spatial_extent_in_metres (Vec3 (640, 650, 640));
  const WorldRecipe recipe = test_world_recipe (extent, 17, Seed { 91 });
  const std::unique_ptr<game::GeneratedWorld> written =
    build_test_world (recipe, game::WorldParams {});
  game::save_world_cache (*written, cache.string ());
  const auto identity = game::read_world_cache_identity (cache.string ());
  MOPPE_CHECK (identity && identity->extent == recipe.extent ());
  std::ofstream (cache / "old-marker") << "old";
  game::save_world_cache (*written, cache.string ());
  MOPPE_CHECK (!std::filesystem::exists (cache / "old-marker"));
  std::filesystem::remove (cache / "topology.bin");
  MOPPE_CHECK (!game::try_load_world_cache (
    game::WorldParams {}, recipe, cache.string ()));
  game::save_world_cache (*written, cache.string ());
  MOPPE_CHECK (game::try_load_world_cache (
                 game::WorldParams {}, recipe, cache.string ()) != nullptr);

  std::exception_ptr failure[2];
  auto save = [&] (int index) {
    try {
      game::save_world_cache (*written, cache.string ());
    } catch (...) {
      failure[index] = std::current_exception ();
    }
  };
  std::thread first (save, 0);
  std::thread second (save, 1);
  first.join ();
  second.join ();
  MOPPE_CHECK (!failure[0] && !failure[1]);

  const std::unique_ptr<game::GeneratedWorld> restored =
    game::try_load_world_cache (game::WorldParams {}, recipe, cache.string ());
  MOPPE_CHECK (restored != nullptr);
  MOPPE_CHECK (restored->surface ().size () == written->surface ().size ());
  MOPPE_CHECK (restored->readings ().size () == written->readings ().size ());
  MOPPE_CHECK (restored->water_surface ().size () ==
               written->water_surface ().size ());
  MOPPE_CHECK (restored->roads () == written->roads ());
  MOPPE_CHECK (restored->route_graph ().places.size () ==
               written->route_graph ().places.size ());
  MOPPE_CHECK (restored->route_graph ().ways.size () ==
               written->route_graph ().ways.size ());
  MOPPE_CHECK (std::filesystem::is_regular_file (cache / "route-graph.bin"));
  MOPPE_CHECK (restored->forest ().period == written->forest ().period);
  MOPPE_CHECK (restored->forest ().sites.size () ==
               written->forest ().sites.size ());
  MOPPE_CHECK (std::filesystem::is_regular_file (cache / "forest-plan.bin"));

  const WorldRecipe other_seed = test_world_recipe (extent, 17, Seed { 92 });
  MOPPE_CHECK (!game::try_load_world_cache (
    game::WorldParams {}, other_seed, cache.string ()));
  const WorldRecipe other_uplift =
    make_world_recipe (extent,
                       17,
                       Seed { 91 },
                       50.0f * u::m,
                       TerrainGenerationProfile::Fast,
                       750000.0f * moppe::astronomy::Julian_year);
  MOPPE_CHECK (!game::try_load_world_cache (
    game::WorldParams {}, other_uplift, cache.string ()));
  const WorldRecipe other_channel_scale =
    make_world_recipe (extent,
                       17,
                       Seed { 91 },
                       50.0f * u::m,
                       TerrainGenerationProfile::Fast,
                       std::nullopt,
                       1200.0f * u::m * u::m);
  MOPPE_CHECK (!game::try_load_world_cache (
    game::WorldParams {}, other_channel_scale, cache.string ()));
  const WorldRecipe other_hillslope =
    make_world_recipe (extent,
                       17,
                       Seed { 91 },
                       50.0f * u::m,
                       TerrainGenerationProfile::Fast,
                       std::nullopt,
                       std::nullopt,
                       std::nullopt,
                       0.8f * proportion[mp_units::one],
                       4.0f * proportion[mp_units::one]);
  MOPPE_CHECK (!game::try_load_world_cache (
    game::WorldParams {}, other_hillslope, cache.string ()));
  std::filesystem::remove_all (cache);
}

MOPPE_TEST (base_relief_publishes_only_complete_identical_strips) {
  namespace fs = std::filesystem;
  const auto file = fs::temp_directory_path () / "moppe-relief-strips.bin";
  fs::remove (file);
  game::WorldParams params;
  params.map_size = spatial_extent_in_metres (Vec3 (640, 650, 640));
  params.resolution = 33;
  params.water_level = 50.0f * u::m;
  const auto recipe = test_world_recipe (
    params.map_size, params.resolution, terrain::Seed { 42 });
  const auto world = build_test_world (recipe, params);
  const auto reference = game::paint_relief_map (
    world->surface (),
    world->readings (),
    world->water_surface (),
    world->rivers (),
    world->trails (),
    world->roads (),
    terrain::surface_elevation_point (world->params ().water_level),
    params.resolution * 2,
    nullptr,
    { .include_vectors = false, .include_grid = false });
  const game::RasterFiles files { .cache = file.string () };
  {
    game::BaseRelief abandoned (*world, files);
    MOPPE_CHECK (!abandoned.paint_rows (1));
  }
  MOPPE_CHECK (!fs::exists (file));

  for (int step : { 1, 17, 32, reference.size }) {
    game::BaseRelief painter (*world, files);
    int completed = 0;
    for (;;) {
      const auto chart = painter.paint_rows (step);
      completed = std::min (completed + step, reference.size);
      MOPPE_CHECK (painter.progress () == static_cast<float> (completed) /
                                            reference.size * proportion[one]);
      if (completed < reference.size) {
        MOPPE_CHECK (!chart);
        MOPPE_CHECK (!fs::exists (file));
        continue;
      }
      MOPPE_CHECK (chart && chart->rgba == reference.rgba);
      MOPPE_CHECK (chart->summits.size () == reference.summits.size ());
      MOPPE_CHECK (chart->highest_above_sea == reference.highest_above_sea);
      MOPPE_CHECK (chart->contour_interval == reference.contour_interval);
      break;
    }
    game::BaseRelief cached (*world, files);
    const auto hit = cached.paint_rows (1);
    MOPPE_CHECK (hit && hit->rgba == reference.rgba);
    MOPPE_CHECK (cached.progress () == 1.f * proportion[one]);
    MOPPE_CHECK (fs::remove (file));
  }
}

MOPPE_TEST (world_cache_cleanup_retires_only_old_default_worlds) {
  namespace fs = std::filesystem;
  const auto recipe = test_world_recipe (
    spatial_extent_in_metres (Vec3 (640, 650, 640)), 17, terrain::Seed { 91 });
  const auto current = game::world_cache_name (recipe, {});
  const std::string prefix = "world-default-v";
  const auto dash = current.find ('-', prefix.size ());
  const auto version = std::stoi (current.substr (prefix.size ()));
  const auto old =
    prefix + std::to_string (version - 1) + current.substr (dash);
  const auto newer =
    prefix + std::to_string (version + 1) + current.substr (dash);
  const auto root = fs::temp_directory_path () / "moppe-prune-test";
  MOPPE_CHECK (fs::create_directory (root));
  const std::vector<std::string> keep { current,
                                        current + ".gpu-v2",
                                        newer,
                                        "world-key-test-v1-fast.world",
                                        "world-default-v1bad-fast.world",
                                        "world-default-v1-notes" };
  const auto make_world = [&] (const std::string& name) {
    fs::create_directory (root / name);
    std::ofstream (root / name / "topology.bin") << "test";
  };
  for (const auto& name : keep)
    make_world (name);
  make_world (old);
  make_world (old + ".gpu-v2");
  make_world (old + ".gpu-v2.noglacial.nochannels");
  make_world (old + ".backup");
  fs::create_directory (root / (old + ".metal-v2"));
  fs::create_directory (root / (old + ".partial"));
  std::ofstream (root / "world-seed-play-4096.txt") << "123";

  for (const auto& entry : fs::directory_iterator (root))
    game::prune_default_world_cache (entry);
  for (const auto& name : keep)
    MOPPE_CHECK (fs::exists (root / name / "topology.bin"));
  MOPPE_CHECK (!fs::exists (root / old));
  MOPPE_CHECK (!fs::exists (root / (old + ".gpu-v2")));
  MOPPE_CHECK (!fs::exists (root / (old + ".gpu-v2.noglacial.nochannels")));
  MOPPE_CHECK (fs::exists (root / (old + ".backup")));
  MOPPE_CHECK (fs::exists (root / (old + ".metal-v2")));
  MOPPE_CHECK (fs::exists (root / (old + ".partial")));
  MOPPE_CHECK (fs::exists (root / "world-seed-play-4096.txt"));
  fs::remove_all (root);
}

MOPPE_TEST (world_cache_names_are_stable_and_recipe_specific) {
  using namespace moppe;
  using namespace moppe::terrain;

  const spatial_extent_t extent =
    spatial_extent_in_metres (Vec3 (640, 650, 640));
  const WorldRecipe first = test_world_recipe (extent, 17, Seed { 91 });
  const WorldRecipe second = test_world_recipe (extent, 17, Seed { 92 });
  const WorldRecipe other_uplift =
    make_world_recipe (extent,
                       17,
                       Seed { 91 },
                       50.0f * u::m,
                       TerrainGenerationProfile::Fast,
                       750000.0f * moppe::astronomy::Julian_year);
  const WorldRecipe other_channel_scale =
    make_world_recipe (extent,
                       17,
                       Seed { 91 },
                       50.0f * u::m,
                       TerrainGenerationProfile::Fast,
                       std::nullopt,
                       1200.0f * u::m * u::m);
  const WorldRecipe other_hillslope =
    make_world_recipe (extent,
                       17,
                       Seed { 91 },
                       50.0f * u::m,
                       TerrainGenerationProfile::Fast,
                       std::nullopt,
                       std::nullopt,
                       std::nullopt,
                       0.8f * proportion[mp_units::one],
                       4.0f * proportion[mp_units::one]);
  const game::WorldCacheConfig automatic;
  const std::string automatic_path = game::world_cache_name (first, automatic);
  MOPPE_CHECK (automatic_path.find ("world-default-") != std::string::npos);
  MOPPE_CHECK (automatic_path != game::world_cache_name (second, automatic));
  MOPPE_CHECK (automatic_path !=
               game::world_cache_name (other_uplift, automatic));
  MOPPE_CHECK (automatic_path !=
               game::world_cache_name (other_channel_scale, automatic));
  MOPPE_CHECK (automatic_path !=
               game::world_cache_name (other_hillslope, automatic));

  game::WorldCacheConfig named { .key = "terrain-tuning" };
  const std::string first_path = game::world_cache_name (first, named);
  const std::string second_path = game::world_cache_name (second, named);
  MOPPE_CHECK (first_path.find ("world-key-terrain-tuning-") !=
               std::string::npos);
  MOPPE_CHECK (first_path != second_path);

  named.mode = game::WorldCacheMode::Disabled;
  MOPPE_CHECK (game::world_cache_name (first, named).empty ());
}

MOPPE_TEST (runtime_ground_matches_dense_queries_across_the_world_seam) {
  using namespace moppe::terrain;
  const auto extent = spatial_extent_in_metres (Vec3 (640, 650, 640));
  auto world = build_test_world (test_world_recipe (extent, 17, Seed { 8 }),
                                 game::WorldParams {});
  const std::array sites { position (Vec3 (31.1f, 0, 91.f)),
                           position (Vec3 (-4.5f, 0, 638.f)),
                           position (Vec3 (1287.8f, 0, -3.f)) };
  std::vector<map::SurfaceNormal> normals;
  std::vector<map::TrailInfluence> trail;
  std::vector<map::ForestCover> pasture;
  for (const auto& at : sites) {
    normals.push_back (spatial::sample<terrain_normal> (world->surface (), at));
    trail.push_back (world->reading<map::trail_influence> (at));
    pasture.push_back (world->reading<map::forest_cover> (at));
  }
  const auto* heights =
    spatial::get<surface_elevation> (world->surface ()).data ();
  const auto water_bodies = world->lake_census ().domain ().size ();
  world->enter_play ();
  world->enter_play ();
  MOPPE_CHECK (spatial::get<surface_elevation> (world->surface ()).data () ==
               heights);
  MOPPE_CHECK (spatial::get<terrain_normal> (world->surface ()).empty ());
  MOPPE_CHECK (world->water_bodies ().size () == water_bodies);
  for (size_t i = 0; i < sites.size (); ++i) {
    const auto normal = map::ground_normal_at (world->surface (), sites[i]);
    MOPPE_CHECK (length ((normal - normals[i]).numerical_value_in (one)) <
                 0.0001f);
    MOPPE_CHECK (
      std::abs ((world->reading<map::trail_influence> (sites[i]) - trail[i])
                  .numerical_value_in (one)) <= 0.5f / 255.f + 1e-6f);
    MOPPE_CHECK (
      std::abs ((world->reading<map::forest_cover> (sites[i]) - pasture[i])
                  .numerical_value_in (one)) <= 0.5f / 255.f + 1e-6f);
  }
}

MOPPE_TEST (runtime_water_preserves_banks_waves_and_vertical_current) {
  using namespace moppe::terrain;
  const TerrainDomain domain (13, 7);
  std::vector<SurfaceElevation> bed (domain.size (),
                                     surface_elevation_point (20.f * u::m));
  WaterSheets sheets (domain);
  auto& levels = spatial::get<surface_elevation> (sheets);
  levels.assign (bed.begin (), bed.end ());
  for (size_t i : { 0u, 63u, 64u, 90u }) {
    levels[i] = surface_elevation_point ((i % 2 ? 19.f : 24.f) * u::m);
    spatial::get<wave_amplitude> (sheets)[i] = 0.7f * wave_amplitude[one];
    spatial::get<water_velocity> (sheets)[i] =
      Vec3 (0.4f, -1.2f, 3.f) * water_velocity[u::m / u::s];
  }
  const RuntimeWater compact (sheets, bed);
  for (int z = -1; z <= 7; ++z)
    for (int x = -1; x <= 13; ++x) {
      const auto at = position (Vec3 (x + 0.375f, 0, z + 0.75f));
      MOPPE_CHECK (compact.sample<surface_elevation> (at) ==
                   spatial::sample<surface_elevation> (sheets, at));
      MOPPE_CHECK (compact.sample<wave_amplitude> (at) ==
                   spatial::sample<wave_amplitude> (sheets, at));
      const auto difference = compact.sample<water_velocity> (at) -
                              spatial::sample<water_velocity> (sheets, at);
      MOPPE_CHECK (length2 (difference.numerical_value_in (u::m / u::s)) == 0);
    }
}

MOPPE_TEST (packed_cover_reconstructs_all_bit_widths_and_edge_tiles) {
  const terrain::TerrainDomain d (75, 11);
  std::vector<map::SurfaceMoisture> moisture (d.size ());
  for (size_t z = 0; z < d.height (); ++z)
    for (size_t x = 0; x < d.width (); ++x) {
      const unsigned bits = (x / 8) % 9;
      const unsigned mask = (1u << bits) - 1;
      const unsigned offset = (255 - mask) / 2;
      const unsigned value =
        offset + ((x % 8 == 7 ? mask : 23 * x + 31 * z) & mask);
      moisture[z * d.width () + x] = value / 255.f * map::surface_moisture[one];
    }
  game::CoverGrid grid;
  grid.assign (d, moisture);
  for (size_t z = 0; z < d.height (); ++z)
    for (size_t x = 0; x < d.width (); ++x)
      MOPPE_CHECK (
        grid.at ({ x, z }) ==
        std::lround (255.f *
                     moisture[z * d.width () + x].numerical_value_in (one)));
  std::ranges::fill (moisture, .4f * map::surface_moisture[one]);
  grid.assign (d, moisture);
  MOPPE_CHECK (grid.storage_bytes () < d.size () / 4);
  MOPPE_CHECK (grid.at ({ 74, 10 }) == 102);
}

MOPPE_TEST (world_cache_play_load_trim_and_take_forest_plan) {
  using namespace moppe::terrain;
  const auto extent = spatial_extent_in_metres (Vec3 (640, 650, 640));
  game::WorldParams params;
  params.map_size = extent;
  params.resolution = 17;
  params.water_level = 50.0f * u::m;
  const WorldRecipe recipe = test_world_recipe (extent, 17, Seed { 77 });

  std::unique_ptr<game::GeneratedWorld> fresh =
    build_test_world (recipe, params);
  const std::filesystem::path dir =
    std::filesystem::temp_directory_path () / "moppe-play-cache-test";
  std::filesystem::remove_all (dir);
  game::save_world_cache (*fresh, dir.string ());

  // Freshly built worlds trimmed for play drop generation-only columns while
  // keeping elevations, water, play readings, and world identity intact.
  const std::uint32_t expected_tag = fresh->world_tag ();
  const std::size_t expected_bodies = fresh->water_bodies ().size ();
  const std::size_t expected_forest_sites = fresh->forest ().sites.size ();
  const auto probe = position (Vec3 (120.5f, 0.0f, 340.25f));
  const auto expected_moisture = fresh->reading<map::surface_moisture> (probe);
  const auto expected_trail = fresh->reading<map::trail_influence> (probe);

  fresh->trim_for_play ();
  bool threw = false;
  try {
    (void)fresh->hydrology ();
  } catch (const std::bad_optional_access&) {
    threw = true;
  }
  MOPPE_CHECK (threw);
  MOPPE_CHECK (
    spatial::get<terrain::sediment_thickness> (fresh->surface ()).empty ());
  MOPPE_CHECK (
    spatial::get<terrain::soil_wetness> (fresh->readings ()).empty ());
  MOPPE_CHECK (fresh->trails ().earthwork_delta.empty ());
  MOPPE_CHECK (fresh->world_tag () == expected_tag);
  MOPPE_CHECK (fresh->water_bodies ().size () == expected_bodies);

  // Loading the saved cache in Play mode skips generation-only flood,
  // drainage, trail-use, sediment, and forest-planting columns while keeping
  // water bodies, forest plan, and play readings intact until
  // enter_play_fields() / take_forest_plan().
  game::WorldSurvey preview (recipe);
  game::SurveyImage image;
  std::unique_ptr<game::GeneratedWorld> play = game::try_load_world_cache (
    params,
    recipe,
    dir.string (),
    game::WorldCacheLoadMode::Play,
    [&] (const map::SurfaceGeometry& s) { image = preview.surface (s); });
  MOPPE_CHECK (play != nullptr);
  MOPPE_CHECK (image && image->source == game::SurveyMap::Source::surface);
  MOPPE_CHECK (std::ranges::equal (
    image->heights, preview.surface (play->surface ())->heights));
  MOPPE_CHECK (
    spatial::get<terrain::surface_elevation> (play->standing_water ().surface)
      .empty ());
  MOPPE_CHECK (play->drainage ().receiver.empty ());
  MOPPE_CHECK (
    spatial::get<map::trail_influence> (play->trails ().use).empty ());
  MOPPE_CHECK (
    spatial::get<terrain::sediment_thickness> (play->surface ()).empty ());
  MOPPE_CHECK (
    spatial::get<terrain::soil_wetness> (play->readings ()).empty ());
  MOPPE_CHECK (play->world_tag () == expected_tag);
  MOPPE_CHECK (play->water_bodies ().size () == expected_bodies);
  // Play mode streams trees per tile from PlayFields instead of loading a
  // monolithic forest-plan.bin.
  MOPPE_CHECK (play->forest ().sites.empty ());
  MOPPE_CHECK (play->forest ().period ==
               spatial_extent_in_metres (Vec3 (640, 0, 640)));
  MOPPE_CHECK_NEAR (
    (play->reading<map::surface_moisture> (probe) - expected_moisture)
      .numerical_value_in (one),
    0.0f,
    1e-5f);

  play->enter_play_fields ();
  MOPPE_CHECK (
    spatial::get<terrain::terrain_normal> (play->surface ()).empty ());
  MOPPE_CHECK (
    std::abs ((play->reading<map::trail_influence> (probe) - expected_trail)
                .numerical_value_in (one)) <= 0.5f / 255.f + 1e-6f);

  const game::ForestPlan moved = fresh->take_forest_plan ();
  MOPPE_CHECK (moved.sites.size () == expected_forest_sites);
  MOPPE_CHECK (moved.period == spatial_extent_in_metres (Vec3 (640, 0, 640)));
  MOPPE_CHECK (fresh->forest ().sites.empty ());
  MOPPE_CHECK (fresh->forest ().period == moved.period);

  // A corrupted route-graph period (< 0 or NaN) fails cache validation cleanly.
  {
    std::fstream rg (dir / "route-graph.bin",
                     std::ios::binary | std::ios::in | std::ios::out);
    MOPPE_CHECK (static_cast<bool> (rg));
    const meters_t bad_period = -10.0f * u::m;
    const auto raw_period = meters_value (bad_period);
    rg.seekp (8);
    rg.write (reinterpret_cast<const char*> (&raw_period), sizeof raw_period);
  }
  MOPPE_CHECK (!game::try_load_world_cache (
    params, recipe, dir.string (), game::WorldCacheLoadMode::Play));

  std::filesystem::remove_all (dir);
}

MOPPE_TEST (finished_world_cache_round_trips_road_tunnels) {
  using namespace moppe;
  using namespace moppe::terrain;

  const std::filesystem::path cache =
    std::filesystem::temp_directory_path () / "moppe-world-cache-tunnels.world";
  std::filesystem::remove_all (cache);
  const spatial_extent_t extent =
    spatial_extent_in_metres (Vec3 (640, 650, 640));
  const WorldRecipe recipe = test_world_recipe (extent, 17, Seed { 97 });
  map::SurfaceGeometry surface (
    TerrainDomain (recipe.resolution (), recipe.resolution (), extent));
  fill_test_terrain (surface);
  map::rebuild_geometry (surface);
  TrailNetwork trails {
    .domain = surface.domain (),
    .use = TrailUseMap (surface.domain ()),
  };
  trails.earthwork_delta.resize (surface.domain ().size (),
                                 0.0f * terrain::surface_elevation[u::m]);
  auto [roads, use] = game::form_world_roads (surface, recipe, trails);
  Road bore {
    .kind = Road::Kind::Road,
    .points = { plan_position (60.f, 200.f),
                plan_position (120.f, 200.f),
                plan_position (240.f, 200.f),
                plan_position (300.f, 200.f) },
    .heights = { surface_elevation_point (170.f * u::m),
                 surface_elevation_point (170.f * u::m),
                 surface_elevation_point (170.f * u::m),
                 surface_elevation_point (170.f * u::m) },
    .tunnels = { RoadTunnel { .first = 1, .last = 2 } },
    .tier = WayTier::Highway,
  };
  roads.roads.push_back (bore);
  game::Hydrology hydrology = game::analyze_hydrology (surface, recipe, {});
  auto [water, readings] =
    game::analyze_surface (surface, recipe, hydrology, use);
  const auto& [flood_f, lakes_c, drainage_g, rivers_n] = hydrology;
  RouteGraph route_graph = enrich_convivial_route_graph (
    surface.domain (),
    spatial::get<surface_elevation> (surface),
    flood_f,
    drainage_g,
    rivers_n,
    { .forest_cover = spatial::get<map::forest_cover> (readings),
      .mire = spatial::get<map::sphagnum_abundance> (readings),
      .wetness = spatial::get<soil_wetness> (readings) },
    roads,
    visible_river_minimum_area (),
    surface_elevation_point (recipe.water_datum ()),
    recipe.seed ().value ^ 0x5d1c0a7bU);
  game::ForestPlan forest = game::plan_global_forest (
    surface, readings, water, recipe.seed ().value ^ 0xa34c91e5U);
  game::GeneratedWorld written (game::WorldParams {},
                                recipe,
                                std::move (surface),
                                std::move (hydrology),
                                std::move (water),
                                std::move (trails),
                                std::move (readings),
                                std::move (roads),
                                std::move (forest),
                                std::move (route_graph));
  game::save_world_cache (written, cache.string ());
  const auto restored =
    game::try_load_world_cache (game::WorldParams {}, recipe, cache.string ());
  MOPPE_CHECK (restored != nullptr);
  MOPPE_CHECK (restored->roads () == written.roads ());
  MOPPE_CHECK (!restored->roads ().roads.empty ());
  MOPPE_CHECK (restored->roads ().roads.back ().tunnels == bore.tunnels);
  MOPPE_CHECK (restored->road_surface ().has_tunnels ());
  std::filesystem::remove_all (cache);
}
