#pragma once

#include "shadow_noise.hh"

// The value in w and its analytic gradient use the same eight samples.
// Mask both ends of every edge for the periodic mineral field.
inline float4 stone_grain (const float3& p, unsigned mask) {
  float3 cell = gpu_floor (p);
  unsigned a = lattice_index (cell.x) & mask;
  unsigned b = lattice_index (cell.y) & mask;
  unsigned c = lattice_index (cell.z) & mask;
  unsigned i = (a + 1u) & mask;
  unsigned j = (b + 1u) & mask;
  unsigned k = (c + 1u) & mask;
  float3 f = gpu_fract (p);
  float3 u = f * f * (3.0f - 2.0f * f);
  float3 du = 6.0f * f * (1.0f - f);
  float4 lo = { plant_hash (a, b, c),
                plant_hash (i, b, c),
                plant_hash (a, j, c),
                plant_hash (i, j, c) };
  float4 hi = { plant_hash (a, b, k),
                plant_hash (i, b, k),
                plant_hash (a, j, k),
                plant_hash (i, j, k) };
  float4 v = mix (lo, hi, u.z);
  float dx = mix (v.y - v.x, v.w - v.z, u.y);
  float dy = mix (v.z - v.x, v.w - v.y, u.x);
  float4 dz = hi - lo;
  float2 w = mix (swizzle (dz, 0, 1), swizzle (dz, 2, 3), u.y);
  float2 row = mix (swizzle (v, 0, 1), swizzle (v, 2, 3), u.y);
  return rgba (du * float3 { dx, dy, mix (w.x, w.y, u.x) },
               mix (row.x, row.y, u.x));
}

// Nearest of two offset cubic lattices, for both joints and crystals.
inline float3 stone_cell (const float3& p) {
  float3 a = gpu_fract (p) - 0.5f;
  float3 b = gpu_fract (p + 0.5f) - 0.5f;
  if (dot (a, a) < dot (b, b))
    b = a;
  return b;
}

// View and light rays need only the scalar depth. At the hit carry
// the slope through every fold, in xyz, with the value in w.
template <class T>
T stone_plane (const float3& p, const float3& n);
template <>
inline float stone_plane<float> (const float3& p, const float3& n) {
  return dot (p, n);
}
template <>
inline float4 stone_plane<float4> (const float3& p, const float3& n) {
  return rgba (n, dot (p, n));
}

inline float stone_value (float f) {
  return f;
}
inline float stone_value (const float4& f) {
  return f.w;
}

inline float stone_fold (float f) {
  return gpu_abs (gpu_fract (f) - 0.5f);
}
inline float4 stone_fold (const float4& f) {
  float t = gpu_fract (f.w) - 0.5f;
  return rgba (rgb (f) * (t < 0.0f ? -1.0f : 1.0f), gpu_abs (t));
}

inline float stone_opening (float f, float lo, float hi) {
  return gpu_smoothstep (lo, hi, f);
}
inline float4 stone_opening (const float4& f, float lo, float hi) {
  float s = gpu_clamp ((f.w - lo) / (hi - lo), 0.0f, 1.0f);
  float g = 6.0f * s * (1.0f - s) / (hi - lo);
  return rgba (g * rgb (f), s * s * (3.0f - 2.0f * s));
}

inline float stone_joint (float f, float open, float width, float bevel) {
  return open * gpu_clamp (1.0f - bevel * (f - width), 0.0f, 1.0f);
}
inline float4
stone_joint (const float4& f, const float4& open, float width, float bevel) {
  float t = 1.0f - bevel * (f.w - width);
  float g = t > 0.0f && t < 1.0f ? -bevel * open.w : 0.0f;
  return gpu_clamp (t, 0.0f, 1.0f) * open + rgba (g * rgb (f), 0.0f);
}

inline float
stone_facet (const float3&, float square, float hex, float, float, float) {
  return gpu_min (square, hex);
}
inline float4 stone_facet (const float3& cell,
                           float square,
                           float hex,
                           const float4& u,
                           const float4& v,
                           const float4& w) {
  float3 q = gpu_abs (cell);
  float3 dx = rgb (u) * (cell.x < 0.0f ? 1.0f : -1.0f);
  float3 dy = rgb (v) * (cell.y < 0.0f ? 1.0f : -1.0f);
  float3 dz = rgb (w) * (cell.z < 0.0f ? 1.0f : -1.0f);
  float3 side = dz;
  if (q.x > gpu_max (q.y, q.z))
    side = dx;
  else if (q.y > q.z)
    side = dy;
  return rgba (hex < square ? 0.57735027f * (dx + dy + dz) : side,
               gpu_min (square, hex));
}

