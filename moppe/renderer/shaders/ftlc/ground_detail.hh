#pragma once

#include "road_vertex.hh"
#include "terrain_vertex.hh"

inline float stone_face (float stone) {
  return gpu_smoothstep (0.10f, 0.34f, stone);
}

// An integer multiple keeps the grain in metres without opening the seam.
inline float detail_world_scale (float metres) {
  return gpu_max (1.0f, gpu_floor (metres / 5000.0f + 0.5f));
}

inline float4 read_grain (const Texture2D<19>& detail,
                          const Sampler<49>& repeat,
                          const float2& uv,
                          float lod) {
  float2 at = ground_tile_uv (uv, float2 { 0.0f, 0.0f });
  float4 tap = gpu_sample_level (detail, repeat, at, lod);
  return mix (
    tap, float4 { 0.5f, 0.5f, 0.5f, 0.48f }, gpu_smoothstep (5.0f, 8.0f, lod));
}

inline float4 read_detail (const Texture2D<19>& detail,
                           const Sampler<49>& repeat,
                           const float2& uv,
                           const float2& lattice,
                           float metres,
                           float footprint) {
  float scale = detail_world_scale (metres);
  float width = footprint * (length (lattice) * 512.0f) * scale / metres;
  return read_grain (detail,
                     repeat,
                     turn_uv (uv, lattice.x, lattice.y) * scale,
                     1.442695f * gpu_log (gpu_max (1.0f, width)));
}

inline float2 detail_slope (const float4& texel, const float2& lattice) {
  float2 slope =
    (swizzle (texel, 1, 2) * 2.0f - 1.0f) * (4.0f / length (lattice));
  return { lattice.x * slope.x + lattice.y * slope.y,
           lattice.x * slope.y - lattice.y * slope.x };
}
