// Vulkan 1.3 headless compute device and embedded SPIR-V shaders for orogeny.
#include <moppe/nhal/vulkan/vulkan_device.hh>
#include <moppe/terrain/gpu_evolution.hh>

#include <cstddef>
#include <cstdint>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"

namespace moppe::terrain {
  namespace {
#include <orogeny_stages_spirv.inc>

    template <std::size_t N>
    nhal::StageCode spirv (const unsigned char (&code)[N]) {
      static_assert (N % 4 == 0);
      return { {},
               {},
               { reinterpret_cast<const std::uint32_t*> (code), N / 4 } };
    }
  }

  std::unique_ptr<nhal::Device> create_orogeny_device () {
    return nhal::create_vulkan_device ({}, 1, 1, nhal::Format::rgba8_unorm);
  }

  const OrogenyShaders& orogeny_shaders () {
    static const OrogenyShaders shaders {
#define MOPPE_OROGENY_COMPUTE(name) spirv (name##_compute),
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE
    };
    return shaders;
  }
}

#pragma clang diagnostic pop
