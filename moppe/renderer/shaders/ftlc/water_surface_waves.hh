#pragma once

#include "grass_blades.hh"
#include "shadow_noise.hh"
#include "water_flow.hh"
#include "water_geometry.hh"

inline float water_hash (const float2& cell, unsigned lane) {
  return plant_hash (lattice_index (cell.x), lattice_index (cell.y), lane);
}

// The fine ice and foam lattices add the whole-cell address only after
// extracting the fraction. Adding origin to p would lose it at 70 km.
inline float3
wave_noise_at (const float2& p, const float2& origin, unsigned lane) {
  float2 i = gpu_floor (p) + origin;
  float2 f = gpu_fract (p);
  float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  float2 du = f * f * (f * (f - 2.0f) + 1.0f) * 30.0f;
  float a = water_hash (i, lane);
  float b = water_hash (i + float2 { 1.0f, 0.0f }, lane);
  float c = water_hash (i + float2 { 0.0f, 1.0f }, lane);
  float d = water_hash (i + 1.0f, lane);
  float k1 = b - a;
  float k2 = c - a;
  float k3 = a - b - c + d;
  return { a + k1 * u.x + k2 * u.y + k3 * u.x * u.y,
           du.x * (k1 + k3 * u.y),
           du.y * (k2 + k3 * u.x) };
}

// Carry wet corners' bilinear weights all the way to the edge of a cell.
inline float wet_support (Texture2D<16> heights,
                          Texture2D<27> levels,
                          const float2& grid,
                          const float2& extent) {
  float2 site = gpu_floor (grid);
  float2 f = gpu_fract (grid);
  float a = sheet_wet (heights, levels, site, extent) ? 1.0f : 0.0f;
  float b = sheet_wet (heights, levels, site + float2 { 1.0f, 0.0f }, extent)
              ? 1.0f
              : 0.0f;
  float c = sheet_wet (heights, levels, site + float2 { 0.0f, 1.0f }, extent)
              ? 1.0f
              : 0.0f;
  float d = sheet_wet (heights, levels, site + 1.0f, extent) ? 1.0f : 0.0f;
  return mix (mix (a, b, f.x), mix (c, d, f.x), f.y);
}

inline float2
sheet_rise (Texture2D<27> levels, const float2& p, const float2& extent) {
  float2 x = { 1.0f, 0.0f };
  float2 z = { 0.0f, 1.0f };
  return {
    sheet_at (levels, p + x, extent).x - sheet_at (levels, p - x, extent).x,
    sheet_at (levels, p + z, extent).x - sheet_at (levels, p - z, extent).x
  };
}

inline float2 cascade_tilt (Texture2D<27> levels,
                            const float2& grid,
                            const float2& extent,
                            const float2& cell,
                            float height) {
  float2 p = gpu_floor (grid);
  float2 f = gpu_fract (grid);
  float2 a = sheet_rise (levels, p, extent);
  float2 b = sheet_rise (levels, p + float2 { 1.0f, 0.0f }, extent);
  float2 c = sheet_rise (levels, p + float2 { 0.0f, 1.0f }, extent);
  float2 d = sheet_rise (levels, p + 1.0f, extent);
  float2 rise = mix (mix (a, b, f.x), mix (c, d, f.x), f.y);
  float2 gradient = rise * height / (2.0f * cell);
  float steepness = length (gradient);
  return gradient * (gpu_min (steepness, 1.5f) / gpu_max (steepness, 0.0001f));
}

// Interpolate travel times in float: hardware filter steps would move
// the front in jumps of more than half a metre on a large world.
inline float4 shore_field (Texture2D<31> surf,
                           const float2& xz,
                           const float2& size,
                           const float2& period) {
  float2 grid = xz * (size / period);
  float2 lo = gpu_floor (grid);
  float2 f = gpu_fract (grid);
  float2 a = wrap_grid (lo, size);
  float2 b = wrap_grid (lo + 1.0f, size);
  return mix (
    mix (gpu_texel (surf, a), gpu_texel (surf, float2 { b.x, a.y }), f.x),
    mix (gpu_texel (surf, float2 { a.x, b.y }), gpu_texel (surf, b), f.x),
    f.y);
}

inline float2 shoal_cell (const float2& p, const float2& count) {
  return p - count * gpu_floor ((p + 0.5f) / count);
}

