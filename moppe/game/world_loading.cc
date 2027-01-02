// The same NXT task builds a world on every host. The desktop grants each
// turn immediately on a worker. A browser without shared memory grants
// one turn per loading frame so it can present the survey between stages.

#include <moppe/game/world_loading.hh>

#include <moppe/game/biome_study.hh>
#include <moppe/game/land.hh>
#include <moppe/game/memory_report.hh>
#include <moppe/game/raster_files.hh>
#include <moppe/game/world_cache.hh>

#include <moppe/environment.hh>
#include <moppe/platform/platform.hh>
#include <moppe/platform/threads.hh>
#include <moppe/profile.hh>
#include <moppe/runtime/process.hh>

#include <moppe/map/surface.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/readings.hh>
#include <moppe/terrain/river.hh>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

#include <nxtrt/inbox.hpp>

namespace moppe::game {
  namespace {
    std::string grouped_number (int value) {
      std::string result = std::to_string (value);
      for (std::ptrdiff_t i = static_cast<std::ptrdiff_t> (result.size ()) - 3;
           i > 0;
           i -= 3)
        result.insert (static_cast<std::size_t> (i), ",");
      return result;
    }

  }

  std::string bundled_world_cache () {
    if (const char* path = environment ("MOPPE_BAKED_WORLD"))
      return path;
    return {};
  }

  RasterFiles world_raster_files (const std::string& name) {
#ifdef __EMSCRIPTEN__
    // Keep the prefetched sheet in RasterCache's read-only slot. A file in
    // the writable slot then means we actually painted a replacement.
    if (name == "relief.bin")
      return { "/tmp/moppe-relief.bin", "/tmp/moppe-relief.previous" };
    return {};
#else
    const auto directory = bundled_world_cache ();
    return { platform::cache_path (name),
             directory.empty ()
               ? std::string {}
               : (std::filesystem::path (directory) / name).string () };
#endif
  }

  // -- the channel between the worker and the loading screen -------------

  class WorldLoadingState {
  public:
    WorldLoadingState (const terrain::WorldRecipe& initial_recipe,
                       WorldCacheConfig initial_cache_config)
        : seed (initial_recipe.seed ().value), clock_start (platform::now ()),
          cache_config (std::move (initial_cache_config)) {}

    // Everything the mutex guards, resettable in one assignment.
    struct Shared {
      std::string title;
      std::string detail;
      std::optional<proportion_t> progress;
      std::vector<LoadingEvent> events;
      std::unique_ptr<GeneratedWorld> completed_world;
      SurveyImage image;
      SurveyChart roads;
    };

    void reset (const terrain::WorldRecipe& recipe, bool show_survey) {
      survey.reset ();
      if (show_survey)
        survey.emplace (recipe);
      seed = recipe.seed ().value;
      clock_start = platform::now ();
      generation_complete = false;
      {
        const std::lock_guard<std::mutex> lock (mutex);
        shared = Shared {};
      }
      report ("Waking the world builder",
              "Preparing terrain storage and compute");
    }

    seconds_t elapsed () const {
      return static_cast<float> (
               (platform::now () - clock_start).numerical_value_in (u::s)) *
             u::s;
    }

    void report (std::string title,
                 std::string detail,
                 std::optional<proportion_t> progress = std::nullopt) {
      const seconds_t now = elapsed ();
      const std::lock_guard<std::mutex> lock (mutex);
      if (shared.events.empty () || shared.events.back ().title != title)
        shared.events.push_back ({ title, now });
      shared.title = std::move (title);
      shared.detail = std::move (detail);
      shared.progress = progress;
    }

    void publish (SurveyImage image) {
      if (image) {
        const std::lock_guard lock (mutex);
        shared.image = std::move (image);
      }
    }

    void trace (const terrain::RoadNetwork& network) {
      if (!survey)
        return;
      auto roads = survey->trace (network);
      const std::lock_guard lock (mutex);
      shared.roads = std::move (roads);
    }

    void publish_completed (std::unique_ptr<GeneratedWorld> world) {
      survey.reset ();
      const std::lock_guard<std::mutex> lock (mutex);
      if (shared.completed_world)
        throw std::logic_error (
          "a completed world is already awaiting activation");
      shared.completed_world = std::move (world);
    }

    void finish () {
      generation_complete = true;
      in_flight = false;
    }

    // Written at reset, read from both threads.
    std::atomic<std::uint32_t> seed;
    platform::host_time_t clock_start;
    std::atomic<bool> generation_complete = false;
    std::atomic<bool> in_flight = false;

