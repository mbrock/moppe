#include "gpu.hh"

struct Meter {
  float4 sun_glare;
  float4 scene_size;
  float4 aperture;
};

// One group meters a 16 by 16 grid. Every lane reaches the barrier, even
// when the sun is behind the camera or the tap is outside the image.
void exposure_compute (Invocation<256> lane,
                       Uniform<Meter, 0> meter,
                       Texture2D<16> image,
                       Depth2D<17> depth,
                       Sampler<48> linear,
                       RWStorage<float, 1> exposure,
                       Shared<float2, 256> brightness) {
  unsigned i = lane.local;
  float2 cell = { float (i % 16u), float (i / 16u) };
  float2 uv = (cell + 0.5f) / 16.0f;
  float2 a = { 0.008f, 0.014f };
  float2 b = { a.x, -a.y };
  float3 color = 0.2f * (rgb (gpu_sample_level (image, linear, uv, 0.0f)) +
                         rgb (gpu_sample_level (image, linear, uv + a, 0.0f)) +
                         rgb (gpu_sample_level (image, linear, uv - a, 0.0f)) +
                         rgb (gpu_sample_level (image, linear, uv + b, 0.0f)) +
                         rgb (gpu_sample_level (image, linear, uv - b, 0.0f)));
  float3 weights = { 0.2126f, 0.7152f, 0.0722f };
  float luminance = dot (color, weights);
  float2 offset = uv * 2.0f - 1.0f;
  float4 sun = meter.value.sun_glare;
  float4 aperture = meter.value.aperture;
  float2 tap = swizzle (sun, 0, 1) + offset * swizzle (aperture, 0, 1);
  float open = 0.0f;
  if (sun.z > 0.0f && tap.x > 0.0f && tap.x < 1.0f && tap.y > 0.0f &&
      tap.y < 1.0f) {
    float2 size = swizzle (meter.value.scene_size, 0, 1);
    float2 jitter = swizzle (meter.value.scene_size, 2, 3);
    float2 at = tap + jitter * float2 { 0.5f, -0.5f };
    float2 px = gpu_clamp (at * size, float2 { 0.0f, 0.0f }, size - 1.0f);
    float z = gpu_texel (depth, px);
    float energy =
      dot (rgb (gpu_sample_level (image, linear, tap, 0.0f)), weights);
    float weight = 1.0f - gpu_smoothstep (0.12f, 1.0f, dot (offset, offset));
    open =
      z <= 0.000001f ? weight * gpu_smoothstep (0.24f, 2.25f, energy) : 0.0f;
  }
  float2 sample = { gpu_log (gpu_max (luminance, 0.0001f)), open };
  gpu_store (brightness, i, sample);
  gpu_barrier ();
  if (i == 0u) {
    float2 sum = { 0.0f, 0.0f };
    for (unsigned j = 0u; j < 256u; ++j)
      sum = sum + gpu_load (brightness, j);
    float disc = gpu_clamp (sum.y / 112.6f, 0.0f, 1.0f);
    float last = gpu_load (exposure, 1u);
    float blend = aperture.z > 0.5f ? 1.0f : (disc < last ? 0.46f : 0.22f);
    float average = gpu_exp (sum.x / 256.0f);
    float old = gpu_load (exposure, 0u);
    float target = gpu_clamp (0.25f / average, 1.05f, 2.15f);
    float rate = target < old ? 0.10f : 0.04f;
    float adapted = average > 0.00015f ? old + (target - old) * rate : old;
    gpu_store (exposure, 1u, mix (last, disc, blend));
    gpu_store (exposure, 0u, aperture.w < 0.5f ? 1.0f : adapted);
  }
}
