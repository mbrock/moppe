#pragma once

#include "terrain_finish.hh"
#include "terrain_weather_snow.hh"
#include "world_gi.hh"

struct GroundLighting {
  float4 sky;
  float2 bend;
  float sun, opposite, warmth;
  float3 bounce;
};

#ifndef GROUND_LIVE
// The global tile has a one-texel border below the moving rings.
inline float2 cache_world_uv (const float2& xz, const float2& period) {
  float2 ring = gpu_fract (xz / period) * 1022.0f;
  return (float2 { 0.0f, 1024.0f } + ring + 1.0f) / float2 { 1024.0f, 3072.0f };
}
#endif

// Delay these samples until the material is complete. The bent sky
// points away from the forest wall and the opposite slope.
inline GroundLighting read_ground_lighting (const Uniform<Frame, 0>& frame,
                                            const float3& world,
                                            Texture2D<26> sky_gi,
                                            Sampler<49> repeat,
#ifdef GROUND_LIVE
                                            Texture2D<25> closure) {
#else
                                            const float2& period,
                                            Texture2D<20> cache_albedo,
                                            Texture2D<25> cache_grain,
                                            Texture2D<27> horizon_a,
                                            Texture2D<28> horizon_b,
                                            Sampler<48> linear_clamp) {
#endif
  float2 xz = swizzle (world, 0, 2);
  float2 inv = swizzle (frame.value.world_gi, 0, 1);
  float have_gi = frame.value.world_gi.z;
  float2 uv = xz * inv;
  float4 sky = read_sky_gi (frame, sky_gi, repeat, uv);
  float2 bend = ((255.0f * swizzle (sky, 0, 1) - 128.0f) / 127.0f) * have_gi;
#ifdef GROUND_LIVE
  float4 wall =
    gpu_sample_level (closure, repeat, uv - bend * 20.0f * inv, 0.0f);
  return { sky,  bend,   1.0f,
           0.0f, wall.w, default_bounce_albedo (world, frame.value.relief) };
#else
  float3 sun = rgb (frame.value.sun_direction);
  float4 ha = gpu_sample_level (horizon_a, repeat, uv, 0.0f);
  float4 hb = gpu_sample_level (horizon_b, repeat, uv, 0.0f);
  float h = gpu_max (horizon_at (ha, hb, sun), 0.0f);
  float lit =
    mix (1.0f, gpu_smoothstep (h - 0.022f, h + 0.036f, sun.y), have_gi);
  float opposite = horizon_at (ha, hb, -sun);
  float2 wall_uv = cache_world_uv (xz - bend * 20.0f, period);
  float2 opp_uv = cache_world_uv (xz - bend * 160.0f, period);
  float4 wall = gpu_sample_level (cache_grain, linear_clamp, wall_uv, 0.0f);
  float4 slope = gpu_sample_level (cache_albedo, linear_clamp, opp_uv, 0.0f);
  float3 tint = gpu_max (rgb (slope), 0.0f);
  return { sky, bend, lit, opposite, wall.w, srgb (tint.x, tint.y, tint.z) };
#endif
}

inline float3 ground_beam (const float4& beam,
                           const float4& axis,
                           const float3& n,
                           const float3& view,
                           float wet,
                           const float4& finish) {
  bool pendant = axis.w < -1.5f;
  float3 outward = rgb (beam);
  float cosine = dot (n, outward);
  float3 bounce = outward - n * (2.0f * cosine);
  float sheen = (pendant ? 0.0f : wet) * 1.7f *
                gpu_pow (gpu_max (0.0f, dot (view, bounce)), 32.0f);
  float3 base =
    rgb (finish) * (beam.w * (gpu_max (0.0f, 0.25f - cosine) + sheen));
  // Pendants use the sun's lobe with a finite bulb. The reflection
  // retains the colour of the lamp, not the pigment in the ground.
  float nl = gpu_max (0.0f, dot (n, -outward));
  if (pendant && beam.w > 0.0f && nl > 0.0f) {
    float nv = gpu_max (0.001f, dot (n, view));
    float3 h = view - outward;
    float3 mid = h / gpu_sqrt (gpu_max (dot (h, h), 0.000001f));
    float nh = gpu_clamp (dot (n, mid), 0.0f, 1.0f);
    float vh = gpu_clamp (dot (view, mid), 0.0f, 1.0f);
    float r = gpu_max (0.215f, finish.w);
    float a2 = r * r * r * r;
    float f = mix (mix (0.04f, 0.021f, wet), 1.0f, gpu_pow (1.0f - vh, 5.0f));
    base =
      base + f * beam.w * nl * 3.14159265f * ggx (nh, a2) * smith (nl, nv, a2);
  }
  return base;
}

inline float3 ground_lamps (Storage<float4, 11> data,
                            const float4& grid,
                            const float3& relative,
                            const float3& n,
                            float wet,
                            const float4& finish) {
  float2 cell = gpu_floor (0.5f * grid.x - swizzle (-relative, 0, 2) * grid.y);
  float3 fill = { 0.0f, 0.0f, 0.0f };
  if (gpu_min (cell.x, cell.y) >= 0.0f && gpu_max (cell.x, cell.y) < grid.x) {
    float4 span = gpu_load (data, unsigned (cell.x + grid.x * cell.y));
    float3 view = normalize (-relative);
    for (unsigned i = 0u; i < unsigned (span.y); ++i) {
      float4 entry = gpu_load (data, i + unsigned (span.x));
      unsigned base = unsigned (entry.x);
      float4 source = gpu_load (data, base);
      float4 axis = gpu_load (data, base + 1u);
      float3 color = rgb (gpu_load (data, base + 2u));
      float4 beam = local_beam (relative - rgb (source), source, axis);
      fill = fill + color * ground_beam (beam, axis, n, view, wet, finish);
    }
  }
  return fill;
}

