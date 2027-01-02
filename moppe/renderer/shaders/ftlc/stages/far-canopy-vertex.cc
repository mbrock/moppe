#include "forest_vertex.hh"
#include "ground_height.hh"
#include "shadow_roadbed.hh"

struct Chunk {
  float4 placement, morph;
};

struct VertexOut {
  float4 position;
  float3 entry_pos;
  float entry_lift;
};

// Match the diagonal of the coarser terrain strip, not a bilinear patch.
float on_lattice (float a, float b, float c, float d, const float2& f) {
  return f.x + f.y <= 1.0f
           ? a + f.x * (b - a) + f.y * (c - a)
           : d + (1.0f - f.y) * (b - d) + (1.0f - f.x) * (c - d);
}

VertexOut shader_entry (unsigned index,
                        unsigned instance,
                        Uniform<Frame, 0> frame,
                        Uniform<Terrain, 1> terrain,
                        Uniform<Chunk, 2> chunk,
                        Storage<float4, 6> chunk_origins,
                        Texture2D<16> heights,
                        Texture2D<20> fine_heights,
                        Texture2D<23> canopy_species,
                        Texture2D<25> closure,
                        Sampler<49> linear_repeat) {
  unsigned row = unsigned (chunk.value.placement.w);
  float stride = chunk.value.placement.z;
  float4 origin = gpu_load (chunk_origins, instance);
  float2 grid = swizzle (origin, 0, 1) +
                float2 { float (index % row), float (index / row) } * stride;
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float own = stride < 1.0f ? ground_height_between (heights,
                                                     fine_heights,
                                                     grid,
                                                     extent,
                                                     terrain.value.fine_window,
                                                     terrain.value.fine_mask)
                            : height_at (heights, grid, extent);
  float4 scale = terrain.value.scale;
  float2 xz = grid * swizzle (scale, 0, 2) + swizzle (origin, 2, 3);
  float3 eye = rgb (frame.value.camera_position);
  float2 offset = xz - swizzle (eye, 0, 2);
  float4 morph = chunk.value.morph;
  float parent = morph.z;
  float morphing =
    (parent - 0.001f >= stride && morph.y - 0.001f >= morph.x) ? 1.0f : 0.0f;
  float blend = morphing * gpu_smoothstep (
                             morph.x, morph.y, gpu_sqrt (dot (offset, offset)));
  float coarse = own;
  if (blend > 0.0f) {
    float2 cell = gpu_floor (grid / parent) * parent;
    float2 f = gpu_clamp ((grid - cell) / parent, 0.0f, 1.0f);
    coarse =
      on_lattice (height_at (heights, cell, extent),
                  height_at (heights, cell + float2 { parent, 0.0f }, extent),
                  height_at (heights, cell + float2 { 0.0f, parent }, extent),
                  height_at (heights, cell + parent, extent),
                  f);
  }
  float ground_y = placement_mix (own, coarse, blend) * scale.y;

  // Keep peaks on the inner shell. Farther away, lift by mean crown
  // height and taper out where the stand thins.
  float4 fields = terrain.value.fields;
  float2 uv = xz * swizzle (fields, 2, 3);
  float step_m = stride * gpu_max (scale.x, scale.z);
  float texels = step_m * gpu_max (fields.z, fields.w) * 1024.0f;
  float lod = gpu_clamp (
    1.442695f * gpu_log (gpu_max (texels, 1.0f)) + 0.65f, 0.0f, 6.0f);
  float wide = gpu_sample_level (canopy_species, linear_repeat, uv, lod).w;
  float fine = gpu_sample_level (canopy_species, linear_repeat, uv, 0.0f).w;
  float peak = gpu_max (wide, fine) * 48.0f * fields.y;
  float4 stand = gpu_sample_level (closure, linear_repeat, uv, lod);
  float mean = stand.y * 48.0f * fields.y;
  float3 delta = float3 { xz.x, ground_y, xz.y } - eye;
  float distance = gpu_max (gpu_sqrt (dot (delta, delta)), 1.0f);
  float px_m = 2.0f * distance / gpu_max (frame.value.view_right.w, 1.0f);
  float shell = peak + 0.6f * gpu_smoothstep (0.0f, 2.0f, peak);
  float macro = mean * 0.98f * gpu_smoothstep (0.03f, 0.22f, stand.z);
  float lift = placement_mix (shell, macro, gpu_smoothstep (2.1f, 3.0f, px_m));
  float3 world = { xz.x, ground_y + lift, xz.y };
  float4 here = frame.value.view_proj * rgba (world - eye, 1.0f);
  return { forest_clip (here, frame.value.temporal), world, lift };
}
