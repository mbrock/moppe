#include "bilateral.hh"

Screen gtao_apply_vertex (unsigned index) {
  return fullscreen (index);
}

float4 gtao_apply_fragment (float2 uv,
                            FragCoord pixel,
                            Uniform<Post, 0> post,
                            Texture2D<16> occluded,
                            Depth2D<17> scene_depth,
                            Sampler<50> nearest) {
  float2 p = swizzle (pixel.value, 0, 1);
  float z = gpu_texel (scene_depth, p);
  float ao = 1.0f;
  if (z > 0.000001f) {
    float centre = view_depth (z, post.value.occlusion);
    float inv_c = 1.0f / gpu_max (centre, 0.001f);
    float2 pos = half_position (p);
    float2 cell = gpu_floor (pos + 0.5f);
    float2 off = pos - cell;
    float2 acc = { 0.0f, 0.0f };
    for (unsigned k = 0u; k < 9u; ++k) {
      float2 step = { float (k % 3u) - 1.0f, float (k / 3u) - 1.0f };
      float4 tap =
        half_tap (occluded, nearest, post.value.blur, cell + (step + 0.5f));
      float2 delta = step - off;
      float spatial = 1.0f / (1.0f + 1.6f * dot (delta, delta));
      float rel = gpu_abs (tap.y - centre) * inv_c;
      float same = 1.0f - gpu_smoothstep (0.004f, 0.035f, rel);
      acc = acc + (spatial * same) * float2 { 1.0f - tap.x, 1.0f };
    }
    // Leave isolated strands lit rather than borrowing a background shadow.
    ao = 1.0f - acc.x / gpu_max (0.15f, acc.y);
  }
  return { 0.0f, 0.0f, 0.0f, 1.0f - ao };
}
