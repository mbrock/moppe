#pragma once

#include "boulder_snow.hh"
#include "water_surface_waves.hh"

inline float2 rime_grid (const float2& xz) {
  return { dot (xz, float2 { 16.0f, 9.0f }),
           dot (xz, float2 { -24.0f, 41.0f }) };
}

// Linear stress on each triangular plate gives straight cracks with a
// kink where they cross the next joint. Return the value and gradient.
inline float3 ice_stress (const float2& p, unsigned lane) {
  float2 skew = { p.x + 0.5f * p.y, 0.866f * p.y };
  float2 f = gpu_fract (skew);
  bool above = f.x + f.y > 1.0f;
  float side = above ? -1.0f : 1.0f;
  float2 i = gpu_floor (skew) + (above ? 1.0f : 0.0f);
  float a = water_hash (i, lane);
  float b = water_hash (i + float2 { side, 0.0f }, lane);
  float c = water_hash (i + float2 { 0.0f, side }, lane);
  float2 g = side * float2 { b - a, c - a };
  return { a - 0.5f + dot (g, skew - i),
           g.x,
           dot (g, float2 { 0.5f, 0.866f }) };
}

inline float3 ice_joint (const float3& field,
                         float frequency,
                         const float2& dx,
                         const float2& dy) {
  float2 gradient = swizzle (field, 1, 2);
  float slope = gpu_sqrt (gpu_max (0.0001f, dot (gradient, gradient)));
  float2 normal = gradient / slope;
  float span = gpu_abs (dot (normal, dx)) + gpu_abs (dot (normal, dy));
  float d = field.x / (frequency * gpu_max (0.12f, slope));
  return { d,
           gpu_clamp (0.5f * span, 0.001f, 0.12f),
           gpu_smoothstep (0.066f, 0.19f, slope) };
}

inline float ice_seam (const float3& joint, float width) {
  float radius = width + joint.y;
  return (1.0f - gpu_smoothstep (0.0f, radius, gpu_abs (joint.x))) *
         (width / radius) * joint.z;
}

inline float frozen_bubbles (const float2& xz, float footprint) {
  float2 p = xz * 3.2f;
  float2 cell = gpu_floor (p);
  float2 ab = { water_hash (cell, 102u), water_hash (cell, 103u) };
  float2 offset = gpu_fract (p) - (0.2f + ab * 0.6f);
  float r = water_hash (cell, 104u);
  float radius = 0.023f + 0.105f * r * r;
  float feather = gpu_max (0.01f, 1.7f * footprint);
  float d = length (offset);
  float2 small = offset - radius * float2 { 1.32f, 0.62f };
  float lens = 1.0f - gpu_smoothstep (radius - feather, radius + feather, d);
  float rim = gpu_smoothstep (radius * 0.44f, radius, d);
  float second =
    1.0f - gpu_smoothstep (0.0f,
                           radius * radius * 0.23f + feather * feather,
                           dot (small, small));
  return (lens * (0.49f + 0.51f * rim) + second * 0.65f) *
         (1.0f - gpu_smoothstep (0.009f, 0.037f, footprint));
}

// Follow the refracted ray into the ice to find the submerged part of
// the rock. Return packed snow, crushed rim, bare seam and buried shadow.
inline float4 ice_foot (Storage<float4, 12> contacts,
                        const float2& eye,
                        const float3& relative,
                        float gap,
                        const float3& obstacle,
                        const float2& wind,
                        const float2& shift,
                        const float2& xz,
                        float grain,
                        const float2& chip,
                        float footprint) {
  float2 away = swizzle (obstacle, 0, 1);
  float lee = gpu_smoothstep (-0.58f, 0.76f, dot (away, wind));
  float d = gpu_max (0.0f, gap);
  float4 inside =
    contact_at (contacts, relative - float3 { shift.x, 0.126f, shift.y });
  float buried = 1.0f - gpu_smoothstep (-0.021f, 0.15f, inside.x);
  float scuff = wave_noise (xz * 8.7f + chip, 105u).x;
  float resolved = 1.0f - gpu_smoothstep (0.003f, 0.024f, footprint);
  float2 local = swizzle (relative, 0, 2) + gpu_fract (eye);
  float3 fine = { 0.5f, 0.0f, 0.0f };
  if (resolved > 0.0f)
    fine = wave_noise_at (rime_grid (local), rime_grid (gpu_floor (eye)), 106u);
  float lint = mix (0.5f, fine.x, resolved);
  float drift = wave_noise (xz * 2.67f, 109u).x;
  float grit = 0.12f * grain + 0.29f * scuff + 0.24f * lint + 0.35f * drift;
  float width = 0.025f + 0.085f * lee + 0.104f * grit;
  float packed = 0.29f * lee + 0.66f * grit +
                 0.37f * (1.0f - gpu_smoothstep (0.0f, width, d));
  float split = d - (0.008f + 0.039f * grit);
  float feather = gpu_max (0.003f, 0.56f * footprint);
  float bare = 1.0f - gpu_smoothstep (0.0f, 0.014f + feather, gpu_abs (split));
  float lip =
    1.0f - gpu_smoothstep (0.0f, 0.013f + feather, gpu_abs (split - 0.018f));
  float crush =
    gpu_smoothstep (0.19f, 0.75f, scuff) * lip * (0.013f / (0.013f + feather));
  float patch = gpu_smoothstep (0.66f, 0.80f, packed) *
                (1.0f - gpu_smoothstep (0.58f * width, width, d)) *
                gpu_smoothstep (0.0f, 0.016f, split) * (0.33f + 0.56f * lint);
  float crease = bare * (0.014f / (0.014f + feather));
  float shade = 0.59f * gpu_exp (-21.0f * d) + 0.40f * buried +
                0.28f * patch * resolved * fine.z;
  return obstacle.z * float4 { patch, crush, crease, shade };
}

