#include "terrain_vertex.hh"

float4 terrain_shadow_vertex (unsigned index,
                              unsigned instance,
                              Uniform<Caster, 0> caster,
                              Uniform<Terrain, 1> terrain,
                              Uniform<Chunk, 2> chunk,
                              Storage<float4, 3> road_segments,
                              Storage<unsigned, 4> road_index,
                              Uniform<Frame, 5> frame,
                              Storage<float4, 6> chunk_origins,
                              Texture2D<16> heights,
                              Texture2D<18> fine_heights) {
  float stride = chunk.value.placement.z;
  float4 origin = gpu_load (chunk_origins, instance);
  float2 grid = terrain_grid (index, origin, chunk.value.placement);
  float4 scale = terrain.value.scale;
  float2 xz = grid * swizzle (scale, 0, 2) + swizzle (origin, 2, 3);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float h = stride <= 1.0f ? ground_height_between (heights,
                                                    fine_heights,
                                                    grid,
                                                    extent,
                                                    terrain.value.fine_window,
                                                    terrain.value.fine_mask)
                           : height_at (heights, grid, extent);
  // Follow the eye, not the light focus, when cutting the near roadbed.
  float2 eye = swizzle (frame.value.camera_position, 0, 2);
  if (stride < 1.0f && terrain.value.roads.w > 0.5f)
    h = terrain_road_height (
          road_segments, road_index, xz, eye, terrain, stride, h)
          .x;
  float clearance = field_clearance (
    xz, eye, stride, stride * scale.x, terrain.value.road_batter.w);
  float3 point = { xz.x, h * scale.y - clearance, xz.y };
  return clip (caster.value.light_view *
               rgba (point - rgb (caster.value.focus), 1.0f));
}
