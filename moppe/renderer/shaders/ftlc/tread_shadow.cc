#include "tread_surface.hh"

struct TreadShadow {
  float4 position;
  float lift;
};

TreadShadow tread_shadow_vertex (unsigned index,
                                 unsigned instance,
                                 Uniform<Frame, 0> frame,
                                 Uniform<Terrain, 1> terrain,
                                 Uniform<Ribbon, 2> ribbon,
                                 Storage<float4, 3> road_segments,
                                 Storage<unsigned, 4> road_index,
                                 Uniform<Caster, 5> caster,
                                 Storage<float4, 6> tiles,
                                 Storage<float4, 8> nodes,
                                 Storage<float4, 12> contacts,
                                 Texture2D<19> detail,
                                 Sampler<49> linear_repeat) {
  TreadSurface s = tread_surface (index,
                                  instance,
                                  frame,
                                  terrain,
                                  ribbon,
                                  road_segments,
                                  road_index,
                                  tiles,
                                  nodes,
                                  contacts,
                                  detail,
                                  linear_repeat);
  float3 offset = rgb (frame.value.camera_position) - rgb (caster.value.focus);
  return { clip (caster.value.light_view *
                 rgba (rgb (s.location) + offset, 1.0f)),
           s.location.w };
}

void tread_shadow_fragment (float lift) {
  gpu_discard_if (lift < 0.004f);
}
