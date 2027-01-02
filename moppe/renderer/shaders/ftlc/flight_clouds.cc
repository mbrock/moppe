#define SKY_VERTEX flight_clouds_vertex
#include "sky_clouds.hh"

float4 flight_clouds_fragment (float2 ndc,
                               FragCoord pixel,
                               Uniform<Frame, 0> frame,
                               Texture2D<16> cloud_shape,
                               Texture2D<17> cloud_weather,
                               Depth2D<18> scene_depth,
                               Sampler<48> linear_clamp,
                               Sampler<49> linear_repeat) {
  float2 at = gpu_floor (swizzle (pixel.value, 0, 1));
  float z = gpu_texel (scene_depth, at);
  float3 ray = sky_ray (ndc, frame);
  // Solve clip.z / clip.w = z along the unit ray, converting to km.
  float4 origin = frame.value.view_proj * float4 { 0.0f, 0.0f, 0.0f, 1.0f };
  float4 dir = frame.value.view_proj * rgba (ray, 0.0f);
  float limit = origin.z * 0.001f / gpu_max (0.0000001f, z * dir.w - dir.z);
  float haze = sky_haze (ray.y, frame.value.camera_position.y * 0.001f);
  float opacity = gpu_smoothstep (0.006f, 0.016f, limit) * (1.0f - haze);
  // Skip sky pixels and the few metres between the pilot and a wing.
  float4 clouds = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (z > 0.0f && opacity > 0.0f) {
    clouds = cloud_layer (frame,
                          sky_light (frame),
                          ray,
                          at,
                          limit,
                          cloud_shape,
                          cloud_weather,
                          linear_clamp,
                          linear_repeat);
  }
  return clouds * opacity;
}
