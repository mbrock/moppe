#include <moppe/terrain/local_evolution.hh>

#include <moppe/environment.hh>

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace moppe::terrain {
#ifdef MOPPE_GPU_EVOLUTION
  LocalEvolutionBudget evolve_gpu (map::SurfaceGeometry&,
                                   std::span<const meters_per_julian_year_t>,
                                   const StreamPowerEvolution&,
                                   bool multigrid,
                                   const EvolutionPreview&);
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

  void reduce_elevations (std::span<const SurfaceElevation> source,
                          const TerrainDomain& d,
                          std::span<SurfaceElevation> target,
                          std::uint32_t side) {
    if (!side || side > d.width () || side > d.height () ||
        source.size () != d.size () ||
        target.size () != std::size_t (side) * side)
      throw std::invalid_argument ("invalid terrain preview size");
    if (source.size () == target.size ()) {
      std::ranges::copy (source, target.begin ());
      return;
    }
    // Same row-major blocks as the ice kernel. For odd reference grids
    // distribute remainder cells across the whole field, including edges.
    for (std::size_t z = 0; z < side; ++z) {
      const auto top = z * d.height () / side;
      const auto bottom = (z + 1) * d.height () / side;
      for (std::size_t x = 0; x < side; ++x) {
        const auto first = x * d.width () / side;
        const auto last = (x + 1) * d.width () / side;
        ElevationChange sum {};
        for (auto v = top; v < bottom; ++v)
          for (auto u = first; u < last; ++u)
            sum += source[v * d.width () + u].delta_from_zero ();
        const auto cells = (last - first) * (bottom - top);
        target[z * side + x] = SurfaceElevation (sum / float (cells));
      }
    }
  }

  LocalEvolutionBudget
  evolve_local (map::SurfaceGeometry& surface,
                std::span<const meters_per_julian_year_t> uplift,
                const StreamPowerEvolution& parameters,
                EvolutionBackend backend,
                const EvolutionPreview& preview) {
    if (backend == EvolutionBackend::Cpu) {
      StreamPowerProgress observe;
      if (preview.step)
        observe = [&] (IterationCount done,
                       IterationCount total,
                       std::span<const SurfaceElevation> heights) {
          const auto& d = surface.domain ();
          if (!preview.side ||
              preview.side > std::min (d.width (), d.height ()))
            preview.step (done, total, {});
          else
            preview.step (done, total, [&] (auto out) {
              reduce_elevations (heights, d, out, preview.side);
            });
        };
      const auto report =
        map::evolve_terrain (surface, uplift, parameters, observe);
      return { report.tectonic_uplift_volume,
               report.exported_sediment_volume,
               report.sediment_balance_residual,
               std::nullopt };
    }
#ifdef MOPPE_GPU_EVOLUTION
    return evolve_gpu (surface,
                       uplift,
                       parameters,
                       backend == EvolutionBackend::GpuMultigrid,
                       preview);
#else
    throw std::runtime_error ("GPU evolution is unavailable on this host");
#endif
  }
}
