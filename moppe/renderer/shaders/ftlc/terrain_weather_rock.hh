#pragma once

#include "shadow_noise.hh"

struct RockDetail {
  float3 dn;
  float tone, ao, ledge;
};

// A smooth ridge and its analytic gradient.
inline float3 smooth_ridge (const float3& g) {
  float d = 2.0f * g.x - 1.0f;
  float r = gpu_sqrt (d * d + 0.035f);
  float k = -2.0f * d / r;
  return { 1.0f - r, k * g.y, k * g.z };
}

// Buttresses, crags, folded beds, vertical joints and crystal facets in
// a vertical wall plane. Return its two slopes, mineral tone and AO.
inline float4 wall_rock_plane (float u, float y, float footprint) {
  float fm = 1.0f - gpu_smoothstep (48.0f, 175.0f, footprint);
  float3 gm = value_noise_gradient (float2 { u * 0.0085f, y * 0.017f });
  float3 rm = smooth_ridge (gm);
  float f0 = 1.0f - gpu_smoothstep (22.0f, 78.0f, footprint);
  float3 g0 = value_noise_gradient (
    float2 { u * 0.025f + 0.55f * gm.x, y * 0.040f + 4.1f });
  float3 r0 = smooth_ridge (g0);
  float y_bed = y + u * 0.11f + 15.0f * (gm.x - 0.5f) + 8.5f * (g0.x - 0.5f);
  float f1 = 1.0f - gpu_smoothstep (4.0f, 22.0f, footprint);
  float3 g1 = { 0.5f, 0.0f, 0.0f };
  if (f1 > 0.01f)
    g1 = value_noise_gradient (float2 { u * 0.095f, y_bed * 0.20f });
  float3 r1 = smooth_ridge (g1);
  float phase = y_bed * 0.36f + 3.8f * g1.x;
  float dbed = gpu_cos (phase) + 0.55f * gpu_cos (2.0f * phase);
  float f2 = 1.0f - gpu_smoothstep (0.55f, 3.4f, footprint);
  float3 g2 = { 0.5f, 0.0f, 0.0f };
  if (f2 > 0.01f)
    g2 = value_noise_gradient (
      float2 { u * 0.38f + 0.70f * g1.x, y_bed * 0.56f + 11.3f });
  float3 r2 = smooth_ridge (g2);
  float f3 = 1.0f - gpu_smoothstep (0.08f, 0.55f, footprint);
  float3 g3 = { 0.5f, 0.0f, 0.0f };
  if (f3 > 0.01f)
    g3 = value_noise_gradient (float2 { u * 2.1f, y_bed * 2.6f });
  float3 r3 = smooth_ridge (g3);
  float dh_u = rm.y * 0.38f * fm + r0.y * 0.42f * f0 + r1.y * 0.32f * f1 +
               dbed * (0.02f + g1.y * 0.06f) * f1 + r2.y * 0.30f * f2 +
               r3.y * 0.22f * f3;
  float dh_y = rm.z * 0.34f * fm + r0.z * 0.44f * f0 + r1.z * 0.36f * f1 +
               dbed * 0.14f * f1 + r2.z * 0.26f * f2 + r3.z * 0.22f * f3;
  float tone = 0.50f + 0.28f * (gm.x - 0.5f) * fm + 0.28f * (g0.x - 0.5f) * f0 +
               0.26f * (g1.x - 0.5f) * f1 + 0.11f * gpu_sin (phase) * f1 +
               0.16f * (g2.x - 0.5f) * f2 + 0.14f * (g3.x - 0.5f) * f3;
  float cleftm = mix (1.0f, gpu_smoothstep (0.04f, 0.58f, rm.x), fm);
  float cleft0 = mix (1.0f, gpu_smoothstep (0.05f, 0.55f, r0.x), f0);
  float cleft1 = mix (1.0f, gpu_smoothstep (0.05f, 0.48f, r1.x), f1);
  float cleft2 = mix (1.0f, gpu_smoothstep (0.04f, 0.38f, r2.x), f2);
  float under =
    mix (1.0f, 1.0f - 0.30f * gpu_smoothstep (0.1f, 1.1f, dbed), f1);
  float ao = mix (0.56f, 1.0f, cleftm) * mix (0.54f, 1.0f, cleft0) *
             mix (0.64f, 1.0f, cleft1) * mix (0.56f, 1.0f, cleft2) * under;
  return {
    dh_u, dh_y, gpu_clamp (tone, 0.0f, 1.0f), gpu_clamp (ao, 0.28f, 1.0f)
  };
}

inline RockDetail triplanar_rock_detail (const float3& world,
                                         const float3& normal,
                                         float footprint) {
  float wx = normal.x * normal.x;
  float wz = normal.z * normal.z;
  float sum = gpu_max (wx + wz, 0.0001f);
  float bx = wx / sum;
  float bz = wz / sum;
  float4 px = { 0.0f, 0.0f, 0.5f, 1.0f };
  float4 pz = px;
  if (bx > 0.02f)
    px = wall_rock_plane (world.z, world.y, footprint);
  if (bz > 0.02f)
    pz = wall_rock_plane (world.x + 17.3f, world.y + 3.7f, footprint);
  float3 dn = { -bz * pz.x, -(bx * px.y + bz * pz.y), -bx * px.x };
  float tone = bx * px.z + bz * pz.z;
  float ao = bx * px.w + bz * pz.w;
  float ledge = 0.56f * gpu_smoothstep (-0.14f, 0.44f, dn.y) +
                0.44f * gpu_smoothstep (0.84f, 0.40f, ao);
  return { dn, tone, ao, gpu_clamp (ledge, 0.0f, 1.0f) };
}

