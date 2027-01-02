#include "world_text.hh"

WorldTextVertex world_text_overlay_vertex (unsigned index,
                                           unsigned instance,
                                           Uniform<Frame, 0> frame,
                                           Storage<float4, 1> quads) {
  return world_glyph (index, instance, frame, quads);
}

GuidedOut world_text_overlay_fragment (float3 relative,
                                       float2 em,
                                       Flat<float4> bounds,
                                       Flat<float4> ink,
                                       Flat<float4> glyph,
                                       Flat<float4> facing,
                                       float4 here,
                                       float4 then,
                                       Uniform<Frame, 0> frame,
                                       Storage<float4, 2> curves,
                                       Storage<unsigned, 3> bands,
                                       Storage<float, 10> cloud_shade,
                                       Storage<float4, 11> light_data,
                                       Depth2D<24> shadow_map,
                                       Texture2D<25> closure,
                                       Texture2D<26> sky_gi,
                                       Texture2D<27> horizon_a,
                                       Texture2D<28> horizon_b,
                                       Sampler<49> linear_repeat,
                                       Sampler<51> shadow_compare) {
  float4 color = world_text_color (relative,
                                   em,
                                   bounds.value,
                                   ink.value,
                                   glyph.value,
                                   facing.value,
                                   frame,
                                   curves,
                                   bands,
                                   cloud_shade,
                                   light_data,
                                   shadow_map,
                                   closure,
                                   sky_gi,
                                   horizon_a,
                                   horizon_b,
                                   linear_repeat,
                                   shadow_compare);
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { color, clip_uv (then) - clip_uv (here), zero, zero };
}
