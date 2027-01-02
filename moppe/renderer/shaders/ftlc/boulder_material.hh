#pragma once

#include "boulder_shape.hh"
#include "boulder_skin.hh"
#include "enclosed.hh"

inline float3 boulder_normal (const float3& v, const float3& fallback) {
  return dot (v, v) > 1.0e-20f ? normalize (v) : fallback;
}

struct MossHit {
  float3 tint;
  float mask, height, rim;
  float3 shift;
};

inline MossHit boulder_moss (const float3& wp,
                             const float3& base,
                             const float3& view,
                             float radius,
                             float seed,
                             float area,
                             float detail,
                             float fine,
                             float mode,
                             const float4& a,
                             const float4& b,
                             float grain,
                             float speck,
                             float incision,
                             float damp,
                             float upward,
                             float film) {
  float root =
    0.035f * (a.w - 0.55f) + 0.018f * (b.w - 0.51f) + 0.010f * (grain - 0.5f) +
    0.0040f * (speck - 0.5f) + 0.013f * incision +
    0.009f * (gpu_fract (seed * 21.67f) - 0.61f) + 0.024f * (damp - 0.765f) +
    0.031f * (upward - 0.61f) - 0.035f * film -
    0.015f * (1.0f - gpu_smoothstep (0.045f, 0.30f, radius));
  // The positive root of h² = k (root + h slope) gives the visible
  // side of the cushion. Sample its finest pores at the displaced hit.
  float3 root_g =
    0.0945f * swizzle (a, 0, 2, 1) + 0.1476f * swizzle (b, 0, 2, 1);
  float nv = gpu_max (0.0f, dot (base, view));
  float pom = mode > 1.5f && mode < 3.5f
                ? detail * gpu_smoothstep (0.05f, 0.32f, nv)
                : 0.0f;
  float3 ray = view * (pom / gpu_max (nv, 0.33f));
  float3 g = root_g - base * dot (root_g, base);
  float s = gpu_clamp (dot (ray, g), -0.46f, 0.46f);
  float mid = 0.0027f * s;
  float hit =
    gpu_max (0.0f, mid + gpu_sqrt (gpu_max (0.0f, mid * mid + 0.0054f * root)));
  float tips = 0.5f;
  if (fine > 0.001f && root > -0.009f)
    tips = mix (0.5f, stone_noise ((wp + hit * ray) * 389.0f), fine);
  float cushion = root + s * hit + 0.0038f * (tips - 0.5f);
  float aa = gpu_clamp (0.72f * area, 0.0005f, 0.012f);
  float mask = gpu_smoothstep (-aa, aa, cushion);
  float height = gpu_sqrt (gpu_max (0.0f, 0.0054f * cushion));
  float rim = 1.0f - gpu_smoothstep (aa, aa + 0.0023f, gpu_abs (cushion));
  float tuft =
    0.28f * grain + 0.29f * speck + 0.52f * tips + 0.28f * (b.w - 0.5f);
  float dome = gpu_smoothstep (0.26f, 0.85f, tuft);
  float russet = gpu_smoothstep (0.41f, 0.91f, b.w + 0.27f * (seed - 0.5f));
  float3 shoot =
    mix (srgb (0.33f, 0.371f, 0.155f), srgb (0.383f, 0.351f, 0.169f), russet);
  float3 tint = mix (srgb (0.127f, 0.15f, 0.069f), shoot, dome) *
                (0.69f + 0.41f * b.w + 0.68f * (tips - 0.5f));
  return { tint, mask, height, rim, ray * (hit * mask) };
}

struct Gneiss {
  float3 tint;
  float quartz, mica, feldspar;
};