inline float ledge_snow (float snow_raw,
                         float rise_here,
                         const float3& normal,
                         const RockDetail& rock_hit) {
  float snow = snow_raw;
  if (normal.y < 0.95f) {
    float climate = gpu_smoothstep (0.65f, 0.80f, rise_here);
    float zone = gpu_max (gpu_smoothstep (0.02f, 0.15f, snow_raw), climate) *
                 gpu_smoothstep (0.95f, 0.72f, normal.y);
    float shift = (rock_hit.ledge - 0.48f) * 0.82f * zone;
    float cover = gpu_smoothstep (0.36f, 0.64f, snow_raw + shift);
    snow = mix (snow_raw, cover, zone);
  }
  return snow;
}

// Replace stretched vegetation on sheer faces, retaining the colour of
// the local rock. Then strip or deposit snow on its shelves.
inline float3 ledge_albedo (const float3& raw,
                            const float3& normal,
                            const RockDetail& rock_hit,
                            float snow_raw,
                            float snow_share,
                            float snow_added) {
  float3 albedo = raw;
  if (normal.y < 0.80f || snow_share != snow_raw) {
    float cliff = gpu_smoothstep (0.68f, 0.44f, normal.y);
    float green = gpu_smoothstep (0.02f, 0.14f, raw.y - raw.x * 1.06f);
    float luma = 0.30f * raw.x + 0.59f * raw.y + 0.11f * raw.z;
    float3 clean = mix (raw,
                        float3 { 0.92f, 0.91f, 0.94f } *
                          gpu_clamp (luma * 0.88f, 0.24f, 0.54f),
                        cliff * green);
    float warmth = gpu_clamp ((clean.x - clean.z) * 3.0f, 0.0f, 1.0f);
    float band = gpu_clamp (luma / 0.42f, 0.72f, 1.48f);
    float3 hue = mix (mix (float3 { 0.26f, 0.27f, 0.30f },
                           float3 { 0.52f, 0.50f, 0.47f },
                           rock_hit.tone),
                      mix (float3 { 0.44f, 0.41f, 0.36f },
                           float3 { 0.64f, 0.60f, 0.53f },
                           rock_hit.tone),
                      0.75f * warmth);
    float3 rock = hue * mix (0.82f, 1.10f, band - 0.40f);
    float replace = gpu_smoothstep (0.80f, 0.48f, normal.y) *
                    (1.0f - 0.85f * snow_raw) * 0.98f;
    float3 exposed = mix (clean, rock, replace);
    float3 tint =
      mix (float3 { 0.89f, 0.94f, 1.0f },
           float3 { 0.995f, 0.998f, 1.0f },
           gpu_clamp (0.48f + 0.38f * (rock_hit.ledge - 0.5f), 0.0f, 1.0f));
    float stripped = gpu_max (snow_raw - snow_share, 0.0f);
    albedo = mix (mix (exposed, rock, gpu_clamp (stripped * 1.7f, 0.0f, 1.0f)),
                  tint,
                  gpu_clamp (snow_added * 1.7f, 0.0f, 1.0f));
  }
  return albedo;
}

inline float crystal_glint (const float2& space,
                            float pixel,
                            const float3& normal,
                            const float3& halfway) {
  float2 cell = gpu_floor (space);
  float2 jitter = { wind_hash (cell),
                    wind_hash (cell + float2 { 23.0f, 41.0f }) };
  float2 offset = gpu_fract (space) - (0.25f + jitter * 0.50f);
  float width = gpu_min (0.14f, 0.045f + 0.45f * pixel);
  float distance = gpu_abs (offset.x) + gpu_abs (offset.y);
  float spot = 1.0f - gpu_smoothstep (0.0f, width, distance);
  float2 tilt = 2.0f * jitter - 1.0f;
  float3 facet = normalize (normal * gpu_max (0.08f, 1.0f - dot (tilt, tilt)) +
                            float3 { tilt.x, 0.0f, tilt.y });
  return spot * (0.0064f / (width * width)) *
         (1.0f - gpu_smoothstep (0.14f, 0.42f, pixel)) *
         gpu_smoothstep (0.94f, 0.997f, dot (facet, halfway));
}

inline float rock_glint (const float2& xz,
                         float footprint,
                         const float3& normal,
                         const float3& sun,
                         const float3& to_eye,
                         float direct,
                         float overcast) {
  float spark = direct * (1.0f - overcast) *
                gpu_smoothstep (0.05f, 0.35f, dot (normal, sun));
  float glint = 0.0f;
  if (spark > 0.02f && footprint < 0.055f)
    glint = spark * 0.18f *
            crystal_glint (
              xz * 34.0f, footprint * 34.0f, normal, normalize (sun + to_eye));
  return glint;
}
