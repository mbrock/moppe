#pragma once

#include "noise.hh"

inline float wind_hash (const float2& cell) {
  unsigned x = lattice_index (cell.x);
  unsigned y = lattice_index (cell.y);
  unsigned seed = (x * 0x9e3779b9u) ^ (y * 0x85ebca6bu);
  return hash_unit (seed);
}

inline float value_noise (const float2& p) {
  float2 cell = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * (f * (3.0f - f * 2.0f));
  float a = wind_hash (cell);
  float b = wind_hash (cell + float2 { 1.0f, 0.0f });
  float c = wind_hash (cell + float2 { 0.0f, 1.0f });
  float d = wind_hash (cell + float2 { 1.0f, 1.0f });
  return mix (mix (a, b, u.x), mix (c, d, u.x), u.y);
}

inline float wind_pressure (const float2& xz, float time) {
  float2 air = xz * 0.083f - float2 { 0.83f, 0.56f } * (time * 0.249f);
  return gpu_smoothstep (0.13f, 0.89f, value_noise (air));
}

inline float3 wind_offset (const float3& root,
                           const float3& point,
                           float bend,
                           float flutter,
                           float time) {
  float pressure = wind_pressure (swizzle (root, 0, 2), time);
  float phase = dot (swizzle (point, 0, 2), float2 { 0.24f, 0.37f });
  float bough = gpu_sin (time * 3.9f + phase + 2.6f * pressure);
  float flick = gpu_sin (time * 8.4f + phase * 4.1f + point.y * 1.9f + bough);
  float lean = 0.26f * bend * (0.06f + pressure * (0.87f + 0.18f * bough));
  float shake = 0.11f * flutter * (0.13f + 0.87f * pressure);
  return { 0.83f * lean + (0.62f * bough + 0.44f * flick) * shake,
           -(0.15f * lean + 0.10f * gpu_abs (bough) * shake),
           0.56f * lean + (0.47f * bough - 0.38f * flick) * shake };
}
