#include <moppe/environment.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/parallel.hh>

#include <moppe/game/disturbance.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/raster_cache.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/biomes.hh>
#include <moppe/terrain/downhill.hh>
#include <moppe/terrain/moisture.hh>
#include <moppe/terrain/readings.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/river_surface.hh>
#include <moppe/terrain/tile_refinement.hh>
#include <moppe/terrain/waterline.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <future>
#include <iostream>
#include <optional>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>

namespace moppe::game {
  WorldParams bind_world_params (WorldParams params,
                                 const terrain::WorldRecipe& recipe) {
    params.map_size = recipe.extent ();
    params.resolution = recipe.resolution ();
    params.water_level = recipe.water_datum ();
    return params;
  }

  static auto drain_surface (
    const map::SurfaceGeometry& geometry,
    const terrain::WorldRecipe& recipe,
    const HydrologyProgress& progress,
    std::optional<terrain::FloodField> precomputed = std::nullopt) {
    MOPPE_PROFILE_ZONE ("game::drain_surface");
    const auto report = [&progress] (HydrologyStage stage) {
      if (progress)
        progress (stage);
    };

    report (HydrologyStage::StandingWater);
    terrain::FloodField standing_water =
      precomputed
        ? std::move (*precomputed)
        : terrain::analyze_standing_water (
            geometry, terrain::surface_elevation_point (recipe.water_datum ()));

    report (HydrologyStage::Lakes);
    terrain::LakeCensus lakes = terrain::census_lakes (standing_water);

    report (HydrologyStage::Drainage);
    terrain::DrainageGraph drainage =
      terrain::analyze_wet_drainage (standing_water, lakes);

    return std::tuple (
      std::move (standing_water), std::move (lakes), std::move (drainage));
  }

  terrain::TrailNetwork
  analyze_world_trails (const map::SurfaceGeometry& geometry,
                        const terrain::WorldRecipe& recipe,
                        SurfaceBuildCache* cache) {
    MOPPE_PROFILE_ZONE ("game::analyze_world_trails");
    const terrain::TrailFormation& params = recipe.trail_formation ();
    if (!cache || params.sea_level !=
                    terrain::surface_elevation_point (recipe.water_datum ()))
      return terrain::analyze_trail_network (geometry, params);
    if (cache->survey) {
      auto& survey = *cache->survey;
      cache->standing_water =
        terrain::analyze_standing_water (geometry, params.sea_level);
      return terrain::trace_trail_plan (geometry.domain (),
                                        params,
                                        *cache->standing_water,
                                        std::move (survey.trail),
                                        std::move (survey.alignment));
    }
    std::optional<terrain::DrainageGraph> dry_drainage;
    std::optional<terrain::FloodField> flood;
    if (parallel_width () > 1) {
      std::exception_ptr flood_error;
      {
        std::jthread flood_worker ([&] {
          try {
            flood.emplace (
              terrain::analyze_standing_water (geometry, params.sea_level));
          } catch (...) {
            flood_error = std::current_exception ();
          }
        });
        dry_drainage.emplace (terrain::analyze_drainage (geometry));
      }
      if (flood_error)
        std::rethrow_exception (flood_error);
    } else {
      dry_drainage.emplace (terrain::analyze_drainage (geometry));
      flood.emplace (
        terrain::analyze_standing_water (geometry, params.sea_level));
    }
    terrain::TrailNetwork trails =
      terrain::analyze_trail_network (geometry, params, *dry_drainage, *flood);
    cache->standing_water = std::move (*flood);
    return trails;
  }

  Hydrology analyze_hydrology (const map::SurfaceGeometry& geometry,
                               const terrain::WorldRecipe& recipe,
                               const HydrologyProgress& progress,
                               SurfaceBuildCache* cache) {
    auto [standing_water, lakes, drainage] = [&] {
      if (cache && cache->standing_water && cache->lakes && cache->drainage) {
        if (progress) {
          progress (HydrologyStage::StandingWater);
          progress (HydrologyStage::Lakes);
          progress (HydrologyStage::Drainage);
        }
        auto result = std::tuple (std::move (*cache->standing_water),
                                  std::move (*cache->lakes),
                                  std::move (*cache->drainage));
        cache->standing_water.reset ();
        cache->lakes.reset ();
        cache->drainage.reset ();
        return result;
      }
      return drain_surface (geometry, recipe, progress);
    }();
    if (progress)
      progress (HydrologyStage::Channels);
    terrain::FractionalDrainage channels =
      terrain::analyze_fractional_drainage (standing_water, lakes);

    if (progress)
      progress (HydrologyStage::Rivers);
    terrain::RiverNetwork rivers =
      terrain::extract_river_network (standing_water,
                                      lakes,
                                      drainage,
                                      channels,
                                      terrain::visible_river_minimum_area ());

    return Hydrology (std::move (standing_water),
                      std::move (lakes),
                      std::move (drainage),
                      std::move (rivers));
  }

  namespace {
    using spatial::get;

    std::uint32_t vegetation_seed (const terrain::WorldRecipe& recipe) {
      return recipe.seed ().value ^ 0x3b10e5a1U;
    }

    std::uint32_t cover_seed (const terrain::WorldRecipe& recipe) {
      return recipe.seed ().value ^ 0x6f12ad37U;
    }

