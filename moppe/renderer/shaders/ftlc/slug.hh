#pragma once

#include "gpu.hh"

inline float4 slug_glyph (const float4& words, float filter_pixels) {
  return { float (gpu_as_uint (words.x)),
           float (gpu_as_uint (words.y)),
           float (gpu_as_uint (words.z)),
           filter_pixels };
}

inline unsigned band_of (float value, float low, float high, float count) {
  float span = high - low;
  float band = span > 0.0f ? gpu_floor ((value - low) / span * count) : 0.0f;
  return unsigned (gpu_clamp (band, 0.0f, count - 1.0f));
}

// Luv.Slug's two intersections, with x along the ray. Each root gives
// a coverage and a weight. The signs of the control points across the
// ray determine which roots count, including at shared endpoints.
inline float4
crossings (const float2& p1, const float2& p2, const float2& p3, float scale) {
  float2 a = p1 - p2 * 2.0f + p3;
  float2 b = p1 - p2;
  float epsilon = 1.0f / 65536.0f;
  bool linear = gpu_abs (a.y) < epsilon;
  float den = linear ? 1.0f : a.y;
  float t = (p1.y * 0.5f) / (gpu_abs (b.y) < epsilon ? 1.0f : b.y);
  float d = gpu_sqrt (gpu_max (b.y * b.y - a.y * p1.y, 0.0f));
  float t1 = linear ? t : (b.y - d) / den;
  float t2 = linear ? t : (b.y + d) / den;
  float s1 = p1.y > 0.0f ? 1.0f : 0.0f;
  float s2 = p2.y > 0.0f ? 1.0f : 0.0f;
  float s3 = p3.y > 0.0f ? 1.0f : 0.0f;
  float first = s1 * (1.0f - s2 * s3) + (1.0f - s1) * s2 * (1.0f - s3);
  float second = s3 * (1.0f - s1 * s2) + (1.0f - s3) * s2 * (1.0f - s1);
  float r1 = ((a.x * t1 - b.x * 2.0f) * t1 + p1.x) * scale;
  float r2 = ((a.x * t2 - b.x * 2.0f) * t2 + p1.x) * scale;
  return { first * gpu_clamp (r1 + 0.5f, 0.0f, 1.0f),
           second * gpu_clamp (r2 + 0.5f, 0.0f, 1.0f),
           first * gpu_clamp (1.0f - gpu_abs (r1) * 2.0f, 0.0f, 1.0f),
           second * gpu_clamp (1.0f - gpu_abs (r2) * 2.0f, 0.0f, 1.0f) };
}

inline float2 walk_band (Storage<float4, 2> curves,
                         Storage<unsigned, 3> bands,
                         unsigned slot,
                         const float2& em,
                         float scale,
                         bool vertical) {
  unsigned n = gpu_load (bands, slot);
  unsigned count = n < 1024u ? n : 1024u;
  unsigned list = gpu_load (bands, slot + 1u);
  float coverage = 0.0f;
  float weight = 0.0f;
  for (unsigned i = 0u; i < count; ++i) {
    unsigned texel = gpu_load (bands, list + i);
    float4 curve = gpu_load (curves, texel);
    float2 p1 = swizzle (curve, 0, 1) - em;
    float2 p2 = swizzle (curve, 2, 3) - em;
    float2 p3 = swizzle (gpu_load (curves, texel + 1u), 0, 1) - em;
    // Exchanging axes reverses the sense of the two roots.
    if (vertical) {
      p1 = swizzle (p1, 1, 0);
      p2 = swizzle (p2, 1, 0);
      p3 = swizzle (p3, 1, 0);
    }
    float4 hit = crossings (p1, p2, p3, scale);
    coverage += vertical ? hit.y - hit.x : hit.x - hit.y;
    weight = gpu_max (gpu_max (weight, hit.z), hit.w);
    // Bands are sorted by decreasing reach along the ray.
    float reach = gpu_max (gpu_max (p1.x, p2.x), p3.x);
    if (reach * scale < -0.5f)
      count = 0u;
  }
  return { coverage, weight };
}

inline float slug_coverage (const float2& em,
                            const float4& bounds,
                            const float4& glyph,
                            Storage<float4, 2> curves,
                            Storage<unsigned, 3> bands) {
  float2 dx = gpu_ddx (em);
  float2 dy = gpu_ddy (em);
  float2 x = { dx.x, dy.x };
  float2 y = { dx.y, dy.y };
  float2 footprint = { gpu_sqrt (dot (x, x)), gpu_sqrt (dot (y, y)) };
  float2 scale = (1.0f / gpu_max (footprint, 1.0f / 65536.0f)) / glyph.w;

  float coverage = 0.0f;
  if (glyph.y >= 1.0f && glyph.z >= 1.0f) {
    unsigned base = unsigned (glyph.x);
    unsigned row = band_of (em.y, bounds.y, bounds.w, glyph.y);
    unsigned column =
      unsigned (glyph.y) + band_of (em.x, bounds.x, bounds.z, glyph.z);
    float2 h = walk_band (curves, bands, base + 2u * row, em, scale.x, false);
    float2 v = walk_band (curves, bands, base + 2u * column, em, scale.y, true);
    float weighted =
      gpu_abs (h.x * h.y + v.x * v.y) / gpu_max (h.y + v.y, 1.0f / 65536.0f);
    float both = gpu_min (gpu_abs (h.x), gpu_abs (v.x));
    coverage = gpu_clamp (gpu_max (weighted, both), 0.0f, 1.0f);
  }
  return coverage;
}
