#include "grass_vertex.hh"
#include "terrain_vertex.hh"

void sward_patches_compute (Invocation<64> lane,
                            Uniform<Frame, 0> frame,
                            Uniform<Grass, 1> grass,
                            Storage<unsigned, 2> marks,
                            RWStorage<unsigned, 3> tiles,
                            Uniform<Terrain, 4> terrain,
                            Storage<float4, 5> road_segments,
                            Storage<unsigned, 6> road_index,
                            Texture2D<16> heights,
                            Texture2D<18> fine_heights) {
  unsigned index = lane.x;
  float4 window = grass.value.window;
  unsigned side = unsigned (window.z);
  unsigned cells = side * side;
  if (index < cells && gpu_load (marks, index) > 0u) {
    // Preserve window order for blending: count preceding groups, then
    // preceding cells in this group, rather than appending atomically.
    unsigned group = index / 64u;
    unsigned start = group * 64u;
    unsigned slot = 0u;
    for (unsigned g = 0u; g < group; ++g)
      slot += gpu_load (marks, cells + g);
    for (unsigned j = 0u; j < index - start; ++j)
      slot += gpu_load (marks, start + j);
    float2 cell = swizzle (window, 0, 1) +
                  float2 { float (index % side), float (index / side) };
    unsigned at = slot * 27u;
    gpu_store (tiles, at, gpu_as_uint (cell.x));
    gpu_store (tiles, at + 1u, gpu_as_uint (cell.y));

    // Seat the 5x5 grid on the graded bank, fading to the raw field at
    // the same range as the blades the translucent canopy replaces.
    float2 eye = swizzle (frame.value.camera_position, 0, 2);
    float2 reach = swizzle (grass.value.interaction, 2, 3);
    float2 extent = swizzle (terrain.value.size, 0, 1);
    float4 scale = terrain.value.scale;
    for (unsigned corner = 0u; corner < 25u; ++corner) {
      float2 offset = { float (corner % 5u), float (corner / 5u) };
      float2 xz = (cell + offset / 4.0f) * window.w;
      float2 node = xz * swizzle (grass.value.lattice, 0, 1);
      float field = ground_height_between (heights,
                                           fine_heights,
                                           node,
                                           extent,
                                           terrain.value.fine_window,
                                           terrain.value.fine_mask);
      float2 ground = node * swizzle (scale, 0, 2);
      float2 delta = ground - eye;
      float d = gpu_sqrt (dot (delta, delta));
      float formed = field;
      if (d < reach.y) {
        if (terrain.value.roads.w > 0.5f)
          formed =
            terrain_road_height (
              road_segments, road_index, ground, eye, terrain, 0.25f, field)
              .x;
        formed =
          placement_mix (formed, field, gpu_smoothstep (reach.x, reach.y, d));
      }
      gpu_store (tiles, at + 2u + corner, gpu_as_uint (formed * scale.y));
    }
  }
}
