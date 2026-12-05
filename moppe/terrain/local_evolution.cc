#include <moppe/terrain/local_evolution.hh>

#include <moppe/environment.hh>

#include <stdexcept>
#include <string_view>

namespace moppe::terrain {
#ifdef MOPPE_GPU_EVOLUTION
  LocalEvolutionBudget evolve_gpu (map::SurfaceGeometry&,
                                   std::span<const meters_per_julian_year_t>,
                                   const StreamPowerEvolution&,
                                   bool multigrid);
#endif

  bool gpu_evolution_available () noexcept {
#ifdef MOPPE_GPU_EVOLUTION
    return true;
#else
    return false;
#endif
  }

  const char* backend_name (EvolutionBackend backend) {
    switch (backend) {
    case EvolutionBackend::Cpu:
      return "cpu";
    case EvolutionBackend::Gpu:
      return "gpu";
    case EvolutionBackend::GpuMultigrid:
      return "gpu-multigrid";
    }
    throw std::invalid_argument ("unknown evolution backend");
  }

  EvolutionBackend local_evolution_backend () {
    const char* choice = environment ("MOPPE_OROGENY");
    if (choice) {
      const std::string_view name (choice);
      if (name == "cpu")
        return EvolutionBackend::Cpu;
      if (name == "gpu" || name == "metal")
        return EvolutionBackend::Gpu;
      if (name == "gpu-multigrid" || name == "metal-multigrid")
        return EvolutionBackend::GpuMultigrid;
      throw std::invalid_argument ("unknown MOPPE_OROGENY backend");
    }
#ifdef MOPPE_GPU_EVOLUTION
    return EvolutionBackend::Gpu;
#else
    return EvolutionBackend::Cpu;
#endif
  }

  LocalEvolutionBudget
  evolve_local (map::SurfaceGeometry& surface,
                std::span<const meters_per_julian_year_t> uplift,
                const StreamPowerEvolution& parameters,
                EvolutionBackend backend) {
    if (backend == EvolutionBackend::Cpu) {
      const auto report = map::evolve_terrain (surface, uplift, parameters);
      return { report.tectonic_uplift_volume,
               report.exported_sediment_volume,
               report.sediment_balance_residual,
               std::nullopt };
    }
#ifdef MOPPE_GPU_EVOLUTION
    return evolve_gpu (
      surface, uplift, parameters, backend == EvolutionBackend::GpuMultigrid);
#else
    throw std::runtime_error ("GPU evolution is unavailable on this host");
#endif
  }
}