inline float2 ice_windward (const float2& xz) {
  return { dot (xz, float2 { 0.86f, 0.51f }),
           dot (xz, float2 { -0.51f, 0.86f }) };
}

// Only the slopes of terrain-snow's wind bed and crust reach the ice.
inline float2
sastrugi_slope (const float2& xz, const float2& q, float footprint) {
  float mid = 1.0f - gpu_smoothstep (0.35f, 1.20f, footprint);
  float fine = 1.0f - gpu_smoothstep (0.05f, 0.24f, footprint);
  float3 broad = (1.0f - gpu_smoothstep (1.6f, 4.4f, footprint)) *
                 (0.36f * float3 { 1.0f, 0.095f, 0.150f } *
                  wind_wave (q * float2 { 0.095f, 0.150f }, 0xffffffffu));
  float3 drift = broad;
  if (mid > 0.0f) {
    float2 p =
      q * float2 { 0.29f, 0.50f } + float2 { 20.0f - 3.4f * broad.x, 3.7f };
    float3 wave =
      0.048f * float3 { 1.0f, 0.29f, 0.50f } * wind_wave (p, 0xffffffffu);
    float slid = -11.7f * wave.y;
    drift =
      broad + mid * (wave + float3 { 0.0f, slid * broad.y, slid * broad.z });
  }
  float2 bed = swizzle (drift, 1, 2);
  if (fine > 0.0f) {
    float2 frequency = { 0.34f, 1.18f };
    float3 ruffle =
      wind_wave (q * frequency + float2 { 3.1f * drift.x, 9.0f }, 0xffffffffu);
    float f = gpu_fract (7.0f * drift.x + 1.18f * ruffle.x);
    float2 rate = 7.0f * bed + 1.18f * frequency * swizzle (ruffle, 1, 2);
    float fall = gpu_clamp (f / 0.68f, 0.0f, 1.0f);
    float rise = gpu_clamp ((f - 0.62f) / 0.38f, 0.0f, 1.0f);
    float pitch =
      6.0f * rise * (1.0f - rise) / 0.38f - 6.0f * fall * (1.0f - fall) / 0.68f;
    float worn =
      fine * 0.040f *
      gpu_smoothstep (0.15f, 0.75f, rate.x / (0.05f + length (rate))) *
      gpu_smoothstep (-0.16f, 0.34f, ruffle.x + 2.2f * broad.x);
    bed = bed + worn * (pitch * rate);
  }
  float2 slope =
    float2 { 0.86f, 0.51f } * bed.x + float2 { -0.51f, 0.86f } * bed.y;
  if (footprint < 0.09f) {
    float3 clods = wind_wave (xz * 8.0f, 63u);
    slope = slope + 0.058f *
                      (1.0f - gpu_smoothstep (0.022f, 0.09f, footprint)) *
                      (0.55f + 0.45f * gpu_smoothstep (-0.2f, 0.4f, clods.x)) *
                      swizzle (clods, 1, 2);
  }
  return slope;
}

