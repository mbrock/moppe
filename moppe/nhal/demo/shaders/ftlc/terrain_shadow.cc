#include "scene.hh"

float4 terrain_shadow_vertex (unsigned index,
                              unsigned instance,
                              Uniform<FrameState, 0> frame,
                              Storage<float4, 1> samples) {
  float4 sample = gpu_load (samples, index);
  float3 world = terrain_world (float (index), sample, frame.value.terrain);
  float3 light = light_space (world,
                              frame.value.shadow_row_x,
                              frame.value.shadow_row_y,
                              frame.value.shadow_row_z);
  return light_clip (light);
}