inline float shoal_delay (const float2& xz,
                          const float2& period,
                          float step,
                          unsigned lane) {
  float2 count = gpu_max (1.0f, gpu_floor (period / step + 0.5f));
  float2 p = xz * (count / period);
  float2 f = gpu_fract (p);
  float2 u = f * f * (3.0f - 2.0f * f);
  float2 i = shoal_cell (gpu_floor (p), count);
  float2 j = shoal_cell (i + 1.0f, count);
  float a = water_hash (i, lane);
  float b = water_hash (float2 { j.x, i.y }, lane);
  float c = water_hash (float2 { i.x, j.y }, lane);
  float d = water_hash (j, lane);
  return mix (mix (a, b, u.x), mix (c, d, u.x), u.y) - 0.5f;
}

inline float4 sea_train_shape (const float2& xz,
                               const float4& train,
                               const float4& pace,
                               float footprint) {
  float theta = dot (swizzle (train, 0, 1), xz) + train.w;
  float resolved = 1.0f - gpu_smoothstep (0.25f, 0.6f, footprint / pace.z);
  float c = gpu_cos (theta) * resolved;
  float s = gpu_sin (theta) * resolved;
  return { train.z * train.x * c,
           train.z * train.y * c,
           pace.w * pace.y * s,
           train.z * s };
}

inline float4
sea_shape (const Uniform<Sea, 3>& sea, const float2& xz, float footprint) {
  return sea_train_shape (
           xz, sea.value.sea_train_0, sea.value.sea_pace_0, footprint) +
         sea_train_shape (
           xz, sea.value.sea_train_1, sea.value.sea_pace_1, footprint) +
         sea_train_shape (
           xz, sea.value.sea_train_2, sea.value.sea_pace_2, footprint) +
         sea_train_shape (
           xz, sea.value.sea_train_3, sea.value.sea_pace_3, footprint) +
         sea_train_shape (
           xz, sea.value.sea_train_4, sea.value.sea_pace_4, footprint) +
         sea_train_shape (
           xz, sea.value.sea_train_5, sea.value.sea_pace_5, footprint);
}

// Recover the gap gradient on the receiving sheet from screen differences.
inline float3 contact_edge (const float4& foot,
                            const float3& dx,
                            const float3& dy,
                            float gx,
                            float gy,
                            float footprint) {
  float det = dx.x * dy.z - dy.x * dx.z;
  float3 edge = { 0.0f, 0.0f, 0.0f };
  if (foot.x < 0.53f && gpu_abs (det) > 1e-12f) {
    float2 g = float2 { gx * dy.z - gy * dx.z, gy * dx.x - gx * dy.x } / det;
    float len = length (g);
    float weight = foot.w * gpu_smoothstep (0.12f, 0.72f, len) *
                   (1.0f - gpu_smoothstep (0.018f, 0.085f, footprint)) *
                   (1.0f - gpu_smoothstep (0.26f, 0.53f, foot.x));
    float2 n = g / gpu_max (len, 0.001f);
    edge = float3 { n.x, n.y, weight };
  }
  return edge;
}

// Slice the oriented hull at the water level at the rock, accounting for
// the grade of the river. ZW carry the bow foam and the quiet wake.
inline float4 rock_stream (const float3& point,
                           const float2& down,
                           const float2& grade,
                           float time,
                           const float4& a,
                           const float4& b) {
  float2 d = swizzle (point, 0, 2) - swizzle (a, 0, 1);
  float h = (point.y - a.z + dot (d, grade)) / gpu_max (0.05f, a.w);
  float slice = gpu_sqrt (gpu_max (0.10f, 1.0f - 0.82f * h * h));
  float2 axis = swizzle (b, 0, 1);
  float2 perp = { -axis.y, axis.x };
  float2 radii = gpu_max (0.04f, slice * swizzle (b, 2, 3));
  float2 q = float2 { dot (axis, d), dot (perp, d) } / radii;
  float2 ell = q / radii;
  float2 g = axis * ell.x + perp * ell.y;
  float2 n = g / gpu_sqrt (gpu_max (0.00001f, dot (g, g)));
  float inc = dot (down, n);
  float r2 = gpu_max (1.0f, dot (q, q));
  float size = gpu_max (b.z, b.w);
  float band = gpu_min (5.0f * size, 4.0f + size);
  float fade = (1.0f - gpu_smoothstep (0.76f, 1.08f, gpu_abs (h))) *
               (1.0f - gpu_smoothstep (0.74f * band, band, length (d)));
  float2 turn = (0.55f * down - 1.55f * inc * n) / r2;
  float2 across = { -down.y, down.x };
  float radius = gpu_max (0.16f, size * slice);
  float along = dot (d, down) / radius;
  float crossing = dot (d, across) / radius;
  float eddy = gpu_sin (3.4f * along - 4.3f * time);
  float lane = gpu_abs (crossing - 0.13f * eddy);
  float lee = gpu_smoothstep (0.26f, 0.95f, along) *
              (1.0f - gpu_smoothstep (1.3f, 4.9f, along));
  float wake = lee * (1.0f - gpu_smoothstep (0.22f, 0.96f, lane));
  float bow =
    (1.0f - gpu_smoothstep (0.0f, 0.6f, inc)) *
      (1.0f - gpu_smoothstep (1.0f, 1.62f, gpu_sqrt (r2))) +
    lee * 0.60f * (1.0f - gpu_smoothstep (0.0f, 0.46f, gpu_abs (lane - 0.8f)));
  float2 correction = turn + wake * (0.17f * eddy * across - 0.31f * down);
  return fade * float4 { correction.x, correction.y, bow, wake };
}