struct StoneFace {
  float4 profile;
  float bed, warp, joint;
};

inline float stone_face (float profile, float, float, float) {
  return profile;
}
inline StoneFace stone_face (const float4& profile,
                             const float4& v,
                             const float4& warp,
                             const float4& cut) {
  return { profile, v.w, warp.w, cut.w };
}

template <class T, class Result>
inline Result stone_section (const float3& p, float lime) {
  T t0 = stone_fold (stone_plane<T> (p, float3 { 0.375f, 0.25f, -0.1875f }));
  T t1 = stone_fold (stone_plane<T> (p, float3 { -1.625f, 1.125f, 1.75f }));
  T t2 = stone_fold (stone_plane<T> (p, float3 { 5.625f, 4.875f, -3.25f }));
  T t3 = stone_fold (stone_plane<T> (p, float3 { -2.8125f, 6.375f, 4.875f }));
  T fold = stone_fold (stone_plane<T> (p, float3 { -0.75f, 0.1875f, -0.5f }));
  T warp = 0.31f * t0 + 0.067f * t1 + 0.021f * t2;
  T u = stone_plane<T> (p, float3 { 0.6875f, -0.625f, 0.375f }) + 0.36f * fold +
        0.027f * t3 + warp;
  T v = stone_plane<T> (p, float3 { -0.3125f, 1.8125f, 0.3125f }) +
        1.36f * warp + 0.014f * t3;
  T w =
    stone_plane<T> (p, float3 { -0.4375f, 0.1875f, 0.75f }) - warp - 0.19f * t1;
  float3 cell =
    stone_cell (float3 { stone_value (u), stone_value (v), stone_value (w) });
  float3 q = gpu_abs (cell);
  float square = 0.5f - gpu_max (q.x, gpu_max (q.y, q.z));
  float hex = 0.57735027f * (0.75f - dot (q, float3 { 1.0f, 1.0f, 1.0f }));
  T seam = stone_facet (cell, square, hex, u, v, w);
  T broken = stone_opening (fold + 0.37f * t1 + 0.15f * t3, 0.33f, 0.67f);
  T joint = stone_joint (seam, broken, 0.009f, 33.0f);
  // Skew about each split: a long worn sill below a short, sharp lip.
  // Fold again so the skew closes across the back of each bed.
  T dip = v + 0.31f * fold;
  T bed = stone_fold (dip + 0.46f * stone_fold (dip));
  T split = stone_joint (bed, stone_opening (t0, 0.08f, 0.45f), 0.007f, 16.0f);
  // Blend after folding so the wider limestone beds still close at 16 m.
  T beds = split;
  if (lime > 0.001f) {
    T rise =
      stone_fold (stone_plane<T> (p, float3 { 0.125f, 1.125f, -0.0625f }));
    T course = stone_plane<T> (p, float3 { 0.0625f, 2.375f, -0.0625f }) +
               0.67f * rise + 0.34f * warp + 0.066f * t1 + 0.035f * t2;
    T shelf = stone_fold (course + 0.57f * stone_fold (course));
    T washed = stone_opening (fold + 0.4f * t1 + 0.24f * t0, 0.085f, 0.37f);
    T ledge = stone_joint (shelf, washed, 0.021f, 13.0f);
    beds = mix (split, ledge, lime);
  }
  T cut = beds;
  if (stone_value (joint) > stone_value (beds))
    cut = joint;
  T flake = stone_fold (3.0f * v + 2.0f * warp);
  T profile =
    0.023f * cut + 0.008f * flake + 0.010f * t1 + 0.004f * t2 + 0.003f * t3;
  return stone_face (profile, v, warp, cut);
}

inline float stone_depth (const float3& p, float lime) {
  return stone_section<float, float> (p, lime);
}

inline StoneFace stone_profile (const float3& p, float lime) {
  return stone_section<float4, StoneFace> (p, lime);
}

// Stop at the first sign change, then tighten the bracket across the lip.
inline float
stone_intersection (const float3& p, const float3& ray, float lime) {
  float4 bracket = { 0.0f, stone_depth (p, lime), 0.0f, 0.0f };
  for (unsigned i = 0u; i < 10u; ++i) {
    if (bracket.y > 0.0f) {
      float near = bracket.x + gpu_min (0.004f, 0.80f * bracket.y + 0.00032f);
      float d =
        i == 9u
          ? 0.036f
          : (i == 8u ? gpu_max (near, mix (bracket.x, 0.036f, 0.47f)) : near);
      bracket =
        float4 { d, stone_depth (p - ray * d, lime) - d, bracket.x, bracket.y };
    }
  }
  float hi = -bracket.y;
  float lo = bracket.w;
  float first = mix (bracket.z, bracket.x, lo / gpu_max (1.0e-7f, lo + hi));
  float gap = stone_depth (p - ray * first, lime) - first;
  float2 left = gap > 0.0f ? float2 { first, gap } : float2 { bracket.z, lo };
  float2 right = gap > 0.0f ? float2 { bracket.x, hi } : float2 { first, -gap };
  return mix (left.x, right.x, left.y / gpu_max (1.0e-7f, left.y + right.y));
}

