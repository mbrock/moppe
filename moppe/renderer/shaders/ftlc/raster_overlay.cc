#include "raster.hh"

MeshVertex raster_overlay_vertex (unsigned index,
                                  Uniform<Frame, 0> frame,
                                  Storage<unsigned, 1> vertices,
                                  Uniform<Draw, 2> draw,
                                  Storage<unsigned, 3> history) {
  return mesh_vertex (index, frame, vertices, draw, history);
}

GuidedOut raster_overlay_fragment (float3 relative,
                                   float3 surface_normal,
                                   float2 uv,
                                   float4 tint,
                                   float4 shading,
                                   float4 here,
                                   float4 then,
                                   float4 made,
                                   float3 finish_extra,
                                   Texture2D<16> picture,
                                   Sampler<50> nearest_clamp) {
  float4 color =
    raster_color (picture, nearest_clamp, uv, tint, finish_extra.z);
  // Even masked guide attachments need defined values on lavapipe.
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { color, clip_uv (then) - clip_uv (here), zero, zero };
}
