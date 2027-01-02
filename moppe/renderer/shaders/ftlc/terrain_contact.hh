#pragma once

#include "boulder_contact.hh"

inline unsigned stool_index (const float2& cell, unsigned side, unsigned base) {
  return base + 2u * (unsigned (cell.x) + side * unsigned (cell.y));
}

inline float2 stool_origin (const float2& eye, float tile, float side) {
  return gpu_floor (eye / tile) - 0.5f * side;
}

inline float2 stool_unpack (unsigned word) {
  float2 pair = { float (word % 65536u), float (word / 65536u) };
  return 0.001f * (pair - 32768.0f);
}

// ScatterGrid keeps a pair of packed millimetre offsets per planting cell
// after the chip counts. Only the four cells at the nearest vertex can
// contribute, and elevation keeps stools below a bridge off the deck.
inline float4 stool_contact (const float3& relative,
                             const float3& eye,
                             const float4& solid,
                             Storage<unsigned, 13> counts) {
  float2 p = swizzle (relative, 0, 2);
  float radius2 = dot (p, p);
  unsigned width = gpu_load (counts, 5u);
  float4 foot = solid;
  if (width > 0u && radius2 < 576.0f && solid.x > 0.0f) {
    unsigned base = gpu_load (counts, 6u);
    float tile = 0.001f * float (gpu_load (counts, 7u));
    float2 eye_xz = swizzle (eye, 0, 2);
    float2 origin = stool_origin (eye_xz, tile, float (width));
    float2 local = p + (eye_xz - origin * tile);
    float2 lo = gpu_floor (local / tile - 0.5f);
    float hit = 0.19f;
    for (unsigned k = 0u; k < 4u; ++k) {
      float2 offset = { float (k % 2u), float (k / 2u) };
      unsigned i = stool_index (lo + offset, width, base);
      unsigned xz = gpu_load (counts, i);
      if (xz > 0u) {
        float2 yr = stool_unpack (gpu_load (counts, i + 1u));
        float2 delta = p - stool_unpack (xz);
        float dy = gpu_max (0.0f, gpu_abs (relative.y - yr.x) - 0.13f);
        float gap = gpu_sqrt (dot (delta, delta) + dy * dy) - yr.y;
        hit = gpu_min (hit, gap);
      }
    }
    if (hit < gpu_min (0.19f, solid.x)) {
      float fade = (1.0f - gpu_smoothstep (324.0f, 576.0f, radius2)) *
                   (1.0f - gpu_smoothstep (0.105f, 0.19f, hit));
      foot = float4 { hit, 1.0f, solid.z, fade };
    }
  }
  return foot;
}

// Recover the outward gradient on the receiving sheet from screen steps.
inline float3 contact_edge (const float4& foot,
                            const float3& dx,
                            const float3& dy,
                            float gap_x,
                            float gap_y,
                            float footprint) {
  float det = dx.x * dy.z - dy.x * dx.z;
  float3 edge = { 0.0f, 0.0f, 0.0f };
  if (foot.x < 0.53f && gpu_abs (det) > 1.0e-12f) {
    float2 g =
      float2 { gap_x * dy.z - gap_y * dx.z, gap_y * dx.x - gap_x * dy.x } / det;
    float len = length (g);
    float weight = foot.w * gpu_smoothstep (0.12f, 0.72f, len) *
                   (1.0f - gpu_smoothstep (0.018f, 0.085f, footprint)) *
                   (1.0f - gpu_smoothstep (0.26f, 0.53f, foot.x));
    float2 n = g / gpu_max (len, 0.001f);
    edge = float3 { n.x, n.y, weight };
  }
  return edge;
}

inline float4 contact_soil (const float3& base,
                            const float4& hit,
                            const float2& xz,
                            const float4& micro,
                            float pixel,
                            float snow) {
  float4 collar = rgba (base, 0.0f);
  if (hit.x < 0.5f) {
    float d = hit.x;
    bool bark = hit.y < 1.5f;
    float h = value_noise (xz * 9.0f);
    float grain = micro.x;
    float fray = 0.19f * (h - 0.5f) + 0.27f * (grain - 0.5f);
    float block = gpu_max (0.0f, hit.y - 4.0f);
    float width = bark ? 0.157f : 0.082f + 0.059f * block;
    float scale = hit.y < 0.0f ? -6.0f * hit.y : 1.0f;
    float margin = d - scale * (width + fray);
    float aa = gpu_clamp (pixel, 0.007f, 0.065f);
    float soil =
      (1.0f - gpu_smoothstep (-aa, aa, margin)) * (1.0f - snow) * hit.w;
    float moss = gpu_smoothstep (
      0.58f - aa, 0.63f + aa, 0.75f * h + 0.37f * grain + 0.39f * d);
    float3 loam = bark ? float3 { 0.068f, 0.031f, 0.012f }
                       : float3 { 0.056f, 0.045f, 0.028f };
    float3 tint = mix (loam,
                       float3 { 0.098f, 0.128f, 0.034f },
                       moss * (bark ? 1.0f : 0.57f * block));
    float fleck = 0.42f + 0.48f * h + 0.88f * grain;
    collar =
      rgba (mix (base, (0.21f * base + 0.79f * tint) * fleck, soil), soil);
  }
  return collar;
}

