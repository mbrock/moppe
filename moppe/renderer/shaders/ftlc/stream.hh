#pragma once
#include "gpu.hh"
#include "layouts/streamed_vertex.hh"

namespace streamed = moppe::nhal::streamed_vertex;

// The first three words of both streamed vertices and skin positions.
inline float4 position (Storage<unsigned, 1> vertices, unsigned first) {
  return { gpu_as_float (gpu_load (vertices, first)),
           gpu_as_float (gpu_load (vertices, first + 1u)),
           gpu_as_float (gpu_load (vertices, first + 2u)),
           1.0f };
}

inline float4 clip (const float4& p) {
  return { p.x, -p.y, p.z, p.w };
}
