#include "forest_root_ao.hh"

RootVertex forest_root_ao_overlay_vertex (unsigned index,
                                          unsigned instance,
                                          Uniform<Frame, 0> frame,
                                          Uniform<Terrain, 1> terrain,
                                          Uniform<Draw, 2> draw,
                                          Storage<float4, 3> visible,
                                          Storage<unsigned, 4> candidates,
                                          Texture2D<16> heights,
                                          Texture2D<18> fine_heights) {
  return root_vertex (index,
                      instance,
                      frame,
                      terrain,
                      draw,
                      visible,
                      candidates,
                      heights,
                      fine_heights);
}

GuidedOut forest_root_ao_overlay_fragment (float3 world,
                                           float2 uv,
                                           Flat<float3> meta,
                                           float4 here,
                                           float4 then,
                                           Uniform<Frame, 0> frame) {
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { root_color (world, uv, meta.value, frame),
           clip_uv (then) - clip_uv (here),
           zero,
           zero };
}