inline float3 lake_ice (Storage<float4, 12> contacts,
                        const float2& eye,
                        const float3& relative,
                        const float2& xz,
                        const float2& dx,
                        const float2& dy,
                        const float3& view,
                        const float3& light,
                        const float3& sky_light,
                        const float3& sun_light,
                        const float3& reflection,
                        const float3& ground,
                        const float3& obstacle,
                        const float2& tilt,
                        float gap,
                        float margin,
                        float footprint,
                        float depth,
                        float path) {
  float2 wind = ice_windward (xz);
  float cloud_a = wave_noise (xz * 0.055f, 51u).x;
  float cloud_b = wave_noise (xz * 0.19f, 52u).x;
  float cloud = gpu_clamp (0.62f * cloud_a + 0.38f * cloud_b, 0.0f, 1.0f);
  float2 warp = { wave_noise (xz * 0.08f, 53u).x,
                  wave_noise (xz * 0.08f, 54u).x };
  float2 drift = wind * float2 { 0.63f, 2.43f } + 2.9f * warp;
  float3 grains = wave_noise (drift, 100u);
  float near = 1.0f - gpu_smoothstep (0.023f, 0.092f, footprint);
  float3 streak = { 0.5f, 0.0f, 0.0f };
  if (near > 0.0f)
    streak = wave_noise (wind * float2 { 2.8f, 12.6f } + warp * 8.5f +
                           0.72f * swizzle (grains, 1, 2),
                         101u);
  float grain = grains.x;
  float rime = gpu_smoothstep (0.47f, 0.92f, grain) *
               mix (0.24f, gpu_smoothstep (0.38f, 0.91f, streak.x), near);

  // Parallax of the inner edge follows the ray inside the refracting slab.
  float2 chip =
    0.003f * near * swizzle (streak, 1, 2) + 0.005f * swizzle (grains, 1, 2);
  float2 uv = xz * 0.16f + warp * 0.46f + chip;
  float2 uv2 = wind * 0.47f + warp * 0.32f + chip;
  float3 j = ice_joint (ice_stress (uv, 55u), 0.16f, dx, dy);
  float3 k = ice_joint (
    ice_stress (uv2, 56u), 0.47f, ice_windward (dx), ice_windward (dy));
  float fade = 1.0f - gpu_smoothstep (0.065f, 0.58f, footprint);
  float fracture_a = ice_seam (j, 0.004f + 0.012f * cloud_b);
  float fracture_b = ice_seam (k, 0.005f);
  float broken = gpu_smoothstep (0.34f, 0.78f, 0.64f * cloud_b + 0.36f * grain);
  float branch = 0.44f * broken +
                 0.56f * (1.0f - gpu_smoothstep (0.04f, 0.58f, gpu_abs (j.x)));
  float surface_crack =
    gpu_max (0.79f * fracture_a, 0.61f * fracture_b * branch) * fade;
  float2 shift =
    swizzle (view, 0, 2) * (0.126f / gpu_sqrt (0.72f + view.y * view.y));
  float3 inside =
    ice_joint (ice_stress (uv - shift * 0.16f, 55u), 0.16f, dx, dy);
  float inner_crack = ice_seam (inside, 0.022f) * fade * 0.42f;
  float through = j.z * fade * gpu_smoothstep (0.0f, 0.002f, -j.x * inside.x);

  // Shelf plates only form in the shallow fringe. Snow also gathers in
  // the lee of trapped stones, along the short secondary fractures.
  float plate_a = wave_noise (wind * float2 { 0.045f, 0.095f }, 57u).x;
  float plate_b = wave_noise (wind * float2 { 0.16f, 0.28f }, 58u).x;
  float plates = 0.62f * plate_a + 0.38f * plate_b;
  float shelf =
    0.56f * (1.0f - gpu_smoothstep (0.03f, 0.42f, depth)) + 0.62f * plates;
  float shelf_plate = gpu_smoothstep (0.78f, 0.84f, shelf);
  float shelf_rim = gpu_smoothstep (0.72f, 0.80f, shelf) *
                    (1.0f - gpu_smoothstep (0.82f, 0.89f, shelf));
  float plume =
    0.63f * plates + 0.20f * grain + 0.10f * streak.x + 0.07f * cloud_b;
  float wind_snow = (0.54f * gpu_smoothstep (0.612f, 0.753f, plume) +
                     0.21f * rime * gpu_smoothstep (0.32f, 0.7f, plates)) *
                    gpu_smoothstep (0.10f, 0.45f, depth);
  float4 joint = { 0.0f, 0.0f, 0.0f, 0.0f };
  float splinter = 0.0f;
  if (obstacle.z > 0.0f) {
    joint = ice_foot (contacts,
                      eye,
                      relative,
                      gap,
                      obstacle,
                      float2 { 0.86f, 0.51f },
                      shift,
                      xz,
                      grain,
                      chip,
                      footprint);
    float3 split = ice_stress (xz * 3.15f + chip * 1.4f, 108u);
    float3 line = ice_joint (split, 3.15f, dx, dy);
    splinter = obstacle.z * ice_seam (line, 0.0038f) *
               gpu_smoothstep (0.33f, 0.8f, grain);
  }
  float snow =
    gpu_clamp (gpu_max (gpu_max (shelf_plate, wind_snow), joint.x), 0.0f, 1.0f);
  float2 plate_slope = { 0.0f, 0.0f };
  if (snow > 0.025f)
    plate_slope = sastrugi_slope (xz, wind, footprint) * snow * 0.75f;
  float2 slope = tilt + plate_slope -
                 0.46f * joint.x * swizzle (obstacle, 0, 1) +
                 near * 0.021f * rime * swizzle (streak, 1, 2);
  float3 n = normalize (float3 { -slope.x, 1.0f, -slope.y });
  float fresnel =
    0.06f +
    0.92f *
      gpu_pow (gpu_max (1.0f - gpu_max (dot (n, view), 0.0f), 0.0f), 4.0f);
  float3 glacial =
    gpu_exp (float3 { -0.64f, -0.28f, -0.17f } * gpu_min (path, 14.0f));
  float3 bed_glow = ground * glacial * srgb (0.55f, 0.77f, 0.86f);
  float deep_share = gpu_smoothstep (0.18f, 2.6f, depth);
  float3 shallow =
    mix (srgb (0.09f, 0.32f, 0.42f), srgb (0.27f, 0.59f, 0.64f), cloud);
  float3 deep =
    mix (srgb (0.045f, 0.18f, 0.23f), srgb (0.15f, 0.48f, 0.53f), cloud);
  float pockets = gpu_smoothstep (0.29f, 0.83f, plate_a) *
                  gpu_smoothstep (0.33f, 0.82f, plate_b);
  float pearls = 0.0f;
  if (footprint < 0.037f)
    pearls = frozen_bubbles (xz - 0.33f * shift, footprint);
  float frost = 0.48f * pockets + 0.23f * rime + 0.078f * grain +
                0.70f * pearls * gpu_smoothstep (0.22f, 0.82f, grain);
  float3 base = mix (mix (shallow, deep, deep_share),
                     srgb (0.59f, 0.82f, 0.87f),
                     gpu_min (0.85f, frost));
  float3 cracked = mix (
    base * (1.0f - 0.48f * through), srgb (0.47f, 0.85f, 0.88f), inner_crack);
  float3 albedo = mix (cracked,
                       srgb (0.96f, 0.99f, 1.0f),
                       gpu_max (gpu_max (joint.y, splinter),
                                gpu_max (surface_crack, 0.95f * shelf_rim)));
  float3 fill = sky_light * float3 { 0.86f, 0.98f, 1.16f } +
                sun_light * (0.18f + 1.18f * gpu_max (dot (n, light), 0.0f));
  float3 half_way = normalize (light + view);
  float3 spec = sun_light * (0.08f + 0.92f * fresnel) *
                (4.0f * gpu_pow (gpu_max (dot (n, half_way), 0.0f), 160.0f)) *
                (1.0f - 0.92f * snow) * gpu_smoothstep (0.0f, 0.08f, light.y);
  float3 transmitted = albedo * fill * (1.0f - 0.48f * (1.0f - deep_share)) +
                       bed_glow * (1.0f - deep_share) * 0.78f;
  float mirror = (0.12f + 0.86f * fresnel) * (1.0f - 0.33f * frost);
  float shade = gpu_max (0.0f, joint.w);
  float transmission = mix (1.0f - mirror, 1.0f - 0.65f * fresnel, deep_share);
  float3 bare =
    transmitted * transmission * (1.0f - shade) + reflection * mirror + spec;
  float wrap = gpu_clamp ((dot (n, light) + 0.12f) / 1.12f, 0.0f, 1.0f);
  float3 snow_lit = srgb (0.95f, 0.98f, 1.0f) *
                    (sky_light * float3 { 0.72f, 0.90f, 1.24f } * 1.12f +
                     sun_light * (1.72f * wrap));
  float rim_frost =
    gpu_smoothstep (0.112f, 0.148f, margin) * (0.28f + 0.59f * grain);
  float3 patch = mix (bare, snow_lit, gpu_max (rim_frost, snow));
  float bruise = gpu_clamp (0.74f * shade + 0.52f * joint.z, 0.0f, 0.90f);
  return patch * mix (float3 { 1.0f, 1.0f, 1.0f },
                      float3 { 0.035f, 0.11f, 0.23f },
                      bruise);
}
