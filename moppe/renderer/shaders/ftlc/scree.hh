#pragma once

#include "survey.hh"

namespace scree {
  float3
  tree_root (const float4& rock, const float2& period, const float3& eye) {
    float2 d = swizzle (eye, 0, 2) - swizzle (rock, 0, 2);
    float2 shift = period * gpu_floor (d / gpu_max (period, 0.001f) + 0.5f);
    return rgb (rock) + float3 { shift.x, 0.0f, shift.y };
  }

  // Dry cells store the coarse ground level, not a water surface.
  float stone_water_depth (const float2& xz,
                           float bed,
                           const Uniform<Terrain, 6>& terrain,
                           const Texture2D<16>& heights,
                           const Texture2D<29>& sheet) {
    float2 grid = xz / swizzle (terrain.value.scale, 0, 2);
    float2 extent = swizzle (terrain.value.size, 0, 1);
    float2 cell = gpu_floor (grid);
    float2 a = wrap_grid (cell, extent);
    float2 d = wrap_grid (cell + 1.0f, extent);
    float2 b = { d.x, a.y };
    float2 c = { a.x, d.y };
    float p = gpu_texel (sheet, a).x;
    float q = gpu_texel (sheet, b).x;
    float r = gpu_texel (sheet, c).x;
    float s = gpu_texel (sheet, d).x;
    bool wet = p > gpu_texel (heights, a).x || q > gpu_texel (heights, b).x ||
               r > gpu_texel (heights, c).x || s > gpu_texel (heights, d).x;
    float2 f = gpu_fract (grid);
    float water =
      placement_mix (placement_mix (p, q, f.x), placement_mix (r, s, f.x), f.y);
    return wet ? water * terrain.value.scale.y - bed : 0.0f;
  }
} // namespace scree
