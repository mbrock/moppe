#pragma once

#include "gpu.hh"

struct Bounce {
  float4 planes;         // Near, far, gather radius, indirect strength.
  float4 gather;         // Active half size, debug view, sample phase.
  float4 history_region; // Previous scene size and jitter.
  float4 trace_info;
  float4 region;
};

// The sign tags lamp versus sky shadows for the temporal clamp. Combine
// magnitudes so the two kinds of shadow never cancel at a beam's edge.
inline float4 untag_light (const float4& light) {
  return rgba (rgb (light), gpu_abs (light.w));
}
