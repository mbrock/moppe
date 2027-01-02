#pragma once

#include "grass_vertex.hh"
#include "road_vertex.hh"
#include "terrain_vertex.hh"

// Only the low bits address the torus. The entire signed cell determines
// the species and the first shoot shared with the flower pass.
struct ShrubCell {
  float2 cell;
  unsigned address, x, z;
  float pick;
};

inline ShrubCell shrub_cell (const float4& window, unsigned index) {
  unsigned width = unsigned (window.z);
  float2 cell = swizzle (window, 0, 1) +
                float2 { float (index % width), float (index / width) };
  unsigned x = lattice_index (cell.x);
  unsigned z = lattice_index (cell.y);
  return { cell,
           (x & 1023u) + 1024u * (z & 1023u),
           x * 1597334677u,
           z * 3812015801u,
           plant_hash (x, z, 47u) };
}

inline float2 field_uv (const float2& xz, const float4& lattice) {
  return xz * swizzle (lattice, 0, 1) / lattice.w;
}

// A sheared ellipse in each 13 m patch. The stand's wettest hollows
// have room for the largest willow stools.
float willow_stool (const float2& xz, float wet, float clump) {
  float2 site = xz * (1.0f / 13.0f) + float2 { 1.034f, -0.371f };
  unsigned x = lattice_index (gpu_floor (site.x));
  unsigned z = lattice_index (gpu_floor (site.y));
  float seed = plant_hash (x, z, 46u);
  float2 shift = { plant_hash (x, z, 47u), plant_hash (x, z, 48u) };
  float2 offset = 13.0f * (gpu_fract (site) - 0.32f - shift * 0.36f);
  float across = offset.x + (seed - 0.49f) * offset.y;
  float deep = offset.y * placement_mix (0.79f, 1.21f, shift.x);
  float radius = 1.28f + 1.26f * shift.y + 0.68f * wet;
  float r2 = (across * across + deep * deep) / (radius * radius);
  float chance = 0.19f + 0.40f * wet + 0.51f * clump;
  return (1.0f - gpu_smoothstep (chance - 0.12f, chance, seed)) *
         (1.0f - gpu_smoothstep (0.04f, 1.0f, r2));
}

float pavement_soil (
  const float2& xz, float wet, float patch, float drift, float up) {
  float course =
    dot (xz, float2 { 0.025f, 0.0124f }) + 0.57f * drift + 0.13f * patch;
  float seam = gpu_abs (gpu_fract (course) - 0.5f);
  return 0.595f + 0.85f * (drift - 0.5f) + 0.62f * (patch - 0.5f) -
         0.15f * (1.0f - gpu_smoothstep (0.81f, 0.975f, up)) +
         0.42f * (wet - 0.18f) +
         0.16f * (0.5f - gpu_smoothstep (0.055f, 0.33f, seam));
}

float snow_reach (float rise, float support, float shelter) {
  return gpu_smoothstep (0.63f, 0.79f, rise + 0.13f * shelter) *
         gpu_smoothstep (0.55f, 0.78f, support);
}

// A dry sheet sample stores the coarse height. A hollow in the fine
// ground is only flooded if at least one corner is genuinely wet.
template <unsigned Sheet>
float4 sheet_corners (const Texture2D<Sheet>& water,
                      const float2& cell,
                      const float2& extent) {
  float2 a = wrap_grid (cell, extent);
  float2 b = wrap_grid (cell + 1.0f, extent);
  return { gpu_texel (water, a).x,
           gpu_texel (water, float2 { b.x, a.y }).x,
           gpu_texel (water, float2 { a.x, b.y }).x,
           gpu_texel (water, b).x };
}

bool wet_cell (const Texture2D<16>& heights,
               const float4& sheet,
               const float2& cell,
               const float2& extent) {
  return sheet.x > height_at (heights, cell, extent) ||
         sheet.y > height_at (heights, cell + float2 { 1.0f, 0.0f }, extent) ||
         sheet.z > height_at (heights, cell + float2 { 0.0f, 1.0f }, extent) ||
         sheet.w > height_at (heights, cell + 1.0f, extent);
}

float sheet_level (const float4& s, const float2& f) {
  return placement_mix (
    placement_mix (s.x, s.y, f.x), placement_mix (s.z, s.w, f.x), f.y);
}

template <unsigned Sheet>
float dry_shoots (const Texture2D<16>& heights,
                  const Texture2D<Sheet>& water,
                  const float2& site,
                  const float2& extent,
                  float scale,
                  float height) {
  float2 cell = gpu_floor (site);
  float4 sheet = sheet_corners (water, cell, extent);
  float level = sheet_level (sheet, gpu_fract (site)) * scale;
  float dry = 1.0f;
  if (level > height && wet_cell (heights, sheet, cell, extent))
    dry = 1.0f - gpu_smoothstep (0.0f, 0.054f, level - height);
  return dry;
}
