#include "hud_quad.hh"
#include "slug.hh"

struct SlugVertex {
  float4 position;
  float2 em;
  Flat<float4> bounds;
  Flat<float4> ink;
  Flat<float4> glyph;
};

SlugVertex slug_text_vertex (unsigned index,
                             unsigned instance,
                             Uniform<Hud, 0> hud,
                             Storage<float4, 1> quads) {
  unsigned row = instance * 6u;
  float4 origin = gpu_load (quads, row);
  float2 axis_x = swizzle (gpu_load (quads, row + 1u), 0, 1);
  float2 axis_y = swizzle (gpu_load (quads, row + 2u), 0, 1);
  float4 bounds = gpu_load (quads, row + 3u);
  float4 ink = gpu_load (quads, row + 4u);
  float4 words = gpu_load (quads, row + 5u);
  float filter_pixels = gpu_max (origin.w, 1.0f);
  float4 glyph = slug_glyph (words, filter_pixels);

  // Grow the quad in em to include every pixel the filter can reach.
  float pixels_per_point = gpu_max (hud.value.output.y, 0.001f);
  float2 axes = { gpu_sqrt (dot (axis_x, axis_x)),
                  gpu_sqrt (dot (axis_y, axis_y)) };
  float2 pixels_per_em = gpu_max (axes * pixels_per_point, 0.001f);
  float2 dilation = (0.5f * filter_pixels + 0.75f) / pixels_per_em;
  float2 low = swizzle (bounds, 0, 1) - dilation;
  float2 high = swizzle (bounds, 2, 3) + dilation;
  float2 at = low + (high - low) * quad_corner (index);
  float2 point = swizzle (origin, 0, 1) + axis_x * at.x + axis_y * at.y;
  return {
    hud_clip (hud.value.projection, point), at, { bounds }, { ink }, { glyph }
  };
}

float4 slug_text_fragment (float2 em,
                           Flat<float4> bounds,
                           Flat<float4> ink,
                           Flat<float4> glyph,
                           Uniform<Hud, 0> hud,
                           Storage<float4, 2> curves,
                           Storage<unsigned, 3> bands) {
  float coverage = slug_coverage (em, bounds.value, glyph.value, curves, bands);
  return hud_color (
    rgb (ink.value), ink.value.w * coverage, hud.value.output.x);
}
