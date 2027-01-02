#pragma once

#include "plant_cull.hh"

// Same field as plant placement, but retain the nearest solid for shading.
// A boulder excludes itself, allowing 1 cm for the periodic image.
inline float4 contact_near (Storage<float4, 12> contacts,
                            const float3& position,
                            bool exclude_self,
                            const float3& self) {
  float4 at = gpu_load (contacts, 0u);
  float2 p = swizzle (position, 0, 2);
  float radius2 = dot (p, p);
  float side = at.y;
  float4 hit = { 1.0f, 0.0f, at.x, 0.0f };
  if (side > 0.0f && radius2 < side * side) {
    float2 cell = gpu_clamp (
      gpu_floor (p * at.z + side * 0.5f), 0.0f, gpu_max (0.0f, side - 1.0f));
    float4 span =
      gpu_load (contacts, unsigned (1.0f + (cell.x + side * cell.y)));
    float skip = radius2 > 576.0f ? span.y - span.w : 0.0f;
    unsigned base = unsigned (span.x + 2.0f * skip);
    float3 best = { at.w, 0.0f, 1.0f };
    for (unsigned k = 0u; k < unsigned (span.y - skip); ++k) {
      unsigned j = base + k * 2u;
      float4 shape = gpu_load (contacts, j);
      float4 axes = gpu_load (contacts, j + 1u);
      bool rock = shape.w > 3.5f;
      float d = best.x;
      if (rock) {
        float3 delta = float3 { shape.x, axes.w, shape.y } - self;
        if (!exclude_self || dot (delta, delta) > 0.0001f)
          d = stone_contact (contacts, position, shape, axes, best.x);
      } else if (axes.z < 0.0f)
        d = root_contact (contacts, p, shape, axes);
      else
        d = contact_distance (position, shape, axes);
      if (d < best.x) {
        float kind = rock             ? 4.0f + gpu_min (1.0f, shape.z)
                     : shape.w < 0.0f ? -shape.z
                                      : (shape.w == 0.0f ? 3.0f : shape.w);
        best = float3 { d, kind, rock ? axes.z : 1.0f };
      }
    }
    float fade = best.y > 3.5f ? gpu_smoothstep (2916.0f, 3600.0f, radius2)
                               : gpu_smoothstep (324.0f, 576.0f, radius2);
    hit = float4 { best.x, best.y, at.x, best.z * (1.0f - fade) };
  }
  return hit;
}

// Only sky obstruction is needed here. Crowded bins include all overflow.
inline float scree_occlusion (Storage<unsigned, 13> counts,
                              Storage<float4, 14> shapes,
                              const float3& position,
                              const float3& self) {
  float d2 = dot (position, position);
  unsigned side = gpu_load (counts, 0u);
  float shade = 0.0f;
  if (side > 0u && d2 < 42.25f) {
    float2 p = gpu_floor (swizzle (position, 0, 2) * (float (side) / 15.0f) +
                          0.5f * float (side));
    unsigned cell = unsigned (p.x) + side * unsigned (p.y);
    unsigned limit = gpu_load (counts, 1u);
    unsigned base = gpu_load (counts, 2u);
    unsigned start = base + cell * limit;
    unsigned local = gpu_load (counts, cell + gpu_load (counts, 3u));
    unsigned end = local > limit ? limit + gpu_load (counts, 4u) : local;
    unsigned spill = base + side * side * limit;
    for (unsigned i = 0u; i < end; ++i) {
      unsigned row = i < limit ? start + i : spill + (i - limit);
      float4 shape = gpu_load (shapes, row);
      float3 delta = rgb (shape) - self;
      float3 d = (position - rgb (shape)) * float3 { 1.0f, 1.54f, 1.0f };
      float inside = 1.0f - gpu_smoothstep (0.29f, 2.25f, dot (d, d) * shape.w);
      shade = gpu_max (shade, dot (delta, delta) > 0.00006f ? inside : 0.0f);
    }
  }
  return shade * (1.0f - gpu_smoothstep (20.25f, 42.25f, d2));
}

inline float3
contact_view (const float4& hit, const float3& lit, float pixel, float chips) {
  float3 color = lit;
  if (hit.z > 1.5f) {
    float d = hit.x;
    if (d < 0.55f) {
      float width = gpu_max (0.04f, 7.0f * pixel);
      float period = gpu_abs (gpu_fract (10.0f * d + 0.5f) - 0.5f);
      float line = (1.0f - gpu_smoothstep (0.0f, width, period)) *
                   (1.0f - gpu_smoothstep (0.02f, 0.06f, pixel));
      float3 tint = hit.y > 3.5f   ? float3 { 0.13f, 0.32f, 1.0f }
                    : hit.y < 1.5f ? float3 { 0.025f, 0.56f, 0.47f }
                                   : float3 { 0.99f, 0.27f, 0.039f };
      float3 fill = mix (
        tint * (d < 0.0f ? 0.23f : 1.0f), float3 { 1.0f, 1.0f, 0.82f }, line);
      color = mix (
        lit, fill, 0.87f * hit.w * (1.0f - gpu_smoothstep (0.4f, 0.55f, d)));
    }
    color = mix (color,
                 float3 { 1.0f, 0.045f, 0.40f },
                 gpu_smoothstep (0.01f, 0.82f, chips));
  }
  return color;
}
