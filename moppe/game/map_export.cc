// Headless high-resolution shaded topographic map exporter.
// Loads a cached Moppe world (or generates it) and writes a lossless P6 PPM
// image plus optional JSON cartographic metadata (summits, Swedish place names,
// elevation range, contour interval) for whole worlds or zoomed regions.

#include <moppe/game/forest.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/land.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/map/surface.hh>
#include <moppe/terrain/world_recipe.hh>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
  using namespace moppe;
  using namespace moppe::terrain;

  struct Options {
    std::filesystem::path out_ppm;
    std::filesystem::path meta_json;
    std::filesystem::path cache_dir;
    std::filesystem::path explicit_cache;
    meters_t world_size = 10000.0f * u::m;
    int resolution = 4096;
    std::uint32_t seed = 123;
    TerrainGenerationProfile profile = TerrainGenerationProfile::Play;
    int image_size = 4096;
    bool has_region = false;
    plan_position_t region_center = plan_position (0.0f, 0.0f);
    meters_t region_span = 0.0f * u::m;
  };

  std::filesystem::path default_cache_dir () {
#ifdef __APPLE__
    if (const char* home = std::getenv ("HOME"); home && *home)
      return std::filesystem::path (home) / "Library" / "Caches" / "Moppe";
#else
    if (const char* xdg = std::getenv ("XDG_CACHE_HOME"); xdg && *xdg)
      return std::filesystem::path (xdg) / "moppe";
    if (const char* home = std::getenv ("HOME"); home && *home)
      return std::filesystem::path (home) / ".cache" / "moppe";
#endif
    return std::filesystem::temp_directory_path () / "moppe-cache";
  }

  TerrainGenerationProfile parse_profile (std::string_view text) {
    if (text == "smoke")
      return TerrainGenerationProfile::Smoke;
    if (text == "fast")
      return TerrainGenerationProfile::Fast;
    if (text == "play")
      return TerrainGenerationProfile::Play;
    if (text == "research")
      return TerrainGenerationProfile::Research;
    throw std::invalid_argument (
      "profile must be smoke, fast, play, or research");
  }

  std::string json_escape (std::string_view s) {
    std::string out;
    out.reserve (s.size () + 4);
    for (const char c : s) {
      if (c == '"' || c == '\\')
        out.push_back ('\\');
      out.push_back (c);
    }
    return out;
  }

  const char* place_kind_name (RoadPlace::Kind kind) {
    switch (kind) {
    case RoadPlace::Kind::Trailhead:
      return "trailhead";
    case RoadPlace::Kind::Landing:
      return "landing";
    case RoadPlace::Kind::LakeOutlet:
      return "outlet";
    case RoadPlace::Kind::Sanctuary:
      return "sanctuary";
    }
    return "place";
  }

  Options parse_args (int argc, char** argv) {
    Options opt;
    opt.cache_dir = default_cache_dir ();
    for (int i = 1; i < argc; ++i) {
      const std::string_view arg = argv[i];
      auto need = [&] () -> std::string_view {
        if (i + 1 >= argc)
          throw std::invalid_argument ("missing value after " +
                                       std::string (arg));
        return argv[++i];
      };
      if (arg == "--out") {
        opt.out_ppm = need ();
      } else if (arg == "--meta") {
        opt.meta_json = need ();
      } else if (arg == "--cache-dir") {
        opt.cache_dir = need ();
      } else if (arg == "--cache-path") {
        opt.explicit_cache = need ();
      } else if (arg == "--world-size") {
        const float km = std::stof (std::string (need ()));
        if (km < 2.5f || km > 160.0f)
          throw std::invalid_argument ("--world-size must be 2.5..160 km");
        opt.world_size = km * 1000.0f * u::m;
      } else if (arg == "--resolution") {
        opt.resolution = std::stoi (std::string (need ()));
      } else if (arg == "--seed") {
        opt.seed =
          static_cast<std::uint32_t> (std::stoul (std::string (need ())));
      } else if (arg == "--profile") {
        opt.profile = parse_profile (need ());
      } else if (arg == "--size") {
        opt.image_size = std::stoi (std::string (need ()));
        if (opt.image_size < 256 || opt.image_size > 8192)
          throw std::invalid_argument ("--size must be 256..8192");
      } else if (arg == "--region") {
        const std::string val (need ());
        const std::size_t c1 = val.find (',');
        const std::size_t c2 =
          c1 == std::string::npos ? std::string::npos : val.find (',', c1 + 1);
        if (c1 == std::string::npos || c2 == std::string::npos)
          throw std::invalid_argument ("--region expects CX,CZ,SPAN in metres");
        const meters_t cx = std::stof (val.substr (0, c1)) * u::m;
        const meters_t cz = std::stof (val.substr (c1 + 1, c2 - c1 - 1)) * u::m;
        const meters_t span = std::stof (val.substr (c2 + 1)) * u::m;
        if (span <= 0.0f * u::m)
          throw std::invalid_argument ("--region span must be positive");
        opt.has_region = true;
        opt.region_center = plan_position (cx, cz);
        opt.region_span = span;
      } else if (arg == "-h" || arg == "--help") {
        std::cout
          << "usage: map-export --out OUT.ppm [--meta OUT.json]\n"
          << "                  [--world-size KM] [--seed N] [--resolution N]\n"
          << "                  [--profile play|fast|smoke|research]\n"
          << "                  [--size PX] [--region CX,CZ,SPAN]\n"
          << "                  [--cache-dir DIR | --cache-path DIR]\n";
        std::exit (0);
      } else {
        throw std::invalid_argument ("unknown option: " + std::string (arg));
      }
    }
    if (opt.out_ppm.empty ())
      throw std::invalid_argument ("--out OUT.ppm is required");
    return opt;
  }

  std::unique_ptr<game::GeneratedWorld>
  load_or_build_world (const Options& opt) {
    game::WorldParams params;
    const meters_t height = extent_value (params.map_size)[1] * u::m;
    params.map_size =
      spatial_extent_in_metres (Vec3 (meters_value (opt.world_size),
                                      meters_value (height),
                                      meters_value (opt.world_size)));
    params.resolution = opt.resolution;

    if (!opt.explicit_cache.empty ()) {
      const auto id =
        game::read_world_cache_identity (opt.explicit_cache.string ());
      if (!id)
        throw std::runtime_error ("could not read cache identity at " +
                                  opt.explicit_cache.string ());
      params.map_size = id->extent;
      params.resolution = id->resolution;
      const WorldRecipe recipe = make_world_recipe (id->extent,
                                                    id->resolution,
                                                    Seed { id->seed },
                                                    50.0f * u::m,
                                                    id->profile);
      auto loaded = game::try_load_world_cache (params,
                                                recipe,
                                                opt.explicit_cache.string (),
                                                game::WorldCacheLoadMode::Full);
      if (!loaded)
        throw std::runtime_error ("failed to load cached world at " +
                                  opt.explicit_cache.string ());
      std::cerr << "map-export: loaded cached world " << opt.explicit_cache
                << "\n";
      return loaded;
    }

    const WorldRecipe recipe = make_world_recipe (params.map_size,
                                                  opt.resolution,
                                                  Seed { opt.seed },
                                                  50.0f * u::m,
                                                  opt.profile);
    const std::string base_name = game::world_cache_name (recipe, {});
    const std::vector<std::filesystem::path> candidates = {
      opt.cache_dir / (base_name + ".gpu-v4"),
      opt.cache_dir / (base_name + ".gpu-v3"),
      opt.cache_dir / (base_name + ".gpu-v2"),
      opt.cache_dir / (base_name + ".metal-v2"),
      opt.cache_dir / base_name,
      opt.cache_dir / (base_name + ".metal-v1"),
    };
    for (const auto& dir : candidates) {
      if (!std::filesystem::exists (dir))
        continue;
      if (auto loaded = game::try_load_world_cache (
            params, recipe, dir.string (), game::WorldCacheLoadMode::Full)) {
        std::cerr << "map-export: loaded cached world " << dir << "\n";
        return loaded;
      }
    }

    std::cerr << "map-export: generating " << opt.resolution << "x"
              << opt.resolution << " "
              << meters_value (opt.world_size) / 1000.0f << " km seed "
              << opt.seed << "...\n";
    map::SurfaceGeometry surface (
      TerrainDomain (static_cast<std::size_t> (opt.resolution),
                     static_cast<std::size_t> (opt.resolution),
                     recipe.extent ()));
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
    map::evolve_terrain (surface, uplift, recipe.evolution ());
    (void)map::form_river_channels (surface, recipe.water_datum ());
    (void)map::form_terrain_trails (surface, recipe.trail_formation ());
    game::quantize_land (surface);
    game::SurfaceBuildCache build_cache;
    TrailNetwork trails =
      game::analyze_world_trails (surface, recipe, &build_cache);
    map::rebuild_geometry (surface);
    auto [roads, use] =
      game::form_world_roads (surface, recipe, trails, &build_cache);
    game::Hydrology hydrology =
      game::analyze_hydrology (surface, recipe, {}, &build_cache);
    auto [water, readings] =
      game::analyze_surface (surface, recipe, hydrology, use, &build_cache);
    bridge_wet_roads (surface.domain (),
                      spatial::get<surface_elevation> (surface),
                      spatial::get<surface_elevation> (water),
                      roads);
    game::disturb_surface (
      surface, recipe, water, roads, readings, &build_cache);
    const std::uint32_t forest_seed = opt.seed ^ 0xa34c91e5U;
    game::ForestPlan forest =
      game::plan_global_forest (surface, readings, water, forest_seed);
    auto world = std::make_unique<game::GeneratedWorld> (params,
                                                         recipe,
                                                         std::move (surface),
                                                         std::move (hydrology),
                                                         std::move (water),
                                                         std::move (trails),
                                                         std::move (readings),
                                                         std::move (roads),
                                                         std::move (forest));
    std::error_code ec;
    std::filesystem::create_directories (opt.cache_dir, ec);
    const auto cache_out = opt.cache_dir / base_name;
    try {
      game::save_world_cache (*world, cache_out.string ());
      std::cerr << "map-export: cached world to " << cache_out << "\n";
    } catch (const std::exception& e) {
      std::cerr << "map-export: warning: cache save skipped (" << e.what ()
                << ")\n";
    }
    return world;
  }

  void write_ppm (const std::filesystem::path& path,
                  const game::ReliefMap& sheet) {
    if (path.has_parent_path ()) {
      std::error_code ec;
      std::filesystem::create_directories (path.parent_path (), ec);
    }
    std::ofstream out (path, std::ios::binary);
    if (!out)
      throw std::runtime_error ("cannot open output file " + path.string ());
    out << "P6\n" << sheet.size << ' ' << sheet.size << "\n255\n";
    const std::size_t pixels = static_cast<std::size_t> (sheet.size) *
                               static_cast<std::size_t> (sheet.size);
    std::vector<std::uint8_t> rgb (pixels * 3);
    for (std::size_t i = 0; i < pixels; ++i) {
      rgb[i * 3 + 0] = sheet.rgba[i * 4 + 0];
      rgb[i * 3 + 1] = sheet.rgba[i * 4 + 1];
      rgb[i * 3 + 2] = sheet.rgba[i * 4 + 2];
    }
    out.write (reinterpret_cast<const char*> (rgb.data ()),
               static_cast<std::streamsize> (rgb.size ()));
    if (!out)
      throw std::runtime_error ("failed writing PPM to " + path.string ());
  }

  void write_meta (const std::filesystem::path& path,
                   const game::GeneratedWorld& world,
                   const game::ReliefMap& sheet,
                   const game::ReliefMap& full_meta,
                   const Options& opt) {
    if (path.has_parent_path ()) {
      std::error_code ec;
      std::filesystem::create_directories (path.parent_path (), ec);
    }
    const std::vector<std::string> names =
      game::name_places (world.roads (), world.recipe ().seed ().value);
    std::ofstream out (path);
    if (!out)
      throw std::runtime_error ("cannot open metadata file " + path.string ());
    out << std::fixed << std::setprecision (2);
    out << "{\n";
    out << "  \"seed\": " << world.recipe ().seed ().value << ",\n";
    out << "  \"resolution\": " << world.recipe ().resolution () << ",\n";
    out << "  \"size\": " << sheet.size << ",\n";
    out << "  \"period_x\": " << plan_value (sheet.period).x () << ",\n";
    out << "  \"period_z\": " << plan_value (sheet.period).z () << ",\n";
    out << "  \"highest_above_sea\": "
        << sheet.highest_above_sea.numerical_value_in (u::m) << ",\n";
    out << "  \"contour_interval\": "
        << sheet.contour_interval.numerical_value_in (u::m) << ",\n";
    out << "  \"regional\": " << (opt.has_region ? "true" : "false") << ",\n";
    if (opt.has_region) {
      out << "  \"region_center\": [" << meters_value (x_of (opt.region_center))
          << ", " << meters_value (z_of (opt.region_center)) << "],\n";
      out << "  \"region_span\": " << meters_value (opt.region_span) << ",\n";
    }
    out << "  \"summits\": [\n";
    for (std::size_t i = 0; i < full_meta.summits.size (); ++i) {
      const auto& s = full_meta.summits[i];
      out << "    {\"x\": " << meters_value (x_of (s.position))
          << ", \"z\": " << meters_value (z_of (s.position))
          << ", \"height\": " << s.above_sea.numerical_value_in (u::m) << "}"
          << (i + 1 < full_meta.summits.size () ? "," : "") << "\n";
    }
    out << "  ],\n";
    out << "  \"places\": [\n";
    const auto& places = world.roads ().places;
    for (std::size_t i = 0; i < places.size (); ++i) {
      const auto& p = places[i];
      const std::string_view label =
        i < names.size () ? std::string_view (names[i]) : std::string_view ();
      out << "    {\"x\": " << meters_value (x_of (p.at))
          << ", \"z\": " << meters_value (z_of (p.at)) << ", \"kind\": \""
          << place_kind_name (p.kind) << "\", \"name\": \""
          << json_escape (label) << "\", \"abandoned\": "
          << (p.abandoned > age_t::zero () ? "true" : "false") << "}"
          << (i + 1 < places.size () ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";
  }
}

int main (int argc, char** argv) {
  try {
    const Options opt = parse_args (argc, argv);
    const auto t0 = std::chrono::steady_clock::now ();
    auto world = load_or_build_world (opt);
    const SurfaceElevation sea =
      surface_elevation_point (world->params ().water_level);

    game::ReliefMap sheet;
    game::ReliefMap meta_sheet;
    if (opt.has_region) {
      // Quick low-res full pass for summit list and global relief height.
      meta_sheet = game::paint_relief_map (world->surface (),
                                           world->readings (),
                                           world->water_surface (),
                                           world->rivers (),
                                           world->trails (),
                                           world->roads (),
                                           sea,
                                           512);
      const terrain::WaterView water = world->water_view ();
      const auto forest_sampler = [&world] (plan_position_t at) {
        return world->reading<map::forest_cover> (at_height (at, 0.0f * u::m));
      };
      sheet = game::paint_relief_region (world->surface (),
                                         forest_sampler,
                                         water,
                                         world->rivers (),
                                         world->trails (),
                                         world->roads (),
                                         sea,
                                         opt.region_center,
                                         opt.region_span,
                                         opt.image_size,
                                         meta_sheet.highest_above_sea);
    } else {
      sheet = game::paint_relief_map (world->surface (),
                                      world->readings (),
                                      world->water_surface (),
                                      world->rivers (),
                                      world->trails (),
                                      world->roads (),
                                      sea,
                                      opt.image_size);
    }

    write_ppm (opt.out_ppm, sheet);
    if (!opt.meta_json.empty ())
      write_meta (
        opt.meta_json, *world, sheet, opt.has_region ? meta_sheet : sheet, opt);

    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds> (
                      std::chrono::steady_clock::now () - t0)
                      .count ();
    std::cerr << "map-export: wrote " << sheet.size << "x" << sheet.size
              << " map to " << opt.out_ppm << " in " << ms << " ms\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "map-export: " << error.what () << '\n';
    return -1;
  }
}