    const WorldCacheConfig cache_config;

    // Only the worker samples the solver. The main thread sees immutable
    // maps under the same lock as the progress text.
    std::optional<WorldSurvey> survey;
    std::mutex mutex;
    Shared shared;
  };

  // -- the build ---------------------------------------------------------

  namespace {
    // Geology reports row completion from several worker threads at once;
    // only the furthest row should reach the status line.
    bool advance_watermark (std::atomic<int>& watermark, int row) {
      int observed = watermark.load ();
      while (observed < row)
        if (watermark.compare_exchange_weak (observed, row))
          return true;
      return false;
    }

    // Build the surface in its one real order: geology, erosion, then trails.
    // The formed trails' network is left behind: a world finds its trails
    // in the formed surface, so one evolved here and one read from saved
    // land are the same world (docs/determinism.md).
    void evolve_terrain (terrain::EvolutionBackend& backend,
                         WorldLoadingState& state,
                         const terrain::WorldRecipe& recipe,
                         map::SurfaceGeometry& terrain) {
      seconds_t last_map = -1.f * u::s;
      const auto report_geological_time =
        [&] (terrain::IterationCount completed_steps,
             terrain::IterationCount total_steps,
             const terrain::EvolutionPreview::Copy& read) {
          const auto now = state.elapsed ();
          if (state.survey && read &&
              (completed_steps == total_steps ||
               now - last_map >= .11f * u::s)) {
            state.publish (
              state.survey->record (SurveyMap::Source::evolution, read));
            last_map = now;
          }
          const julian_years_t duration = recipe.evolution ().duration;
          const julian_years_t elapsed =
            std::min (duration,
                      terrain::count_value (completed_steps) *
                        recipe.evolution ().time_step);
          const auto whole_years = [] (julian_years_t time) {
            return static_cast<int> (std::lround (
              time.numerical_value_in (moppe::astronomy::Julian_year)));
          };
          std::ostringstream detail;
          detail << "Geological time  "
                 << grouped_number (whole_years (elapsed)) << " / "
                 << grouped_number (whole_years (duration))
                 << " years  /  step " << terrain::count_value (completed_steps)
                 << " of " << terrain::count_value (total_steps);
          state.report (
            "Running geological time",
            detail.str (),
            static_cast<float> (terrain::count_value (completed_steps)) /
              std::max (1, terrain::count_value (total_steps)) *
              proportion[one]);
        };

      std::atomic<int> row_watermark { 0 };
      const auto report_field_rows = [&] (std::size_t completed_rows,
                                          std::size_t total_rows) {
        if (!advance_watermark (row_watermark,
                                static_cast<int> (completed_rows)))
          return;
        std::ostringstream detail;
        detail << "Geology row " << completed_rows << " of " << total_rows;
        state.report ("Drawing the continents",
                      detail.str (),
                      static_cast<float> (completed_rows) /
                        std::max<std::size_t> (1, total_rows) *
                        proportion[one]);
      };

      std::vector<meters_per_julian_year_t> uplift = map::initialize_terrain (
        terrain, recipe.seed (), recipe.water_datum (), report_field_rows);
      terrain::EvolutionPreview preview;
      if (state.survey) {
        preview.side = state.survey->side ();
        preview.interactive = true;
        preview.step = report_geological_time;
      }
      if (backend != terrain::EvolutionBackend::Cpu) {
        state.report ("Running geological time",
                      terrain::backend_name (backend));
        try {
          const auto before = state.elapsed ();
          terrain::evolve_local (
            terrain, uplift, recipe.evolution (), backend, preview);
          std::cerr << "moppe: " << terrain::backend_name (backend)
                    << " orogeny in "
                    << seconds_value (state.elapsed () - before) << " s\n";
        } catch (const std::exception& error) {
          std::cerr << "moppe: GPU evolution failed: " << error.what ()
                    << ". Using the CPU reference.\n";
          backend = terrain::EvolutionBackend::Cpu;
        }
      }
      if (backend == terrain::EvolutionBackend::Cpu) {
        preview.step = report_geological_time;
        terrain::evolve_local (
          terrain, uplift, recipe.evolution (), backend, preview);
      }
      state.report ("Refining the terrain",
                    "Shaping coasts, channels, and the overland route");
      const terrain::ChannelFormationResult beds =
        map::form_river_channels (terrain, recipe.water_datum ());
      std::cerr << "moppe: river beds: "
                << beds.cut.numerical_value_in (u::m * u::m * u::m)
                << " m3 cut, "
                << beds.filled.numerical_value_in (u::m * u::m * u::m)
                << " m3 filled" << std::endl;
      (void)map::form_terrain_trails (terrain, recipe.trail_formation ());
    }

