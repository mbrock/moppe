#pragma once

#include "bounce_lighting.hh"
#include "shadow_noise.hh"
#include "uber_vertex.hh"

MeshVertex FALL_VERTEX (unsigned index,
                        Uniform<Frame, 0> frame,
                        Storage<unsigned, 1> vertices,
                        Uniform<Draw, 2> draw,
                        Storage<unsigned, 3> history) {
  return mesh_vertex (index, frame, vertices, draw, history);
}

// Raised pools use metres from the nearest jet. Fade the ripple before
// the next jet's sector takes over.
inline float4 fountain_pool (const Uniform<Frame, 0>& frame,
                             const float2& uv,
                             float time,
                             const float3& view,
                             const float3& sunlight) {
  float r = length (uv);
  float3 noise = wave_noise (uv * 28.0f + time * float2 { 2.1f, -3.7f }, 67u);
  float phase = r * 44.0f - time * 13.0f + noise.x;
  float crest = gpu_cos (phase) * (1.0f - gpu_smoothstep (0.04f, 0.49f, r));
  float2 slope =
    uv * (0.19f * crest / gpu_max (r, 0.01f)) + 0.048f * swizzle (noise, 1, 2);
  float3 n = normalize (float3 { slope.x, 1.0f, slope.y });
  float nv = gpu_max (0.0f, dot (n, view));
  float3 ray = 2.0f * nv * n - view;
  float3 sky = water_sky (ray,
                          rgb (frame.value.sky_sun),
                          rgb (frame.value.fog_color),
                          frame.value.sun_direction.w,
                          frame.value.relief.w);
  float fresnel = 0.09f + 0.91f * gpu_pow (1.0f - nv, 4.0f);
  float highlight = gpu_max (0.0f, dot (ray, rgb (frame.value.sun_direction)));
  float3 glint = sunlight * 2.4f * gpu_pow (highlight, 150.0f);
  float foam =
    1.0f - gpu_smoothstep (0.02f, 0.16f, r + 0.09f * (noise.x - 0.5f));
  float3 lit = rgb (frame.value.ambient) + 0.6f * sunlight;
  float3 pool = float3 { 0.036f, 0.22f, 0.23f } * lit * (0.92f + 0.27f * crest);
  return rgba (mix (mix (pool, sky, fresnel) + glint, lit, foam),
               mix (0.61f, 1.0f, gpu_max (foam, fresnel)));
}

#ifdef FALL_OVERLAY
using FallOut = GuidedOut;
#else
using FallOut = SceneOut;
#endif

FallOut FALL_FRAGMENT (float3 world,
                       float3 surface_normal,
                       float2 uv,
                       float4 tint,
                       float4 shading,
                       float4 here,
                       float4 then,
                       float4 made,
                       float3 finish_extra,
                       Uniform<Frame, 0> frame,
                       Storage<float, 10> cloud_shade,
                       Depth2D<24> shadow_map,
                       Sampler<51> shadow_compare) {
  float3 eye = rgb (frame.value.camera_position);
  float time = frame.value.camera_position.w;
  float3 light = rgb (frame.value.sun_direction);
  float3 to_eye = eye - world;
  float3 view = to_eye / gpu_max (length (to_eye), 0.001f);
  float3 n = normalize (surface_normal + float3 { 0.0f, 0.00001f, 0.0f });
  float3 facing = dot (n, view) < 0.0f ? -n : n;
  // Gravity stretches each streak. Use elapsed fall time rather than
  // distance down the curtain, starting at two metres per second.
  float falling =
    (gpu_sqrt (4.0f + 19.62f * gpu_max (uv.y, 0.0f)) - 2.0f) / 9.81f;
  float travel = falling - time;
  float3 chute =
    wave_noise (float2 { 6.0f * uv.x, travel * 3.8f + uv.x * 1.7f }, 60u);
  float column = uv.x * 17.0f + 2.1f * chute.x + 0.56f * chute.z;
  float2 crossing = { column, travel * 8.0f + uv.x * 2.6f };
  float3 braid = wave_noise (crossing, 61u);
  float3 lace = wave_noise (
    crossing * float2 { 3.4f, 2.1f } + 0.42f * swizzle (braid, 1, 2), 62u);
  float streak = 0.56f * braid.x + 0.44f * lace.x;
  float body = mix (gpu_smoothstep (0.25f, 0.7f, streak),
                    0.7f * gpu_smoothstep (0.4f, 0.8f, streak),
                    gpu_smoothstep (0.6f, 2.4f, falling));
  float foam = gpu_smoothstep (0.22f, 0.75f, 0.66f * body + 0.34f * chute.x);
  float lit =
    sun_lit_once (frame, shadow_map, shadow_compare, cloud_shade, world, 1.0f);
  float front = gpu_max (dot (facing, light), 0.0f);
  float behind = gpu_max (-dot (facing, light), 0.0f) * (1.0f - body);
  float3 sunlight = rgb (frame.value.sun_diffuse) * mix (0.25f, 1.0f, lit);
  float3 white = gpu_pow (
    mix (float3 { 0.36f, 0.59f, 0.60f }, float3 { 0.89f, 0.93f, 0.94f }, foam),
    2.2f);
  float3 shaded = white *
                  (rgb (frame.value.ambient) * 1.15f +
                   sunlight * (0.75f * front + 0.35f * behind + 0.15f)) *
                  (0.72f + 0.36f * streak);
  float4 water = tint.x < 0.5f
                   ? fountain_pool (frame, uv, time, view, sunlight)
                   : rgba (shaded, tint.w * mix (0.04f, 0.84f, foam));
  gpu_discard_if (water.w < 0.01f);
  float3 fogged = hazed (rgb (water),
                         world,
                         eye,
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         frame.value.relief);
  float2 motion = clip_uv (then) - clip_uv (here);
#ifdef FALL_OVERLAY
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { rgba (fogged, water.w), motion, zero, zero };
#else
  return { rgba (fogged, water.w), motion };
#endif
}
