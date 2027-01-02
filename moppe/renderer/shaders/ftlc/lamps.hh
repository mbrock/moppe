#pragma once

#include "enclosed.hh"

// A surface can carry its own film of water even in dry weather.
inline float3 lamp_light_on (const Uniform<Frame, 0>& frame,
                             Storage<float4, 11> data,
                             const float3& world,
                             const float3& normal,
                             float wet) {
  float4 grid = frame.value.light_grid;
  float3 to_eye = rgb (frame.value.camera_position) - world;
  float2 cell = gpu_floor (0.5f * grid.x - swizzle (to_eye, 0, 2) * grid.y);
  float3 fill = { 0.0f, 0.0f, 0.0f };
  if (gpu_min (cell.x, cell.y) >= 0.0f && gpu_max (cell.x, cell.y) < grid.x) {
    float4 span = gpu_load (data, unsigned (cell.x + grid.x * cell.y));
    float3 view = normalize (to_eye);
    for (unsigned i = 0u; i < unsigned (span.y); ++i) {
      float4 entry = gpu_load (data, i + unsigned (span.x));
      unsigned base = unsigned (entry.x);
      float4 source = gpu_load (data, base);
      float4 axis = gpu_load (data, base + 1u);
      float3 color = rgb (gpu_load (data, base + 2u));
      float4 beam = local_beam (-to_eye - rgb (source), source, axis);
      float cosine = dot (normal, rgb (beam));
      float3 bounce = rgb (beam) - normal * (2.0f * cosine);
      float sheen =
        wet * 1.7f * gpu_pow (gpu_max (0.0f, dot (view, bounce)), 32.0f);
      fill = fill + color * (beam.w * (gpu_max (0.0f, 0.25f - cosine) + sheen));
    }
  }
  return fire_light (frame.value.lamp, frame.value.lamp_color, world, normal) +
         fill;
}

inline float3 lamp_light (const Uniform<Frame, 0>& frame,
                          Storage<float4, 11> data,
                          const float3& world,
                          const float3& normal) {
  return lamp_light_on (frame, data, world, normal, frame.value.light_grid.w);
}
