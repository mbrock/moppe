#include "terrain_vertex.hh"

TerrainVertex GROUND_VERTEX (unsigned index,
                             unsigned instance,
                             Uniform<Frame, 0> frame,
                             Uniform<Terrain, 1> terrain,
                             Uniform<Chunk, 2> chunk,
                             Storage<float4, 6> chunk_origins,
                             Texture2D<16> heights,
                             Texture2D<17> normals,
                             Texture2D<23> ground,
                             Texture2D<29> snow_pack,
                             Sampler<49> linear_repeat) {
  float4 origin = gpu_load (chunk_origins, instance);
  float2 grid = terrain_grid (index, origin, chunk.value.placement);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float4 scale = terrain.value.scale;
  float2 offset = swizzle (origin, 2, 3);
  float2 xz = grid * swizzle (scale, 0, 2) + offset;
  float y = height_at (heights, grid, extent) * scale.y;
  float3 eye = rgb (frame.value.camera_position);
  float blend =
    terrain_blend (xz, y, eye, chunk.value.placement.z, chunk.value.morph);
  float rise = terrain_rise (y, frame.value.relief);
  float winter = frame.value.ambient.w;
  float mantle = 0.0f;
  if (blend < 1.0f && gpu_max (rise, winter) > 0.50f) {
    float2 uv = (grid + 0.5f) / extent;
    float3 n = normal_at (normals, linear_repeat, uv);
    float4 sheet = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
    mantle = settled_powder (winter, rise, n, sheet) * drift_height (xz);
  }
  return project_terrain (frame,
                          terrain,
                          chunk,
                          heights,
                          normals,
                          ground,
                          snow_pack,
                          linear_repeat,
                          grid,
                          offset,
                          xz,
                          y,
                          blend,
                          mantle,
                          0.0f,
                          0.0f);
}
