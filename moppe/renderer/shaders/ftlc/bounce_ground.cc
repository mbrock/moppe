#include "bounce_lighting.hh"
#include "ground_cache.hh"
#include "ground_height.hh"
#include "shadow_roadbed.hh"

struct GroundLight {
  float4 region; // Origin xz, inverse span and cell size in metres.
};

Screen bounce_ground_vertex (unsigned index) {
  return fullscreen (index);
}

float4 bounce_ground_fragment (float2 uv,
                               FragCoord pixel,
                               Uniform<Frame, 0> frame,
                               Uniform<Terrain, 1> terrain,
                               Uniform<GroundLight, 2> ground_light,
                               Uniform<Cache, 5> cache,
                               Storage<float, 10> cloud_shade,
                               Storage<float4, 11> light_data,
                               Texture2D<16> heights,
                               Texture2D<18> fine_heights,
                               Texture2D<20> cache_albedo,
                               Texture2D<21> cache_slope,
                               Texture2D<22> cache_normal,
                               Depth2D<24> shadow_map,
                               Texture2D<25> cache_grain,
                               Sampler<48> linear_clamp,
                               Sampler<51> shadow_compare) {
  float3 eye = rgb (frame.value.camera_position);
  float4 region = ground_light.value.region;
  float2 xz = swizzle (region, 0, 1) + swizzle (pixel.value, 0, 1) * region.w;
  float2 local = xz - swizzle (eye, 0, 2);
  float2 stride = swizzle (terrain.value.scale, 0, 2);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float height = ground_height_between (heights,
                                        fine_heights,
                                        xz / stride,
                                        extent,
                                        terrain.value.fine_window,
                                        terrain.value.fine_mask) *
                 terrain.value.scale.y;
  float3 world = { xz.x, height, xz.y };

  // Choose ring 2 or 3 by the square footprint, without blending rings.
  float radius = gpu_max (gpu_abs (local.x), gpu_abs (local.y));
  float4 tier = radius * cache.value.level2.z < 227.0f ? cache.value.level2
                                                       : cache.value.level3;
  CachedGround cached = read_cache_tile (cache_albedo,
                                         cache_slope,
                                         cache_normal,
                                         cache_grain,
                                         linear_clamp,
                                         tier,
                                         local,
                                         xz,
                                         extent * stride,
                                         region.w);
  float2 n = (255.0f * swizzle (cached.normal, 0, 1) - 128.0f) / 127.0f;
  float3 normal = { n.x, gpu_sqrt (gpu_max (1.0f - dot (n, n), 0.0f)), n.y };
  float3 albedo = gpu_pow (gpu_max (rgb (cached.albedo), 0.0f), 2.2f);
  float3 ambient = rgb (frame.value.ambient) * (1.0f - 0.49f * cached.grain.z);
  float nl = gpu_max (0.0f, dot (normal, rgb (frame.value.sun_direction)));
  float lit = sun_lit_once (frame,
                            shadow_map,
                            shadow_compare,
                            cloud_shade,
                            world + normal * 0.18f,
                            1.8f);
  float3 sunlight = rgb (frame.value.sun_diffuse) * nl * lit;
  float3 lamps = lamp_light (frame, light_data, world, normal);
  // Keep the height relative so small differences survive the FP16 target.
  return rgba (albedo * (ambient + sunlight + lamps), height - eye.y);
}
