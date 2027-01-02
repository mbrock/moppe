#pragma once

#include "water_surface_waves.hh"

inline float churn (float descent) {
  return 0.85f * gpu_smoothstep (0.06f, 0.5f, descent) +
         gpu_smoothstep (0.9f, 2.6f, descent);
}

// Three compact discs on a triangular grid. The support of each disc
// ends at the opposite edge, avoiding grid lines through the froth.
inline float foam_disc (const float2& corner,
                        const float2& p,
                        const float2& origin,
                        unsigned lane) {
  float2 d = p - corner;
  float2 r = { d.x - 0.5f * d.y, 0.8660254f * d.y };
  float k = gpu_max (0.0f, 0.75f - dot (r, r));
  return (water_hash (corner + origin, lane) - 0.5f) * k * k * k;
}

inline float froth_at (const float2& p, const float2& origin, unsigned lane) {
  float2 a = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 c = a + (f.x > f.y ? float2 { 1.0f, 0.0f } : float2 { 0.0f, 1.0f });
  return 2.85f * (foam_disc (a, p, origin, lane) +
                  foam_disc (a + 1.0f, p, origin, lane) +
                  foam_disc (c, p, origin, lane));
}

inline float foam_froth (const float2& p, unsigned lane) {
  float2 site = { p.x + 0.5773503f * p.y, 1.1547005f * p.y };
  return froth_at (site, float2 { 0.0f, 0.0f }, lane);
}

inline float2 pore_grid (const float2& p) {
  return { dot (p, float2 { 12.0f, 7.0f }), 14.0f * p.y };
}

inline float2 bubble_grid (const float2& p, const float2& frequency) {
  return { dot (p, frequency), p.x * frequency.y - p.y * frequency.x };
}

inline float
bubble_at (const float2& cell, const float2& q, float width, unsigned lane) {
  float seed = water_hash (cell, lane);
  float2 offset = gpu_fract (seed * float2 { 1.0f, 128.0f }) - 0.5f;
  float size = gpu_fract (seed * 16384.0f);
  float d = length (q - 0.74f * offset);
  float r = 0.068f + size * size * 0.298f;
  float glass = 1.0f - gpu_smoothstep (r - width, r + width, d);
  float rim = gpu_smoothstep (0.7f * r - width, 0.7f * r + width, d);
  return glass * (0.57f + 0.43f * rim);
}

// Fade to mean coverage before the pixel outgrows this neighbourhood.
inline float bubble_film (const float2& p,
                          const float2& origin,
                          const float2& frequency,
                          float pixel,
                          unsigned lane) {
  float width = 0.56f * pixel * length (frequency);
  float film = 0.089f;
  if (width < 0.26f) {
    float2 site = bubble_grid (p, frequency);
    float2 cell = gpu_floor (site) + bubble_grid (origin, frequency);
    float2 f = gpu_fract (site);
    float2 x = { 1.0f, 0.0f };
    float2 y = { 0.0f, 1.0f };
    float w = gpu_max (0.011f, width);
    float a = bubble_at (cell, f, w, lane);
    float b = bubble_at (cell + x, f - x, w, lane);
    float c = bubble_at (cell + y, f - y, w, lane);
    float d = bubble_at (cell + 1.0f, f - 1.0f, w, lane);
    film = mix (gpu_max (gpu_max (a, b), gpu_max (c, d)),
                0.089f,
                gpu_smoothstep (0.14f, 0.26f, width));
  }
  return film;
}

inline float2 even_metres (const float2& xz) {
  return 2.0f * gpu_floor (0.5f * xz);
}

inline float foam_raft (const float2& base,
                        const float2& local,
                        const float2& shift,
                        float pixel) {
  float2 jump = even_metres (shift);
  float2 origin = base + jump;
  float2 xz = local + (shift - jump);
  float coast = wave_noise ((origin + xz) * 0.09f, 81u).x;
  float3 raft = wave_noise_at (xz * 3.5f, origin * 3.5f, 82u);
  float centre = gpu_smoothstep (0.61f, 0.80f, coast) *
                 gpu_smoothstep (0.60f, 0.925f, raft.x);
  float result = 0.0f;
  if (centre > 0.001f) {
    float fringe = froth_at (pore_grid (xz), pore_grid (origin), 83u);
    float patch = gpu_clamp (centre + 1.20f * fringe, 0.0f, 1.0f);
    float2 p = xz + 0.023f * swizzle (raft, 1, 2);
    float big = bubble_film (p, origin, float2 { 26.0f, 7.0f }, pixel, 84u);
    float small = bubble_film (p, origin, float2 { -19.0f, 56.0f }, pixel, 87u);
    float fizz = big + (1.0f - big) * 0.86f * small;
    result = gpu_smoothstep (0.0f, 0.37f, centre) * (0.13f + 0.87f * patch) *
             (0.125f * patch + 0.98f * fizz);
  }
  return result;
}

// Drifting rafts follow a longer cycle than the ripples. Compute their
// positions relative to an even number of metres to preserve the pores.
inline float foam_specks (const float2& eye,
                          const float2& relative,
                          const float2& background,
                          const float2& turned,
                          float speed,
                          float age,
                          float footprint) {
  float a = gpu_fract (age);
  float b = gpu_fract (age + 0.5f);
  float weight = 1.0f - gpu_abs (2.0f * a - 1.0f);
  float2 base = even_metres (eye);
  float2 local = relative + (eye - base);
  float2 at_a =
    local - past_rock (background, turned, speed, 3.7f * (a - 0.5f));
  float2 at_b =
    local - past_rock (background, turned, speed, 3.7f * (b - 0.5f));
  float raft_a = foam_raft (
    base, at_a, float2 { 5.17f, 2.93f } * gpu_floor (age), footprint);
  float raft_b = foam_raft (
    base, at_b, float2 { 3.71f, 6.43f } * gpu_floor (age + 0.5f), footprint);
  return weight * raft_a + (1.0f - weight) * raft_b;
}

