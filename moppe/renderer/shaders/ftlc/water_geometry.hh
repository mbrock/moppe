#pragma once

#include "forest_vertex.hh"
#include "ground_height.hh"
#include "shadow_roadbed.hh"

struct Chunk {
  float4 placement, morph;
};

// Each Gerstner train packs wave vector, amplitude and phase, followed by
// frequency, horizontal amplitude, wavelength and wave number.
struct Sea {
  float4 sea_train_0, sea_pace_0;
  float4 sea_train_1, sea_pace_1;
  float4 sea_train_2, sea_pace_2;
  float4 sea_train_3, sea_pace_3;
  float4 sea_train_4, sea_pace_4;
  float4 sea_train_5, sea_pace_5;
};

struct WaterVertex {
  float4 position;
  float3 world_rel;
  float still_y;
  float swell;
  float4 here;
  float2 rest;
  float waves;
  float3 lag;
};

float2 sheet_at (const Texture2D<27>& sheet,
                 const float2& cell,
                 const float2& extent) {
  return swizzle (gpu_texel (sheet, wrap_grid (cell, extent)), 0, 1);
}

// Interpolate both height and swell in the same order as the ground.
float2 sheet_mix (const float2& a, const float2& b, float t) {
  return b * t + a * (1.0f - t);
}

float2 sheet_between (const Texture2D<27>& sheet,
                      const float2& grid,
                      const float2& extent) {
  float2 cell = gpu_floor (grid);
  float2 f = gpu_fract (grid);
  float2 a = sheet_at (sheet, cell, extent);
  float2 b = sheet_at (sheet, cell + float2 { 1.0f, 0.0f }, extent);
  float2 c = sheet_at (sheet, cell + float2 { 0.0f, 1.0f }, extent);
  float2 d = sheet_at (sheet, cell + 1.0f, extent);
  return sheet_mix (sheet_mix (a, b, f.x), sheet_mix (c, d, f.x), f.y);
}

bool sheet_wet (const Texture2D<16>& heights,
                const Texture2D<27>& sheet,
                const float2& cell,
                const float2& extent) {
  return sheet_at (sheet, cell, extent).x > height_at (heights, cell, extent);
}

bool wet_cell (const Texture2D<16>& heights,
               const Texture2D<27>& sheet,
               const float2& grid,
               const float2& extent) {
  float2 cell = gpu_floor (grid);
  return sheet_wet (heights, sheet, cell, extent) ||
         sheet_wet (heights, sheet, cell + float2 { 1.0f, 0.0f }, extent) ||
         sheet_wet (heights, sheet, cell + float2 { 0.0f, 1.0f }, extent) ||
         sheet_wet (heights, sheet, cell + 1.0f, extent);
}

float shore_candidate (const Texture2D<16>& heights,
                       const Texture2D<27>& sheet,
                       const float2& cell,
                       const float2& extent,
                       float fallback) {
  float water = sheet_at (sheet, cell, extent).x;
  return water > height_at (heights, cell, extent) ? water : fallback;
}

// Coarse dry vertices beyond the shoreline ring store ground height. Lower
// them to the lowest wet neighbour so triangles don't climb the cliffs.
float coarse_shore_level (const Texture2D<16>& heights,
                          const Texture2D<27>& sheet,
                          const float2& grid,
                          const float2& extent,
                          float stride,
                          float fallback) {
  float2 x = { stride, 0.0f };
  float2 z = { 0.0f, stride };
  float2 diagonal = { stride, stride };
  float2 opposite = { stride, -stride };
  float a = shore_candidate (heights, sheet, grid - x, extent, fallback);
  float b = shore_candidate (heights, sheet, grid + x, extent, fallback);
  float c = shore_candidate (heights, sheet, grid - z, extent, fallback);
  float d = shore_candidate (heights, sheet, grid + z, extent, fallback);
  float e = shore_candidate (heights, sheet, grid - diagonal, extent, fallback);
  float f = shore_candidate (heights, sheet, grid + opposite, extent, fallback);
  float g = shore_candidate (heights, sheet, grid - opposite, extent, fallback);
  float h = shore_candidate (heights, sheet, grid + diagonal, extent, fallback);
  float edges = gpu_min (gpu_min (a, b), gpu_min (c, d));
  float corners = gpu_min (gpu_min (e, f), gpu_min (g, h));
  return gpu_min (fallback, gpu_min (edges, corners));
}

float3 sea_train_offset (const float2& xz,
                         const float4& train,
                         const float4& pace,
                         float later,
                         float spacing) {
  float2 k = swizzle (train, 0, 1);
  float theta = dot (k, xz) + train.w + (-1.0f * pace.x * later);
  float2 along = k / pace.w;
  float resolved = gpu_smoothstep (4.5f, 9.0f, pace.z / spacing);
  float travel = pace.y * resolved * gpu_cos (theta);
  return { travel * along.x,
           train.z * resolved * gpu_sin (theta),
           travel * along.y };
}

