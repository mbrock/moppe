#include "cloud_density.hh"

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
    float2 wind = cloud_wind (frame.value.camera_position.w);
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
      float d = cloud_density (
        xz + wind, h, w, cloudiness, 0.0f, 0.0f, false, shape, linear);
      tau += d * mix (12.60f, 3.45f, overcast) * dt;
    }
    float light = gpu_exp (-tau) + 0.46f * gpu_exp (-0.26f * tau) +
                  0.13f * gpu_exp (-0.07f * tau);
    gpu_store (cloud_shade, lane.y * 256u + lane.x, light / 1.59f);
  }
}
