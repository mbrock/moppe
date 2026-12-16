// Portable GPU terrain orogeny over NHAL compute.
// Shaders are lowered from moppe/terrain/shaders/orogeny.lisp by luv-shaderc
// into MSL (Apple), SPIR-V (Linux/Windows Vulkan), DXIL (Xbox D3D12), and WGSL.
#ifndef MOPPE_TERRAIN_GPU_EVOLUTION_HH
#define MOPPE_TERRAIN_GPU_EVOLUTION_HH

#include <moppe/nhal/nhal.hh>
#include <moppe/terrain/local_evolution.hh>

#include <functional>
#include <memory>

namespace moppe::terrain {
  struct OrogenyShaders {
#define MOPPE_OROGENY_COMPUTE(name) nhal::StageCode name;
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE
  };

  // Platform-specific headless compute device and embedded shader bundle.
  std::unique_ptr<nhal::Device> create_orogeny_device ();
  const OrogenyShaders& orogeny_shaders ();

  // Called on the solver thread between command buffers, after each
  // geological step has been submitted. The height buffer is borrowed
  // until return. A preview may enqueue reads on this same device before
  // the solver reuses it. The domain can change between multigrid levels.
  struct GpuEvolutionProgress {
    std::function<void (std::uint32_t completed,
                        std::uint32_t total,
                        const TerrainDomain& domain,
                        nhal::Buffer heights)>
      step;
    // Allow a foreground queue to run between expensive passes of a
    // large step. Batch generation keeps the original submission layout.
    bool interactive = false;
  };

  // Runs the portable FastFlow orogeny solver on `device` with `shaders`.
  LocalEvolutionBudget
  evolve_gpu (nhal::Device& device,
              const OrogenyShaders& shaders,
              map::SurfaceGeometry& surface,
              std::span<const meters_per_julian_year_t> uplift,
              const StreamPowerEvolution& model,
              bool multigrid,
              const GpuEvolutionProgress& progress = {});

  // Convenience entry point using the platform's default headless compute
  // device and embedded shaders.
  LocalEvolutionBudget
  evolve_gpu (map::SurfaceGeometry& surface,
              std::span<const meters_per_julian_year_t> uplift,
              const StreamPowerEvolution& model,
              bool multigrid);
}

#endif
