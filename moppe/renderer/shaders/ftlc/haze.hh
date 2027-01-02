#pragma once

#include "gpu.hh"

// Distance haze and drifting valley mist from core/shared.lisp.
inline float3
warmed_fog (const float3& fog, const float3& view, const float3& sun) {
  float daylight = gpu_smoothstep (-0.08f, 0.18f, sun.y);
  float golden = daylight * (1.0f - gpu_smoothstep (0.10f, 0.52f, sun.y));
  float toward = gpu_max (dot (view, sun), 0.0f);
  float away = gpu_max (-dot (view, sun), 0.0f);
  float horizon = gpu_pow (gpu_max (1.0f - gpu_abs (view.y), 0.0f), 3.0f);
  float3 sun_color = mix (gpu_pow (float3 { 1.0f, 0.96f, 0.84f }, 2.2f),
                          gpu_pow (float3 { 1.0f, 0.56f, 0.26f }, 2.2f),
                          golden);
  float3 base = fog * mix (float3 { 1.0f, 1.0f, 1.0f },
                           float3 { 0.94f, 0.98f, 1.06f },
                           0.45f * (away * daylight));
  float glow = gpu_pow (toward, 5.0f) * (0.06f + 0.18f * golden) +
               gpu_pow (toward, 24.0f) * (0.04f + 0.14f * golden);
  return base + sun_color * (daylight * glow * (0.35f + 0.65f * horizon));
}

inline float mist_hash (const float2& p) {
  float3 v = gpu_fract (swizzle (p, 0, 1, 0) * 0.1031f);
  float3 q = v + dot (v, swizzle (v, 1, 2, 0) + 33.33f);
  return gpu_fract ((q.x + q.y) * q.z);
}

inline float mist_noise (const float2& p) {
  float2 cell = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * (f * (3.0f - f * 2.0f));
  float a = mist_hash (cell);
  float b = mist_hash (cell + float2 { 1.0f, 0.0f });
  float c = mist_hash (cell + float2 { 0.0f, 1.0f });
  float d = mist_hash (cell + float2 { 1.0f, 1.0f });
  return mix (mix (a, b, u.x), mix (c, d, u.x), u.y);
}

inline float mist_banks (const float2& xz, float time) {
  float2 drift_a = float2 { 1.1f, 0.45f } * time;
  float2 drift_b = float2 { 2.2f, -0.80f } * time;
  float pool = mist_noise ((xz + drift_a) * 0.0019f);
  float2 warp = (pool - 0.5f) * float2 { 1.15f, 0.55f };
  float wisp = mist_noise ((xz + drift_b) * 0.0072f + warp);
  float shaped = gpu_smoothstep (0.18f, 0.84f, 0.60f * pool + 0.40f * wisp);
  return gpu_clamp (0.22f + 1.56f * shaped, 0.20f, 1.78f);
}

// Integral of exp(-height) along the ray, including near-level rays.
inline float mist_height_integral (float hc, float hw) {
  float dh = hw - hc;
  return gpu_abs (dh) > 0.002f
           ? (gpu_exp (-gpu_min (hc, 24.0f)) - gpu_exp (-gpu_min (hw, 24.0f))) /
               dh
           : gpu_exp (-0.5f * gpu_min (hc + hw, 48.0f));
}

inline float3 mist_inscatter (const float3& fog,
                              const float3& view,
                              const float3& sun,
                              float crest) {
  float daylight = gpu_smoothstep (-0.08f, 0.16f, sun.y);
  float golden = daylight * (1.0f - gpu_smoothstep (0.06f, 0.38f, sun.y));
  float toward = gpu_max (dot (view, sun), 0.0f);
  float away = gpu_max (-dot (view, sun), 0.0f);
  float3 cool = mix (float3 { 1.0f, 1.0f, 1.0f },
                     float3 { 0.86f, 0.94f, 1.10f },
                     away * daylight * 0.65f);
  float lift = mix (0.90f, 1.16f, gpu_clamp (crest, 0.0f, 1.0f));
  float3 base = fog * cool * mix (0.88f, lift, daylight);
  float3 white = gpu_pow (float3 { 1.0f, 0.97f, 0.90f }, 2.2f);
  float3 warm =
    mix (white, gpu_pow (float3 { 1.0f, 0.60f, 0.28f }, 2.2f), golden);
  float3 pale =
    mix (white, gpu_pow (float3 { 1.0f, 0.90f, 0.76f }, 2.2f), golden);
  float3 mie = pale * (gpu_pow (toward, 3.0f) * (0.16f + 0.40f * golden)) +
               warm * (gpu_pow (toward, 16.0f) * (0.16f + 0.72f * golden));
  return base + mie * (daylight * (0.45f + 0.55f * crest));
}

