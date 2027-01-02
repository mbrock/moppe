#pragma once
#include "gpu.hh"

struct HzbInfo {
  float4x4 hzb_view;
  float4 hzb_eye;
  float4 hzb_cull;
};

// Preserve Luv's explicit mix arithmetic at visibility thresholds rather
// than letting an FMix instruction choose a different interpolation.
inline float cull_mix (float a, float b, float t) {
  return b * t + a * (1.0f - t);
}

inline unsigned hzb_cell (float uv, unsigned extent) {
  unsigned cell = unsigned (gpu_max (0.0f, gpu_floor (uv * float (extent))));
  return cell < extent ? cell : extent - 1u;
}

// The 512 by 256 pyramid packs successive levels contiguously. In
// reversed Z the minimum over all intersected cells is farthest.
template <unsigned Binding>
inline float hzb_farthest (Storage<float, Binding> hzb,
                           const float2& lower,
                           const float2& upper,
                           float finer) {
  float2 size = (upper - lower) * float2 { 512.0f, 256.0f };
  float span = gpu_max (size.x, size.y);
  float level = gpu_floor (1.442695f * gpu_log (gpu_max (span, 1.0f)));
  unsigned mip = unsigned (gpu_clamp (level - finer, 0.0f, 8.0f));
  unsigned width = 512u >> mip;
  unsigned height = 256u >> mip;
  unsigned offset = 174762u - (174762u >> (2u * mip));
  unsigned x0 = hzb_cell (lower.x, width);
  unsigned x1 = hzb_cell (upper.x, width);
  unsigned y0 = hzb_cell (lower.y, height);
  unsigned y1 = hzb_cell (upper.y, height);
  float depth = 1.0f;
  for (unsigned y = y0; y <= y1; ++y) {
    unsigned row = offset + y * width;
    for (unsigned x = x0; x <= x1; ++x)
      depth = gpu_min (depth, gpu_load (hzb, row + x));
  }
  return depth;
}

inline bool in_frustum (const float4& clip, float radius, const float4& cull) {
  return clip.w > -radius && gpu_abs (clip.x) < clip.w + radius * cull.x &&
         gpu_abs (clip.y) < clip.w + radius * cull.y;
}

// Only query the previous frame for spheres fully inside its viewport.
template <unsigned Binding>
inline bool hzb_occluded (const float3& centre,
                          float radius,
                          const float4x4& view,
                          const float4& eye,
                          const float4& cull,
                          Storage<float, Binding> hzb) {
  float4 p = view * rgba (centre - rgb (eye), 1.0f);
  float near_w = p.w - radius * cull.w;
  float inv_near = 1.0f / gpu_max (near_w, 0.5f);
  float2 n = swizzle (p, 0, 1) * (1.0f / gpu_max (p.w, 0.001f));
  float2 b = n * cull.w;
  float2 r = radius * inv_near * gpu_sqrt (swizzle (cull, 0, 1) + b * b);
  float2 lower = { (n.x - r.x) * 0.5f + 0.5f, 0.5f - (n.y + r.y) * 0.5f };
  float2 upper = { (n.x + r.x) * 0.5f + 0.5f, 0.5f - (n.y - r.y) * 0.5f };
  bool hidden = false;
  if (eye.w > 0.5f && near_w > 1.5f && lower.x > 0.02f && upper.x < 0.98f &&
      lower.y > 0.02f && upper.y < 0.98f) {
    float closest = (p.z + radius * cull.z) * inv_near;
    hidden = closest < hzb_farthest (hzb, lower, upper, 1.0f) * 0.992f;
  }
  return hidden;
}
