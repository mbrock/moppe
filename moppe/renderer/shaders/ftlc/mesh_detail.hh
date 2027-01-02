#pragma once

#include "enclosed.hh"
#include "shadow_noise.hh"

// Fade each octave to its mean before the scuffs become subpixel.
inline float film_octave (const float2& flat,
                          float frequency,
                          float pixel,
                          const float2& offset) {
  return mix (value_noise (flat * frequency + offset),
              0.5f,
              gpu_smoothstep (0.2f, 0.45f, pixel * frequency));
}

// The boat's plywood: exposed wood in X, film roughness offset in Y.
inline float2 worn_film (const float2& flat, float wear) {
  float2 footprint = gpu_fwidth (flat);
  float pixel = gpu_max (footprint.x, footprint.y);
  float fray =
    (film_octave (flat, 22.0f, pixel, float2 { 0.0f, 0.0f }) +
     0.7f * film_octave (flat, 47.0f, pixel, float2 { 13.7f, 5.1f }) +
     0.49f * film_octave (flat, 101.0f, pixel, float2 { 3.3f, 29.9f }) +
     0.34f * film_octave (flat, 213.0f, pixel, float2 { 41.2f, 7.7f }) +
     0.24f * film_octave (flat, 449.0f, pixel, float2 { 17.9f, 53.4f })) /
    2.77f;
  float value = wear * 0.75f + (fray - 0.5f) * 1.8f;
  float width = gpu_max (gpu_fwidth (value), 0.04f);
  float scuff = gpu_smoothstep (0.55f - width, 0.55f + width, value);
  float streak =
    value_noise (flat * float2 { 4.0f, 70.0f } + float2 { 7.1f, 2.3f });
  float blur = 0.012f + gpu_fwidth (streak);
  float line = (1.0f - gpu_smoothstep (0.004f, blur, gpu_abs (streak - 0.5f))) *
               (0.012f / blur);
  float scratch = line * gpu_smoothstep (0.15f, 0.5f, wear);
  float matte = 0.6f * value_noise (flat * 3.0f) +
                0.4f * value_noise (flat * 7.0f + float2 { 9.4f, 1.6f });
  return { gpu_max (scuff, 0.8f * scratch),
           mix (-0.12f, 0.15f, gpu_smoothstep (0.35f, 0.65f, matte)) };
}

inline float dither (const float3& point) {
  float3 cell = gpu_floor (point);
  return plant_hash (
    lattice_index (cell.x), lattice_index (cell.y), lattice_index (cell.z));
}

// Broaden the reflected lobe with the lamp's apparent size.
inline float3 lamp_glint (const float4& source,
                          const float4& tint,
                          const float3& p,
                          const float3& normal,
                          const float3& eye,
                          float coat,
                          float width) {
  float3 toward = rgb (source) - p;
  float r = source.w;
  float d2 = dot (toward, toward);
  float3 glint = { 0.0f, 0.0f, 0.0f };
  if (coat > 0.035f && d2 < r * r) {
    float3 light = toward / gpu_sqrt (gpu_max (d2, 0.0001f));
    float facing = gpu_max (dot (normal, light), 0.0f);
    float3 outward = normal * (2.0f * facing) - light;
    float miss = 1.0f - gpu_min (1.0f, dot (eye, outward));
    float a2 = 0.009f + width * width * 0.36f + 0.012f / (d2 + 0.05f);
    float tail = 1.0f + miss / a2;
    float radial = gpu_max (0.0f, 1.0f - d2 / gpu_max (0.0001f, r * r));
    float spec = 0.17f * coat * facing * radial * radial /
                 ((1.0f + d2) * a2 * tail * tail);
    glint = spec * rgb (tint);
  }
  return glint;
}

// Each atlas tile has 480 useful texels and a 16-texel gutter per side.
inline float2 swatch_uv (const float2& uv, float index) {
  bool structure = index >= 8.0f;
  float row = gpu_floor (index * 0.25f);
  float column = index - row * 4.0f;
  float2 origin = { column, structure ? 0.0f : row };
  return (structure ? 0.5f : 0.25f) *
         (origin + 0.03125f + 0.9375f * gpu_fract (uv));
}

inline float swatch_lod (const float2& tx, const float2& ty) {
  float extent = gpu_max (dot (tx, tx), dot (ty, ty));
  return gpu_clamp (
    0.72134752f * gpu_log (gpu_max (1.0f, 230400.0f * extent)), 0.0f, 5.0f);
}