    std::pair<const char*, const char*>
    hydrology_report (HydrologyStage stage) {
      using Stage = HydrologyStage;
      switch (stage) {
      case Stage::StandingWater:
        return { "Filling seas and lakes",
                 "Finding the connected water surface" };
      case Stage::Lakes:
        return { "Cataloguing lakes",
                 "Measuring every separate body of water" };
      case Stage::Drainage:
        return { "Tracing the drainage", "Following every wet cell downhill" };
      case Stage::Channels:
      case Stage::Rivers:
        return { "Extracting the rivers",
                 "Selecting the channels visible in the world" };
      }
      return { "Analyzing the water", "" };
    }

    void log_standing_water (const Hydrology& hydrology) {
      const terrain::LakeCensus& census =
        std::get<terrain::LakeCensus> (hydrology);
      std::size_t wet = 0;
      for (const terrain::WaterBody& body : census.water_bodies ())
        wet += terrain::count_value (body.cells);
      std::cerr << "standing water: " << census.domain ().size () << " bodies, "
                << wet << " wet cells\n";
    }

    struct GenerationJob {
      std::shared_ptr<WorldLoadingState> state;
      WorldParams params;
      terrain::WorldRecipe recipe;
      std::string bake_directory {};
    };

    enum class Turn { proceed };