inline float3 valley_mist (const float3& fogged,
                           const float3& world,
                           const float3& camera,
                           const float3& fog,
                           const float3& sun,
                           const float4& relief,
                           const float3& view,
                           float distance,
                           float vapor_range) {
  float land = gpu_max (relief.y, 1.0f);
  float y0 = relief.x + 0.03f * land;
  float scale = gpu_clamp (land * 0.145f, 38.0f, 95.0f);
  float hc = gpu_max ((camera.y - y0) / scale, 0.0f);
  float hw = gpu_max ((world.y - y0) / scale, 0.0f);
  float daylight = gpu_smoothstep (-0.04f, 0.16f, sun.y);
  float dawn = 1.0f - 0.62f * gpu_smoothstep (0.14f, 0.45f, sun.y);
  float vapor = 0.00028f * daylight * (0.42f + 0.95f * dawn) * vapor_range *
                mist_height_integral (hc * 1.55f, hw * 1.55f) * distance;
  float weather = relief.w * 0.0040f * distance * mist_height_integral (hc, hw);
  float basin = relief.w * 0.0055f * distance *
                mist_height_integral (hc * 2.35f, hw * 2.35f);

  float banks = 1.0f;
  if (weather + basin + vapor > 0.008f) {
    float t = gpu_clamp (gpu_max (hc, 0.25f) / (hc + hw + 0.5f), 0.20f, 0.85f);
    float2 xz = mix (swizzle (camera, 0, 2), swizzle (world, 0, 2), t);
    banks = mist_banks (xz, relief.z);
  }
  float ribbons = gpu_smoothstep (0.62f, 1.35f, banks);
  float tau_weather = weather * banks + basin * ribbons;
  float tau_vapor = vapor * (0.50f + 0.50f * banks);
  float mist_weather = gpu_clamp (1.0f - gpu_exp (-tau_weather), 0.0f, 0.94f);
  float mist_vapor = gpu_clamp (1.0f - gpu_exp (-tau_vapor), 0.0f, 0.36f);
  float total = gpu_clamp (gpu_max (mist_weather, mist_vapor), 0.0f, 0.94f);
  float3 mist_color = fog;
  if (total > 0.004f) {
    float crest =
      gpu_smoothstep (0.0f, 1.8f, gpu_min (hc, hw) + 0.45f * gpu_abs (hw - hc));
    mist_color = mist_inscatter (fog, view, sun, crest);
  }
  return mix (fogged, mist_color, total);
}

inline float3 hazed (const float3& color,
                     const float3& world,
                     const float3& camera,
                     const float4& fog_color,
                     const float3& sun,
                     const float4& relief) {
  float3 relative = world - camera;
  float distance = gpu_sqrt (dot (relative, relative));
  float3 view = relative / gpu_max (distance, 0.0001f);
  float altitude = (world.y - relief.x) / gpu_max (relief.y, 1.0f);
  float extinction = gpu_pow (distance * fog_color.w, 1.5f);
  float fog = gpu_clamp (1.0f - gpu_exp (-extinction), 0.0f, 1.0f) *
              mix (1.0f, 0.58f, gpu_smoothstep (0.36f, 0.82f, altitude));
  float3 fogged = mix (color,
                       warmed_fog (rgb (fog_color), view, sun),
                       gpu_smoothstep (0.0f, 0.9f, fog));
  // In clear air a short ray needs none of the height integrals.
  float vapor_range = gpu_smoothstep (260.0f, 1100.0f, distance);
  if (relief.w != 0.0f || vapor_range > 0.0f) {
    fogged = valley_mist (fogged,
                          world,
                          camera,
                          rgb (fog_color),
                          sun,
                          relief,
                          view,
                          distance,
                          vapor_range);
  }
  return fogged;
}
