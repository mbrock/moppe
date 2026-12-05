// Direct3D 12 headless compute device and embedded DXIL shaders for orogeny.
#include <moppe/nhal/d3d12/d3d12_device.hh>
#include <moppe/terrain/gpu_evolution.hh>

#include <orogeny_stages_hlsl.inc>

#include <cstddef>

namespace moppe::terrain {
  namespace {
    template <std::size_t N>
    nhal::StageCode dxil (const unsigned char (&code)[N]) {
      return { {}, { code, N } };
    }
  }

  std::unique_ptr<nhal::Device> create_orogeny_device () {
    return nhal::create_d3d12_device (nullptr, 0, 0, nhal::Format::undefined);
  }

  const OrogenyShaders& orogeny_shaders () {
    static const OrogenyShaders shaders {
#define MOPPE_OROGENY_COMPUTE(name) dxil (shader_##name##_compute),
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE
    };
    return shaders;
  }
}