    // The permits live on the task's own thread. Only immutable survey
    // data and status cross to the renderer when it runs on another.
    nxtrt::task<void> build_world (GenerationJob& job,
                                   nxtrt::inbox<Turn>& turns) {
      co_await turns.receive ();
      WorldLoadingState& state = *job.state;
      const terrain::WorldRecipe& recipe = job.recipe;
      if (state.survey) {
        state.report ("Drawing the coast", "Sampling the first contours");
        state.publish (state.survey->sketch ());
        co_await turns.receive ();
      }
      const auto preview_surface = [&] (const map::SurfaceGeometry& s) {
        if (state.survey) {
          state.publish (state.survey->surface (s));
          state.report ("Opening the chart", "Waterways, roads and forest");
        }
      };
      const char* opening = moppe::environment ("MOPPE_OPENING");
      const WorldCacheLoadMode cache_load_mode =
        (opening && (std::string_view (opening) == "flight" ||
                     std::string_view (opening) == "river"))
          ? WorldCacheLoadMode::Full
          : WorldCacheLoadMode::Play;
      const terrain::TerrainDomain domain (
        recipe.resolution (), recipe.resolution (), recipe.extent ());
      const auto& landscape = job.params.landscape;
      const auto& levels = landscape.levels;
      const bool study = biome_study (domain);
      if (const std::string bundled = bundled_world_cache ();
          !study && !landscape.reshapes_land () && !bundled.empty () &&
          terrain::uses_default_route_policy (domain)) {
        state.report ("Reading the bundled world",
                      "Loading the finished terrain baked into this package");
        if (std::unique_ptr<GeneratedWorld> world = try_load_world_cache (
              job.params, recipe, bundled, cache_load_mode, preview_surface)) {
          std::cerr << "moppe: world cache: bundled=" << bundled << " in "
                    << seconds_value (state.elapsed ()) << " s" << std::endl;
          state.trace (world->roads ());
          state.publish_completed (std::move (world));
          co_return;
        }
        std::cerr << "moppe: the bundled world is another recipe's"
                  << std::endl;
      }

      const std::string land_name = land_file_name (recipe);
      const char* land_override = moppe::environment ("MOPPE_MAPCACHE");
      const bool explicit_orogeny =
        moppe::environment ("MOPPE_OROGENY") != nullptr;
      const std::string bundled_land =
        platform::asset_path ("worlds/" + land_name);
      const std::string canonical_land = platform::cache_path (land_name);
      auto world_cache_file = land_override || !landscape.pins.empty ()
                                ? std::string {}
                                : world_cache_name (recipe, state.cache_config);
      // Reuse the pristine land, never another landscape's finished roads.
      if (study && !world_cache_file.empty ())
        world_cache_file += ".biomes2";
      if (landscape.reshapes_land () && !world_cache_file.empty ()) {
        world_cache_file += ".shape1-";
        for (auto feature :
             { Landscape::mountains, Landscape::coast, Landscape::lakes })
          world_cache_file += char ('0' + levels[feature]);
      }
      const std::string canonical_world =
        world_cache_file.empty () ? std::string {}
                                  : platform::cache_path (world_cache_file);
      auto backend = terrain::local_evolution_backend ();
      // A canonical CPU asset takes precedence over local GPU caches unless
      // MOPPE_OROGENY explicitly asked for another backend.
      std::error_code ignored;
      const bool has_canonical_world =
        !canonical_world.empty () &&
        state.cache_config.mode == WorldCacheMode::Reuse &&
        std::filesystem::is_directory (canonical_world, ignored);
      if (!land_override && !explicit_orogeny &&
          (std::filesystem::is_regular_file (bundled_land, ignored) ||
           std::filesystem::is_regular_file (canonical_land, ignored) ||
           has_canonical_world))
        backend = terrain::EvolutionBackend::Cpu;
      if (backend != terrain::EvolutionBackend::Cpu)
        std::cerr << "moppe: terrain: using local "
                  << terrain::backend_name (backend)
                  << " orogeny (differs from CPU terrain; run tools/fetch-land "
                     "or MOPPE_OROGENY=cpu for cross-platform worlds)\n";
      auto local_path = [&] (const std::string& name) {
        if (name.empty ())
          return std::string {};
        const auto flag = [] (const char* key) {
          const char* value = moppe::environment (key);
          return value && *value && std::string_view (value) != "0";
        };
        std::string suffix =
          backend == terrain::EvolutionBackend::Cpu
            ? ""
            : std::string (".") + terrain::backend_name (backend) + "-v2";
        if (flag ("MOPPE_NO_SCULPT"))
          suffix += ".nosculpt";
        else {
          if (flag ("MOPPE_NO_GLACIAL"))
            suffix += ".noglacial";
          if (flag ("MOPPE_NO_CHANNELS"))
            suffix += ".nochannels";
        }
        return platform::cache_path (name + suffix);
      };
      std::string world_cache = local_path (world_cache_file);
      if (!world_cache.empty () &&
          state.cache_config.mode == WorldCacheMode::Reuse) {
        state.report ("Reading the landscape", "Opening the saved world");
        if (std::unique_ptr<GeneratedWorld> world =
              try_load_world_cache (job.params,
                                    recipe,
                                    world_cache,
                                    cache_load_mode,
                                    preview_surface)) {
          world->set_evolution_backend (backend);
          std::cerr << "moppe: world cache: local=" << world_cache << std::endl;
          state.trace (world->roads ());
          state.report ("Reading the saved world",
                        "Reusing terrain, water, routes, and forest plan");
          state.publish_completed (std::move (world));
          co_return;
        }
        std::cerr << "moppe: world cache miss: " << world_cache << std::endl;
      }
      map::SurfaceGeometry surface (domain);

      const auto saved_land = [&] {
        return land_override ? std::string (land_override)
                             : local_path (land_name);
      };
      std::vector<std::string> land_paths;
      if (!land_override && backend == terrain::EvolutionBackend::Cpu)
        land_paths.push_back (bundled_land);
      land_paths.push_back (saved_land ());

      state.report ("Looking for the land",
                    "Checking for this profile and seed's finished land");
      const auto found =
        std::ranges::find_if (land_paths, [&surface] (const std::string& path) {
          return try_load_land (surface, path);
        });
      if (found != land_paths.end ()) {
        std::cerr << "moppe: land: " << *found << std::endl;
        state.report ("Reading the land", "Reusing the finished heightfield");
      } else {
        state.report ("Drawing the continents",
                      "Materializing the geological field");
        evolve_terrain (backend, state, recipe, surface);
        world_cache = local_path (world_cache_file);
        quantize_land (surface);
        if (const auto path = saved_land (); !path.empty ()) {
          state.report ("Saving the land",
                        "Keeping this expensive result for the next launch");
          try {
            save_land (surface, path);
            std::cerr << "moppe: land saved: " << path << std::endl;
          } catch (const std::exception& error) {
            std::cerr << "moppe: warning: land cache save failed: "
                      << error.what () << std::endl;
          }
        }
      }

      if (landscape.reshapes_land ()) {
        state.report ("Shaping your world", "Moving peaks and shores");
        const auto sea =
          terrain::surface_elevation_point (recipe.water_datum ());
        auto& heights = spatial::get<terrain::surface_elevation> (surface);
        const auto relief = terrain::measure_climatic_relief (surface, sea);
        const auto coast = levels[Landscape::coast];
        const auto shore = sea + (coast == Landscape::high  ? .32f
                                  : coast == Landscape::low ? -.12f
                                                            : 0.f) *
                                   relief;
        const auto peaks = levels[Landscape::mountains];
        for (auto& height : heights) {
          height -= shore - sea;
          if (height > sea && peaks != Landscape::normal)
            height =
              sea + (height - sea) * (peaks == Landscape::high ? 1.55f : .5f);
        }
        // On a torus the lowest basin can become the ocean. Keep a new
        // lake above the outlet or its rim could flood the whole world.
        const auto lake_floor =
          std::max (sea, *std::ranges::min_element (heights)) + 2.f * u::m;
        // Shape peaks and basins first. A town placed in an inland lake
        // needs a shelf above its spillway, not just above sea level.
        auto pins = landscape.pins;
        const auto dry = [] (const Landscape::Pin& pin) {
          return pin.site == Landscape::town || pin.site == Landscape::grove;
        };
        std::stable_partition (pins.begin (),
                               pins.end (),
                               [&] (const auto& pin) { return !dry (pin); });
        std::optional<terrain::FloodField> water;
        for (const auto& pin : pins) {
          const auto& [site, at] = pin;
          if (dry (pin) && !water)
            water = terrain::analyze_standing_water (surface, sea);
          const auto cell = [] (meters_t x, meters_t step) {
            return int (std::round ((x / step).numerical_value_in (one)));
          };
          const auto center =
            domain.shifted ({ 0, 0 },
                            cell (x_of (at), domain.spacing_x ()),
                            cell (z_of (at), domain.spacing_z ()));
          auto base =
            std::max (sea + 6.f * u::m, heights[domain.offset (center)]);
          if (water)
            base = std::max (
              base, water->water_level (domain.offset (center)) + 4.f * u::m);
          const auto radius = std::min (
            (site == Landscape::peak || site == Landscape::crater ? 320.f
                                                                  : 145.f) *
              u::m,
            .45f * std::min (domain.period_x (), domain.period_z ()));
          const int nx = cell (radius, domain.spacing_x ());
          const int nz = cell (radius, domain.spacing_z ());
          for (int j = -nz; j <= nz; ++j)
            for (int i = -nx; i <= nx; ++i) {
              const auto d =
                length (plan_displacement (float (i) * domain.spacing_x (),
                                           float (j) * domain.spacing_z ()));
              if (d >= radius)
                continue;
              const auto t = (d / radius).numerical_value_in (one);
              auto& h = heights[domain.offset (domain.shifted (center, i, j))];
              auto target = base;
              if (water)
                target += .025f * (radius - d);
              if (site == Landscape::peak)
                target += .52f * radius * (1.f - t);
              if (site == Landscape::lake || site == Landscape::crater) {
                const auto rim = site == Landscape::crater ? .24f : .015f;
                target += radius * rim;
                const auto bed = std::max (lake_floor, base - radius * .09f);
                target += (bed - target) * std::max (0.f, 1.f - 4.f * t * t);
              }
              const auto fade = std::clamp ((1.f - t) / .45f, 0.f, 1.f);
              h += (target - h) * (fade * fade * (3.f - 2.f * fade));
            }
        }
        // Move only submerged inland beds, leaving their outlets intact.
        const auto lakes = levels[Landscape::lakes];
        if (lakes != Landscape::normal) {
          const auto flood = terrain::analyze_standing_water (surface, sea);
          for (std::size_t i = 0; i < heights.size (); ++i)
            if (!flood.ocean[i] && flood.water_level (i) > heights[i])
              heights[i] = std::max (
                std::min (lake_floor, heights[i]),
                heights[i] + (flood.water_level (i) - heights[i]) *
                               (lakes == Landscape::high ? -.75f : .65f));
        }
      }
      if (study) {
        const auto sea =
          terrain::surface_elevation_point (recipe.water_datum ());
        auto& heights = spatial::get<terrain::surface_elevation> (surface);
        const auto deposit = [&] (std::size_t i, meters_t sand) {
          heights[i] += quantity_cast<terrain::surface_elevation> (sand);
          spatial::get<terrain::sediment_thickness> (surface)[i] +=
            quantity_cast<terrain::sediment_thickness> (sand);
          spatial::get<map::deposited_surface_material> (surface)[i] +=
            quantity_cast<map::deposited_surface_material> (sand);
        };
        for (std::size_t i = 0; i < heights.size (); ++i) {
          const auto [chalk, desert] = provinces (domain, i);
          if (std::max (chalk, desert) == 0.f * proportion[one])
            continue;
          const auto site = domain.index (i);
          const auto [east, south] = domain.lap_position (site);
          const auto variation = [&] (unsigned patches) {
            return periodic_noise (east, south, patches, recipe.seed ().value)
              .numerical_value_in (one);
          };
          auto& height = heights[i];
          const auto h = quantity_cast<isq::length> (height - sea);
          // Keep the tidal shelf. Lift the turf almost in one cell, then
          // roll it gently back into the existing uplands.
          if (chalk > 0.f * proportion[one]) {
            const auto lip = band (.05f * u::m, .86f * u::m, h);
            const auto uplift = (59.f + 68.f * variation (55)) * u::m;
            const auto down = band (230.f * u::m, 8.f * u::m, h);
            height += quantity_cast<terrain::surface_elevation> (
              portion (uplift, portion (portion (lip, down), chalk)));
          }
          if (desert <= 0.f * proportion[one] || h <= 0.f * u::m)
            continue;
          // Highlight the high sandstone beds. Sand collects below them,
          // in long asymmetric ridges with a wandering crest.
          const auto cap = band (155.f * u::m, 171.f * u::m, h);
          const auto x = float (site.column) * domain.spacing_x ();
          const auto z = float (site.row) * domain.spacing_z ();
          const auto wave = [] (meters_t d, int cycles) {
            return sin ((d / (80000.f * u::m)).numerical_value_in (one) *
                        float (cycles) * 6.2831853f * u::rad);
          };
          const auto wind = x + .25f * z + 74.f * u::m * wave (z, 51) +
                            275.f * u::m * variation (89);
          const auto sand = portion (band (42.f * u::m, 97.f * u::m, h),
                                     band (160.f * u::m, 125.f * u::m, h));
          const auto crest =
            (16.f + 12.f * wave (wind, 220) - 3.f * wave (wind, 440)) * u::m;
          height += quantity_cast<terrain::surface_elevation> (
            portion (115.f * u::m, portion (cap, desert)));
          deposit (i,
                   portion (crest * (.35f + 1.4f * variation (135)),
                            portion (sand, desert)));
        }
        // Prevailing winds fill closed interdune basins to the spillway.
        // Leave the sea and through-flowing channels to normal hydrology.
        const auto flood = terrain::analyze_standing_water (surface, sea);
        for (std::size_t i = 0; i < heights.size (); ++i) {
          if (flood.ocean[i] || flood.water_level (i) <= heights[i])
            continue;
          const auto depth =
            quantity_cast<isq::length> (flood.water_level (i) - heights[i]);
          const auto fill = band (0.f * proportion[one],
                                  .7f * proportion[one],
                                  provinces (domain, i).desert);
          deposit (i, portion (depth, fill));
        }
      }
      if (state.survey)
        state.publish (state.survey->surface (surface));
      state.report ("Calculating slopes",
                    "Rebuilding normals and broad surface readings");
      co_await turns.receive ();
      map::rebuild_geometry (surface);
      log_memory_phase ("gen.rebuild_geometry");

      state.report ("Finding the trails",
                    "Following the ridges and dry ground");
      co_await turns.receive ();
      SurfaceBuildCache build_cache;
      if (!study && !landscape.reshapes_land () && found != land_paths.end () &&
          terrain::wants_convivial_route_graph (domain)) {
        // Embedded files are unpacked individually. Resolve the matching
        // companion through the same provider as the land that was read.
        const auto path =
          !land_override && *found == bundled_land
            ? platform::asset_path ("worlds/" + land_name + ".routes")
            : *found + ".routes";
        build_cache.survey = try_load_route_survey (path, recipe, surface);
        if (build_cache.survey) {
          const auto& graph = build_cache.survey->routes;
          std::cerr << "moppe: route survey: " << graph.places.size ()
                    << " places, " << graph.ways.size () << " ways from "
                    << path << std::endl;
        }
      }
      terrain::TrailNetwork trails =
        analyze_world_trails (surface, recipe, &build_cache);
      log_memory_phase ("gen.trails");

      state.report ("Laying out the roads",
                    "Joining the trailhead, the shore, the lakes, and the "
                    "sanctuaries");
      co_await turns.receive ();
      terrain::RouteGraph route_graph;
      auto [roads, use] =
        form_world_roads (surface, recipe, trails, &build_cache, &route_graph);
      state.trace (roads);
      log_memory_phase ("gen.roads");

      state.report ("Tracing the drainage", "Following water to the sea");
      co_await turns.receive ();
      Hydrology hydrology = analyze_hydrology (
        surface,
        recipe,
        [&state] (HydrologyStage stage) {
          const auto [title, detail] = hydrology_report (stage);
          state.report (title, detail);
        },
        &build_cache);
      log_standing_water (hydrology);
      log_memory_phase ("gen.hydrology");

      state.report ("Assembling the world",
                    "Painting water, moisture and materials");
      co_await turns.receive ();
      auto [water, readings] =
        analyze_surface (surface, recipe, hydrology, use, &build_cache);
      log_memory_phase ("gen.analyze_surface");
      terrain::bridge_wet_roads (
        surface.domain (),
        spatial::get<terrain::surface_elevation> (surface),
        spatial::get<terrain::surface_elevation> (water),
        roads);
      if (route_graph.places.empty ()) {
        const auto& [flood_f, lakes_c, drainage_g, rivers_n] = hydrology;
        route_graph = terrain::enrich_convivial_route_graph (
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
      }
      state.report ("Reading the ground's history",
                    "Burning, grazing, and letting the forest back in");
      co_await turns.receive ();
      disturb_surface (
        surface, recipe, water, roads, readings, &build_cache, &route_graph);
      if (study) {
        for (std::size_t i = 0; i < domain.size (); ++i) {
          const auto [chalk, desert] = provinces (domain, i);
          const auto retain = 1.f * proportion[one] - std::max (chalk, desert);
          if (retain == 1.f * proportion[one])
            continue;
          const auto thin = [&] (auto& value) {
            value = portion (value, retain);
          };
          thin (spatial::get<map::tree_habitat> (readings)[i]);
          thin (spatial::get<map::forest_cover> (readings)[i]);
          // Open pine, fell birch and standing snags recruit independently
          // of closed canopy cover.
          thin (spatial::get<map::pine_abundance> (readings)[i]);
          thin (spatial::get<map::mountain_birch_abundance> (readings)[i]);
          thin (spatial::get<map::spruce_abundance> (readings)[i]);
          thin (spatial::get<map::birch_abundance> (readings)[i]);
          thin (spatial::get<map::burn_recency> (readings)[i]);
          auto& lime = spatial::get<map::limestone_cover> (readings)[i];
          lime = lerp (lime, 1.f * map::limestone_cover[one], chalk);
          auto& moisture = spatial::get<map::surface_moisture> (readings)[i];
          moisture = portion (moisture, 1.f * proportion[one] - desert);
        }
      }
      log_memory_phase ("gen.disturb_surface");

      ForestPlan forest;
      forest.period = spatial_extent_in_metres (
        Vec3 (meters_value (surface.domain ().period_x ()),
              0.0f,
              meters_value (surface.domain ().period_z ())));
      if (cache_load_mode != WorldCacheLoadMode::Play) {
        state.report ("Planting the forests",
                      "Choosing the persistent trees across the landscape");
        co_await turns.receive ();
        forest = plan_global_forest (
          surface, readings, water, recipe.seed ().value ^ 0xa34c91e5U);
        log_memory_phase ("gen.forest_plan");
      }

      std::unique_ptr<GeneratedWorld> world =
        std::make_unique<GeneratedWorld> (job.params,
                                          recipe,
                                          std::move (surface),
                                          std::move (hydrology),
                                          std::move (water),
                                          std::move (trails),
                                          std::move (readings),
                                          std::move (roads),
                                          std::move (forest),
                                          std::move (route_graph));
      world->set_evolution_backend (backend);
      if (!job.bake_directory.empty ()) {
        save_world_cache (*world, job.bake_directory);
      } else if (!world_cache.empty ()) {
        state.report ("Saving the finished world",
                      state.cache_config.key.empty ()
                        ? "Keeping every generated artifact across builds"
                        : "Updating named cache '" + state.cache_config.key +
                            "'");
        try {
          save_world_cache (*world, world_cache);
          std::cerr << "moppe: world cache saved: " << world_cache << std::endl;
        } catch (const std::exception& error) {
          std::cerr << "moppe: warning: world cache save failed: "
                    << error.what () << std::endl;
        }
      }
      if (cache_load_mode == WorldCacheLoadMode::Play)
        world->trim_for_play ();
      if (state.survey)
        state.publish (state.survey->surface (world->surface ()));
      state.publish_completed (std::move (world));
    }
  }

