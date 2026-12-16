#ifndef MOPPE_TERRAIN_LOCAL_EVOLUTION_HH
#define MOPPE_TERRAIN_LOCAL_EVOLUTION_HH

#include <moppe/map/surface.hh>

#include <functional>
#include <optional>

namespace moppe::terrain {
  enum class EvolutionBackend { Cpu, Gpu, GpuMultigrid };

  // The baker and fingerprint always use the CPU reference. Local evolution
  // publishes the surface only after the entire accelerator job succeeds.
  EvolutionBackend local_evolution_backend ();
  const char* backend_name (EvolutionBackend backend);
  bool gpu_evolution_available () noexcept;

  struct LocalEvolutionBudget {
    cubic_meters_f64_t tectonic_uplift {};
    cubic_meters_f64_t exported_sediment {};
    cubic_meters_f64_t balance_error {};
    // Set when the backend audits the summed area delivered to its outlets.
    std::optional<square_meters_t> drainage_area_error;
  };

  // A small elevation raster on demand, while the solver still owns
  // the source. Copy must be called synchronously, at most once in step.
  // Some coarse multigrid levels cannot supply this size. They report
  // time with an empty Copy. A busy viewer can always skip a sample.
  struct EvolutionPreview {
    using Copy = std::function<void (std::span<SurfaceElevation>)>;
    std::uint32_t side = 0;
    std::function<void (IterationCount, IterationCount, const Copy&)> step;
    bool interactive = false;
  };

  void reduce_elevations (std::span<const SurfaceElevation> source,
                          const TerrainDomain& domain,
                          std::span<SurfaceElevation> target,
                          std::uint32_t side);

  LocalEvolutionBudget
  evolve_local (map::SurfaceGeometry& surface,
                std::span<const meters_per_julian_year_t> uplift,
                const StreamPowerEvolution& parameters,
                EvolutionBackend backend,
                const EvolutionPreview& preview = {});
}
#endif
