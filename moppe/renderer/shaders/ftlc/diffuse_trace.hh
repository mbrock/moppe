#pragma once

#include "diffuse.hh"
#include "enclosed.hh"

inline float bounce_depth (const Depth2D<17>& scene_depth,
                           const float2& at,
                           const float4& planes) {
  float z = gpu_texel (scene_depth, at);
  return planes.x * planes.y / (z * (planes.y - planes.x) + planes.x);
}

// Unjitter the ray through the centre of the full-resolution depth winner.
inline float3
bounce_point (const Uniform<Frame, 0>& frame, const float2& at, float depth) {
  float4 temporal = frame.value.temporal;
  float2 ndc = 2.0f * (at + 0.5f) / swizzle (temporal, 0, 1) - 1.0f;
  return (rgb (frame.value.view_forward) +
          rgb (frame.value.view_right) * (ndc.x - temporal.z) +
          rgb (frame.value.view_up) * (-ndc.y - temporal.w)) *
         depth;
}

// Scramble both lattice coordinates on the actual half-resolution grid.
// The phase steps wrap at 256 frames. Keep all 32 bits of tree-mix here.
inline float3
bounce_direction (const float2& centre, float phase, const float3& normal) {
  float2 cell = 0.5f * centre;
  unsigned seed =
    (unsigned (cell.x) * 0x9e3779b9u) ^ (unsigned (cell.y) * 0x85ebca6bu);
  unsigned h = (seed ^ (seed >> 16u)) * 0x7feb352du;
  unsigned k = (h ^ (h >> 15u)) * 0x846ca68bu;
  unsigned key = k ^ (k >> 16u);
  float3 p = float3 { cell.x, cell.y, phase } / 1024.0f;
  float a = gpu_fract (dot (p, float3 { 381.0f, 490.0f, 156.0f }) +
                       float (key & 65535u) * (0.14f / 65536.0f));
  float b = gpu_fract (dot (p, float3 { 127.0f, 646.0f, 624.0f }) +
                       float (key >> 16u) * (0.14f / 65536.0f));
  float angle = 6.28318531f * a;
  float y = 2.0f * b - 1.0f;
  float r = gpu_sqrt (gpu_max (0.0f, 1.0f - y * y));
  float3 v = normal + float3 { r * gpu_cos (angle), y, r * gpu_sin (angle) };
  return dot (v, v) > 0.0001f ? normalize (v) : normal;
}

inline float bounce_energy (const float3& light) {
  return dot (light, float3 { 0.27f, 0.64f, 0.09f });
}

// Spend the ray on the strongest local light, or on a diffuse bounce.
// Negative power tags a headlight, zero a diffuse path. Only the fire
// uses absolute world coordinates; all other lights are eye-relative.
inline float4 bounce_choice (const Uniform<Frame, 0>& frame,
                             Storage<float4, 11> light_data,
                             const float2& centre,
                             float phase,
                             const float3& normal,
                             const float3& point) {
  float3 start = point + 0.065f * normal;
  float3 world = start + rgb (frame.value.camera_position);
  float4 lamp = frame.value.lamp;
  float3 fire = fire_light (lamp, frame.value.lamp_color, world, normal);
  float4 best = rgba (rgb (lamp) - world, bounce_energy (fire));
  float4 grid = frame.value.light_grid;
  float2 cell = gpu_floor (0.5f * grid.x + swizzle (start, 0, 2) * grid.y);
  if (gpu_min (cell.x, cell.y) >= 0.0f && gpu_max (cell.x, cell.y) < grid.x) {
    float4 span = gpu_load (light_data, unsigned (cell.x + cell.y * grid.x));
    for (unsigned i = 0u; i < unsigned (span.y); ++i) {
      float4 entry = gpu_load (light_data, i + unsigned (span.x));
      unsigned base = unsigned (entry.x);
      float4 source = gpu_load (light_data, base);
      float4 axis = gpu_load (light_data, base + 1u);
      float3 tint = rgb (gpu_load (light_data, base + 2u));
      float3 delta = rgb (source) - start;
      float4 beam = local_beam (-delta, source, axis);
      // local-fill with zero wetness: no sheen in the light selection.
      float fill = beam.w * gpu_max (0.0f, 0.25f - dot (normal, rgb (beam)));
      float power = bounce_energy (tint) * fill;
      if (power > gpu_abs (best.w))
        best = rgba (delta, axis.w > 0.5f ? -power : power);
    }
  }
  float3 offset = rgb (best);
  return gpu_abs (best.w) > 0.035f && dot (offset, offset) > 0.25f
           ? best
           : rgba (bounce_direction (centre, phase, normal), 0.0f);
}

inline float lamp_limit (float distance) {
  return distance - 0.36f;
}

inline float4 bounce_reach (const float4& choice) {
  float3 delta = rgb (choice);
  float distance = gpu_sqrt (gpu_max (0.0001f, dot (delta, delta)));
  return gpu_abs (choice.w) > 0.0f
           ? rgba (delta / distance, gpu_min (48.0f, lamp_limit (distance)))
           : rgba (delta, 19.0f);
}

// A lamp ray must clear the receiver's own fittings. Keep daylight close
// enough to avoid opening a bright gap under stones.
inline float4 bounce_origin (const float3& point,
                             const float3& normal,
                             const float4& choice) {
  return gpu_abs (choice.w) > 0.0f ? rgba (point + 0.065f * normal, 0.045f)
                                   : rgba (point + 0.011f * normal, 0.005f);
}
