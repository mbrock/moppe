#pragma once

#include "ground_height.hh"

// Invert compact_flow: each directory texel describes eight 3x3 pages.
// The rank among occupied pages selects a 4x4 tile with its seam taps.
inline float4 water_current (Texture2D<28> flow,
                             Sampler<49> linear_repeat,
                             const float2& uv,
                             const float2& extent,
                             float dy) {
  float4 current = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (dy <= 0.0f) {
    current = gpu_sample_level (flow, linear_repeat, uv, 0.0f);
  } else {
    float2 grid = uv * extent - 0.5f;
    float2 cell = wrap_grid (gpu_floor (grid), extent);
    unsigned bx = unsigned (cell.x) / 3u;
    unsigned by = unsigned (cell.y) / 3u;
    unsigned cols = (unsigned (extent.x) + 2u) / 3u;
    unsigned page = bx + by * cols;
    unsigned group = page >> 3u;
    float2 directory = { float (group & 2047u), float (group >> 11u) };
    float4 info = gpu_texel (flow, directory);
    unsigned mask = unsigned (info.z);
    unsigned bit = 1u << (page & 7u);
    if ((mask & bit) > 0u) {
      unsigned bits = mask & (bit - 1u);
      unsigned pairs = bits - ((bits >> 1u) & 85u);
      unsigned fours = (pairs & 51u) + ((pairs >> 2u) & 51u);
      unsigned rank = (fours + (fours >> 4u)) & 15u;
      unsigned slot = unsigned (info.x) + rank;
      float2 tile = { float (slot & 511u), info.y + float (slot >> 9u) };
      float2 local = cell - 3.0f * float2 { float (bx), float (by) };
      float2 at = 4.0f * tile + local + gpu_fract (grid) + 0.5f;
      float2 coord = at * float2 { 1.0f / 2048.0f, dy };
      current = gpu_sample_level (flow, linear_repeat, coord, 0.0f);
    }
  }
  return current;
}