inline float mirror_share (float rough, float up, float distance) {
  return (1.0f - gpu_smoothstep (0.33f, 0.48f, rough)) *
         gpu_smoothstep (0.965f, 0.992f, up) *
         (1.0f - gpu_smoothstep (90.0f, 150.0f, distance));
}

struct GroundLight {
  float3 lit, fill, lamps, wood;
  float blown, mirrored;
};

inline GroundLight light_ground (const Uniform<Frame, 0>& frame,
                                 Storage<float4, 11> light_data,
                                 float mirror_pass,
                                 const GroundLighting& lighting,
                                 const DryGround& dry,
                                 const float3& world,
                                 const float3& local_position,
                                 const float3& to_eye,
                                 float distance,
                                 float footprint,
                                 float rise_here,
                                 const float3& normal,
                                 const float3& shaded,
                                 const float3& base_albedo,
                                 float scree,
                                 float rock_ao,
                                 float micro_ao,
                                 const float2& lip,
                                 const float4& snow_data,
                                 const float2& access,
                                 float direct,
                                 float snow_share,
                                 float wet,
                                 float rough,
                                 float rough_seen,
                                 float mirror_rise,
                                 float puddle,
                                 const float3& response_sun,
                                 const float3& response_sky,
                                 const float4& soffit) {
  float3 albedo = base_albedo * (1.0f - 0.21f * scree);
  float surface_ao =
    rock_ao * micro_ao * lip.x * snow_data.w * (1.0f - 0.79f * scree);
  float3 indirect =
    world_sky_indirect (frame,
                        shaded,
                        lighting.sky,
                        lighting.bend,
                        dry.canopy_density,
                        gpu_max (dry.canopy_warmth, lighting.warmth),
                        lighting.sun,
                        lighting.opposite,
                        lighting.bounce,
                        direct,
                        0.0f) *
    mix (0.42f, 1.0f, surface_ao) * access.x;
  float overcast = gpu_smoothstep (0.6f, 0.95f, frame.value.sun_direction.w);
  float4 gi = frame.value.world_gi;
  float sky_open = sky_visibility (mix (1.0f, lighting.sky.z, gi.z), overcast) *
                   (1.0f - 0.25f * dry.canopy_density * gi.w) *
                   mix (0.45f, 1.0f, surface_ao) * access.x;
  float3 sun_light = rgb (frame.value.sun_diffuse);
  float3 fill = ground_fill (indirect,
                             sun_light,
                             frame.value.sky_sun.y,
                             direct,
                             lighting.sun,
                             dry.base_rough,
                             normal.y,
                             snow_share,
                             surface_ao * access.x,
                             dry.compaction);
  float3 diffuse =
    snow_skylight (fill, snow_share) * response_sky + sun_light * response_sun +
    fire_light (frame.value.lamp, frame.value.lamp_color, world, shaded);
  float blown = 0.0f;
  if (snow_share > 0.0f)
    blown = snow_share * spindrift (swizzle (world, 0, 2),
                                    footprint,
                                    frame.value.camera_position.w,
                                    gpu_smoothstep (0.50f, 0.70f, rise_here),
                                    to_eye);
  float angle = gpu_clamp (dot (shaded, to_eye), 0.0f, 1.0f);
  float body =
    mix (0.96f, gpu_min (0.96f, rough_seen), gpu_pow (1.0f - angle, 5.0f));
  float4 finish = rgba (albedo * body, mix (rough, rough_seen, 0.59f));
  float3 lamps = ground_lamps (
    light_data, frame.value.light_grid, local_position, shaded, wet, finish);
  float3 wood = (1.0f - body) * rgb (soffit);
  float mirrored = mirror_pass * mirror_share (rough_seen, shaded.y, distance);
  // The mirror pass owns all of the pool, right up to the wet bank.
  float pool = mirror_pass * gpu_smoothstep (0.0f, 0.3f, puddle);
  float seen = (1.0f - soffit.w) * (1.0f - gpu_max (mirrored, pool)) *
               mix (0.4f, 1.0f, direct) * mix (0.30f, 1.0f, sky_open) *
               (1.0f - 0.75f * gpu_smoothstep (0.35f, 0.9f, rough)) *
               mix (1.0f,
                    gpu_smoothstep (0.0f, 0.3f, mirror_rise),
                    gpu_smoothstep (0.15f, 0.5f, rough));
  float3 lit = rgb (material_light (frame,
                                    albedo,
                                    float4 { 0.0f, rough_seen, 0.0f, 0.0f },
                                    shaded,
                                    to_eye,
                                    diffuse,
                                    direct,
                                    seen,
                                    1.0f,
                                    0.0f));
  return { lit, fill, lamps, wood, blown, mirrored };
}
