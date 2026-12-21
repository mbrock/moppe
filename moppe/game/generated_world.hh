#ifndef MOPPE_GAME_GENERATED_WORLD_HH
#define MOPPE_GAME_GENERATED_WORLD_HH

#include <moppe/game/cover_grid.hh>
#include <moppe/game/forest_plan.hh>
#include <moppe/map/surface.hh>
#include <moppe/shared/world.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/site_earthworks.hh>
#include <moppe/terrain/trail.hh>
#include <moppe/terrain/water_view.hh>
#include <moppe/terrain/world_recipe.hh>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace moppe::game {
  enum class HydrologyStage {
    StandingWater,
    Lakes,
    Drainage,
    Channels,
    Rivers,
  };

  using HydrologyProgress = std::function<void (HydrologyStage)>;

  // What analyzing a world's water leaves behind, in the order the stages
  // derive it.
  using Hydrology = std::tuple<terrain::FloodField,
                               terrain::LakeCensus,
                               terrain::DrainageGraph,
                               terrain::RiverNetwork>;

  // A survey holds only decisions made on the ungraded land. Road beds,
  // water, forest and the physical trail footprints still use today's code.
  struct RouteSurvey {
    terrain::TrailPlan trail;
    terrain::TrailAlignment alignment;
    terrain::RouteGraph routes;
  };

  RouteSurvey survey_routes (const map::SurfaceGeometry& geometry,
                             const terrain::WorldRecipe& recipe);

  // Intermediate analysis carried across trails -> roads -> hydrology ->
  // surface -> disturbance so unchanged fields are not recomputed.
  struct SurfaceBuildCache {
    std::optional<RouteSurvey> survey;
    std::optional<terrain::FloodField> standing_water;
    std::optional<terrain::LakeCensus> lakes;
    std::optional<terrain::DrainageGraph> drainage;
    std::optional<terrain::MoistureMap> moisture;
    std::optional<map::TreeHabitatMap> habitat;
    std::optional<map::VegetationMap> vegetation;
    std::optional<map::VegetationContext> vegetation_context;
  };

  // The recipe is authoritative for a world's extent, resolution, and datum,
  // both before it is generated and after.
  WorldParams bind_world_params (WorldParams params,
                                 const terrain::WorldRecipe& recipe);

  // Analyze the trail network on GEOMETRY, optionally storing its standing
  // water field in CACHE for form_world_roads to reuse on the same surface.
  terrain::TrailNetwork
  analyze_world_trails (const map::SurfaceGeometry& geometry,
                        const terrain::WorldRecipe& recipe,
                        SurfaceBuildCache* cache = nullptr);

  Hydrology analyze_hydrology (const map::SurfaceGeometry& geometry,
                               const terrain::WorldRecipe& recipe,
                               const HydrologyProgress& progress = {},
                               SurfaceBuildCache* cache = nullptr);

  // Painted water and the readings over the ground arrive together: the
  // waterline the readings measure against comes from the sheets.
  std::tuple<terrain::WaterSheets, map::SurfaceReadings>
  analyze_surface (map::SurfaceGeometry& geometry,
                   const terrain::WorldRecipe& recipe,
                   const Hydrology& hydrology,
                   const terrain::TrailUseMap& use,
                   SurfaceBuildCache* cache = nullptr);

  // Form the road bed and return its combined road and trail influence.
  // On macro worlds (>= 20 km) or when MOPPE_ROUTE_GRAPH=1, plans the full
  // 5-tier convivial RouteGraph and projects it into RoadNetwork for earthwork.
  // Run the full hydrology and surface analysis on the resulting ground.
  std::pair<terrain::RoadNetwork, terrain::TrailUseMap>
  form_world_roads (map::SurfaceGeometry& geometry,
                    const terrain::WorldRecipe& recipe,
                    const terrain::TrailNetwork& trails,
                    SurfaceBuildCache* cache = nullptr,
                    terrain::RouteGraph* out_route_graph = nullptr);

  // What has happened to the ground since (game/disturbance.hh): the fires,
  // the pastures of the places the roads join, and the roads' verges,
  // written into READINGS -- which analyze_surface leaves undisturbed --
  // with the vegetation and the forest cover read again over them.
  void disturb_surface (const map::SurfaceGeometry& geometry,
                        const terrain::WorldRecipe& recipe,
                        const terrain::WaterSheets& water,
                        const terrain::RoadNetwork& roads,
                        map::SurfaceReadings& readings,
                        SurfaceBuildCache* cache = nullptr,
                        const terrain::RouteGraph* route_graph = nullptr);

  // A generated world's durable, renderer-free artifacts. It is assembled
  // from finished parts, so holding one means the world is complete; the
  // build itself lives in world_loading.
  class GeneratedWorld {
  public:
    GeneratedWorld (WorldParams params,
                    terrain::WorldRecipe recipe,
                    map::SurfaceGeometry surface,
                    Hydrology hydrology,
                    terrain::WaterSheets water,
                    terrain::TrailNetwork trails,
                    map::SurfaceReadings readings,
                    terrain::RoadNetwork roads,
                    ForestPlan forest,
                    terrain::RouteGraph route_graph = {});
    GeneratedWorld (const GeneratedWorld&) = delete;
    GeneratedWorld& operator= (const GeneratedWorld&) = delete;
    GeneratedWorld (GeneratedWorld&&) = delete;
    GeneratedWorld& operator= (GeneratedWorld&&) = delete;

    const WorldParams& params () const noexcept {
      return m_params;
    }

    const terrain::WorldRecipe& recipe () const noexcept {
      return m_recipe;
    }

    const map::SurfaceGeometry& surface () const noexcept {
      return m_surface;
    }

    const Hydrology& hydrology () const {
      return m_build.value ().hydrology.value ();
    }

    const terrain::FloodField& standing_water () const {
      return std::get<terrain::FloodField> (hydrology ());
    }

    const terrain::LakeCensus& lake_census () const {
      return std::get<terrain::LakeCensus> (hydrology ());
    }

    std::span<const terrain::WaterBody> water_bodies () const {
      return m_build && m_build->hydrology
               ? lake_census ().water_bodies ()
               : std::span<const terrain::WaterBody> (m_runtime_bodies);
    }

    const terrain::DrainageGraph& drainage () const {
      return std::get<terrain::DrainageGraph> (hydrology ());
    }

    const terrain::RiverNetwork& rivers () const noexcept {
      return m_build && m_build->hydrology
               ? std::get<terrain::RiverNetwork> (*m_build->hydrology)
               : m_runtime_rivers;
    }

    const map::SurfaceReadings& readings () const {
      return m_build.value ().readings;
    }

    const terrain::WaterSheets& water_surface () const {
      return m_build.value ().water;
    }

    terrain::WaterView water_view () const {
      return m_build ? terrain::WaterView (&m_build->water)
                     : terrain::WaterView (m_runtime_water.value ());
    }

    void add_footpath (std::span<const plan_position_t> points) {
      m_road_surface.add_footpath (points);
    }

    void add_driveway (std::span<const plan_position_t> points) {
      m_road_surface.add_driveway (points);
    }

    void add_tunnel_bore (std::span<const plan_position_t> points,
                          std::span<const terrain::SurfaceElevation> heights,
                          meters_t half_width,
                          meters_t extra_vault = 0.0f * u::m) {
      m_road_surface.add_tunnel_bore (points, heights, half_width, extra_vault);
    }

    // Grades the in-memory terrain surface (and build-time soil exposure
    // readings, while present) with engineered cut-and-fill site pads.
    void apply_earthworks (const terrain::SiteEarthworks& earthworks) {
      auto& build = m_build.value ();
      earthworks.apply_to_surface (
        m_surface,
        &build.readings,
        spatial::get<terrain::surface_elevation> (build.water));
    }

    // The ground cover, open to changes until play begins. The cache is
    // already written, so nothing done here outlives this visit.
    map::SurfaceReadings& arriving_readings () {
      return m_build.value ().readings;
    }

    // Drop generation-only fields (hydrology grids, earthwork, sediment, and
    // unused readings) after saving the cache and before play activation.
    void trim_for_play ();

    // Release the build-time fields (hydrology, water sheets, surface
    // readings, and non-elevation surface columns) into compact runtime
    // grids, while keeping the forest plan until the forest is built.
    void enter_play_fields (bool fingerprint = false);

    // Optional fingerprints of the graded ground, water levels and cover
    // columns before their full-precision sources were released.
    std::span<const std::uint64_t> play_field_key () const noexcept {
      return m_field_key;
    }

    // Move the forest sites out to build the forest, preserving period.
    ForestPlan take_forest_plan () noexcept;

    // Release the analysis after painting the map, uploading textures and
    // placing inhabitants. Sessions retain the elevation buffer in place.
    void enter_play ();

    template <auto Field>
    auto reading (const position_t& at) const {
      if (m_build) {
        if constexpr (Field == map::snow_support)
          return spatial::sample<Field> (m_surface, at);
        else
          return spatial::sample<Field> (m_build->readings, at);
      }
      return spatial::sample_field (m_surface.domain (), at, [&] (auto site) {
        const auto value = m_cover[PlayFields::spec_index<Field>].at (site);
        return (value / 255.f) * Field[one];
      });
    }

    template <auto Field>
    auto reading_at_cell (terrain::TerrainIndex site) const {
      if (m_build) {
        const std::size_t index = m_surface.domain ().offset (site);
        if constexpr (Field == map::snow_support)
          return spatial::get<Field> (m_surface)[index];
        else
          return spatial::get<Field> (m_build->readings)[index];
      }
      const auto value = m_cover[PlayFields::spec_index<Field>].at (site);
      return (value / 255.f) * Field[one];
    }

    terrain::WaterlineDistance
    waterline_at_cell (terrain::TerrainIndex site) const {
      if (m_build)
        return spatial::get<terrain::waterline_distance> (
          m_build->readings)[m_surface.domain ().offset (site)];
      const auto value = m_waterline_cover.at (site);
      return (static_cast<float> (value) / 255.0f) * 8.0f *
             terrain::waterline_distance[u::m];
    }

    const terrain::TrailNetwork& trails () const noexcept {
      return m_trails;
    }

    const terrain::RoadNetwork& roads () const noexcept {
      return m_roads;
    }

    // The multi-tier convivial route graph (RFC-016): hubs, trails, viewshed-
    // oriented benches, campsites, gardens, fountains, and waypoints.
    const terrain::RouteGraph& route_graph () const noexcept {
      return m_route_graph;
    }

    // The built roads exactly, for the renderer and for footing.
    const terrain::RoadSurface& road_surface () const noexcept {
      return m_road_surface;
    }

    void capture_coarse_drainage ();

    const std::vector<std::uint8_t>& coarse_drainage_log2 () const noexcept {
      return m_coarse_drainage_log2;
    }

    const ForestPlan& forest () const noexcept {
      return m_forest;
    }

    // FNV-1a of the recipe, finished elevations and road/trail alignments.
    // Computed on the loading worker so multiplayer can start any time.
    std::uint32_t world_tag () const noexcept {
      return m_world_tag;
    }

    terrain::EvolutionBackend evolution_backend () const noexcept {
      return m_evolution_backend;
    }

    void set_evolution_backend (terrain::EvolutionBackend backend) noexcept {
      m_evolution_backend = backend;
    }

  private:
    WorldParams m_params;
    terrain::WorldRecipe m_recipe;
    map::SurfaceGeometry m_surface;
    std::uint32_t m_world_tag = 0;
    terrain::EvolutionBackend m_evolution_backend =
      terrain::EvolutionBackend::Cpu;
    struct BuildFields {
      std::optional<Hydrology> hydrology;
      terrain::WaterSheets water;
      map::SurfaceReadings readings;
    };
    std::optional<BuildFields> m_build;
    terrain::RiverNetwork m_runtime_rivers;
    std::vector<terrain::WaterBody> m_runtime_bodies;
    std::vector<std::uint8_t> m_coarse_drainage_log2;
    std::optional<terrain::RuntimeWater> m_runtime_water;
    // The first five lanes feed wheel and snow physics. The rest supply
    // animals choosing pasture and tile-local streaming forest generation.
    using PlayFields = spatial::Bundle<terrain::TerrainDomain,
                                       map::TrailInfluence,
                                       map::ErosionExposure,
                                       map::DepositionCover,
                                       map::SurfaceMoisture,
                                       map::SnowSupport,
                                       map::GrazingPressure,
                                       map::ForestCover,
                                       map::DwarfBirchAbundance,
                                       map::MountainBirchAbundance,
                                       map::LichenAbundance,
                                       map::SphagnumAbundance,
                                       map::TreeHabitat,
                                       map::HomeBaseInfluence,
                                       map::SpruceAbundance,
                                       map::PineAbundance,
                                       map::BirchAbundance,
                                       map::StandRecovery,
                                       map::BurnRecency,
                                       map::BedrockExposure,
                                       map::AlvarAbundance>;
    std::array<CoverGrid, PlayFields::column_count> m_cover;
    CoverGrid m_waterline_cover;
    std::vector<std::uint64_t> m_field_key;
    terrain::TrailNetwork m_trails;
    terrain::RoadNetwork m_roads;
    terrain::RouteGraph m_route_graph;
    terrain::RoadSurface m_road_surface;
    ForestPlan m_forest;
  };
}

#endif
