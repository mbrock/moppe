#include "frame.hh"

// The 48 depth slices each have a one-texel gutter around 46 periodic
// samples. Interpolate across the wrap from the last slice to the first.
float2 slice_uv (float z, const float2& local) {
  float row = gpu_floor (z * 0.125f);
  float2 tile = { z - row * 8.0f, row };
  return (tile * 48.0f + local) * float2 { 1.0f / 384.0f, 1.0f / 288.0f };
}

float4 cloud_volume (const Texture2D<16>& shape,
                     const Sampler<48>& linear,
                     const float3& p) {
  float2 local = 1.5f + gpu_fract (swizzle (p, 0, 1)) * 46.0f;
  float z = gpu_fract (p.z) * 48.0f;
  float a = gpu_floor (z);
  float b = a + 1.0f >= 48.0f ? 0.0f : a + 1.0f;
  return mix (gpu_sample_level (shape, linear, slice_uv (a, local), 0.0f),
              gpu_sample_level (shape, linear, slice_uv (b, local), 0.0f),
              z - a);
}

// Light rays sample the coarse volume, without the eye ray's erosion taps.
float light_density (const float2& flow,
                     float height,
                     const float4& weather,
                     float cloudiness,
                     const Texture2D<16>& shape,
                     const Sampler<48>& linear) {
  float overcast = gpu_smoothstep (0.64f, 0.97f, cloudiness);
  float top = mix (mix (0.49f, 0.97f, weather.y), 0.92f, 0.70f * overcast);
  float base = gpu_smoothstep (0.021f, 0.073f, height);
  float grad = base * (1.0f - gpu_smoothstep (top * 0.32f, top, height));
  float coverage = 0.29f + 0.36f * cloudiness + 0.79f * (weather.x - 0.5f) -
                   0.5f * (1.0f - gpu_smoothstep (0.0f, 0.16f, cloudiness));
  float storm = 0.81f + 0.21f * weather.x + 0.38f * (weather.w - 0.5f);
  float cover = mix (coverage, storm, overcast);
  float density = 0.0f;
  if (grad > 0.035f && cover > 0.22f) {
    float2 xz = flow * 0.144f + height * float2 { 0.051f, 0.026f };
    float3 uvw = { xz.x, 0.17f + height * 0.311f, xz.y };
    float4 s = cloud_volume (shape, linear, uvw);
    float threshold = 0.634f - 0.68f * (cover - 0.5f);
    float rim = 0.83f * s.x + 0.17f * s.y - threshold - 0.35f * (1.0f - grad);
    density = grad * gpu_smoothstep (-0.058f, 0.085f, rim);
  }
  return density;
}

void cloud_shadow_compute (Invocation<8, 8> lane,
                           Uniform<Frame, 0> frame,
                           RWStorage<float, 1> cloud_shade,
                           Texture2D<16> shape,
                           Texture2D<17> weather,
                           Sampler<48> linear,
                           Sampler<49> repeat) {
  if (lane.x < 256u && lane.y < 256u) {
    float2 cell = float2 { float (lane.x), float (lane.y) } + 0.5f;
    float4 grid = frame.value.cloud_shadow;
    float2 base = (swizzle (grid, 0, 1) + cell / grid.z) * 0.001f;
    float3 key = normalize (rgb (frame.value.sun_direction));
    float cloudiness = frame.value.sun_direction.w;
    float2 wind = frame.value.camera_position.w * float2 { 0.022f, 0.009f };
    float overcast = gpu_smoothstep (0.72f, 0.98f, cloudiness);
    // The deck is two kilometres deep. Limit the path at grazing angles.
    float dt = gpu_min (2.0f / gpu_max (key.y, 0.05f), 12.0f) / 10.0f;
    float tau = 0.0f;
    for (unsigned i = 0u; i < 10u; ++i) {
      float3 p =
        float3 { base.x, 1.35f, base.y } + key * ((float (i) + 0.5f) * dt);
      float h = gpu_clamp ((p.y - 1.35f) / 2.0f, 0.0f, 1.0f);
      float2 xz = swizzle (p, 0, 2);
      float2 uv = xz * 0.0625f + wind * 0.0625f;
      float4 w = gpu_sample_level (weather, repeat, uv, 0.0f);
      float d = light_density (xz + wind, h, w, cloudiness, shape, linear);
      tau += d * mix (12.60f, 3.45f, overcast) * dt;
    }
    float light = gpu_exp (-tau) + 0.46f * gpu_exp (-0.26f * tau) +
                  0.13f * gpu_exp (-0.07f * tau);
    gpu_store (cloud_shade, lane.y * 256u + lane.x, light / 1.59f);
  }
}