float3 sea_offset (const Uniform<Sea, 3>& sea,
                   const float2& xz,
                   float later,
                   float spacing) {
  return sea_train_offset (
           xz, sea.value.sea_train_0, sea.value.sea_pace_0, later, spacing) +
         sea_train_offset (
           xz, sea.value.sea_train_1, sea.value.sea_pace_1, later, spacing) +
         sea_train_offset (
           xz, sea.value.sea_train_2, sea.value.sea_pace_2, later, spacing) +
         sea_train_offset (
           xz, sea.value.sea_train_3, sea.value.sea_pace_3, later, spacing) +
         sea_train_offset (
           xz, sea.value.sea_train_4, sea.value.sea_pace_4, later, spacing) +
         sea_train_offset (
           xz, sea.value.sea_train_5, sea.value.sea_pace_5, later, spacing);
}

WaterVertex water_vertex_at (unsigned index,
                             unsigned instance,
                             const Uniform<Frame, 0>& frame,
                             const Uniform<Terrain, 1>& terrain,
                             const Uniform<Chunk, 2>& chunk,
                             const Uniform<Sea, 3>& sea,
                             Storage<float4, 4> patches,
                             Texture2D<16> heights,
                             Texture2D<18> fine_heights,
                             Texture2D<27> water_levels) {
  unsigned row = unsigned (chunk.value.placement.w);
  float stride = chunk.value.placement.z;
  float4 patch =
    gpu_load (patches, unsigned (chunk.value.placement.x) + instance);
  float2 grid = swizzle (patch, 0, 1) +
                float2 { float (index % row), float (index / row) } * stride;
  float2 extent = swizzle (terrain.value.size, 0, 1);
  // Integer samples outside the fine window read the exact ground used by
  // the wet-cell test. Only the subdivided grid needs sheet interpolation.
  float4 window = terrain.value.fine_window;
  float span = window.z * window.w;
  float2 rel = wrap_grid (grid - swizzle (window, 0, 1) * window.z, extent);
  bool inside = window.w > 0.5f && rel.x < span && rel.y < span;
  bool native = stride >= 1.0f;
  bool coarse = native && !inside;
  float ground =
    coarse
      ? height_at (heights, grid, extent)
      : ground_height_between (
          heights, fine_heights, grid, extent, window, terrain.value.fine_mask);
  float2 sheet = native ? sheet_at (water_levels, grid, extent)
                        : sheet_between (water_levels, grid, extent);
  float water = sheet.x;
  if (water <= ground && stride > 1.0f)
    water =
      coarse_shore_level (heights, water_levels, grid, extent, stride, sheet.x);

  float4 scale = terrain.value.scale;
  float2 xz = grid * swizzle (scale, 0, 2) + swizzle (patch, 2, 3);
  float3 still = { xz.x, water * scale.y, xz.y };
  float deep = (water - ground) * scale.y;
  float share = sheet.y * sheet.y * gpu_smoothstep (0.0f, 4.0f, deep);
  float3 eye = rgb (frame.value.camera_position);
  float3 moved = { 0.0f, 0.0f, 0.0f };
  float3 moved_then = { 0.0f, 0.0f, 0.0f };
  if (share > 0.0f) {
    // Fade out waves too short for this LOD, using the same spacing for
    // both frames so lag tracks displacement of the same resting water.
    float2 delta = xz - swizzle (eye, 0, 2);
    float cells = gpu_sqrt (dot (delta, delta)) / scale.x;
    float spacing =
      scale.x * gpu_max (0.25f + 0.75f * gpu_smoothstep (40.0f, 64.0f, cells),
                         cells / 192.0f);
    float interval = gpu_clamp (
      frame.value.camera_position.w - frame.value.relief.z, 0.0f, 0.1f);
    moved = sea_offset (sea, xz, 0.0f, spacing) * share;
    moved_then = sea_offset (sea, xz, -interval, spacing) * share;
  }

  // Sink dry vertices below the terrain for early depth rejection, but keep
  // the unsunk position for shading. A wet coarse tap proves its cell wet.
  float3 level = still + moved;
  bool dry = water <= ground;
  if (!coarse && !dry)
    dry = !wet_cell (heights, water_levels, grid, extent);
  float3 to_eye = eye - level;
  float sink = dry ? 0.05f + 0.003f * gpu_sqrt (dot (to_eye, to_eye)) : 0.0f;
  float3 position = level - float3 { 0.0f, sink, 0.0f };
  float4 current = frame.value.view_proj * rgba (position - eye, 1.0f);
  return { forest_clip (current, frame.value.temporal),
           -to_eye,
           still.y,
           sheet.y,
           current,
           xz,
           share,
           moved_then - moved };
}