inline float4 river_obstruction (Storage<float4, 7> rocks,
                                 const float3& point,
                                 const float2& flow,
                                 const float3& dx,
                                 const float3& dy,
                                 float time,
                                 float footprint,
                                 float running) {
  float4 header = gpu_load (rocks, 0u);
  float side = header.x;
  float2 p = swizzle (point, 0, 2);
  float weight =
    running * (1.0f - gpu_smoothstep (0.10f, 0.36f, footprint)) *
    (1.0f - gpu_smoothstep (
              0.77f * header.z, gpu_max (0.01f, header.z), length (point)));
  float4 result = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (side > 0.0f && dot (p, p) < header.w * header.w && weight > 0.001f) {
    float2 cell =
      gpu_clamp (gpu_floor (p * header.y + 0.5f * side), 0.0f, side - 1.0f);
    float4 span = gpu_load (rocks, unsigned (1.0f + cell.x + cell.y * side));
    float3 plane = cross (dx, dy);
    float2 grade =
      swizzle (plane, 0, 2) * (plane.y / gpu_max (1e-20f, plane.y * plane.y));
    float2 correction = { 0.0f, 0.0f };
    float2 foam = { 0.0f, 0.0f };
    for (unsigned k = 0u; k < unsigned (span.y); ++k) {
      unsigned i = unsigned (span.x) + k * 2u;
      float4 effect = rock_stream (point,
                                   flow,
                                   grade,
                                   time,
                                   gpu_load (rocks, i),
                                   gpu_load (rocks, i + 1u));
      correction = correction + swizzle (effect, 0, 1);
      foam = gpu_max (foam, swizzle (effect, 2, 3));
    }
    float2 turn =
      correction / gpu_sqrt (gpu_max (1.0f, dot (correction, correction)));
    result = weight * float4 { turn.x, turn.y, foam.x, foam.y };
  }
  return result;
}

// Don't extrapolate a small eddy through the whole foam cycle.
inline float2
past_rock (const float2& base, const float2& local, float speed, float dt) {
  float d = speed * dt * 1.65f;
  return base * dt + local * (dt / gpu_sqrt (1.0f + d * d));
}

inline float3 water_lip (const float3& obstacle,
                         float gap,
                         float incident,
                         float running,
                         float lively,
                         float shore,
                         const float2& xz,
                         float time,
                         float footprint) {
  float3 lip = { 0.0f, 0.0f, 0.0f };
  if (obstacle.z > 0.0f) {
    float d = gpu_max (0.0f, gap);
    float front = gpu_max (0.0f, -incident);
    float pressure = front * front * lively;
    float grain =
      wave_noise (xz * 3.2f + time * float2 { 0.37f, 0.28f }, 93u).x;
    float edge = 0.029f + 0.069f * grain + 0.14f * pressure;
    float lace = (0.038f + shore * 0.26f + running * 0.16f + lively * 0.13f +
                  pressure * 0.38f) *
                 (1.0f - gpu_smoothstep (0.0f, edge, d));
    float resolved = 1.0f - gpu_smoothstep (0.012f, 0.044f, footprint);
    float wet = -0.31f * gpu_exp (-58.0f * d);
    float bow = pressure * gpu_sin (d * 23.0f + grain * 1.7f) * 0.12f;
    float ripple = (0.009f + 0.046f * running + 0.035f * shore) *
                   gpu_sin (d * 47.0f - time * 6.9f + 5.3f * grain);
    float turn = wet + gpu_exp (-6.8f * d) * (bow + ripple);
    float2 slope = swizzle (obstacle, 0, 1) * turn * resolved;
    lip = obstacle.z * float3 { slope.x, slope.y, lace };
  }
  return lip;
}

inline float2 wave_turn (const float2& p, float c, float s) {
  return { c * p.x - s * p.y, s * p.x + c * p.y };
}