inline float stone_blocker (
  const float3& p, const float3& sun, float depth, float step, float lime) {
  // Once the ray clears the mesh no part of the inset can block it.
  float blocked = 0.0f;
  if (depth > 0.0006f) {
    float over = depth - stone_depth (p + sun * step, lime);
    blocked = gpu_smoothstep (0.0006f, 0.002f + 0.065f * step, over);
  }
  return blocked;
}

inline float4 stone_fabric (const float3& p, float frequency, unsigned mask) {
  float3 a = { 1.0f, 0.0f, 1.0f };
  float3 b = { -1.0f, 4.0f, 1.0f };
  float3 c = { -2.0f, -1.0f, 2.0f };
  float3 q = { dot (a, p), dot (b, p), dot (c, p) };
  float4 f = stone_grain (q * frequency, mask);
  return rgba ((a * f.x + b * f.y + c * f.z) * 0.25f, f.w);
}

inline float stone_crystal (const float3& p) {
  float3 q = gpu_floor (2.0f * (p - stone_cell (p)) + 0.5f);
  return plant_hash (lattice_index (q.x) & 4095u,
                     lattice_index (q.y) & 4095u,
                     lattice_index (q.z) & 4095u);
}

inline float4 stone_minerals (const float3& at,
                              const StoneFace& face,
                              float pixel,
                              float fleck,
                              float grain,
                              float crystal,
                              float lime) {
  float warp = face.warp;
  float vein = dot (at, float3 { -0.1875f, 1.1875f, 0.375f }) + 0.37f * warp +
               0.031f * (fleck - 0.5f) + 0.008f * (grain - 0.5f);
  float d = stone_fold (vein);
  float width = 0.0025f + 0.024f * fleck * fleck;
  float aa = gpu_clamp (pixel * 1.24f, 0.001f, 0.045f);
  float quartz = (1.0f - gpu_smoothstep (width - aa, width + aa, d)) *
                 gpu_smoothstep (0.047f, 0.137f, warp) *
                 gpu_smoothstep (0.16f, 0.39f, grain) *
                 (1.0f - gpu_smoothstep (0.013f, 0.042f, pixel));
  float leaf = 2.0f * face.bed + 2.31f * warp + 0.34f * (fleck - 0.5f) +
               0.08f * (grain - 0.5f);
  float mica = (1.0f - gpu_smoothstep (0.015f, 0.21f, stone_fold (leaf))) *
               gpu_smoothstep (0.28f, 0.66f, 1.0f - fleck) *
               (1.0f - gpu_smoothstep (0.016f, 0.049f, pixel));
  float warm = gpu_smoothstep (0.25f, 0.77f, fleck + 0.72f * (warp - 0.10f));
  float3 smoke = mix (
    float3 { 0.946f, 0.993f, 1.045f }, float3 { 1.17f, 1.045f, 0.93f }, warm);
  float spar = gpu_smoothstep (0.61f, 0.87f, grain + 0.35f * (crystal - 0.5f));
  float dark =
    1.0f - gpu_smoothstep (0.10f, 0.29f, grain + 0.38f * (crystal - 0.5f));
  float3 granite = smoke * (1.0f - 0.47f * mica) * (1.0f - 0.54f * dark) *
                   (1.085f + 0.39f * spar + 0.68f * (grain - 0.5f) +
                    0.22f * (fleck - 0.5f) + 0.915f * (crystal - 0.5f));
  float3 lens =
    float3 { 3.11f, 2.87f, 2.58f } * (0.47f + 0.58f * grain + 0.45f * crystal);
  float trace = stone_fold (5.75f * at.y + 0.125f * at.x + 0.75f * warp +
                            0.19f * fleck + 0.07f * grain);
  float stain = (1.0f - gpu_smoothstep (0.012f, 0.095f, trace)) *
                gpu_smoothstep (0.19f, 0.68f, fleck);
  float3 chalk = mix (float3 { 1.04f, 1.06f, 1.09f },
                      float3 { 1.42f, 1.235f, 1.04f },
                      gpu_smoothstep (0.095f, 0.87f, fleck)) *
                 (1.094f + 0.55f * (grain - 0.5f) + 0.43f * (crystal - 0.5f) -
                  0.35f * stain - 0.39f * dark);
  return rgba (mix (mix (granite, lens, quartz), chalk, lime),
               (1.0f - lime) * quartz);
}