    // A narrow bundle's columns moved out of a wide one, back in, or dropped.
    template <typename Narrow, typename Wide>
    Narrow extract (Wide& wide) {
      Narrow narrow = Narrow::unallocated (wide.domain ());
      [&]<typename Domain, typename... Quantities> (
        std::type_identity<spatial::Bundle<Domain, Quantities...>>) {
        ((get<Quantities::quantity_spec> (narrow) =
            std::move (get<Quantities::quantity_spec> (wide))),
         ...);
      }(std::type_identity<Narrow> {});
      return narrow;
    }

    template <typename Wide, typename Narrow>
    void install (Wide& wide, Narrow&& narrow) {
      [&]<typename Domain, typename... Quantities> (
        std::type_identity<spatial::Bundle<Domain, Quantities...>>) {
        ((get<Quantities::quantity_spec> (wide) =
            std::move (get<Quantities::quantity_spec> (narrow))),
         ...);
      }(std::type_identity<std::remove_cvref_t<Narrow>> {});
    }

    template <typename Narrow, typename Wide>
    void release_columns (Wide& wide) {
      const auto drop = [] (auto& column) {
        std::remove_reference_t<decltype (column)> ().swap (column);
      };
      [&]<typename Domain, typename... Quantities> (
        std::type_identity<spatial::Bundle<Domain, Quantities...>>) {
        (drop (get<Quantities::quantity_spec> (wide)), ...);
      }(std::type_identity<Narrow> {});
    }

    // How much of the dry ground each species holds the most of, as a
    // reading of the world's handwriting.
    template <typename VegetationBundle>
    void log_vegetation (const VegetationBundle& vegetation,
                         const terrain::WaterSheets& water,
                         const map::SurfaceGeometry& geometry) {
      const auto& ground = spatial::get<terrain::surface_elevation> (geometry);
      const auto& level = spatial::get<terrain::surface_elevation> (water);
      const auto column = [&] (auto quantity) {
        return std::span (spatial::get<quantity> (vegetation));
      };
      const auto trees = std::tuple (column (map::spruce_abundance),
                                     column (map::pine_abundance),
                                     column (map::birch_abundance),
                                     column (map::mountain_birch_abundance));
      const auto field = std::tuple (column (map::lichen_abundance),
                                     column (map::heather_abundance),
                                     column (map::bilberry_abundance),
                                     column (map::sphagnum_abundance),
                                     column (map::dwarf_birch_abundance),
                                     column (map::sedge_abundance),
                                     column (map::alvar_abundance),
                                     column (map::fireweed_abundance),
                                     column (map::spring_fen_abundance));
      const auto tally = [&] (const auto& columns, const char* const* names) {
        constexpr std::size_t n =
          std::tuple_size_v<std::remove_cvref_t<decltype (columns)>>;
        std::array<std::size_t, n + 1> leads {};
        std::size_t dry = 0;
        for (std::size_t i = 0; i < ground.size (); ++i) {
          if (level[i] > ground[i])
            continue;
          ++dry;
          std::size_t best = n;
          proportion_t most = 0.15f * proportion[one];
          std::size_t s = 0;
          std::apply (
            [&] (const auto&... each) {
              ((each[i] > most ? (most = each[i], best = s) : 0, ++s), ...);
            },
            columns);
          ++leads[best];
        }
        for (std::size_t s = 0; s <= n; ++s)
          std::cerr << ' ' << names[s] << ' '
                    << std::lround (100.0 * leads[s] /
                                    std::max<std::size_t> (dry, 1))
                    << '%';
      };
      static const char* const tree_names[] = {
        "spruce", "pine", "birch", "fell-birch", "treeless"
      };
      static const char* const field_names[] = {
        "lichen", "heather", "bilberry", "sphagnum",   "dwarf-birch",
        "sedge",  "alvar",   "fireweed", "spring-fen", "grass"
      };
      std::cerr << "moppe: vegetation: trees";
      tally (trees, tree_names);
      std::cerr << "; field layer";
      tally (field, field_names);
      const auto rock = column (map::bedrock_exposure);
      std::size_t dry = 0, bare = 0;
      for (std::size_t i = 0; i < ground.size (); ++i)
        if (level[i] <= ground[i]) {
          ++dry;
          bare += rock[i] > 0.5f * map::bedrock_exposure[one];
        }
      std::cerr << "; bare rock "
                << std::lround (100.0 * bare / std::max<std::size_t> (dry, 1))
                << '%' << std::endl;
    }
  }

