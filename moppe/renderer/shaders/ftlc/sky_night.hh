#pragma once

#include "wind.hh"

// Hash all three coordinates: collapsing the lattice to one sine hash
// would leave streaks at the stars' spatial frequencies.
inline float lattice_hash (const float3& site) {
  float3 scattered = gpu_fract (site * 0.1031f);
  float shift = dot (scattered, swizzle (scattered, 2, 1, 0) + 31.32f);
  float3 folded = scattered + shift;
  return gpu_fract ((folded.x + folded.y) * folded.z);
}

inline float lattice_noise (const float3& p) {
  float3 i = gpu_floor (p);
  float3 f0 = gpu_fract (p);
  float3 f = f0 * (f0 * (3.0f - f0 * 2.0f));
  float a =
    mix (lattice_hash (i), lattice_hash (i + float3 { 1.0f, 0.0f, 0.0f }), f.x);
  float b = mix (lattice_hash (i + float3 { 0.0f, 1.0f, 0.0f }),
                 lattice_hash (i + float3 { 1.0f, 1.0f, 0.0f }),
                 f.x);
  float c = mix (lattice_hash (i + float3 { 0.0f, 0.0f, 1.0f }),
                 lattice_hash (i + float3 { 1.0f, 0.0f, 1.0f }),
                 f.x);
  float d = mix (lattice_hash (i + float3 { 0.0f, 1.0f, 1.0f }),
                 lattice_hash (i + float3 { 1.0f, 1.0f, 1.0f }),
                 f.x);
  return mix (mix (a, b, f.y), mix (c, d, f.y), f.z);
}

inline float3 turned (const float3& v, const float3& axis, float angle) {
  float c = gpu_cos (angle);
  return v * c + cross (axis, v) * gpu_sin (angle) +
         axis * (dot (axis, v) * (1.0f - c));
}

// Keep one star per cell, clear of its walls. Return light and tint seed.
inline float2
star_layer (const float3& direction, float cells, float sharpness, float time) {
  float3 point = direction * cells;
  float3 cell = gpu_floor (point);
  float3 place = { lattice_hash (cell + float3 { 19.7f, 5.3f, 11.1f }),
                   lattice_hash (cell + float3 { 3.1f, 23.9f, 7.7f }),
                   lattice_hash (cell + float3 { 41.3f, 13.7f, 29.5f }) };
  float bright = lattice_hash (cell + float3 { 7.9f, 31.1f, 17.3f });
  float3 offset = gpu_fract (point) - (0.25f + place * 0.5f);
  float magnitude = gpu_pow (bright, 9.0f);
  float twinkle = 0.74f + 0.26f * gpu_sin (time * 2.3f + place.x * 43.0f);
  return { magnitude * twinkle * gpu_exp (-sharpness * dot (offset, offset)),
           place.y };
}

// Sample the folds by bearing so they stay upright through a turn.
inline float3
aurora_curtain (const float2& bearing, float rise, float time, float phase) {
  float flow = time * 0.13f + phase;
  float bend = dot (bearing, float2 { 4.7f, -3.4f }) + flow;
  float fold =
    dot (bearing, float2 { 11.0f, 8.0f }) + 1.7f * gpu_sin (bend) - 1.3f * flow;
  float hem = 0.23f + 0.10f * gpu_sin (bend) + 0.045f * gpu_sin (fold) +
              0.018f * gpu_sin (2.8f * fold + flow);
  float h = rise - hem;
  float2 drift = bearing + float2 { 0.024f, 0.032f } * gpu_sin (flow);
  float rays = value_noise (drift * 170.0f);
  float pleats = value_noise (drift * 38.0f);
  float veil = gpu_smoothstep (
    0.10f, 0.82f, value_noise (bearing * 3.5f + float2 { flow, phase }));
  float shine = gpu_smoothstep (-0.035f, 0.018f, h) *
                gpu_exp (-5.8f * gpu_max (h, 0.0f)) *
                (0.12f + pleats * 0.67f + 0.83f * rays * rays);
  float3 tint = mix (float3 { 0.016f, 0.25f, 0.12f },
                     float3 { 0.17f, 0.048f, 0.28f },
                     gpu_smoothstep (0.04f, 0.31f, h));
  return tint * veil * shine;
}

