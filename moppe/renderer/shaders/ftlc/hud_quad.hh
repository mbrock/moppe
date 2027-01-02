#pragma once
#include "stream.hh"

struct Hud {
  float4x4 projection;
  float4 output;
};

inline float2 quad_corner (unsigned index) {
  return { index == 1u || index == 4u || index == 5u ? 1.0f : 0.0f,
           index == 2u || index == 3u || index == 5u ? 1.0f : 0.0f };
}

inline float4 hud_clip (const float4x4& projection, const float2& point) {
  return clip (projection * float4 { point.x, point.y, 0.0f, 1.0f });
}

inline float4 hud_color (const float3& color, float alpha, float linear) {
  return rgba (mix (color, gpu_pow (color, 2.2f), linear), alpha);
}