  static auto read_vegetation (const map::SurfaceGeometry& geometry,
                               const terrain::WorldRecipe& recipe,
                               const terrain::TrailUseMap& use,
                               const terrain::FloodField& standing_water,
                               const terrain::LakeCensus& lakes,
                               const terrain::DrainageGraph& drainage,
                               map::RouteClearing clearing,
                               bool keep_context = false) {
    const meters_t water_level = recipe.water_datum ();
    terrain::MoistureMap moisture =
      terrain::analyze_moisture (standing_water, lakes.membership (), drainage);
    // Where the forest stops is a fraction of this world's own relief, not a
    // fixed climb from the sea. A flat island and an alpine world both want a
    // tree line, and they do not want the same one in metres. This fraction
    // sits just under where the terrain shader begins to hold snow, so the
    // last trees thin out into the snowfields instead of ending under them.
    constexpr proportion_t tree_line_share_of_relief = 0.62f * proportion[one];
    const meters_t land_relief = terrain::measure_climatic_relief (
      geometry, terrain::surface_elevation_point (water_level));
    // A near-flat world (the grass laboratory's rolling plain, or any
    // low-forcing recipe) still deserves a terrestrial habitat band: clamp
    // the tree line above the analysis floor instead of refusing to finish
    // the world. Everything on such a plain simply lies below the trees'
    // altitude limit, which is the truthful reading.
    const meters_t tree_line = std::max<meters_t> (
      water_level +
        quantity_cast<isq::length> (tree_line_share_of_relief * land_relief),
      water_level + 21.0f * u::m);
    map::TreeHabitatMap habitat =
      map::analyze_tree_habitat (geometry, moisture, water_level, tree_line);
    map::DisturbanceMap disturbance = map::undisturbed (geometry.domain ());
    std::optional<map::VegetationContext> context;
    map::VegetationMap vegetation = [&] {
      if (!keep_context)
        return map::analyze_vegetation (geometry,
                                        get<terrain::soil_wetness> (moisture),
                                        water_level,
                                        water_level + land_relief,
                                        vegetation_seed (recipe),
                                        disturbance);
      context.emplace (
        map::prepare_vegetation_context (geometry,
                                         get<terrain::soil_wetness> (moisture),
                                         water_level,
                                         water_level + land_relief,
                                         vegetation_seed (recipe)));
      map::VegetationMap map_values =
        map::evaluate_vegetation (*context, disturbance);
      context->release_rock_columns ();
      return map_values;
    }();
    map::ForestCoverMap cover = map::analyze_forest_cover (
      habitat, use, vegetation, cover_seed (recipe), clearing);

    return std::tuple (std::move (moisture),
                       std::move (habitat),
                       std::move (disturbance),
                       std::move (vegetation),
                       std::move (cover),
                       std::move (context));
  }

  std::tuple<terrain::WaterSheets, map::SurfaceReadings>
  analyze_surface (map::SurfaceGeometry& geometry,
                   const terrain::WorldRecipe& recipe,
                   const Hydrology& hydrology,
                   const terrain::TrailUseMap& use,
                   SurfaceBuildCache* cache) {
    MOPPE_PROFILE_ZONE ("game::analyze_surface");
    const auto& [standing_water, lakes, drainage, rivers] = hydrology;
    terrain::WaterSheets sheets = terrain::paint_watercourses (
      geometry, standing_water, lakes, drainage, rivers);
    auto& bed = spatial::get<terrain::surface_elevation> (geometry);
    const bool cleared =
      terrain::clear_river_bed (bed, sheets, drainage, rivers);
    if (terrain::clear_lake_outlets (
          bed, sheets, standing_water, lakes, drainage, rivers) ||
        cleared)
      map::rebuild_geometry (geometry);
    const terrain::Waterline waterline =
      terrain::extract_waterline (geometry, sheets, lakes.membership ());

    auto [moisture, habitat, disturbance, vegetation, cover] = [&] {
      if (cache && cache->moisture && cache->habitat && cache->vegetation) {
        terrain::MoistureMap cached_moisture = std::move (*cache->moisture);
        map::TreeHabitatMap cached_habitat = std::move (*cache->habitat);
        map::VegetationMap cached_vegetation = std::move (*cache->vegetation);
        cache->moisture.reset ();
        cache->habitat.reset ();
        cache->vegetation.reset ();
        map::DisturbanceMap fresh_disturbance =
          map::undisturbed (geometry.domain ());
        map::ForestCoverMap fresh_cover =
          map::analyze_forest_cover (cached_habitat,
                                     use,
                                     cached_vegetation,
                                     cover_seed (recipe),
                                     map::RouteClearing::none);
        return std::tuple (std::move (cached_moisture),
                           std::move (cached_habitat),
                           std::move (fresh_disturbance),
                           std::move (cached_vegetation),
                           std::move (fresh_cover));
      }
      auto [m, h, d, v, c, ctx] = read_vegetation (geometry,
                                                   recipe,
                                                   use,
                                                   standing_water,
                                                   lakes,
                                                   drainage,
                                                   map::RouteClearing::none,
                                                   cache != nullptr);
      if (cache)
        cache->vegetation_context = std::move (ctx);
      return std::tuple (std::move (m),
                         std::move (h),
                         std::move (d),
                         std::move (v),
                         std::move (c));
    }();

    // The join names the readings in the order the bundle declares them; a
    // world is finished when every one of them is present.
    return { std::move (sheets),
             spatial::join (std::move (moisture),
                            terrain::waterline_proximity (
                              waterline,
                              has_provinces (geometry.domain ()) ? 120.f * u::m
                                                                 : 8.f * u::m),
                            map::analyze_geology_materials (geometry),
                            std::move (habitat),
                            std::move (cover),
                            use,
                            std::move (vegetation),
                            std::move (disturbance)) };
  }

