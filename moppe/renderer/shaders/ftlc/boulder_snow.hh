#pragma once

#include "foliage.hh"
#include "survey.hh"

// The two 12-bit coordinates fit in the low 24 bits of tree-mix.
inline float2 lattice_pair (const float2& cell, unsigned mask) {
  unsigned x = lattice_index (cell.x) & mask;
  unsigned y = lattice_index (cell.y) & mask;
  unsigned h = hash_bits ((x * 0x9e3779b9u) ^ (y * 0x85ebca6bu));
  return float2 { float (h & 4095u), float ((h >> 12u) & 4095u) } / 4096.0f;
}

inline float2 lattice_lean (unsigned x, unsigned y) {
  unsigned a = x ^ y;
  unsigned h = (a ^ (a >> 15u)) * 0x7feb352du;
  return float2 { float (h >> 20u), float ((h >> 8u) & 4095u) } / 4096.0f -
         0.5f;
}

// Gradient noise and its slope for the wind-formed crust.
inline float3 wind_wave (const float2& p, unsigned mask) {
  float2 i = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  float2 du = f * f * (f * (f - 2.0f) + 1.0f) * 30.0f;
  unsigned ix = lattice_index (i.x);
  unsigned iy = lattice_index (i.y);
  unsigned x0 = (ix & mask) * 0x9e3779b9u;
  unsigned x1 = ((ix + 1u) & mask) * 0x9e3779b9u;
  unsigned y0 = (iy & mask) * 0x85ebca6bu;
  unsigned y1 = ((iy + 1u) & mask) * 0x85ebca6bu;
  float2 ga = lattice_lean (x0, y0);
  float2 gb = lattice_lean (x1, y0);
  float2 gc = lattice_lean (x0, y1);
  float2 gd = lattice_lean (x1, y1);
  float a = dot (ga, f);
  float b = dot (gb, f - float2 { 1.0f, 0.0f });
  float c = dot (gc, f - float2 { 0.0f, 1.0f });
  float d = dot (gd, f - 1.0f);
  float k = a - b - c + d;
  float2 slope = mix (mix (ga, gb, u.x), mix (gc, gd, u.x), u.y) +
                 du * float2 { b - a + k * u.y, c - a + k * u.x };
  return 3.2f * float3 { mix (mix (a, b, u.x), mix (c, d, u.x), u.y),
                         slope.x,
                         slope.y };
}

inline float2 crystal_lattice (float width) {
  float octave = gpu_min (0.0f, 1.442695f * gpu_log (width));
  float level = gpu_floor (octave);
  return { gpu_floor (0.5f + gpu_exp (-0.6931472f * level)), octave - level };
}

inline float2 crystal_tilt (const float2& phase, float density) {
  float2 q = phase * density;
  float2 f = gpu_fract (q);
  unsigned mask = unsigned (8.0f * density - 1.0f);
  float2 cell = lattice_pair (gpu_floor (q), mask);
  float across = cell.x > 0.5f ? f.x : 1.0f - f.x;
  float2 tilt = across > f.y
                  ? lattice_pair (gpu_floor (q) + float2 { 19.0f, 7.0f }, mask)
                  : cell;
  return gpu_fract (7.0f * tilt) - 0.5f;
}

// Only the slope of the grain and crust reaches the rock normal.
inline float2 cap_crystals (const float2& phase, float pixel) {
  float2 slope = { 0.0f, 0.0f };
  if (pixel < 0.12f) {
    float2 lattice = crystal_lattice (gpu_max (0.0045f, 2.3f * pixel));
    float2 tilt = mix (crystal_tilt (phase, lattice.x),
                       crystal_tilt (phase, gpu_max (1.0f, 0.5f * lattice.x)),
                       lattice.y);
    slope = 0.74f * (1.0f - gpu_smoothstep (0.035f, 0.12f, pixel)) * tilt;
    if (pixel < 0.09f) {
      float3 clods = wind_wave (phase * 8.0f, 63u);
      slope =
        slope + 0.058f * (1.0f - gpu_smoothstep (0.022f, 0.09f, pixel)) *
                  (0.55f + 0.45f * gpu_smoothstep (-0.2f, 0.4f, clods.x)) *
                  swizzle (clods, 1, 2);
    }
  }
  return slope;
}

