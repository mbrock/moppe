// Portable GPU terrain orogeny over NHAL compute.
// Shaders are lowered from moppe/terrain/shaders/orogeny.lisp by luv-shaderc
// into MSL (Apple), SPIR-V (Linux/Windows Vulkan), DXIL (Xbox D3D12), and WGSL.
#ifndef MOPPE_TERRAIN_GPU_EVOLUTION_HH
#define MOPPE_TERRAIN_GPU_EVOLUTION_HH

#include <moppe/nhal/nhal.hh>
#include <moppe/terrain/local_evolution.hh>

#include <cstddef>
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

  // Whether the solver can bind its largest grid on this device. This
  // checks single binding limits, independent of available memory.
  bool orogeny_storage_fits (const nhal::DeviceInfo& device,
                             std::size_t cells) noexcept;

  // Runs the portable FastFlow orogeny solver on `device` with `shaders`.
  LocalEvolutionBudget
  evolve_gpu (nhal::Device& device,
              const OrogenyShaders& shaders,
              map::SurfaceGeometry& surface,
              std::span<const meters_per_julian_year_t> uplift,
              const StreamPowerEvolution& model,
              bool multigrid,
              const EvolutionPreview& progress = {});

  // Convenience entry point using the platform's default headless compute
  // device and embedded shaders.
  LocalEvolutionBudget
  evolve_gpu (map::SurfaceGeometry& surface,
              std::span<const meters_per_julian_year_t> uplift,
              const StreamPowerEvolution& model,
              bool multigrid,
              const EvolutionPreview& progress = {});
}

#endif