  // The baker and live generation must make exactly the same choices.
  static terrain::RouteGraph
  plan_network (const map::SurfaceGeometry& geometry,
                const terrain::WorldRecipe& recipe,
                const terrain::TrailNetwork& trails,
                const terrain::FloodField& standing_water,
                const terrain::DrainageGraph& drainage,
                const terrain::RoadGround& road_ground) {
    const terrain::RiverNetwork no_rivers {};
    terrain::RouteGraph graph = terrain::plan_route_graph (
      geometry.domain (),
      get<terrain::surface_elevation> (geometry),
      standing_water,
      drainage,
      no_rivers,
      road_ground,
      terrain::visible_river_minimum_area (),
      trails.plan.home_base,
      terrain::surface_elevation_point (recipe.water_datum ()),
      recipe.seed ().value ^ 0x5d1c0a7bU);
    std::cerr << "moppe: route-graph: " << graph.places.size () << " places ("
              << graph.report.macro_places << " macro, "
              << graph.report.meso_places << " meso, "
              << graph.report.micro_places << " micro; "
              << graph.report.emergent_places << " emergent), "
              << graph.ways.size () << " ways in "
              << graph.report.total_seconds.numerical_value_in (u::s) << " s"
              << std::endl;
    return graph;
  }

  static terrain::RoadGround
  road_ground_from (const map::ForestCoverMap& cover,
                    const map::VegetationMap& vegetation,
                    const terrain::MoistureMap& moisture) {
    return { .forest_cover = get<map::forest_cover> (cover),
             .mire = get<map::sphagnum_abundance> (vegetation),
             .wetness = get<terrain::soil_wetness> (moisture) };
  }

  RouteSurvey survey_routes (const map::SurfaceGeometry& geometry,
                             const terrain::WorldRecipe& recipe) {
    SurfaceBuildCache cache;
    auto trails = analyze_world_trails (geometry, recipe, &cache);
    auto [standing_water, lakes, drainage] =
      drain_surface (geometry, recipe, {}, std::move (cache.standing_water));
    auto [moisture, habitat, disturbance, vegetation, cover, context] =
      read_vegetation (geometry,
                       recipe,
                       trails.use,
                       standing_water,
                       lakes,
                       drainage,
                       map::RouteClearing::felled,
                       true);
    auto routes = plan_network (geometry,
                                recipe,
                                trails,
                                standing_water,
                                drainage,
                                road_ground_from (cover, vegetation, moisture));
    return { std::move (trails.plan),
             std::move (trails.alignment),
             std::move (routes) };
  }

  std::pair<terrain::RoadNetwork, terrain::TrailUseMap>
  form_world_roads (map::SurfaceGeometry& geometry,
                    const terrain::WorldRecipe& recipe,
                    const terrain::TrailNetwork& trails,
                    SurfaceBuildCache* cache,
                    terrain::RouteGraph* out_route_graph) {
    MOPPE_PROFILE_ZONE ("game::form_world_roads");
    std::optional<terrain::FloodField> precomputed_flood;
    if (cache && cache->standing_water) {
      precomputed_flood = std::move (*cache->standing_water);
      cache->standing_water.reset ();
    }
    auto [standing_water, lakes, drainage] =
      drain_surface (geometry, recipe, {}, std::move (precomputed_flood));
    // Roads avoid mires and dense forest. Compute just their inputs on
    // the unformed terrain. Channels and water sheets belong to the final bed.
    std::optional<terrain::MoistureMap> saved_moisture;
    std::optional<map::TreeHabitatMap> saved_habitat;
    std::optional<map::VegetationMap> saved_vegetation;
    std::optional<map::VegetationContext> saved_context;
    auto roads = [&] {
      const auto project = [&] (terrain::RouteGraph graph) {
        auto network = terrain::to_road_network (graph);
        if (out_route_graph)
          *out_route_graph = std::move (graph);
        return network;
      };
      if (cache && cache->survey) {
        auto surveyed = project (std::move (cache->survey->routes));
        cache->survey.reset ();
        return surveyed;
      }
      auto [moisture, habitat, disturbance, vegetation, cover, context] =
        read_vegetation (geometry,
                         recipe,
                         trails.use,
                         standing_water,
                         lakes,
                         drainage,
                         map::RouteClearing::felled,
                         cache != nullptr);
      const auto road_ground = road_ground_from (cover, vegetation, moisture);
      terrain::RoadNetwork planned;
      if (terrain::wants_convivial_route_graph (geometry.domain ())) {
        planned = project (plan_network (
          geometry, recipe, trails, standing_water, drainage, road_ground));
      } else {
        planned = terrain::plan_roads (
          geometry.domain (),
          get<terrain::surface_elevation> (geometry),
          standing_water,
          drainage,
          road_ground,
          terrain::visible_river_minimum_area (),
          trails.plan.home_base,
          terrain::surface_elevation_point (recipe.water_datum ()),
          recipe.seed ().value ^ 0x5d1c0a7bU);
      }
      if (cache) {
        saved_moisture = std::move (moisture);
        saved_habitat = std::move (habitat);
        saved_vegetation = std::move (vegetation);
        saved_context = std::move (context);
      }
      return planned;
    }();
    const auto built =
      map::form_terrain_roads (geometry, roads, standing_water, drainage);
    std::cerr << "moppe: roads: " << roads.places.size () << " places, "
              << roads.roads.size () << " ways, "
              << built.cut.numerical_value_in (u::m * u::m * u::m)
              << " m3 cut, "
              << built.fill.numerical_value_in (u::m * u::m * u::m)
              << " m3 filled, " << built.steep_points << " of " << built.points
              << " points steeper than the road's grade";
    for (const terrain::Road& road : roads.roads)
      if (road.loop)
        std::cerr << ", a loop round the world";
    std::cerr << std::endl;
    const bool geometry_changed =
      std::ranges::any_of (built.change, [] (terrain::ElevationChange delta) {
        return delta != 0.0f * terrain::surface_elevation[u::m];
      });
    if (geometry_changed) {
      saved_moisture.reset ();
      saved_habitat.reset ();
      saved_vegetation.reset ();
      saved_context.reset ();
      map::rebuild_geometry (geometry);
    } else if (cache) {
      cache->standing_water = std::move (standing_water);
      cache->lakes = std::move (lakes);
      cache->drainage = std::move (drainage);
      cache->moisture = std::move (saved_moisture);
      cache->habitat = std::move (saved_habitat);
      cache->vegetation = std::move (saved_vegetation);
      cache->vegetation_context = std::move (saved_context);
    }
    terrain::TrailUseMap use = trails.use;
    auto& tread = spatial::get<map::trail_influence> (use);
    for (std::size_t cell = 0; cell < tread.size (); ++cell)
      tread[cell] =
        std::max (tread[cell],
                  quantity_cast<map::trail_influence> (built.influence[cell]));
    return { std::move (roads), std::move (use) };
  }

