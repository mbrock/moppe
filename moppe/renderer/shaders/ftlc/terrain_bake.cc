#include "dry_ground.hh"

struct BakeStrip {
  float4 position;
  Flat<float4> slot, window;
};

// Each instance updates one rectangle of the material cache atlas.
BakeStrip terrain_bake_vertex (unsigned index,
                               unsigned instance,
                               Storage<float4, 5> strips) {
  unsigned base = instance * 3u;
  float4 rect = gpu_load (strips, base);
  bool right = index == 1u || index == 3u || index == 4u;
  bool bottom = index == 2u || index == 4u || index == 5u;
  float2 pixel = { right ? rect.z : rect.x, bottom ? rect.w : rect.y };
  float2 ndc = pixel / float2 { 1024.0f, 3072.0f } * 2.0f - 1.0f;
  return { { ndc.x, ndc.y, 0.0f, 1.0f },
           { gpu_load (strips, base + 1u) },
           { gpu_load (strips, base + 2u) } };
}

struct MaterialTile {
  float4 albedo_rough, slope_powder, normal_wet, grain_strength;
};

float encode_byte (float v) {
  return (128.0f + 127.0f * gpu_clamp (v, -1.0f, 1.0f)) / 255.0f;
}

MaterialTile terrain_bake_fragment (Flat<float4> slot,
                                    Flat<float4> window,
                                    FragCoord pixel,
                                    Uniform<Frame, 0> frame,
                                    Uniform<Terrain, 1> terrain,
                                    Storage<float4, 3> road_segments,
                                    Storage<unsigned, 4> road_index,
                                    Texture2D<16> heights,
                                    Texture2D<17> normals,
                                    Texture2D<18> fine_heights,
                                    Texture2D<19> detail,
                                    Texture2D<20> more_plants,
                                    Texture2D<21> plants,
                                    Texture2D<22> landscape,
                                    Texture2D<23> ground,
                                    Texture2D<25> closure,
                                    Texture2D<26> litter,
                                    Texture2D<27> scars,
                                    Texture2D<28> bedrock,
                                    Texture2D<30> water_levels,
                                    Sampler<49> repeat) {
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float2 period = extent * swizzle (terrain.value.scale, 0, 2);
  // Wrap in texels first: both borders must address the same world point
  // when the moving window comes back around.
  float side = slot.value.z;
  float2 at = swizzle (pixel.value, 0, 1) - swizzle (slot.value, 0, 1) - 1.0f;
  float2 origin = swizzle (window.value, 0, 1);
  float2 wrapped = at - gpu_floor ((at - origin) / side) * side;
  bool fine = window.value.z > 0.0f;
  float2 xz = fine ? wrapped * slot.value.w : (wrapped / side) * period;
  float2 uv = xz / period;
  float2 grid = uv * extent;
  float2 cell = gpu_floor (grid);
  float height = fine ? ground_height_between (heights,
                                               fine_heights,
                                               grid,
                                               extent,
                                               terrain.value.fine_window,
                                               terrain.value.fine_mask)
                      : bilinear_height (heights,
                                         wrap_grid (cell, extent),
                                         wrap_grid (cell + 1.0f, extent),
                                         gpu_fract (grid));
  DryGround dry = eval_dry_ground (xz,
                                   height * terrain.value.scale.y,
                                   uv,
                                   slot.value.w,
                                   window.value.w,
                                   fine,
                                   frame,
                                   terrain,
                                   road_segments,
                                   road_index,
                                   heights,
                                   normals,
                                   fine_heights,
                                   detail,
                                   more_plants,
                                   plants,
                                   landscape,
                                   ground,
                                   closure,
                                   litter,
                                   scars,
                                   bedrock,
                                   water_levels,
                                   repeat);
  float2 s = dry.dry_slope / (0.25f + gpu_abs (dry.dry_slope));
  // Limestone fades out on slopes gentle enough for puddles. The sign
  // distinguishes the two without consuming another attachment.
  return { rgba (dry.path_ground, dry.base_rough),
           { encode_byte (s.x),
             encode_byte (s.y),
             dry.powder.x,
             encode_byte (dry.substrate) },
           { encode_byte (dry.normal.x),
             encode_byte (dry.normal.z),
             dry.compaction,
             encode_byte (dry.puddle_pot - dry.limestone) },
           { gpu_clamp (dry.grain_strength * 2.5f, 0.0f, 1.0f),
             dry.closure,
             dry.canopy_density,
             dry.canopy_warmth } };
}