// Differentiate the drift_height used for vertex placement.
inline float2 drift_slope (const float2& xz) {
  float2 u = { 0.86f, 0.32f };
  float2 v = { -0.14f, 0.31f };
  float2 w = { 0.18f, -0.09f };
  float b = dot (xz, v);
  float c = dot (xz, w);
  float phase = dot (xz, u) + 1.65f * gpu_sin (b);
  float crest = 0.50f + 0.34f * gpu_sin (phase) + 0.16f * gpu_sin (c);
  float2 slope = 0.34f * gpu_cos (phase) * (u + 1.65f * gpu_cos (b) * v) +
                 0.16f * gpu_cos (c) * w;
  return 0.28f * crest * slope;
}

struct BankHit {
  float2 slope;
  float travel, gap, cover;
};

// Solve height + s*t = depth*(u - v*t)^2 for the first hit on the bank.
// On a rock the ray starts at the wall. On the ground it starts gap away.
inline BankHit snow_bank (const float2& xz,
                          const float2& outward,
                          float gap,
                          float height,
                          float weight,
                          const float3& normal,
                          const float3& view,
                          float pixel) {
  BankHit bank = { { 0.0f, 0.0f }, 0.0f, gap, 0.0f };
  if (weight > 0.005f && gap < 0.50f && height < 0.18f) {
    float lee =
      gpu_smoothstep (-0.63f, 0.92f, dot (outward, float2 { 0.86f, 0.51f }));
    float reach = mix (0.23f, 0.48f, lee);
    float3 ruffle = value_noise_gradient ((xz - gap * outward) * 2.6f);
    float load = weight * lee * 0.091f;
    float depth = load * (0.41f + 1.17f * ruffle.x);
    float u = gpu_clamp (1.0f - gap / reach, 0.0f, 1.0f);
    float s = gpu_max (0.055f, dot (normal, view));
    float q = gpu_max (0.0f, dot (swizzle (view, 0, 2), outward));
    float v = q / reach;
    float y = gpu_max (0.0f, height);
    float c = depth * u * u - y;
    float root = gpu_sqrt (s * s + 4.0f * depth * v * (s * u + v * y));
    float travel =
      gpu_clamp (2.0f * c / (s + 2.0f * depth * u * v + root), 0.0f, 0.46f);
    float at = gap + travel * q;
    float f = gpu_max (0.0f, u - v * travel);
    float2 crosswind = swizzle (ruffle, 1, 2);
    float2 along = crosswind - outward * dot (outward, crosswind);
    float2 tilt = load * 1.17f * 2.6f * f * f * along;
    float rim = gpu_clamp (at / 0.15f, 0.0f, 1.0f);
    float scour = weight * (1.0f - lee) * 1.66f * rim * (1.0f - rim);
    float fall = 2.0f * depth * f / reach;
    float aa = 0.003f + 1.13f * pixel;
    bank = BankHit { tilt + (scour - fall) * outward,
                     travel,
                     at,
                     gpu_smoothstep (0.0f, 0.017f, depth) *
                       gpu_smoothstep (-aa, aa, c) };
  }
  return bank;
}

