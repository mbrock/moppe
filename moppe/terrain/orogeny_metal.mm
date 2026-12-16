// Metal 4 headless compute device and embedded MSL shaders for GPU orogeny.
#include <moppe/nhal/metal/metal_device.hh>
#include <moppe/terrain/gpu_evolution.hh>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"

namespace moppe::terrain {
  namespace {
#include <orogeny_stages_msl.inc>

    nhal::StageCode msl (const char* code) {
      return { .msl = code };
    }
  }

  std::unique_ptr<nhal::Device> create_orogeny_device () {
    return nhal::create_metal_device (nullptr, nhal::Format::undefined);
  }

  const OrogenyShaders& orogeny_shaders () {
    static const OrogenyShaders shaders {
#define MOPPE_OROGENY_COMPUTE(name) msl (name##_compute),
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE
    };
    return shaders;
  }
}

#pragma clang diagnostic pop