  // Construct and drive the deck on the same thread. Its destructor
  // cancels a suspended build before releasing the job's borrowed inputs.
  struct WorldLoading::Build {
    GenerationJob job;
    nxtrt::inbox<Turn> turns;
    // The build and its turn reader.
    nxtrt::static_deck_task_storage<2> tasks;
    runtime::Process process;

    explicit Build (GenerationJob input)
        : job (std::move (input)),
          process (tasks.ref (), [this] { return build_world (job, turns); }) {}

    bool advance () {
      MOPPE_PROFILE_ZONE ("WorldLoading::build_world");
      if (!turns.try_send (Turn::proceed))
        throw std::logic_error ("unconsumed world build turn");
      return process.pump ();
    }

    static void run (void* context) {
      MOPPE_PROFILE_THREAD ("World generation");
      try {
        Build build (*static_cast<GenerationJob*> (context));
        while (build.advance ()) {}
      } catch (const std::exception& error) {
        std::cerr << "world generation failed: " << error.what () << std::endl;
        std::_Exit (-1);
      }
    }
  };

  // -- the main-thread facade --------------------------------------------

  WorldLoading::WorldLoading (const terrain::WorldRecipe& recipe,
                              WorldCacheConfig cache_config)
      : m_state (std::make_shared<WorldLoadingState> (
          recipe, std::move (cache_config))) {}