// The wall limits skylight; only a crease facing away from the sun
// reduces direct light below the shadow map bias.
inline float2
contact_light (const float4& hit, const float3& edge, const float3& sun) {
  float2 access = { 1.0f, 1.0f };
  if (hit.x < 0.55f) {
    float d = gpu_max (0.0f, hit.x);
    float kind = hit.y;
    float block = gpu_max (0.0f, kind - 4.0f);
    float h = block > 0.0f  ? 0.32f * block
              : kind < 0.0f ? -2.7f * kind
                            : (kind < 1.5f ? 0.137f : 0.083f);
    float wall = 1.0f - d / gpu_sqrt (d * d + h * h);
    float fade = hit.w * (1.0f - gpu_smoothstep (0.31f, 0.55f, d));
    float crease =
      1.0f - gpu_smoothstep (0.0f, kind < 0.0f ? -1.6f * kind : 0.087f, d);
    float sky = (1.0f - 0.49f * wall) * (1.0f - 0.61f * crease);
    float into = -dot (swizzle (edge, 0, 1), swizzle (sun, 0, 2));
    float shade = gpu_smoothstep (0.0f, 0.38f, into) * edge.z *
                  (1.0f - gpu_smoothstep (0.0f, 0.14f, d));
    access = float2 { mix (1.0f, sky, fade), 1.0f - 0.86f * shade };
  }
  return access;
}

inline float3 contact_view (const float4& hit, const float3& lit, float pixel) {
  // Apply the chip overlay separately, after the ten-centimetre contours.
  return contact_view (hit, lit, pixel, 0.0f);
}

inline float2 scree_cell (const float2& p, float side) {
  return p * (side / 15.0f) + 0.5f * side;
}

// Terrain has no self to omit. Besides sky obstruction, test the sunlight
// ray against each chip's ellipsoidal hull in scaled space.
inline float2 scree_occlusion (const float3& relative,
                               const float3& sun,
                               Storage<unsigned, 13> counts,
                               Storage<float4, 14> shapes) {
  float d2 = dot (relative, relative);
  unsigned side = gpu_load (counts, 0u);
  float2 shade = { 0.0f, 0.0f };
  if (side > 0u && d2 < 42.25f) {
    float3 axis = { 1.0f, 1.54f, 1.0f };
    float3 sun_ray = axis * sun;
    float3 ray = sun_ray / gpu_max (0.001f, length (sun_ray));
    float2 p = gpu_floor (scree_cell (swizzle (relative, 0, 2), float (side)));
    unsigned cell = unsigned (p.x) + side * unsigned (p.y);
    unsigned limit = gpu_load (counts, 1u);
    unsigned base = gpu_load (counts, 2u);
    unsigned start = base + cell * limit;
    unsigned local = gpu_load (counts, cell + gpu_load (counts, 3u));
    // Crowded bins also visit the entire overflow. Max ignores duplicates.
    unsigned end = local > limit ? limit + gpu_load (counts, 4u) : local;
    unsigned spill = base + side * side * limit;
    for (unsigned i = 0u; i < end; ++i) {
      unsigned row = i < limit ? start + i : spill + (i - limit);
      float4 shape = gpu_load (shapes, row);
      float3 d = (relative - rgb (shape)) * axis;
      float inv = shape.w;
      float q = dot (d, d) * inv;
      float inside = 1.0f - gpu_smoothstep (0.29f, 2.25f, q);
      float along = gpu_max (0.0f, -dot (d, ray));
      float miss = q - along * along * inv;
      float end2 = inv > 64.0f ? 7.84f : 2.25f;
      float umbra = (1.0f - gpu_smoothstep (0.31f, 1.03f, miss)) *
                    (1.0f - gpu_smoothstep (0.73f, end2, q));
      shade = gpu_max (shade, float2 { inside, umbra });
    }
    shade = shade * (1.0f - gpu_smoothstep (20.25f, 42.25f, d2));
  }
  return shade;
}

inline float3 scree_view (const float3& lit, float mode, float shade) {
  return mode > 1.5f ? mix (lit,
                            float3 { 1.0f, 0.045f, 0.40f },
                            gpu_smoothstep (0.01f, 0.82f, shade))
                     : lit;
}
