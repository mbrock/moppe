#include "fullscreen.hh"

struct Present {
  float4 grade, sun_glare, heat, cut_planes;
};

Screen bloom_bright_vertex (unsigned index) {
  return fullscreen (index);
}

float4 bloom_bright_fragment (float2 uv,
                              Uniform<Present, 0> present,
                              Storage<float, 1> exposure,
                              Texture2D<16> image,
                              Sampler<48> linear) {
  float3 c = rgb (gpu_sample (image, linear, uv)) *
             (gpu_load (exposure, 0u) * present.value.grade.x);
  float luma = dot (c, float3 { 0.2126f, 0.7152f, 0.0722f });
  float excess = gpu_max (luma - 1.35f, 0.0f);
  float knee =
    gpu_smoothstep (1.20f, 2.60f, luma) * (excess / (excess + 0.80f));
  return rgba (c * knee * 1.35f, 1.0f);
}