  WorldLoading::~WorldLoading () = default;

  void WorldLoading::bake (const WorldParams& world,
                           const terrain::WorldRecipe& recipe,
                           const std::string& directory) {
    WorldCacheConfig config { .mode = WorldCacheMode::Disabled };
    {
      Build build ({ std::make_shared<WorldLoadingState> (recipe, config),
                     world,
                     recipe,
                     directory });
      while (build.advance ()) {}
    }
    if (!try_load_world_cache (
          world, recipe, directory, WorldCacheLoadMode::Play))
      throw std::runtime_error ("packaged world did not validate");
  }

  void WorldLoading::start (const WorldParams& world,
                            terrain::WorldRecipe recipe,
                            bool show_survey) {
    if (m_state->in_flight.exchange (true))
      throw std::logic_error ("world generation is already in flight");
    {
      const std::lock_guard<std::mutex> lock (m_state->mutex);
      if (m_state->shared.completed_world) {
        m_state->in_flight = false;
        throw std::logic_error ("a completed world has not activated");
      }
    }
    const auto* setting = environment ("MOPPE_SURVEY");
    m_surveying =
      show_survey && (!setting || std::string_view (setting) != "0");
    m_playback = {};
    m_state->reset (recipe, m_surveying);
    GenerationJob job { m_state, world, std::move (recipe) };
#if MOPPE_THREADLESS
    m_build = std::make_unique<Build> (std::move (job));
#else
    platform::async (
      Build::run,
      [] (void* context) {
        static_cast<GenerationJob*> (context)->state->finish ();
      },
      std::make_shared<GenerationJob> (std::move (job)));
#endif
  }

