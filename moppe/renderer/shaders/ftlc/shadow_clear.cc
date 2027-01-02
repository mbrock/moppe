#include "gpu.hh"

float4 shadow_clear_vertex (unsigned index) {
  return { index == 1u ? 3.0f : -1.0f, index == 2u ? 3.0f : -1.0f, 1.0f, 1.0f };
}
