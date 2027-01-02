#include "fullscreen.hh"

Screen puddle_apply_vertex (unsigned index) {
  return fullscreen (index);
}

float4
puddle_apply_fragment (float2 uv, FragCoord pixel, Texture2D<16> mirrored) {
  float2 p = gpu_floor (swizzle (pixel.value, 0, 1));
  float4 held = gpu_texel (mirrored, p);
  gpu_discard_if (held.w <= 0.0f);

  // Soften the reflection without softening the water's edge.
  float4 around = { 0.0f, 0.0f, 0.0f, 0.0f };
  for (unsigned i = 0u; i < 9u; ++i) {
    float2 offset = { float (i % 3u) - 1.0f, float (i / 3u) - 1.0f };
    around = around + gpu_texel (mirrored, gpu_max (0.0f, p + offset));
  }
  return rgba (rgb (around) * (held.w / gpu_max (around.w, 1e-5f)), held.w);
}
