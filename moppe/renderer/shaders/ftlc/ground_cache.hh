#pragma once

#include "gpu.hh"

struct Cache {
  // Eye in tile texels, texels per metre, atlas slot.
  float4 level0, level1, level2, level3;
  float4 level4, level5, level6, level7;
};

struct CachedGround {
  float4 albedo, slope, normal, grain;
  float missing, texel;
  float4 unpainted;
};

// Wrap each tap within its own tile before adding the one-texel border.
inline float2 cache_uv (const float2& coord, const float2& slot, float side) {
  return (slot + gpu_fract (coord / side) * side + 1.0f) /
         float2 { 1024.0f, 3072.0f };
}

// Group the four cubic B-spline weights in each axis into two linear taps.
inline float4 sample_cache_bspline (const Texture2D<20>& albedo,
                                    const Sampler<48>& linear_clamp,
                                    const float2& coord,
                                    const float2& slot,
                                    float side) {
  float2 t = coord - 0.5f;
  float2 i = gpu_floor (t);
  float2 f = t - i;
  float2 e = 1.0f - f;
  float2 w0 = e * e * e / 6.0f;
  float2 w3 = f * f * f / 6.0f;
  float2 w1 = 0.6666667f - 0.5f * (f * f * (2.0f - f));
  float2 w2 = 1.0f - (w0 + w1 + w3);
  float2 g0 = w0 + w1;
  float2 g1 = w2 + w3;
  float2 p0 = i - 0.5f + w1 / g0;
  float2 p1 = i + 1.5f + w3 / g1;
  float2 a = cache_uv (p0, slot, side);
  float2 b = cache_uv (p1, slot, side);
  return g0.x * g0.y * gpu_sample_level (albedo, linear_clamp, a, 0.0f) +
         g1.x * g0.y *
           gpu_sample_level (albedo, linear_clamp, float2 { b.x, a.y }, 0.0f) +
         g0.x * g1.y *
           gpu_sample_level (albedo, linear_clamp, float2 { a.x, b.y }, 0.0f) +
         g1.x * g1.y * gpu_sample_level (albedo, linear_clamp, b, 0.0f);
}

inline CachedGround read_cache_tile (const Texture2D<20>& albedo,
                                     const Texture2D<21>& slope,
                                     const Texture2D<22>& normal,
                                     const Texture2D<25>& grain,
                                     const Sampler<48>& linear_clamp,
                                     const float4& level,
                                     const float2& local,
                                     const float2& xz,
                                     const float2& period,
                                     float footprint) {
  float density = level.z;
  bool global = density < 0.000001f;
  float row = gpu_floor (level.w * 0.5f);
  float2 slot = float2 { level.w - 2.0f * row, row } * 512.0f;
  float side = global ? 1022.0f : 510.0f;
  // For a moving ring the CPU wrapped the eye in double precision.
  float2 coord =
    global ? (xz / period) * side : swizzle (level, 0, 1) + local * density;
  float2 uv = cache_uv (coord, slot, side);
  float texel = global ? gpu_max (period.x, period.y) / side
                       : 1.0f / gpu_max (density, 0.000001f);
  float mag =
    footprint * (global ? side / gpu_min (period.x, period.y) : density);
  float smooth =
    density > 5.0f ? 0.0f : 1.0f - gpu_smoothstep (0.50f, 1.0f, mag);
  float4 tint = gpu_sample_level (albedo, linear_clamp, uv, 0.0f);
  if (smooth > 0.0f)
    tint = mix (tint,
                sample_cache_bspline (albedo, linear_clamp, coord, slot, side),
                smooth);
  float missing = (1.0f - gpu_smoothstep (10.0f, 22.0f, density)) *
                  (1.0f - gpu_smoothstep (0.55f, 1.36f, mag));
  float4 unpainted =
    texel > 0.35f ? rgba (rgb (tint), 1.0f) : float4 { 0.0f, 0.0f, 0.0f, 0.0f };
  return { tint,
           gpu_sample_level (slope, linear_clamp, uv, 0.0f),
           gpu_sample_level (normal, linear_clamp, uv, 0.0f),
           gpu_sample_level (grain, linear_clamp, uv, 0.0f),
           missing,
           texel,
           unpainted };
}
