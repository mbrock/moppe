#pragma once

#include "enclosed.hh"

// The near canopy, when present, occupies the bottom of the same sheet
// as the world's sky visibility. Keep both samples inside their tiles.
template <unsigned Binding>
inline float4 read_sky_gi (const Uniform<Frame, 0>& frame,
                           const Texture2D<Binding>& sky,
                           const Sampler<49>& linear_repeat,
                           const float2& uv) {
  float4 near = frame.value.near_canopy;
  float4 gi = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (near.z <= 0.0f) {
    gi = gpu_sample_level (sky, linear_repeat, uv, 0.0f);
  } else {
    float2 inv = swizzle (frame.value.world_gi, 0, 1);
    float2 lap = uv - gpu_floor (uv);
    float2 far_uv = { lap.x,
                      gpu_clamp (1024.0f * lap.y, 0.5f, 1023.5f) / 1280.0f };
    gi = gpu_sample_level (sky, linear_repeat, far_uv, 0.0f);
    float2 off = uv - swizzle (near, 0, 1) * inv;
    float2 at = (off - gpu_floor (off)) / (512.0f * inv);
    float edge =
      512.0f * gpu_max (gpu_abs (at.x - 0.5f), gpu_abs (at.y - 0.5f));
    if (edge < 240.0f) {
      float2 px = gpu_clamp (256.0f * at, 0.5f, 255.5f);
      float2 near_uv =
        (px + float2 { 0.0f, 1024.0f }) / float2 { 1024.0f, 1280.0f };
      gi = mix (gpu_sample_level (sky, linear_repeat, near_uv, 0.0f),
                gi,
                gpu_smoothstep (170.0f, 240.0f, edge));
    }
  }
  return gi;
}

// Interpolate the terrain horizon between the two bracketing azimuths.
inline float
horizon_at (const float4& ha, const float4& hb, const float3& dir) {
  float horizontal = gpu_sqrt (dir.x * dir.x + dir.z * dir.z);
  float horizon = 0.0f;
  if (horizontal >= 0.0001f) {
    float x = dir.x / horizontal;
    float z = dir.z / horizontal;
    float4 d = { x, 0.70710678f * (x + z), z, 0.70710678f * (z - x) };
    float4 wa = gpu_max (d - 0.707106f, 0.0f);
    float4 wb = gpu_max (-d - 0.707106f, 0.0f);
    float4 ones = { 1.0f, 1.0f, 1.0f, 1.0f };
    float total = dot (wa, ones) + dot (wb, ones);
    horizon = (dot (wa, ha) + dot (wb, hb)) / gpu_max (total, 0.0001f);
  }
  return horizon;
}

inline float3 default_bounce_albedo (const float3& world,
                                     const Uniform<Frame, 0>& frame) {
  float4 relief = frame.value.relief;
  float rise = (world.y - relief.x) / gpu_max (relief.y, 1.0f);
  float snow = gpu_max (rise, frame.value.ambient.w);
  return mix (srgb (0.44f, 0.44f, 0.28f),
              srgb (0.88f, 0.91f, 0.96f),
              gpu_smoothstep (0.54f, 0.78f, snow));
}

// Under a clear sky more of the light comes from near the horizon.
inline float sky_visibility (float visible, float overcast) {
  float rms = gpu_sqrt (gpu_max (1.0f - visible, 0.0f));
  float clear = gpu_clamp (visible * (1.0f - 0.55f * rms), 0.0f, 1.0f);
  return mix (clear, visible, overcast);
}

