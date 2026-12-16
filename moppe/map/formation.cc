// The initial elevation and uplift fields and the stream-power solver.
// Shared by world construction and the flight atelier before there are
// roads, vegetation or a renderer.
#include <moppe/map/surface.hh>
#include <moppe/profile.hh>
#include <moppe/spatial/bundle_operations.hh>

#include <algorithm>
#include <ranges>

namespace moppe::map {
  namespace {
    constexpr auto coastline = 0.4f * terrain::continent_shape[one];
    constexpr meters_t initial_land_relief = 20.0f * u::m;
    constexpr meters_t initial_bathymetric_relief = 240.0f * u::m;
    constexpr auto maximum_uplift_m_per_year =
      0.001f * u::m / moppe::astronomy::Julian_year;

    void reset_material_history (SurfaceGeometry& surface) {
      std::ranges::fill (spatial::get<terrain::sediment_thickness> (surface),
                         0.0f * terrain::sediment_thickness[u::m]);
      std::ranges::fill (spatial::get<eroded_surface_material> (surface),
                         0.0f * eroded_surface_material[u::m]);
      std::ranges::fill (spatial::get<deposited_surface_material> (surface),
                         0.0f * deposited_surface_material[u::m]);
    }

    // The solver answers in linear buffers, so this is where those meet the
    // surface's typed columns. The geological material histories deliberately
    // exclude the later trail earthwork pass.
    void
    set_evolution_result (SurfaceGeometry& surface,
                          const terrain::StreamPowerEvolutionResult& result) {
      const terrain::TerrainDomain& domain = surface.domain ();
      for (const terrain::TerrainIndex site : spatial::sites (surface)) {
        const std::size_t offset = domain.offset (site);
        const auto row = surface[site];
        spatial::get<terrain::surface_elevation> (surface[site]) =
          result.heights[offset];
        spatial::get<terrain::sediment_thickness> (row) =
          result.sediment_thickness[offset];
        spatial::get<eroded_surface_material> (row) +=
          result.eroded_thickness[offset].numerical_value_in (u::m) *
          eroded_surface_material[u::m];
        spatial::get<deposited_surface_material> (row) +=
          result.deposited_thickness[offset].numerical_value_in (u::m) *
          deposited_surface_material[u::m];
      }
    }
  }

  std::vector<meters_per_julian_year_t>
  initialize_terrain (SurfaceGeometry& surface,
                      terrain::Seed seed,
                      meters_t water_datum,
                      const terrain::GeologicalProgress& progress,
                      std::stop_token stop) {
    MOPPE_PROFILE_ZONE ("terrain.initialize");
    terrain::GeologicalSections geology =
      terrain::generate_geology (surface.domain (), seed, progress, stop);
    std::vector<meters_per_julian_year_t> uplift;
    uplift.reserve (geology.size ());
    for (const terrain::TerrainIndex site : spatial::sites (surface)) {
      const auto ground = geology[site];
      const auto land =
        spatial::get<terrain::continent_shape> (ground) - coastline;
      const meters_t relief = land < 0.0f * terrain::continent_shape[one]
                                ? initial_bathymetric_relief
                                : initial_land_relief;
      spatial::get<terrain::surface_elevation> (surface[site]) =
        terrain::surface_elevation_point (water_datum + relief * land);
      uplift.push_back (spatial::get<terrain::uplift_weight> (ground) *
                        maximum_uplift_m_per_year);
    }
    reset_material_history (surface);
    return uplift;
  }

  terrain::StreamPowerEvolutionReport
  evolve_terrain (SurfaceGeometry& surface,
                  std::span<const meters_per_julian_year_t> uplift,
                  const terrain::StreamPowerEvolution& parameters,
                  const terrain::StreamPowerProgress& progress) {
    MOPPE_PROFILE_ZONE ("terrain.evolve");
    const auto& initial_sediment =
      spatial::get<terrain::sediment_thickness> (surface);
    terrain::StreamPowerEvolutionResult result = terrain::evolve_stream_power (
      surface, uplift, parameters, progress, {}, initial_sediment);
    set_evolution_result (surface, result);
    return result.report;
  }
}