// Invert the screen derivatives so a crystal stays round at any slant.
inline float3 snow_crystal (const float2& phase,
                            float density,
                            const float2& dx,
                            const float2& dy,
                            const float3& normal,
                            const float3& halfway) {
  float2 q = phase * density;
  float2 cell = gpu_floor (q);
  unsigned mask = unsigned (8.0f * density - 1.0f);
  float2 place = lattice_pair (cell, mask);
  float2 off = (gpu_fract (q) - (0.22f + 0.56f * place)) / density;
  float area = dx.x * dy.y - dx.y * dy.x;
  float turn = area / gpu_max (1.0e-14f, area * area);
  float2 px =
    turn * float2 { dy.y * off.x - dy.x * off.y, dx.x * off.y - dx.y * off.x };
  float r2 = dot (px, px);
  float3 flash = { 0.0f, 0.0f, 0.0f };
  if (r2 < 6.0f) {
    float2 lean = lattice_pair (cell + float2 { 37.0f, 113.0f }, mask);
    float2 tilt = 1.55f * (lean - 0.5f);
    float3 facet = normalize (normal + float3 { tilt.x, 0.0f, tilt.y });
    float lined = gpu_smoothstep (0.965f, 0.998f, dot (facet, halfway));
    if (lined > 0.0f) {
      float2 luck = lattice_pair (cell + float2 { 71.0f, 59.0f }, mask);
      float l2 = luck.x * luck.x;
      float l6 = l2 * l2 * l2;
      float power = 0.05f + 0.16f * luck.x + l6 + 5.0f * l6 * l6 * l6;
      float hue = 4.0f * gpu_fract (3.0f * luck.y + 2.0f * lined);
      float3 split = gpu_clamp (
        1.6f - gpu_abs (hue - float3 { 1.0f, 2.0f, 3.0f }), 0.0f, 1.3f);
      flash = gpu_exp (-0.9f * r2) * lined * power *
              mix (float3 { 1.0f, 1.0f, 1.0f },
                   split,
                   0.55f * (1.0f - gpu_smoothstep (0.24f, 0.32f, luck.y)));
    }
  }
  return flash;
}

inline float3 snow_flash (const float2& phase,
                          float pixel,
                          const float2& dx,
                          const float2& dy,
                          float top,
                          float direct,
                          float overcast,
                          const float3& normal,
                          const float3& sun,
                          const float3& view) {
  float crystals = top * direct * (1.0f - overcast) *
                   (1.0f - gpu_smoothstep (0.04f, 0.14f, pixel)) *
                   gpu_smoothstep (0.0f, 0.12f, dot (normal, sun));
  float3 flash = { 0.0f, 0.0f, 0.0f };
  if (crystals > 0.01f) {
    float3 halfway = normalize (sun + view);
    float2 lattice = crystal_lattice (gpu_max (0.006f, 7.0f * pixel));
    float wider = gpu_max (1.0f, 0.5f * lattice.x);
    flash = crystals * 5.5f *
            ((1.0f - lattice.y) *
               snow_crystal (phase, lattice.x, dx, dy, normal, halfway) +
             lattice.y * snow_crystal (phase, wider, dx, dy, normal, halfway));
  }
  return flash;
}

struct SnowResponse {
  float3 sky, sun;
};

// The cap is loose snow, with an open sky and no track pressure.
inline SnowResponse snow_light (float cover,
                                const float3& n,
                                const float3& sun,
                                const float3& view,
                                float direct,
                                float overcast) {
  float facing = dot (n, sun);
  float lands = gpu_max (0.0f, facing) * direct;
  float3 wrap = { 0.09f, 0.15f, 0.27f };
  float3 bent = gpu_clamp ((facing + wrap) / (1.0f + wrap), 0.0f, 1.0f);
  float past = gpu_sqrt (direct);
  float3 soaked =
    bent *
    float3 { direct, mix (direct, past, 0.22f), mix (direct, past, 0.48f) };
  float toward = gpu_max (0.0f, -dot (view, sun));
  float onward = 0.90f + 1.55f * toward * toward * toward * toward;
  float3 arrives = 1.16f * onward *
                   (lands * float3 { 0.50f, 0.44f, 0.36f } +
                    soaked * float3 { 0.50f, 0.56f, 0.64f });
  float bare = 0.95f * gpu_clamp (facing, 0.0f, 1.0f) * direct;
  float side = 1.0f + 0.40f * (1.0f - 0.8f * overcast) *
                        dot (swizzle (n, 0, 2), swizzle (sun, 0, 2));
  float sky = mix (1.0f, 1.16f * side, cover);
  return { { sky, sky, sky },
           mix (float3 { bare, bare, bare }, arrives, cover) };
}