// Books of mica follow the strike. A coarser quartz seam cuts across it.
inline Gneiss boulder_gneiss (const float3& albedo,
                              float radius,
                              float seed,
                              float bedded,
                              float area,
                              float detail,
                              float run,
                              float down,
                              float sheet,
                              float patches,
                              float tuft,
                              float grain,
                              float speck,
                              float chips,
                              float crack) {
  float fold = gpu_smoothstep (0.21f, 0.86f, gpu_fract (seed * 35.19f));
  float focus = 1.0f - gpu_smoothstep (0.007f, 0.035f, area);
  float lens = 0.085f;
  if (focus > 0.0f && fold > 0.0f) {
    float slice = sheet + 0.026f * run + 0.014f * down;
    float3 p = { 1.91f * run + 43.0f * seed,
                 slice * mix (16.0f, 29.0f, seed),
                 4.7f * down + 17.0f * seed };
    float mica =
      stone_noise (p) + 0.22f * (grain - 0.5f) + 0.17f * (tuft - 0.5f);
    lens = mix (0.085f, gpu_smoothstep (0.63f, 0.89f, mica), focus);
  }
  float ink = fold * detail * lens;
  float gap = sheet + radius * (gpu_fract (seed * 9.11f) - 0.5f) +
              0.041f * run + 0.092f * down + 0.004f * (speck - 0.5f);
  float width =
    (0.0025f + 0.013f * grain * grain) * gpu_smoothstep (0.041f, 0.19f, radius);
  float quartz =
    (1.0f - gpu_smoothstep (
              width - area, width + gpu_max (area, 0.0011f), gpu_abs (gap))) *
    gpu_smoothstep (0.11f, 0.55f, patches) *
    gpu_smoothstep (0.19f, 0.49f, gpu_fract (seed * 16.97f)) *
    gpu_smoothstep (0.02f, 0.107f, radius) * detail;
  float feldspar =
    gpu_smoothstep (0.58f, 0.87f, speck + 0.36f * (grain - 0.5f));
  float biotite =
    1.0f - gpu_smoothstep (0.12f, 0.33f, chips + 0.36f * (speck - 0.5f));
  float warmth =
    gpu_smoothstep (0.23f, 0.88f, tuft) * gpu_smoothstep (0.15f, 0.72f, seed);
  float3 spar =
    mix (srgb (0.75f, 0.72f, 0.65f), srgb (0.76f, 0.49f, 0.36f), warmth);
  float3 cool = mix (float3 { 0.92f, 0.97f, 1.02f },
                     float3 { 1.27f, 1.01f, 0.83f },
                     warmth * (1.0f - 0.77f * bedded));
  float smoke = mix (
    mix (
      0.42f, 0.93f, gpu_smoothstep (0.02f, 0.97f, gpu_fract (seed * 10.83f))),
    0.77f,
    bedded);
  float3 groundmass =
    mix (albedo * cool * smoke, spar, 0.41f * feldspar) *
    (1.0f - 0.57f * biotite) * (1.0f - 0.67f * ink) *
    (0.92f + 0.43f * (patches - 0.5f) + 0.49f * (grain - 0.5f) +
     0.40f * (speck - 0.5f) + 0.64f * (chips - 0.5f));
  float3 stringer =
    float3 { 0.62f, 0.57f, 0.51f } * (0.60f + 0.41f * speck + 0.38f * chips);
  float3 tint =
    mix (groundmass, stringer, 0.86f * quartz) * (1.0f - 0.79f * crack);
  return { tint, quartz, ink, feldspar };
}

// Register the band on the formation, but keep fine displacements local.
inline float4 bed_weather (const float3& origin,
                           const float3& local,
                           float patches,
                           float tuft,
                           float grain,
                           float area) {
  float3 incline = { 0.099f, 0.884f, 0.056f };
  float3 joint = { 0.507f, -0.073f, 0.248f };
  float section = gpu_fract (dot (origin, incline)) + dot (local, incline);
  float split = gpu_fract (dot (origin, joint)) + dot (local, joint);
  float3 p = local + 32.0f * gpu_fract (origin * 0.03125f);
  float rind = stone_grain (p * float3 { 1.0f, 0.5f, 1.0f }, 15u).w;
  float warp = 0.26f * (rind - 0.5f) + 0.085f * (patches - 0.5f) +
               0.036f * (tuft - 0.5f) + 0.008f * (grain - 0.5f);
  float band = gpu_fract (section + warp) - 0.5f;
  float crack = 1.7f * stone_fold (split - 0.68f * warp);
  float width = 0.020f + 0.32f * gpu_min (area, 0.10f);
  float lip = gpu_smoothstep (0.32f, 0.64f, rind + 0.27f * (patches - 0.5f)) *
              (1.0f - gpu_smoothstep (width, width + 0.044f, gpu_abs (band)));
  float slit = (1.0f - gpu_smoothstep (0.44f, 0.74f, rind)) *
               (1.0f - gpu_smoothstep (0.29f * width, width + 0.018f, crack));
  float cut =
    gpu_max (lip, slit) * (1.0f - gpu_smoothstep (0.008f, 0.101f, area));
  float stain = gpu_smoothstep (0.47f, 0.73f, rind + 0.19f * (patches - 0.5f));
  float3 iron =
    mix (float3 { 0.85f, 0.90f, 0.94f }, float3 { 1.20f, 1.02f, 0.84f }, stain);
  float edge = 0.37f * cut * gpu_smoothstep (0.0f, 0.054f, band);
  float3 tint =
    iron * (1.0f + 0.85f * (rind - 0.5f) + edge) * (1.0f - 0.60f * cut);
  return rgba (tint, -0.031f * cut + 0.043f * (rind - 0.5f));
}
