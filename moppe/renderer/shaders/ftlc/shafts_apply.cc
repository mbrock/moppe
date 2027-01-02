#include "bilateral.hh"

Screen shafts_apply_vertex (unsigned index) {
  return fullscreen (index);
}

float depth_weight (float relative) {
  return gpu_clamp (1.0f - 8.0f * relative, 0.0f, 1.0f);
}

float4 shafts_apply_fragment (float2 uv,
                              FragCoord pixel,
                              Uniform<Post, 0> post,
                              Texture2D<16> scattered,
                              Depth2D<17> scene_depth,
                              Sampler<50> nearest) {
  float2 p = swizzle (pixel.value, 0, 1);
  float z = gpu_texel (scene_depth, p);
  float centre = view_depth (z, post.value.occlusion);
  float2 pos = half_position (p);
  float2 base = gpu_floor (pos);
  float2 f = pos - base;
  float4 blur = post.value.blur;
  float4 t00 = half_tap (scattered, nearest, blur, base + 0.5f);
  float4 t10 =
    half_tap (scattered, nearest, blur, base + float2 { 1.5f, 0.5f });
  float4 t01 =
    half_tap (scattered, nearest, blur, base + float2 { 0.5f, 1.5f });
  float4 t11 = half_tap (scattered, nearest, blur, base + 1.5f);

  float inv_c = 1.0f / gpu_max (centre, 0.001f);
  float r00 = gpu_abs (t00.w - centre) * inv_c;
  float r10 = gpu_abs (t10.w - centre) * inv_c;
  float r01 = gpu_abs (t01.w - centre) * inv_c;
  float r11 = gpu_abs (t11.w - centre) * inv_c;
  float w00 = (1.0f - f.x) * (1.0f - f.y) * depth_weight (r00);
  float w10 = f.x * (1.0f - f.y) * depth_weight (r10);
  float w01 = (1.0f - f.x) * f.y * depth_weight (r01);
  float w11 = f.x * f.y * depth_weight (r11);
  float weight = (w00 + w10) + (w01 + w11);
  float3 sum =
    (w00 * rgb (t00) + w10 * rgb (t10)) + (w01 * rgb (t01) + w11 * rgb (t11));

  // If the bilinear taps miss the surface, use the closest depth. Ties
  // favour the left tap of each row, then the top row.
  float best0 = r00 <= r10 ? r00 : r10;
  float best1 = r01 <= r11 ? r01 : r11;
  float3 fallback = best0 <= best1 ? (r00 <= r10 ? rgb (t00) : rgb (t10))
                                   : (r01 <= r11 ? rgb (t01) : rgb (t11));
  return rgba (weight > 0.001f ? sum / weight : fallback, 1.0f);
}