  void disturb_surface (const map::SurfaceGeometry& geometry,
                        const terrain::WorldRecipe& recipe,
                        const terrain::WaterSheets& water,
                        const terrain::RoadNetwork& roads,
                        map::SurfaceReadings& readings,
                        SurfaceBuildCache* cache,
                        const terrain::RouteGraph* route_graph) {
    MOPPE_PROFILE_ZONE ("game::disturb_surface");
    map::DisturbanceMap disturbance =
      plan_disturbance (geometry,
                        readings,
                        water,
                        roads,
                        recipe.seed ().value ^ 0x7d15ba7eU,
                        route_graph);
    if (cache && cache->vegetation_context) {
      map::apply_disturbed_vegetation (
        *cache->vegetation_context, disturbance, cover_seed (recipe), readings);
      cache->vegetation_context.reset ();
      install (readings, std::move (disturbance));
      log_vegetation (readings, water, geometry);
      return;
    }
    // Release the undisturbed vegetation, cover, and disturbance columns
    // before recomputing vegetation so old and new bundles do not overlap.
    release_columns<map::VegetationMap> (readings);
    release_columns<map::ForestCoverMap> (readings);
    release_columns<map::DisturbanceMap> (readings);
    const meters_t land_top =
      recipe.water_datum () +
      terrain::measure_climatic_relief (
        geometry, terrain::surface_elevation_point (recipe.water_datum ()));
    map::VegetationMap vegetation =
      map::analyze_vegetation (geometry,
                               get<terrain::soil_wetness> (readings),
                               recipe.water_datum (),
                               land_top,
                               vegetation_seed (recipe),
                               disturbance);
    log_vegetation (vegetation, water, geometry);
    map::TreeHabitatMap habitat = extract<map::TreeHabitatMap> (readings);
    terrain::TrailUseMap use = extract<terrain::TrailUseMap> (readings);
    map::ForestCoverMap cover = map::analyze_forest_cover (
      habitat, use, vegetation, cover_seed (recipe), map::RouteClearing::none);
    install (readings, std::move (habitat));
    install (readings, std::move (use));
    install (readings, std::move (vegetation));
    install (readings, std::move (cover));
    install (readings, std::move (disturbance));
  }

