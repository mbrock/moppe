// MIT License, see LICENSE
#include "gpu.hh"

struct Screen {
  float4 position;
  float2 uv;
};

Screen tonemap_vertex (unsigned index) {
  float2 p = { index == 1u ? 3.0f : -1.0f, index == 2u ? -3.0f : 1.0f };
  float2 uv = p * 0.5f + 0.5f;
  return { { p.x, p.y, 0.0f, 1.0f }, uv };
}

float3 display (const float3& hdr) {
  // Narkowicz's ACES fit and display gamma, as in the Moppe NHAL demo.
  float3 x = hdr * 0.8f;
  float3 y = x * (x * 2.51f + 0.03f) / (x * (x * 2.43f + 0.59f) + 0.14f);
  return gpu_pow (gpu_clamp (y, 0.0f, 1.0f), 0.4545454f);
}

float4 tonemap_fragment (float2 uv, Texture2D<16> scene, Sampler<48> linear) {
  float4 c = gpu_sample (scene, linear, uv);
  return rgba (display (rgb (c)), 1.0f);
}