// Drops dry individually in material space. XY are cap slopes, Z coverage.
inline float3
water_beads (const float2& coord, float cells, float water, float lod) {
  float2 point = coord * cells;
  float2 cell = gpu_floor (point);
  float seed = wind_hash (cell);
  float2 centre =
    0.25f + 0.50f * float2 { wind_hash (cell + float2 { 13.0f, 79.0f }),
                             wind_hash (cell + float2 { 83.0f, 3.0f }) };
  float growth = gpu_smoothstep (0.0f, 0.28f, water - seed * 0.91f);
  float radius = 0.045f + 0.166f * growth * gpu_fract (seed * 91.0f);
  float2 d = (gpu_fract (point) - centre) / radius;
  float mask = growth * (1.0f - gpu_smoothstep (0.47f, 1.24f, dot (d, d))) *
               (1.0f - gpu_smoothstep (0.45f, 2.45f, lod));
  float2 slopes = d * (-0.78f * mask);
  return { slopes.x, slopes.y, mask };
}

// Project one bounded parallax step onto the patch, including mirrored UVs.
inline float2 relief_offset (const float3& n,
                             const float3& eye,
                             const float3& px,
                             const float3& py,
                             const float2& tx,
                             const float2& ty,
                             float height) {
  float3 dx = cross (py, n);
  float3 dy = cross (n, px);
  float det = dot (px, dx);
  float scale = height / gpu_max (0.32f, dot (eye, n));
  float2 offset =
    (scale * (det < 0.0f ? -1.0f : 1.0f) / gpu_max (gpu_abs (det), 1e-11f)) *
    (tx * dot (dx, eye) + ty * dot (dy, eye));
  return offset * gpu_min (1.0f, 0.008f / gpu_max (0.00001f, length (offset)));
}

// Skin diffuses red light farther than blue, especially at sharp bends.
inline float3 skin_cosine (const float3& n,
                           const float3& sun,
                           float lambert,
                           const float3& nx,
                           const float3& ny,
                           const float3& px,
                           const float3& py) {
  float curvature = gpu_sqrt ((dot (nx, nx) + dot (ny, ny)) /
                              gpu_max (1e-9f, dot (px, px) + dot (py, py)));
  float3 width = gpu_clamp (0.085f + 0.0032f * curvature, 0.085f, 0.52f) *
                 float3 { 1.0f, 0.44f, 0.28f };
  float d = dot (n, sun);
  float3 residual = gpu_max (0.0f, width - gpu_abs (d));
  float3 spread = gpu_max (d, 0.0f) + residual * residual / (width * 4.0f);
  return lambert * float3 { 0.09f, 0.25f, 0.38f } +
         spread * float3 { 0.91f, 0.75f, 0.62f };
}

// A lock runs along V. Widen the highlight across its fibres.
inline float lock_glint (const float3& n,
                         const float3& eye,
                         const float3& sun,
                         const float3& px,
                         const float3& py,
                         const float2& tx,
                         const float2& ty,
                         float rough) {
  float3 strand = py * tx.x - px * ty.x;
  float3 flat = strand - n * dot (n, strand);
  float3 dir = flat / gpu_max (1e-10f, length (flat));
  float3 h = normalize (eye + sun);
  float along = dot (dir, h);
  float width = 0.15f + rough * 0.37f;
  float lobe = gpu_exp (-(along * along / (width * width)));
  float front = gpu_max (0.0f, dot (n, sun));
  float facing = gpu_max (0.0f, dot (n, h));
  return dot (dir, dir) * front * lobe * facing * facing;
}

inline float fabric_fuzz (const float3& n,
                          const float3& eye,
                          const float3& sun,
                          float rough) {
  float nh = gpu_max (0.0f, dot (n, normalize (eye + sun)));
  float nl = gpu_max (0.0f, dot (n, sun));
  float nv = gpu_max (0.0f, dot (n, eye));
  float inv = 1.0f / gpu_max (0.22f, rough);
  float lobe =
    0.5f * (2.0f + inv) * gpu_pow (gpu_max (0.0f, 1.0f - nh * nh), 0.5f * inv);
  return lobe * nl / gpu_max (0.05f, 4.0f * (nl + nv - nl * nv));
}