  void WorldLoading::report (std::string title,
                             std::string detail,
                             std::optional<proportion_t> progress) {
    m_state->report (std::move (title), std::move (detail), progress);
  }

  std::unique_ptr<GeneratedWorld> WorldLoading::take_completed_world () {
    if (m_build) {
      if (m_build->advance ())
        return {};
      m_build.reset ();
      m_state->finish ();
    }
    if (!m_state->generation_complete.load ())
      return {};
    const std::lock_guard<std::mutex> lock (m_state->mutex);
    return std::move (m_state->shared.completed_world);
  }

  void WorldLoading::release_survey () {
    m_surveying = false;
    m_playback = {};
    const std::lock_guard lock (m_state->mutex);
    m_state->shared.image.reset ();
    m_state->shared.roads.reset ();
  }

  LoadingStatus WorldLoading::status () {
    WorldLoadingState& state = *m_state;
    const std::lock_guard<std::mutex> lock (state.mutex);
    // Select under the lock so the UI pins only the visible pair.
    // Copying a third map here while a blend is in progress could
    // deprive the worker of the slot needed for its final surface.
    const auto now = state.elapsed ();
    const auto view =
      m_surveying
        ? m_playback.frame (state.shared.image, now, state.shared.roads.get ())
        : render::Survey {};
    return {
      .title = state.shared.title,
      .detail = state.shared.detail,
      .progress = state.shared.progress,
      .elapsed = now,
      .seed = state.seed.load (),
      .events = state.shared.events,
      .previous = m_playback.from,
      .image = m_playback.to,
      .view = view,
      .roads = state.shared.roads,
      .ink = m_playback.ink,
    };
  }
}