  void GeneratedWorld::capture_coarse_drainage () {
    if (!m_coarse_drainage_log2.empty () || !m_build || !m_build->hydrology)
      return;
    const terrain::TerrainDomain& domain = m_surface.domain ();
    if (!terrain::wants_fine_terrain_refinement (domain))
      return;
    const auto& drainage =
      std::get<terrain::DrainageGraph> (*m_build->hydrology);
    const auto areas = drainage.contributing_areas ();
    if (areas.size () != domain.size ())
      return;
    const square_meters_t cell_area = domain.cell_area ();
    m_coarse_drainage_log2.resize (areas.size ());
    parallel_for (
      areas.size (), 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i)
          m_coarse_drainage_log2[i] =
            terrain::encode_coarse_drainage_log2 (areas[i], cell_area);
      });
  }

  // A road is made of what it crosses. The same readings that chose the
  // trees beside it say how it wears. A cached world leaves its soil
  // wetness on disk, so ask the plants that grow in it.
  void GeneratedWorld::read_road_ground () {
    if (!m_build)
      return;
    const auto& readings = m_build->readings;
    const auto period = plan_extent (m_surface.domain ().period_x (),
                                     m_surface.domain ().period_z ());
    m_road_surface.read_ground ([&] (plan_position_t p) {
      const auto at = at_height (terrain::wrap (p, period), 0.f * u::m);
      const auto read = [&]<auto field> () {
        return spatial::sample<field> (readings, at).numerical_value_in (one);
      };
      const auto wet = read.template operator()<map::surface_moisture> ();
      const auto peat = read.template operator()<map::sphagnum_abundance> ();
      const auto sedge = read.template operator()<map::sedge_abundance> ();
      const auto rock = read.template operator()<map::bedrock_exposure> ();
      const auto cut = read.template operator()<map::erosion_exposure> ();
      const auto laid = read.template operator()<map::deposition_cover> ();
      const auto lime = read.template operator()<map::limestone_cover> ();
      const terrain::BedGround ground {
        .damp = std::min (1.f, 1.25f * wet + .8f * peat + .5f * sedge) *
                proportion[one],
        .stone = std::clamp (.30f + .62f * rock + .80f * cut - .80f * laid -
                               .30f * peat,
                             0.f,
                             1.f) *
                 proportion[one],
        .lime = lime * proportion[one],
        .rock = rock * proportion[one],
        .wood = read.template operator()<map::forest_cover> () * proportion[one]
      };
      return ground;
    });
    // One line a place: where, damp, stone, care, lime, rock and wood,
    // then the height, the half width and how the way lies.
    if (environment ("MOPPE_ROAD_GROUND"))
      for (const auto& road : m_roads.roads)
        for (const auto& p : road.points) {
          const auto lane = m_road_surface.nearest (terrain::wrap (p, period));
          if (!lane.found || lane.paved || lane.bridge || lane.tunnel)
            continue;
          const auto ground = m_road_surface.bed_ground (lane);
          std::cerr << "RG " << meters_value (x_of (p)) << ' '
                    << meters_value (z_of (p));
          for (const auto share : { ground.damp,
                                    ground.stone,
                                    ground.care,
                                    ground.lime,
                                    ground.rock,
                                    ground.wood })
            std::cerr << ' ' << share.numerical_value_in (one);
          std::cerr << ' ' << terrain::surface_elevation_value (lane.centre)
                    << ' ' << meters_value (lane.half_width) << ' '
                    << (lane.benched ? "benched" : "laid") << '\n';
        }
  }

  void GeneratedWorld::trim_for_play () {
    if (!m_build)
      return;
    const auto release = [] (auto& column) {
      std::remove_reference_t<decltype (column)> ().swap (column);
    };
    if (m_build->hydrology) {
      capture_coarse_drainage ();
      const auto bodies = lake_census ().water_bodies ();
      m_runtime_bodies.assign (bodies.begin (), bodies.end ());
      m_runtime_rivers =
        std::move (std::get<terrain::RiverNetwork> (*m_build->hydrology));
      m_build->hydrology.reset ();
    }
    release (spatial::get<terrain::sediment_thickness> (m_surface));
    release (spatial::get<map::eroded_surface_material> (m_surface));
    release (spatial::get<map::deposited_surface_material> (m_surface));
    release (m_trails.earthwork_delta);
    release (spatial::get<map::trail_influence> (m_trails.use));
    release (spatial::get<map::home_base_influence> (m_trails.use));
    release (spatial::get<terrain::soil_wetness> (m_build->readings));
  }

  void GeneratedWorld::enter_play_fields (bool fingerprint) {
    if (!m_build)
      return;
    const auto release = [] (auto& column) {
      std::remove_reference_t<decltype (column)> ().swap (column);
    };
    if (m_build->hydrology) {
      capture_coarse_drainage ();
      const auto bodies = lake_census ().water_bodies ();
      m_runtime_bodies.assign (bodies.begin (), bodies.end ());
      m_runtime_rivers =
        std::move (std::get<terrain::RiverNetwork> (*m_build->hydrology));
      m_build->hydrology.reset ();
    }
    // Drop non-play readings and unused surface/trail columns before
    // allocating the compact play cover grids and runtime water.
    [&]<typename Domain, typename... Field> (
      std::type_identity<spatial::Bundle<Domain, Field...>>) {
      auto drop_if_unused = [&]<typename Q> () {
        if constexpr (!PlayFields::contains<Q::quantity_spec> &&
                      Q::quantity_spec != terrain::waterline_distance)
          release (spatial::get<Q::quantity_spec> (m_build->readings));
      };
      (drop_if_unused.template operator()<Field> (), ...);
    }(std::type_identity<map::SurfaceReadings> {});

    release (spatial::get<terrain::sediment_thickness> (m_surface));
    release (spatial::get<terrain::terrain_normal> (m_surface));
    release (spatial::get<map::eroded_surface_material> (m_surface));
    release (spatial::get<map::deposited_surface_material> (m_surface));
    release (m_trails.earthwork_delta);
    release (spatial::get<map::trail_influence> (m_trails.use));
    release (spatial::get<map::home_base_influence> (m_trails.use));

    const auto& d = m_surface.domain ();
    [&]<typename Domain, typename... Field> (
      std::type_identity<spatial::Bundle<Domain, Field...>>) {
      // Each task owns its packed tile directory, byte stream, and source
      // column, releasing the float column immediately after packing.
      if (fingerprint)
        m_field_key.resize (PlayFields::column_count + 2);
      const auto pack = [&]<typename Q> () {
        constexpr auto i = PlayFields::spec_index<Q::quantity_spec>;
        auto& grid = m_cover[i];
        const auto assign = [&] (auto& column, std::uint8_t shift) {
          if (fingerprint)
            m_field_key[i] = RasterCache::digest (column);
          grid.assign (d, column, shift);
          release (column);
        };
        if constexpr (Q::quantity_spec == map::snow_support) {
          auto& column = spatial::get<map::snow_support> (m_surface);
          assign (column, 0);
        } else {
          // Macro forest-ecology channels vary smoothly over tens of metres;
          // packing them at quarter resolution (1024^2 on a 4096^2 world)
          // keeps runtime ground cover flat (~60 MiB) at all world sizes.
          constexpr bool macro_forest =
            Q::quantity_spec == map::tree_habitat ||
            Q::quantity_spec == map::home_base_influence ||
            Q::quantity_spec == map::spruce_abundance ||
            Q::quantity_spec == map::pine_abundance ||
            Q::quantity_spec == map::birch_abundance ||
            Q::quantity_spec == map::stand_recovery ||
            Q::quantity_spec == map::burn_recency;
          const uint8_t shift =
            (macro_forest && d.width () >= 256 && d.height () >= 256) ? 2 : 0;
          assign (spatial::get<Q::quantity_spec> (m_build->readings), shift);
        }
      };
      const std::array<std::function<void ()>, sizeof...(Field)> tasks { [&] {
        pack.template operator()<Field> ();
      }... };
      parallel_for (tasks.size (), 1, [&] (size_t first, size_t last) {
        for (size_t i = first; i < last; ++i)
          tasks[i]();
      });
    }(std::type_identity<PlayFields> {});
    {
      auto& wl = spatial::get<terrain::waterline_distance> (m_build->readings);
      if (!wl.empty ()) {
        std::vector<proportion_t> norm (wl.size ());
        parallel_for (wl.size (), 16384, [&] (size_t begin, size_t end) {
          for (size_t i = begin; i < end; ++i)
            norm[i] =
              std::clamp (
                (wl[i] / (8.0f * u::m)).numerical_value_in (one), 0.0f, 1.0f) *
              proportion[one];
        });
        m_waterline_cover.assign (d, norm);
        release (wl);
      }
    }
    if (environment ("MOPPE_MEMORY_REPORT")) {
      size_t bytes = m_waterline_cover.storage_bytes ();
      for (const auto& grid : m_cover)
        bytes += grid.storage_bytes ();
      std::cerr << "moppe: runtime ground cover " << bytes << " bytes\n";
    }
    const auto& ground = spatial::get<terrain::surface_elevation> (m_surface);
    if (fingerprint) {
      m_field_key[PlayFields::column_count] = RasterCache::digest (ground);
      m_field_key.back () = RasterCache::digest (
        spatial::get<terrain::surface_elevation> (m_build->water));
    }
    m_runtime_water.emplace (m_build->water, ground);
    m_build.reset ();
  }

  ForestPlan GeneratedWorld::take_forest_plan () noexcept {
    ForestPlan plan;
    plan.sites = std::move (m_forest.sites);
    spatial::LargeVector<ForestSite> ().swap (m_forest.sites);
    plan.period = m_forest.period;
    return plan;
  }

  void GeneratedWorld::enter_play () {
    enter_play_fields ();
    spatial::LargeVector<ForestSite> ().swap (m_forest.sites);
  }

  GeneratedWorld::GeneratedWorld (WorldParams params,
                                  terrain::WorldRecipe recipe,
                                  map::SurfaceGeometry surface,
                                  Hydrology hydrology,
                                  terrain::WaterSheets water,
                                  terrain::TrailNetwork trails,
                                  map::SurfaceReadings readings,
                                  terrain::RoadNetwork roads,
                                  ForestPlan forest,
                                  terrain::RouteGraph route_graph)
      : m_params (bind_world_params (params, recipe)),
        m_recipe (std::move (recipe)), m_surface (std::move (surface)),
        m_build (BuildFields {
          std::move (hydrology), std::move (water), std::move (readings) }),
        m_trails (std::move (trails)),
        m_roads (terrain::consolidate_trails (
          std::move (roads),
          plan_extent (m_surface.domain ().period_x (),
                       m_surface.domain ().period_z ()))),
        m_route_graph (std::move (route_graph)),
        m_road_surface (m_roads,
                        plan_extent (m_surface.domain ().period_x (),
                                     m_surface.domain ().period_z ())),
        m_forest (std::move (forest)) {
    if (terrain::join_river_surface (
          m_build->water,
          spatial::get<terrain::surface_elevation> (m_surface),
          rivers (),
          &m_road_surface))
      map::rebuild_geometry (m_surface);
    const auto period = plan_extent (m_surface.domain ().period_x (),
                                     m_surface.domain ().period_z ());
    // Two worlds are the same place only if every height agrees. Reading
    // them all takes as long as the rest of this, so do it alongside.
    const auto include = [] (std::uint32_t& tag, const auto& values) {
      for (const auto byte : std::as_bytes (std::span (values))) {
        tag ^= std::to_integer<std::uint8_t> (byte);
        tag *= 16777619U;
      }
    };
    auto land_tag = std::async (
      MOPPE_THREADLESS ? std::launch::deferred : std::launch::async, [&] {
        std::uint32_t tag = 2166136261U;
        include (tag, recipe_cache_identity (m_recipe));
        include (tag, spatial::get<terrain::surface_elevation> (m_surface));
        return tag;
      });
    auto club = terrain::plan_downhills (
      m_trails.alignment.points,
      m_roads,
      m_road_surface,
      period,
      [&] (plan_position_t p) {
        const auto at = at_height (terrain::wrap (p, period), 0.f * u::m);
        return terrain::RidingGround {
          spatial::sample<terrain::surface_elevation> (m_surface, at),
          spatial::sample<terrain::surface_elevation> (m_build->water, at)
        };
      },
      true);
    m_trails.downhills = std::move (club.runs);
    name_downhills (m_trails.downhills, m_recipe.seed ().value);
    constexpr auto cube = u::m * u::m * u::m;
    std::cerr << "moppe: club: " << m_trails.downhills.size () << " runs, "
              << club.spent.numerical_value_in (cube) << " of "
              << club.budget.numerical_value_in (cube) << " m3 of work\n";
    m_road_surface.add_circuit (m_trails.alignment.points);
    for (const auto& run : m_trails.downhills) {
      m_road_surface.add_downhill (run);
      const auto top = run.points.front ();
      std::cerr << "moppe: " << run.name << " at " << meters_value (x_of (top))
                << ' ' << meters_value (z_of (top)) << ", "
                << meters_value (run.length) << " m, " << run.jumps.size ()
                << " jumps, " << run.cut.numerical_value_in (cube) << " cut, "
                << run.fill.numerical_value_in (cube) << " filled\n";
      if (environment ("MOPPE_DOWNHILL_TRACE")) {
        for (std::size_t i = 0; i < run.points.size (); ++i) {
          const auto pt = run.points[i];
          std::cerr << "MX " << i << ' ' << meters_value (x_of (pt)) << ' '
                    << meters_value (z_of (pt)) << ' '
                    << terrain::surface_elevation_value (run.heights[i]) << ' '
                    << terrain::surface_elevation_value (
                         spatial::sample<terrain::surface_elevation> (
                           m_surface,
                           at_height (terrain::wrap (pt, period), 0.f * u::m)))
                    << '\n';
        }
      }
    }
    read_road_ground ();

    m_road_surface.place_guardrails (m_roads, [&] (plan_position_t at) {
      const position_t ground =
        at_height (terrain::wrap (at, period), 0.f * u::m);
      return spatial::sample<terrain::surface_elevation> (m_surface, ground);
    });
    {
      auto tag = land_tag.get ();
      // Tree spacing and the ice line also change collision geometry.
      if (m_params.landscape.levels != Landscape {}.levels)
        include (tag, m_params.landscape.levels);
      for (const auto& pin : m_params.landscape.pins) {
        include (tag, std::array { static_cast<std::uint32_t> (pin.site) });
        include (tag,
                 std::array { meters_value (x_of (pin.at)),
                              meters_value (z_of (pin.at)) });
      }
      // Two surveys can have identical elevations yet different trails,
      // fingerposts and cover. Do not mix their multiplayer sessions.
      for (const auto& road : m_roads.roads) {
        const auto count = static_cast<std::uint32_t> (road.points.size ());
        include (tag,
                 std::array { count, static_cast<std::uint32_t> (road.tier) });
        include (tag, road.points);
      }
      for (const auto& run : m_trails.downhills) {
        include (tag, run.approach);
        include (tag, run.points);
        include (tag, run.heights);
        include (tag, run.outslope);
      }
      m_world_tag = tag;
    }
    // Where the longest stands, to aim a camera at.
    std::size_t posts = 0;
    const terrain::Guardrail* longest = nullptr;
    for (const terrain::Guardrail& run : m_road_surface.guardrails ()) {
      posts += run.posts.size ();
      if (!longest || run.posts.size () > longest->posts.size ())
        longest = &run;
    }
    std::cerr << "moppe: guardrails: " << m_road_surface.guardrails ().size ()
              << " runs, " << posts << " posts";
    if (longest) {
      const terrain::Guardrail::Post& end = longest->posts.front ();
      const plan_position_t at = terrain::wrap (end.at, period);
      std::cerr << "; the longest begins at " << meters_value (x_of (at)) << ' '
                << terrain::surface_elevation_value (end.rail) << ' '
                << meters_value (z_of (at)) << " facing out "
                << plan_value (end.out).x () << ' '
                << plan_value (end.out).z ();
    }
    std::cerr << '\n';
    if (m_build) {
      std::size_t flooded_pts = 0;
      meters_t deepest = 0.0f * u::m;
      for (std::size_t r = 0; r < m_roads.roads.size (); ++r) {
        const terrain::Road& road = m_roads.roads[r];
        if (road.kind != terrain::Road::Kind::Road ||
            road.heights.size () != road.points.size ())
          continue;
        std::vector<bool> bridged (road.points.size (), false);
        for (const terrain::RoadBridge& b : road.bridges)
          for (std::size_t k = b.first; k <= b.last && k < bridged.size (); ++k)
            bridged[k] = true;
        for (std::size_t i = 0; i < road.points.size (); ++i) {
          if (bridged[i])
            continue;
          const plan_position_t wp = terrain::wrap (road.points[i], period);
          const position_t at = at_height (wp, 0.0f * u::m);
          const terrain::SurfaceElevation field =
            spatial::sample<terrain::surface_elevation> (m_surface, at);
          const terrain::SurfaceElevation road_y =
            m_road_surface.ground (wp, field);
          const terrain::SurfaceElevation water_y =
            spatial::sample<terrain::surface_elevation> (m_build->water, at);
          const meters_t sub = quantity_cast<isq::length> (water_y - road_y);
          const meters_t over_ground =
            quantity_cast<isq::length> (water_y - field);
          if (over_ground > 0.05f * u::m && sub > 0.05f * u::m) {
            ++flooded_pts;
            deepest = std::max (deepest, sub);
          }
        }
      }
      if (flooded_pts > 0)
        std::cerr << "moppe: road-water audit: " << flooded_pts
                  << " flooded points, deepest=" << meters_value (deepest)
                  << " m\n";
    }
  }
}
