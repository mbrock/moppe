#pragma once

#include "temporal.hh"

inline float4 bake_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { corner.x, corner.y, 0.0f, 1.0f };
}

inline float encode_signed_byte (float v) {
  return (128.0f + 127.0f * gpu_clamp (v, -1.0f, 1.0f)) / 255.0f;
}