struct StoneHit {
  float3 tilt, mineral, shift;
  float recess, polish, light, weight;
};

inline StoneHit read_stone (const float3& surface,
                            const float3& n,
                            const float3& view,
                            const float3& sun,
                            float pixel,
                            float distance,
                            float mask,
                            float mode,
                            float lime) {
  float3 zero = { 0.0f, 0.0f, 0.0f };
  float3 white = { 1.0f, 1.0f, 1.0f };
  StoneHit hit = { zero, white, zero, 0.0f, 0.0f, 1.0f, 0.0f };
  float amount = mask * (1.0f - gpu_smoothstep (15.0f, 36.0f, distance)) *
                 (1.0f - gpu_smoothstep (0.012f, 0.055f, pixel));
  if (mode > 1.5f && amount > 0.002f) {
    float3 a = { 2.0f, -1.0f, 2.0f };
    float3 b = { 2.0f, 2.0f, -1.0f };
    float3 c = { -1.0f, 2.0f, 2.0f };
    float3 coarse = { dot (surface, a), dot (surface, b), dot (surface, c) };
    float4 fleck = stone_grain (coarse * 2.0f, 31u);
    float3 p = surface + (fleck.w - 0.5f) * float3 { 0.042f, 0.032f, -0.017f };
    float nv = gpu_max (0.0f, dot (n, view));
    float3 ray = view / gpu_max (nv, 0.28f);
    float depth =
      mode > 3.5f ? stone_depth (p, lime) : stone_intersection (p, ray, lime);
    float3 at = mode > 3.5f ? p : p - ray * depth;
    StoneFace face = stone_profile (at, lime);
    float resolved = 1.0f - gpu_smoothstep (0.005f, 0.033f, pixel);
    float fine = 1.0f - gpu_smoothstep (0.005f, 0.016f, pixel);
    float4 grain = { 0.0f, 0.0f, 0.0f, 0.5f };
    if (fine > 0.001f)
      grain = stone_fabric (at + (fleck.w - 0.5f) *
                                   float3 { 0.006f, 0.013f, -0.009f },
                            32.0f,
                            511u);
    float pin = 1.0f - gpu_smoothstep (0.0009f, 0.0055f, pixel);
    float crystal = 0.5f;
    if (pin > 0.001f) {
      float3 site = at + grain.w * float3 { 0.002f, 0.001f, -0.003f };
      crystal = mix (0.5f, stone_crystal (128.0f * site), pin);
    }
    // The implicit surface normal is n + grad(depth). Express it as
    // a tangent tilt before adding the independent mineral grain.
    float3 relief = rgb (face.profile);
    float scale = gpu_max (0.28f, 1.0f + dot (n, relief));
    float3 g = (resolved / scale) * relief +
               0.017f * (fleck.x * a + fleck.y * b + fleck.z * c) +
               fine * mix (0.29f, 0.215f, lime) * rgb (grain);
    float3 slope = g - n * dot (g, n);
    float3 tilt = slope / gpu_sqrt (1.0f + 0.55f * dot (slope, slope));
    float nl = gpu_max (0.0f, dot (n, sun));
    float shadow = 0.0f;
    if (mode < 3.5f && nl > 0.01f) {
      shadow = gpu_max (
        stone_blocker (at, sun, depth - 0.012f * nl, 0.012f, lime),
        gpu_max (stone_blocker (at, sun, depth - 0.032f * nl, 0.032f, lime),
                 stone_blocker (at, sun, depth - 0.072f * nl, 0.072f, lime)));
    }
    float w = amount * gpu_smoothstep (0.03f, 0.24f, nv);
    float4 mineral = stone_minerals (
      at, face, pixel, fleck.w, mix (0.5f, grain.w, fine), crystal, lime);
    hit = StoneHit {
      w * tilt,
      mix (white, rgb (mineral), w),
      w * (at - p),
      w * mix (gpu_smoothstep (0.008f, 0.034f, depth), face.joint, 0.77f),
      w * mineral.w,
      1.0f - w * 0.83f * shadow,
      w
    };
  }
  return hit;
}

// Loose boulders always use the granite section.
inline StoneHit read_stone (const float3& surface,
                            const float3& n,
                            const float3& view,
                            const float3& sun,
                            float pixel,
                            float distance,
                            float mask,
                            float mode) {
  return read_stone (surface, n, view, sun, pixel, distance, mask, mode, 0.0f);
}
