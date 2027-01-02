#include "fullscreen.hh"

struct Blur {
  float4 direction;
};

Screen bloom_blur_vertex (unsigned index) {
  return fullscreen (index);
}

// Five bilinear samples cover the nine taps of one Gaussian axis.
float4 bloom_blur_fragment (float2 uv,
                            Uniform<Blur, 0> blur,
                            Texture2D<16> source,
                            Sampler<48> linear) {
  float2 step = swizzle (blur.value.direction, 0, 1);
  float2 inner = step * 1.3846154f;
  float2 outer = step * 3.2307692f;
  float3 centre = rgb (gpu_sample (source, linear, uv));
  float3 a = rgb (gpu_sample (source, linear, uv + inner)) +
             rgb (gpu_sample (source, linear, uv - inner));
  float3 b = rgb (gpu_sample (source, linear, uv + outer)) +
             rgb (gpu_sample (source, linear, uv - outer));
  return rgba (centre * 0.227027f + a * 0.3162162f + b * 0.07027f, 1.0f);
}
