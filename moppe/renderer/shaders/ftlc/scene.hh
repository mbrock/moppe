#pragma once

#include "gpu.hh"

struct SceneOut {
  float4 color;
  float2 motion;
};

struct GuidedOut {
  float4 color;
  float2 motion;
  float4 base_metal;
  float4 normal_rough;
};

inline float2 clip_uv (const float4& p) {
  return { p.x / p.w * 0.5f + 0.5f, 0.5f - p.y / p.w * 0.5f };
}
