#pragma once

#include "lamps.hh"
#include "wind.hh"
#include "world_gi.hh"

inline float feature_pixels (float metres, float focal, float distance) {
  return metres * focal / gpu_max (distance, 0.5f);
}

inline float plant_ign (const float2& px, const float4& temporal) {
  float spatial = gpu_fract (
    52.9829189f * gpu_fract (0.06711056f * px.x + 0.00583715f * px.y));
  float phase = gpu_fract (temporal.z * temporal.x * 0.5f + 0.5f);
  return gpu_fract (spatial + phase);
}

// Keep the receiver camera-relative. In the inset use the temporal
// contact filter, not the mesh pass's stationary portrait filter.
inline float2 surface_shadow (const Uniform<Frame, 0>& frame,
                              const Depth2D<24>& map,
                              const Sampler<51>& compare,
                              Storage<float, 10> shade,
                              const float3& relative,
                              const float3& world,
                              float bias,
                              const float2& pixel,
                              float spread) {
  SunPlace place = sun_place (frame, relative, world, bias);
  float3 at = place.at;
  float texel = frame.value.shadow.y;
  float taps = 1.0f;
  if (place.trust > 0.0f) {
    if (place.fine > 0.5f) {
      float2 grid = pixel.x < 0.0f
                      ? swizzle (at, 0, 1) * float2 { 10.0f, 4.0f } / texel
                      : pixel;
      float phase = plant_ign (gpu_floor (grid), frame.value.temporal);
      float turn = 3.14159265f * phase;
      float2 axis = { gpu_cos (turn), gpu_sin (turn) };
      float split = 1.6f + 9.0f * gpu_fract (0.3f + phase * 3.0f);
      float3 distant = { at.x, at.y, at.z - split * frame.value.shadow.z };
      float2 close = 0.58f * axis;
      float2 wide = (1.4f + 0.40f * split) * axis;
      float contact = shadow_pair (map, compare, distant, texel, close) -
                      shadow_pair (map, compare, at, texel, close);
      taps =
        (1.0f - contact) * shadow_disk (map, compare, distant, texel, wide);
    } else {
      taps = shadow_disk (map, compare, at, texel, float2 { spread, spread });
    }
  }
  float cloud = cloud_lit (
    shade, frame.value.cloud_shadow, world, rgb (frame.value.sun_direction));
  return { cloud * mix (1.0f, taps, place.trust), place.trust };
}

inline float2 plant_shadow (const Uniform<Frame, 0>& frame,
                            const Depth2D<24>& map,
                            const Sampler<51>& compare,
                            Storage<float, 10> shade,
                            const float3& relative,
                            const float3& world,
                            float bias) {
  return surface_shadow (frame,
                         map,
                         compare,
                         shade,
                         relative,
                         world,
                         bias,
                         float2 { -1.0f, -1.0f },
                         0.5f);
}

// Sample once for both sides of a sward column. Flowers use the side
// facing the viewer. Both passes test the horizon with zero bias.
struct PlantLight {
  float4 gi;
  float2 bend;
  float closure, density, warmth, horizon, opposite;
  float3 bounce;
};

inline PlantLight plant_light (const Uniform<Frame, 0>& frame,
                               const float3& world,
                               const Texture2D<25>& closure,
                               const Texture2D<29>& sky_gi,
                               const Texture2D<30>& horizon_a,
                               const Texture2D<31>& horizon_b,
                               const Sampler<49>& repeat) {
  float3 sun = rgb (frame.value.sun_direction);
  float4 world_gi = frame.value.world_gi;
  float2 inv = swizzle (world_gi, 0, 1);
  float2 uv = swizzle (world, 0, 2) * inv;
  float4 gi = read_sky_gi (frame, sky_gi, repeat, uv);
  float4 ha = gpu_sample_level (horizon_a, repeat, uv, 0.0f);
  float4 hb = gpu_sample_level (horizon_b, repeat, uv, 0.0f);
  float h = gpu_max (horizon_at (ha, hb, sun), 0.0f);
  float horizon =
    mix (1.0f, gpu_smoothstep (h - 0.022f, h + 0.036f, sun.y), world_gi.z);
  float2 bend = ((255.0f * swizzle (gi, 0, 1) - 128.0f) / 127.0f) * world_gi.z;
  float4 canopy = gpu_sample_level (closure, repeat, uv, 0.0f);
  float4 wall =
    gpu_sample_level (closure, repeat, uv - bend * 20.0f * inv, 0.0f);
  return { gi,
           bend,
           canopy.x,
           canopy.z,
           gpu_max (canopy.w, wall.w),
           horizon,
           horizon_at (ha, hb, -sun),
           default_bounce_albedo (world, frame.value.relief) };
}

inline float3 plant_sky (const Uniform<Frame, 0>& frame,
                         const PlantLight& light,
                         const float3& normal,
                         float cast) {
  return world_sky_indirect (frame,
                             normal,
                             light.gi,
                             light.bend,
                             light.density,
                             light.warmth,
                             light.horizon,
                             light.opposite,
                             light.bounce,
                             cast,
                             0.0f);
}