inline float3 northern_lights (const float3& ray, float time) {
  float2 plane = swizzle (ray, 0, 2);
  float2 bearing = plane / gpu_max (0.01f, gpu_sqrt (dot (plane, plane)));
  return gpu_smoothstep (0.035f, 0.16f, ray.y) *
         (1.0f - gpu_smoothstep (0.72f, 0.95f, ray.y)) *
         (aurora_curtain (bearing, ray.y, time, 0.0f) +
          0.56f * aurora_curtain (bearing, ray.y - 0.13f, time, 2.9f));
}

inline float3 night_sky (const float3& ray,
                         const float3& stars_at,
                         const float3& sun,
                         const float3& moon,
                         float moonlight,
                         float daylight,
                         float time) {
  float night = 1.0f - gpu_smoothstep (0.0f, 0.30f, daylight);
  float clear =
    night * gpu_smoothstep (-0.02f, 0.16f, ray.y) * (1.0f - 0.4f * moonlight);
  float along = dot (ray, moon);
  float3 face = (ray - moon * along) / 0.017f;
  float r2 = dot (face, face);
  float disc =
    (1.0f - gpu_smoothstep (0.86f, 1.0f, r2)) * (along >= 0.0f ? 1.0f : 0.0f);

  // Skip the two star fields and the Milky Way behind the moon, below
  // the horizon and in daylight.
  float3 starlight = { 0.0f, 0.0f, 0.0f };
  if (clear * (1.0f - disc) > 0.0f) {
    float off_band = dot (stars_at, float3 { 0.42f, 0.55f, -0.72f });
    float band = gpu_exp (-20.0f * (off_band * off_band));
    float structure = 0.58f * lattice_noise (stars_at * 15.0f) +
                      0.42f * lattice_noise (stars_at * 44.0f);
    float dust = gpu_smoothstep (0.42f, 0.66f, lattice_noise (stars_at * 7.0f));
    float galaxy = band * (0.10f + 1.25f * structure) * (1.0f - 0.55f * dust);
    float2 near = star_layer (stars_at, 46.0f, 150.0f, time);
    float2 far = star_layer (stars_at, 110.0f, 190.0f, time);
    float3 tint = mix (float3 { 0.72f, 0.82f, 1.0f },
                       float3 { 1.0f, 0.86f, 0.68f },
                       gpu_smoothstep (0.35f, 0.95f, near.y));
    starlight =
      tint * (2.6f * near.x) +
      float3 { 0.90f, 0.93f, 1.0f } * (1.1f * far.x * (1.0f + 1.6f * band)) +
      float3 { 0.60f, 0.66f, 0.94f } * (0.085f * galaxy);
  }

  // Shade the visible hemisphere of the moon by the sun's direction.
  float3 normal = face - moon * gpu_sqrt (gpu_max (1.0f - r2, 0.0f));
  float lit = gpu_smoothstep (-0.05f, 0.20f, dot (normal, sun));
  float maria = 0.0f;
  if (disc > 0.0f)
    maria = lattice_noise (face * 1.8f + float3 { 13.0f, 5.0f, 9.0f });
  float surface = (0.66f + 0.50f * maria) * (0.05f + 0.95f * lit);
  float up = gpu_smoothstep (-0.03f, 0.03f, moon.y);
  float toward = gpu_max (along, 0.0f);
  float glow =
    0.30f * gpu_pow (toward, 260.0f) + 0.05f * gpu_pow (toward, 18.0f);
  float3 silver =
    float3 { 0.94f, 0.95f, 1.0f } * up *
    (disc * surface * mix (0.42f, 2.4f, night) + moonlight * glow);
  return starlight * clear * (1.0f - disc) + silver;
}
