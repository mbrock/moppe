#pragma once

#include "gpu.hh"

struct Chunk {
  float4 placement, morph;
};

inline float2 wrap_grid (const float2& cell, const float2& extent) {
  return cell - extent * gpu_floor (cell / extent);
}

// Keep vertex placement on Luv's two products and sum. An FMix may
// instead interpolate the difference, rounding the height differently.
inline float placement_mix (float a, float b, float t) {
  return b * t + a * (1.0f - t);
}

inline float height_at (const Texture2D<16>& heights,
                        const float2& cell,
                        const float2& extent) {
  return gpu_texel (heights, wrap_grid (cell, extent)).x;
}

// Two eight-bit rows of the toroidal slot map per mask lane. A slot
// only belongs to this tile while it is inside the moving window.
inline bool fine_slot_valid (const float2& tile,
                             const float2& tiles,
                             const float4& window,
                             const float4& mask) {
  float2 rel = wrap_grid (tile - swizzle (window, 0, 1), tiles);
  float2 slot = tile - window.w * gpu_floor (tile / window.w);
  unsigned x = unsigned (slot.x);
  unsigned z = unsigned (slot.y);
  unsigned word =
    unsigned (z < 2u ? mask.x : (z < 4u ? mask.y : (z < 6u ? mask.z : mask.w)));
  unsigned bit = (z % 2u) * 8u + x;
  return rel.x < window.w && rel.y < window.w && ((word >> bit) & 1u) != 0u;
}

// Fade both at the window edge and towards any unready neighbour.
inline float fine_window_weight (const float2& grid,
                                 const float2& extent,
                                 const float4& window,
                                 const float4& mask) {
  float size = gpu_max (window.z, 1.0f);
  float2 tiles = extent / size;
  float span = window.w * size;
  float2 rel = wrap_grid (grid - swizzle (window, 0, 1) * size, extent);
  float margin = gpu_max (4.0f, 0.42f * size);
  float dx = span >= extent.x ? margin : gpu_min (rel.x, span - rel.x);
  float dz = span >= extent.y ? margin : gpu_min (rel.y, span - rel.y);
  float weight = gpu_smoothstep (0.0f, margin, gpu_min (dx, dz));

  float2 wrapped = wrap_grid (grid, extent);
  float2 tile = gpu_floor (wrapped / size);
  float2 local = wrapped - tile * size;
  float edge = gpu_max (4.0f, 0.35f * size);
  float2 x = { 1.0f, 0.0f };
  float2 z = { 0.0f, 1.0f };
  float left =
    fine_slot_valid (wrap_grid (tile - x, tiles), tiles, window, mask)
      ? 1.0f
      : gpu_smoothstep (0.0f, edge, local.x);
  float right =
    fine_slot_valid (wrap_grid (tile + x, tiles), tiles, window, mask)
      ? 1.0f
      : gpu_smoothstep (0.0f, edge, size - local.x);
  float bottom =
    fine_slot_valid (wrap_grid (tile - z, tiles), tiles, window, mask)
      ? 1.0f
      : gpu_smoothstep (0.0f, edge, local.y);
  float top = fine_slot_valid (wrap_grid (tile + z, tiles), tiles, window, mask)
                ? 1.0f
                : gpu_smoothstep (0.0f, edge, size - local.y);
  return weight * gpu_min (gpu_min (left, right), gpu_min (bottom, top));
}

template <unsigned Binding>
inline float bilinear_height (const Texture2D<Binding>& heights,
                              const float2& a,
                              const float2& b,
                              const float2& f) {
  float h00 = gpu_texel (heights, a).x;
  float h10 = gpu_texel (heights, float2 { b.x, a.y }).x;
  float h01 = gpu_texel (heights, float2 { a.x, b.y }).x;
  float h11 = gpu_texel (heights, b).x;
  return placement_mix (
    placement_mix (h00, h10, f.x), placement_mix (h01, h11, f.x), f.y);
}

// terrain.lisp's ground-height-between. The four fine taps must all be
// resident. Wrap the world coordinates before addressing the smaller atlas.
template <unsigned Base, unsigned Binding>
inline float ground_height_between (const Texture2D<Base>& heights,
                                    const Texture2D<Binding>& fine_heights,
                                    const float2& grid,
                                    const float2& extent,
                                    const float4& window,
                                    const float4& mask) {
  float2 cell = gpu_floor (grid);
  float ground = bilinear_height (heights,
                                  wrap_grid (cell, extent),
                                  wrap_grid (cell + 1.0f, extent),
                                  gpu_fract (grid));
  if (window.w > 0.5f) {
    float tile = window.z * 4.0f;
    float2 tiles = extent / gpu_max (window.z, 1.0f);
    float2 fine_extent = extent * 4.0f;
    float2 fine = wrap_grid (grid * 4.0f + 1.5f, fine_extent);
    float2 a = gpu_floor (fine);
    float2 b = wrap_grid (a + 1.0f, fine_extent);
    float2 first = gpu_floor (a / tile);
    float2 last = gpu_floor (b / tile);
    if (fine_slot_valid (first, tiles, window, mask) &&
        fine_slot_valid (float2 { last.x, first.y }, tiles, window, mask) &&
        fine_slot_valid (float2 { first.x, last.y }, tiles, window, mask) &&
        fine_slot_valid (last, tiles, window, mask)) {
      float span = window.w * tile;
      float2 atlas = { span, span };
      float refined = bilinear_height (fine_heights,
                                       wrap_grid (a, atlas),
                                       wrap_grid (b, atlas),
                                       gpu_fract (fine));
      float weight = fine_window_weight (grid, extent, window, mask);
      ground = placement_mix (ground, refined, weight);
    }
  }
  return ground;
}
