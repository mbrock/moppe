#include "sprite.hh"

MeshVertex sprite_overlay_vertex (unsigned index,
                                  Uniform<Frame, 0> frame,
                                  Storage<unsigned, 1> vertices,
                                  Uniform<Draw, 2> draw,
                                  Storage<unsigned, 3> history) {
  return mesh_vertex (index, frame, vertices, draw, history);
}

GuidedOut sprite_overlay_fragment (float3 relative,
                                   float3 surface_normal,
                                   float2 uv,
                                   float4 tint,
                                   float4 shading,
                                   float4 here,
                                   float4 then,
                                   float4 made,
                                   float3 finish_extra,
                                   Uniform<Frame, 0> frame,
                                   Texture2D<16> picture,
                                   Sampler<49> linear_repeat) {
  float4 pixel = tint * gpu_sample (picture, linear_repeat, uv);
  float4 color = sprite_color (pixel,
                               relative,
                               shading.y,
                               finish_extra.z,
                               rgb (frame.value.camera_position),
                               frame.value.fog_color,
                               rgb (frame.value.sky_sun),
                               frame.value.relief);
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { color, { 0.0f, 0.0f }, zero, zero };
}
