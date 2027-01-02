#pragma once

#include "fullscreen.hh"

struct Post {
  float4 eye, ray_forward, ray_right, ray_up;
  float4 occlusion, shafts, shaft_color;
  float4 blur; // Inverse half-resolution allocation size, then active size.
  float4 scene_extent;
};

inline float view_depth (float z, const float4& occlusion) {
  float near = occlusion.z;
  float far = occlusion.w;
  return near * far / (z * (far - near) + near);
}

// Half-resolution texel h was evaluated at full-resolution pixel 2h.
inline float2 half_position (const float2& pixel) {
  return (pixel - 0.5f) * 0.5f;
}

// Clamp to the active rectangle before normalizing by the allocation.
inline float4 half_tap (const Texture2D<16>& image,
                        const Sampler<50>& nearest,
                        const float4& blur,
                        const float2& at) {
  float2 last = swizzle (blur, 2, 3) - 0.5f;
  float2 point = gpu_clamp (at, float2 { 0.5f, 0.5f }, last);
  return gpu_sample_level (image, nearest, point * swizzle (blur, 0, 1), 0.0f);
}