// XY are resolved slopes. Z is the variance retired by filtering, for
// the specular lobe. Independent slopes add with squared weights in Z.
inline float3 ripple_octave (const float2& xz,
                             float frequency,
                             float c,
                             float s,
                             unsigned lane,
                             float footprint) {
  float2 p = wave_turn (xz, c, s) * frequency;
  float2 g = swizzle (wave_noise (p, lane), 1, 2);
  float resolved = 1.0f - gpu_smoothstep (0.25f, 0.6f, frequency * footprint);
  return { (c * g.x + s * g.y) * resolved,
           (c * g.y - s * g.x) * resolved,
           0.373119f * (c * c + s * s) * (1.0f - resolved * resolved) };
}

inline float3 ripple_weight (const float3& ripple, float weight) {
  return ripple * float3 { weight, weight, weight * weight };
}

inline float3 river_ripples (const float2& xz, float chop, float footprint) {
  return ripple_weight (ripple_octave (xz, 0.32f, 0.80f, 0.60f, 11u, footprint),
                        0.55f) +
         ripple_weight (ripple_octave (xz, 0.85f, 0.28f, 0.96f, 12u, footprint),
                        0.40f + 0.25f * chop) +
         ripple_weight (
           ripple_octave (xz, 2.10f, -0.70f, 0.71f, 13u, footprint),
           0.28f + 0.45f * chop) +
         ripple_weight (
           ripple_octave (xz, 4.90f, 0.96f, -0.28f, 14u, footprint),
           0.16f + 0.50f * chop);
}

inline float3
sheltered_ripples (const float2& xz, float time, float footprint) {
  float3 a = ripple_octave (xz, 1.38f, 0.96f, -0.28f, 81u, footprint);
  float3 b = ripple_octave (xz, 1.38f, 0.28f, 0.96f, 82u, footprint);
  return ripple_weight (a, gpu_cos (2.73f * time)) +
         ripple_weight (b, gpu_sin (2.73f * time));
}

inline float sea_gusts (const float2& xz, const float2& wind, float time) {
  float2 p0 = wave_turn (xz, 0.80f, 0.60f);
  float2 p1 = wave_turn (xz, 0.58f, -0.81f);
  float2 p2 = wave_turn (xz, 0.94f, 0.34f);
  float n0 = wave_noise (p0 * 0.0062f - wind * (0.003f * time), 45u).x;
  float n1 =
    wave_noise (p1 * 0.0175f + float2 { 0.002f, -0.003f } * time, 48u).x;
  float n2 = wave_noise (p2 * 0.0430f - wind * (0.006f * time), 49u).x;
  float gust = 0.52f * n0 + 0.32f * n1 + 0.16f * n2;
  return mix (0.38f, 1.22f, gpu_smoothstep (0.28f, 0.76f, gust));
}

inline float3 wind_ripples (const float2& xz,
                            const float2& wind,
                            float time,
                            float swell,
                            float footprint) {
  float3 catspaw = { 0.0f, 0.0f, 0.0f };
  if (swell > 0.12f && footprint < 0.045f) {
    float2 at = xz + float2 { -0.17f, 0.14f } * time;
    catspaw = ripple_weight (
      ripple_octave (at, 14.7f, 0.67f, -0.74f, 78u, footprint),
      0.29f * swell * (1.0f - gpu_smoothstep (0.025f, 0.045f, footprint)));
  }
  float2 crosswind = xz + float2 { 0.17f, -0.36f } * time;
  return catspaw +
         ripple_octave (xz - wind * time, 1.1f, 0.8f, 0.6f, 41u, footprint) +
         ripple_weight (
           ripple_octave (crosswind, 2.7f, -0.4f, 0.92f, 42u, footprint),
           0.7f) +
         ripple_weight (
           ripple_octave (
             xz - wind * (1.6f * time), 6.0f, 0.2f, 0.98f, 43u, footprint),
           0.4f);
}

inline float2 macro_swell (const float2& xz,
                           const float2& wind,
                           float time,
                           float swell,
                           float footprint) {
  float2 p0 = wave_turn (xz, 0.83f, 0.56f);
  float2 p1 = wave_turn (xz, 0.48f, -0.88f);
  float3 a = wave_noise (p0 * 0.024f - wind * (0.14f * time), 46u);
  float3 b = wave_noise (p1 * 0.068f + float2 { 0.11f, -0.19f } * time, 47u);
  float visible = gpu_smoothstep (0.20f, 1.4f, footprint) *
                  (1.0f - gpu_smoothstep (12.0f, 42.0f, footprint)) * swell;
  return (swizzle (a, 1, 2) * 0.036f + swizzle (b, 1, 2) * 0.028f) * visible;
}