// The lace, the billow beneath it, and the billow's analytic gradient.
inline float4 foam_pattern (const float2& xz, float footprint) {
  float3 broad = wave_noise (xz * 1.5f, 21u);
  float2 fold = xz + 0.058f * swizzle (broad, 1, 2);
  float2 turned = wave_turn (fold, 0.81f, 0.59f);
  float3 fine = wave_noise (turned * 4.1f, 22u);
  float froth = foam_froth (fold * 10.1f + swizzle (fine, 1, 2) * 0.27f, 23u);
  float fizz = 0.0f;
  if (footprint < 0.035f)
    fizz = foam_froth (turned * 25.0f, 70u) *
           (1.0f - gpu_smoothstep (0.012f, 0.035f, footprint));
  float resolved = 1.0f - gpu_smoothstep (0.25f, 0.6f, 1.3f * footprint);
  float2 g = { dot (swizzle (fine, 1, 2), float2 { 0.81f, 0.59f }),
               dot (swizzle (fine, 1, 2), float2 { -0.59f, 0.81f }) };
  float2 slope =
    (swizzle (broad, 1, 2) + 0.82f * g + float2 { -1.6f, 1.1f } * fizz) *
    (2.2f * resolved);
  return { 0.37f * broad.x + 0.32f * fine.x + 0.31f * (0.5f + froth) +
             0.32f * fizz,
           0.5f + resolved * (broad.x - 0.5f),
           slope.x,
           slope.y };
}

inline float foam_cover (float source, float pattern, float age) {
  float amount = source * (1.0f - 0.3f * age);
  float lace = 1.0f - gpu_abs (2.0f * pattern - 1.0f);
  float laced =
    gpu_smoothstep (0.96f - 0.42f * amount, 1.12f - 0.4f * amount, lace);
  float threshold = 0.8f - 0.4f * amount;
  float blotched = gpu_smoothstep (threshold, threshold + 0.16f, pattern) *
                   gpu_smoothstep (0.32f, 0.58f, amount);
  return gpu_smoothstep (0.002f, 0.11f, source) * gpu_max (laced, blotched) *
         mix (0.51f, 0.94f, amount);
}

// Blend two adjacent fixed headings. Rotating the lattice continuously
// with the current would shear the pattern far from the origin.
inline float streak_at (const float2& xz, float bin) {
  float angle = bin * 0.3926991f;
  float c = gpu_cos (angle);
  float s = gpu_sin (angle);
  float2 p = { c * xz.x + s * xz.y, c * xz.y - s * xz.x };
  unsigned lane = 51u + unsigned (bin) % 8u;
  return 0.5f * wave_noise (p * float2 { 0.49f, 2.2f }, lane).x +
         0.3f * wave_noise (p * float2 { 1.37f, 5.5f }, lane + 8u).x +
         0.2f * wave_noise (p * float2 { 3.49f, 13.0f }, lane + 16u).x;
}

inline float heading_of (const float2& d) {
  float ax = gpu_abs (d.x);
  float ay = gpu_abs (d.y);
  float a = gpu_min (ax, ay) / gpu_max (gpu_max (ax, ay), 1e-6f);
  float q = a * a;
  float r = a + a * q * (-0.327622764f + q * (0.15931422f - q * 0.0464964749f));
  float octant = ay > ax ? 1.5707963f - r : r;
  float half = d.x < 0.0f ? 3.1415927f - octant : octant;
  return d.y < 0.0f ? -half : half;
}

inline float streaks (const float2& xz, float angle) {
  float bins =
    (angle - 3.1415927f * gpu_floor (angle / 3.1415927f)) / 0.3926991f;
  float first = gpu_floor (bins);
  return mix (
    streak_at (xz, first), streak_at (xz, first + 1.0f), bins - first);
}

// Erode each copy separately so the uncovered part never shades creases.
inline float4 foam_detail (const float2& at_a,
                           const float2& at_b,
                           float phase_a,
                           float phase_b,
                           float weight_a,
                           float source,
                           float heading,
                           float drawn,
                           float footprint) {
  float4 a = foam_pattern (at_a, footprint);
  float4 b = foam_pattern (at_b, footprint);
  float2 p_a = at_a + 0.045f * swizzle (a, 2, 3);
  float2 p_b = at_b + 0.045f * swizzle (b, 2, 3);
  float pattern_a = mix (a.x, streaks (p_a, heading), drawn);
  float pattern_b = mix (b.x, streaks (p_b, heading), drawn);
  float cover_a = weight_a * foam_cover (source, pattern_a, phase_a);
  float cover_b = (1.0f - weight_a) * foam_cover (source, pattern_b, phase_b);
  float covered = cover_a + cover_b;
  float3 form =
    (cover_a * swizzle (a, 1, 2, 3) + cover_b * swizzle (b, 1, 2, 3)) /
    gpu_max (covered, 0.0001f);
  return { covered, form.x, form.y, form.z };
}
