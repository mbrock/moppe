#include "scene.hh"

float4 trees_shadow_vertex (unsigned index,
                            unsigned instance,
                            Uniform<FrameState, 0> frame,
                            Storage<float4, 1> instances) {
  // Trees outside the camera frustum still cast shadows.
  unsigned first = instance * 3u;
  float4 root = gpu_load (instances, first);
  float4 shape = gpu_load (instances, first + 1u);
  float4 sway = gpu_load (instances, first + 2u);
  float vertex = float (index);
  float2 around = tree_around (vertex, shape);
  float3 local = tree_local (vertex, root.w, shape, around);
  float3 world = tree_world (local, root, swizzle (sway, 0, 2));
  float3 light = light_space (world,
                              frame.value.shadow_row_x,
                              frame.value.shadow_row_y,
                              frame.value.shadow_row_z);
  return light_clip (light);
}
