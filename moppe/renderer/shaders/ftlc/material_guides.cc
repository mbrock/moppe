#include "temporal.hh"

Screen material_guides_vertex (unsigned index) {
  return ndc_screen (index);
}

struct Guides {
  float4 diffuse, specular, roughness, change;
};

Guides material_guides_fragment (float2 ndc,
                                 FragCoord pixel,
                                 Uniform<Frame, 0> frame,
                                 Texture2D<16> base_metal,
                                 Texture2D<17> normal_rough,
                                 Texture2D<18> scene,
                                 Texture2D<19> motion,
                                 Texture2D<20> history,
                                 Sampler<48> linear) {
  float2 at = swizzle (pixel.value, 0, 1);
  float4 surface = gpu_texel (base_metal, at);
  float rough = gpu_texel (normal_rough, at).w;
  float4 temporal = frame.value.temporal;
  float2 uv = (ndc - swizzle (temporal, 2, 3)) * float2 { 0.5f, -0.5f } + 0.5f;
  float2 flow = swizzle (gpu_texel (motion, at), 0, 1);
  float3 was = rgb (gpu_sample_level (history, linear, uv + flow, 0.0f));
  float3 now = rgb (gpu_texel (scene, at));

  // A moving light changes a whole quad. Grass and spokes change coverage
  // pixel by pixel, so discount the part the neighbours disagree about.
  float3 delta = now - was;
  float3 sum = now + was;
  float3 dx = gpu_ddx (delta);
  float3 dy = gpu_ddy (delta);
  float variation = dot (dx, dx) + dot (dy, dy);
  float2 pixels = flow * swizzle (temporal, 0, 1);
  float moving = gpu_smoothstep (0.04f, 1.0f, dot (pixels, pixels));
  float change = dot (delta, delta) - mix (8.0f, 0.5f, moving) * variation;
  float error = change / (0.000016f + dot (sum, sum));
  float fresh = gpu_smoothstep (0.005f, 0.045f, error);
  float3 dielectric = { 0.04f, 0.04f, 0.04f };
  return { rgba (rgb (surface) * (1.0f - surface.w), 1.0f),
           rgba (mix (dielectric, rgb (surface), surface.w), 1.0f),
           { rough, 0.0f, 0.0f, 1.0f },
           { fresh, 0.0f, 0.0f, 1.0f } };
}