inline float3 world_sky_indirect (const Uniform<Frame, 0>& frame,
                                  const float3& normal,
                                  const float4& gi,
                                  const float2& bend,
                                  float density,
                                  float warmth,
                                  float horizon_lit,
                                  float opposite,
                                  const float3& albedo,
                                  float direct,
                                  float crown_lift) {
  float3 sun = rgb (frame.value.sun_direction);
  float3 diffuse = rgb (frame.value.sun_diffuse);
  float overcast = gpu_smoothstep (0.6f, 0.95f, frame.value.sun_direction.w);
  float have_gi = frame.value.world_gi.z;
  float by =
    gpu_sqrt (gpu_max (1.0f - (bend.x * bend.x + bend.y * bend.y), 0.0f));
  float3 bent = normalize (float3 { bend.x, by, bend.y });
  float total = mix (1.0f, gi.z, have_gi);
  float terrain = mix (1.0f, gi.w, have_gi);
  float active = mix (total, terrain, crown_lift);
  float canopy = density * frame.value.world_gi.w;
  float local = mix (1.0f, 1.0f - 0.10f * canopy, 1.0f - crown_lift);
  float open = sky_visibility (active, overcast) * local;
  float3 dir = normalize (mix (normal, bent, 0.42f * (1.0f - open)));
  float solar =
    gpu_clamp (0.5f + 0.5f * dot (dir, rgb (frame.value.sky_sun)), 0.0f, 1.0f);
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 sky = mix (
    mix (float3 { 0.88f, 0.95f, 1.12f }, float3 { 1.16f, 1.05f, 0.88f }, solar),
    white,
    overcast);
  float height = frame.value.sky_sun.y;
  float low = (1.0f - overcast) * gpu_smoothstep (-0.12f, 0.0f, height) *
              (1.0f - gpu_smoothstep (0.04f, 0.32f, height)) * solar;
  float3 dome =
    rgb (frame.value.ambient) *
    mix (float3 { 0.87f, 0.86f, 0.88f }, float3 { 1.33f, 0.92f, 0.70f }, low);
  float3 floor_light = dome * mix (albedo, white, 0.24f);
  float3 fill = mix (floor_light, dome, 0.5f + 0.5f * normal.y);
  float canopy_occ = gpu_clamp (terrain - active, 0.0f, 1.0f);
  float3 leaf = mix (white,
                     mix (float3 { 1.00f, 1.04f, 0.80f },
                          float3 { 1.22f, 1.03f, 0.66f },
                          warmth),
                     0.62f * canopy_occ);
  float3 sky_fill = sky * fill * leaf * mix (0.24f, 1.0f, open);

  // Sunlight reflected by the opposite ridge, ground and forest wall.
  float daylight = gpu_smoothstep (-0.04f, 0.14f, sun.y);
  float terrain_occ =
    gpu_clamp (1.0f - sky_visibility (terrain, overcast), 0.0f, 1.0f);
  float3 wall = normalize (float3 { bent.x, 0.42f, bent.z });
  float lit = gpu_clamp (
    0.85f * gpu_max (dot (wall, sun), 0.0f) + 0.15f * daylight, 0.0f, 1.0f);
  float opp_wall =
    gpu_max (terrain_occ * lit, opposite * have_gi * daylight * 0.85f);
  float clear = 1.0f - 0.65f * overcast;
  float3 valley = diffuse * albedo * (opp_wall * clear * 0.72f);
  float downward = gpu_clamp (0.44f - 0.56f * normal.y, 0.0f, 1.0f);
  float3 ground =
    diffuse * albedo *
    (downward * gpu_smoothstep (0.0f, 0.45f, sun.y) * horizon_lit *
     mix (0.22f, 1.0f, direct) * mix (1.0f, 0.35f, canopy) * clear * 0.36f);
  float share = gpu_clamp (
    canopy_occ * 0.70f + canopy * (1.0f - crown_lift) * 0.32f, 0.0f, 1.0f);
  float3 trees = normalize (float3 { bent.x, 0.35f, bent.z });
  float tree_sun = 0.30f + 0.70f * gpu_max (dot (trees, sun), 0.0f);
  float3 foliage = mix (
    float3 { 0.18f, 0.28f, 0.11f }, float3 { 0.62f, 0.40f, 0.10f }, warmth);
  float3 bounce = diffuse * foliage *
                  (share * tree_sun * horizon_lit * daylight * clear * 0.62f);
  return sky_fill + valley + ground + bounce;
}

// A sign and the mesh it stands on should see the same sky and treeline.
struct SurfaceLight {
  float3 indirect;
  float direct, open, horizon, density;
};

inline SurfaceLight surface_light (const Uniform<Frame, 0>& frame,
                                   const float3& world,
                                   const float3& normal,
                                   float sun_lit,
                                   float horizon_bias,
                                   float crown_lift,
                                   const Texture2D<25>& closure,
                                   const Texture2D<26>& sky_gi,
                                   const Texture2D<27>& horizon_a,
                                   const Texture2D<28>& horizon_b,
                                   const Sampler<49>& linear_repeat) {
  float3 sun = rgb (frame.value.sun_direction);
  float4 world_gi = frame.value.world_gi;
  float2 inv = swizzle (world_gi, 0, 1);
  float2 uv = swizzle (world, 0, 2) * inv;
  float4 gi = read_sky_gi (frame, sky_gi, linear_repeat, uv);
  float4 ha = gpu_sample_level (horizon_a, linear_repeat, uv, 0.0f);
  float4 hb = gpu_sample_level (horizon_b, linear_repeat, uv, 0.0f);
  float h = gpu_max (horizon_at (ha, hb, sun) - horizon_bias, 0.0f);
  float h_lit =
    mix (1.0f, gpu_smoothstep (h - 0.022f, h + 0.036f, sun.y), world_gi.z);
  float opposite = horizon_at (ha, hb, -sun);

  // Read canopy density here and warmth 20 m into the forest wall.
  float2 bend = ((255.0f * swizzle (gi, 0, 1) - 128.0f) / 127.0f) * world_gi.z;
  float4 canopy = gpu_sample_level (closure, linear_repeat, uv, 0.0f);
  float4 wall =
    gpu_sample_level (closure, linear_repeat, uv - bend * 20.0f * inv, 0.0f);
  float direct = sun_lit * h_lit;
  float3 indirect = world_sky_indirect (frame,
                                        normal,
                                        gi,
                                        bend,
                                        canopy.z,
                                        gpu_max (canopy.w, wall.w),
                                        h_lit,
                                        opposite,
                                        default_bounce_albedo (world, frame),
                                        direct,
                                        crown_lift);
  float overcast = gpu_smoothstep (0.6f, 0.95f, frame.value.sun_direction.w);
  float open = sky_visibility (mix (1.0f, gi.z, world_gi.z), overcast) *
               (1.0f - 0.25f * canopy.z * world_gi.w);
  return { indirect, direct, open, h_lit, canopy.z };
}
