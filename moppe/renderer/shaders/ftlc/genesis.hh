#pragma once
#include "gpu.hh"

// The survey and the website's four looks share the frame and sky from
// moppe/site/shaders/genesis.lisp. The terrain fades into this same sky.
struct GenesisFrame {
  float4 eye;     // Camera position, seconds.
  float4 right;   // Right / tan(horizontal FOV / 2), tan.
  float4 up;      // Up / tan(vertical FOV / 2), tan.
  float4 forward; // Forward, near plane.
  float4 sun;     // Toward the sun, contour survey flag.
  float4 grid;    // Cell size, samples per side, period, tiles per side.
  float4 look;    // Map, relief, wire, land.
  float4 water;   // Sea level, contour interval, step mix, exaggeration.
  float4 paper;
  float4 zenith;  // w: linear drawable.
  float4 horizon; // w: fog density per metre.
};

// Keep Luv's order of operations, in particular for the heights that
// determine where the contours cross the shore.
inline float genesis_mix (float a, float b, float t) {
  return b * t + a * (1.0f - t);
}

inline float3 genesis_mix (const float3& a, const float3& b, float t) {
  return b * t + a * (1.0f - t);
}

inline float genesis_hash (const float2& point) {
  float phase = dot (point, float2 { 127.1f, 311.7f });
  return gpu_fract (gpu_sin (phase) * 43758.5453f);
}

inline float genesis_value_noise (const float2& point) {
  float2 cell = gpu_floor (point);
  float2 f = gpu_fract (point);
  float2 s = f * (f * (3.0f - f * 2.0f));
  float a = genesis_hash (cell);
  float b = genesis_hash (cell + float2 { 1.0f, 0.0f });
  float c = genesis_hash (cell + float2 { 0.0f, 1.0f });
  float d = genesis_hash (cell + float2 { 1.0f, 1.0f });
  return genesis_mix (genesis_mix (a, b, s.x), genesis_mix (c, d, s.x), s.y);
}

inline float fbm (const float2& p) {
  return 0.5f * genesis_value_noise (p) +
         0.25f * genesis_value_noise (p * 2.03f + float2 { 17.1f, -9.7f }) +
         0.125f * genesis_value_noise (p * 4.01f + float2 { -3.3f, 41.9f }) +
         0.0625f * genesis_value_noise (p * 8.07f + float2 { 23.6f, 5.2f });
}

inline float3 sky_color (const float3& ray,
                         const float3& zenith,
                         const float3& horizon,
                         const float3& sun,
                         float seconds) {
  float rise = gpu_clamp (ray.y, 0.0f, 1.0f);
  float3 base = genesis_mix (horizon, zenith, gpu_pow (rise, 0.55f));
  float toward = gpu_max (dot (ray, sun), 0.0f);
  float glow = gpu_pow (toward, 600.0f) * 3.0f + gpu_pow (toward, 8.0f) * 0.12f;
  float2 plane = swizzle (ray, 0, 2) / gpu_max (ray.y, 0.04f);
  float2 drift = { seconds * 0.004f, 0.0f };
  float cloud = gpu_smoothstep (0.5f, 0.78f, fbm (plane * 1.4f + drift)) *
                gpu_smoothstep (0.0f, 0.18f, ray.y);
  return genesis_mix (base + float3 { 1.0f, 0.93f, 0.8f } * glow,
                      float3 { 0.97f, 0.96f, 0.94f },
                      cloud * 0.85f);
}

inline float4 genesis_color (const float3& color, float linear) {
  float3 safe = gpu_max (color, 0.0f);
  return rgba (linear > 0.5f ? gpu_pow (safe, 2.2f) : color, 1.0f);
}
