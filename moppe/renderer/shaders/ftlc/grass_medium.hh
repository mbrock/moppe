#pragma once

#include "plant_site.hh"

// Near a channel, measure along the bank relative to the slope of the
// water itself instead of interpolating a saturated shore distance.
template <unsigned Sheet>
float local_shore (const Texture2D<16>& heights,
                   const Texture2D<Sheet>& water,
                   float lane,
                   const float2& grid,
                   float height,
                   const float3& normal,
                   const float2& extent,
                   const float4& scale) {
  float approx = (lane * 2.0f - 1.0f) * 8.0f;
  float gate = 1.0f - gpu_smoothstep (5.0f, 8.0f, approx);
  float rim = lane;
  if (gate > 0.001f && scale.w >= 0.0f) {
    float2 cell = gpu_floor (grid);
    float2 f = gpu_fract (grid);
    float4 s = sheet_corners (water, cell, extent);
    float level = scale.y * sheet_level (s, f);
    float2 slope = { placement_mix (s.y - s.x, s.w - s.z, f.y),
                     placement_mix (s.z - s.x, s.w - s.y, f.x) };
    float2 delta = scale.y * slope / swizzle (scale, 0, 2) +
                   swizzle (normal, 0, 2) / gpu_max (0.25f, normal.y);
    float distance = (height - level) / gpu_sqrt (0.018f + dot (delta, delta));
    float metres =
      wet_cell (heights, s, cell, extent) ? distance : gpu_max (1.4f, approx);
    rim = placement_mix (
      lane, gpu_clamp (0.5f + 0.0625f * metres, 0.0f, 1.0f), gate);
  }
  return rim;
}

float3 read_heath (const Texture2D<19>& detail,
                   const Sampler<49>& repeat,
                   const float2& field,
                   const float4& lattice) {
  float span = lattice.w / lattice.x;
  float2 uv = field * gpu_max (1.0f, gpu_floor (span / 5000.0f + 0.5f));
  float2 tile = { 0.0f, 0.0f };
  float drift =
    sample_bed (detail, repeat, turn_uv (uv, 6.0f, 4.0f), tile, 0.0f);
  float patch =
    sample_bed (detail, repeat, turn_uv (uv, 40.0f, 21.0f), tile, 0.0f);
  float plant = 0.45f * patch + 0.25f * drift + 0.22f * 0.5f + 0.08f * 0.5f;
  return { plant, drift, patch };
}

float3 heath_colour (float plant, float moisture, float width) {
  float damp = plant + 0.20f * (moisture - 0.5f);
  float3 straw = mix (float3 { 0.41f, 0.42f, 0.23f },
                      float3 { 0.51f, 0.45f, 0.27f },
                      gpu_smoothstep (0.42f - width, 0.42f + width, plant));
  float3 birch = mix (straw,
                      float3 { 0.45f, 0.33f, 0.22f },
                      gpu_smoothstep (0.55f - width, 0.55f + width, plant));
  return mix (birch,
              float3 { 0.36f, 0.26f, 0.23f },
              gpu_smoothstep (0.65f - width, 0.65f + width, damp));
}

struct GrassMedium {
  float leaf_area, moisture, forest_cover, riparian, canopy_height, clump;
  float3 blade_tint;
  float heather, fern, bank, fireweed, osier, sod;
};

GrassMedium read_grass_medium (const float2& xz,
                               const float4& land,
                               const float4& ground,
                               float up,
                               float rise,
                               float density,
                               const float2& stand,
                               const float3& heath,
                               const float4& plants,
                               const float4& more,
                               const float4& scars,
                               const float4& bedrock) {
  float wet = gpu_clamp (land.x, 0.0f, 1.0f);
  float canopy = gpu_clamp (stand.x, 0.0f, 1.0f);
  float leaves = gpu_clamp (stand.y, 0.0f, 1.0f);
  float smothered = 1.0f - 0.45f * leaves;
  float clump = 0.55f * value_noise (xz * 0.085f) +
                0.45f * value_noise (xz * 0.021f + float2 { 17.3f, 4.1f });
  float light = gpu_max (0.10f + 0.14f * gpu_smoothstep (0.15f, 0.55f, wet),
                         gpu_pow (1.0f - canopy, 2.8f));
  float damp = 0.75f + 0.25f * gpu_smoothstep (0.02f, 0.48f, wet);
  float standable = gpu_smoothstep (0.52f, 0.78f, up);
  float cleared = (1.0f - gpu_smoothstep (0.80f, 0.86f, ground.z)) *
                  (1.0f - gpu_clamp (ground.w * 1.6f, 0.0f, 1.0f));
  float variation = 0.88f + 0.24f * gpu_smoothstep (0.18f, 0.72f, clump);
  float snow = snow_reach (rise, ground.y, land.z);
  float alpine = 1.0f - gpu_smoothstep (0.50f, 0.67f, rise);
  float shore = (ground.x * 2.0f - 1.0f) * 8.0f;
  float riparian =
    gpu_smoothstep (0.35f, 1.15f, shore) *
    (1.0f - gpu_smoothstep (2.0f, 4.6f, shore + 1.4f * (clump - 0.5f))) *
    standable * cleared * alpine * (1.0f - snow);
  float ashore =
    gpu_max (gpu_smoothstep (1.0f, 2.4f, shore + 1.6f * (clump - 0.5f)),
             0.88f * riparian);
  float pocket = pavement_soil (xz, wet, heath.z, heath.y, up);
  float exposure =
    bedrock.x * (1.0f - 0.92f * gpu_smoothstep (0.80f, 0.958f, up) *
                          gpu_smoothstep (0.46f, 0.81f, pocket));
  float soil = (1.0f - gpu_smoothstep (0.30f, 0.48f, exposure)) *
               (1.0f - bedrock.w) *
               (1.0f - gpu_smoothstep (0.39f, 0.57f, scars.z));
  float rooted = smothered * light * damp * standable * cleared * variation *
                 alpine * (1.0f - snow) * ashore;
  float cover = gpu_clamp (rooted * density, 0.0f, 1.0f);
  float enabled = density >= 0.001f ? 1.0f : 0.0f;

  // Shade and water thin a turf. Whether it closes at all depends on
  // the competing mats, the soil pockets and a clump-dependent edge.
  float alvar = gpu_smoothstep (0.15f, 0.45f, more.z);
  float sward = gpu_smoothstep (0.49f, 0.68f, pocket);
  float mat = gpu_smoothstep (0.15f, 0.45f, plants.x);
  float lichen = mat * (1.0f - 0.65f * gpu_smoothstep (0.69f, 0.88f, pocket));
  float holds = standable * cleared * alpine * (1.0f - snow) * ashore *
                (1.0f - 0.85f * lichen) *
                (1.0f - 0.60f * gpu_smoothstep (0.15f, 0.45f, plants.w)) *
                placement_mix (1.0f, sward, alvar);
  float fen = gpu_smoothstep (0.12f, 0.45f, bedrock.y);
  float fireweed = gpu_smoothstep (0.10f, 0.45f, scars.x);
  float shrubs = gpu_smoothstep (0.15f, 0.45f, plants.y + more.x);
  float turned = gpu_smoothstep (0.45f, 0.80f, rise + 0.2f * (heath.y - 0.5f));
  float ling = gpu_smoothstep (0.15f, 0.45f, plants.y);
  float ferns =
    gpu_max (gpu_smoothstep (0.12f, 0.44f, canopy), 0.92f * riparian) *
    gpu_smoothstep (0.12f, 0.40f, wet) * (1.0f - ling) *
    (1.0f - 0.78f * fireweed) * standable * cleared * (1.0f - snow) * alpine *
    ashore * soil * enabled;
  float footfall = (1.0f - 0.63f * gpu_smoothstep (0.78f, 0.98f, ground.z)) *
                   (1.0f - gpu_smoothstep (0.17f, 0.69f, ground.w));
  float bank = standable * footfall * ashore * soil * alpine * (1.0f - snow) *
               (1.0f - ling) * (1.0f - fireweed) *
               (1.0f - gpu_smoothstep (0.59f, 0.94f, canopy)) * (1.0f - mat) *
               (1.0f - alvar) * enabled;
  float berry =
    gpu_smoothstep (0.12f, 0.74f, plants.z) *
    gpu_smoothstep (0.08f, 0.45f, gpu_max (canopy, 0.85f * land.w)) *
    gpu_smoothstep (0.69f, 0.92f, up) * cleared * alpine * ashore * soil *
    (1.0f - fireweed) * (1.0f - snow) * (1.0f - ling) * enabled;
  float edge = placement_mix (0.25f, 0.60f, clump);
  float turf = gpu_smoothstep (edge - 0.05f, edge + 0.05f, holds) *
               placement_mix (0.38f, 1.0f, cover) * (1.0f - 0.36f * mat);
  float haven = turf * soil * cleared * alpine * (1.0f - snow) *
                (1.0f - gpu_smoothstep (0.045f, 0.31f, canopy)) *
                (1.0f - gpu_smoothstep (0.13f, 0.46f, scars.y)) *
                (1.0f - gpu_smoothstep (0.11f, 0.58f, ground.z)) *
                (1.0f - gpu_smoothstep (0.04f, 0.21f, ground.w)) *
                (1.0f - fireweed) * (1.0f - ling) *
                gpu_smoothstep (0.78f, 0.95f, up) * enabled;
  float osier = 0.0f;
  if (haven > 0.085f)
    osier = haven * willow_stool (xz, wet, clump);

  float high = standable * cleared * ashore *
               (1.0f - gpu_smoothstep (0.58f, 0.72f, rise)) *
               (1.0f - gpu_smoothstep (0.0f, 0.15f, snow));
  float leaf =
    soil * enabled *
    gpu_max (gpu_max (turf, 0.82f * riparian),
             0.95f * ling * gpu_smoothstep (edge - 0.05f, edge + 0.05f, high));
  // Loose turf on the lip is tested against the actual tread, not the
  // coarse trail lane that cleared the rest of the sward.
  float sod =
    standable * smothered * ashore * alpine * (1.0f - snow) *
    placement_mix (0.26f, 1.0f, soil * placement_mix (1.0f, sward, alvar)) *
    (1.0f - 0.46f * canopy) * (1.0f - gpu_smoothstep (0.17f, 0.69f, ground.w)) *
    (1.0f - gpu_smoothstep (0.39f, 0.57f, scars.z)) *
    gpu_clamp (density, 0.0f, 1.0f);
  float height =
    (1.0f - 0.51f * berry) * (1.0f - 0.57f * mat) * 0.42f *
    (0.72f + 0.22f * wet) * (0.88f + 0.12f * clump) * (1.0f - 0.55f * more.z) *
    (1.0f - 0.45f * shrubs) * (1.0f + 1.6f * fireweed) * (1.0f + 0.5f * fen) *
    (1.0f - 0.55f * scars.y) *
    placement_mix (0.36f, 1.0f, gpu_smoothstep (0.06f, 0.46f, cover));

  float3 lush = mix (float3 { 0.49f, 0.43f, 0.27f },
                     float3 { 0.345f, 0.375f, 0.195f },
                     gpu_smoothstep (0.08f, 0.62f, wet));
  float3 grazed = mix (lush, float3 { 0.47f, 0.44f, 0.26f }, 0.5f * scars.y);
  float3 tint = mix (grazed, float3 { 0.16f, 0.254f, 0.119f }, osier);
  float3 sedge = mix (
    tint, float3 { 0.56f, 0.58f, 0.26f }, gpu_smoothstep (0.1f, 0.4f, more.y));
  float depth = gpu_smoothstep (0.51f, 0.90f, pocket + 0.43f * (wet - 0.24f));
  float3 pavement = mix (
    float3 { 0.565f, 0.465f, 0.254f }, float3 { 0.295f, 0.36f, 0.147f }, depth);
  float3 base =
    mix (sedge, pavement * 1.12f, gpu_smoothstep (0.1f, 0.4f, more.z));
  float bloom = gpu_clamp (1.0f - gpu_smoothstep (0.45f, 0.90f, rise) +
                             0.5f * (heath.y - 0.5f),
                           0.0f,
                           1.0f);
  float3 spikes = mix (
    float3 { 0.47f, 0.42f, 0.38f }, float3 { 0.482f, 0.346f, 0.418f }, bloom);
  float3 heather =
    mix (heath_colour (heath.x, wet, 0.04f) * 0.92f, spikes, ling);
  float3 ruska = mix (heather,
                      float3 { 0.80f, 0.52f, 0.15f },
                      turned * gpu_smoothstep (0.1f, 0.4f, more.x));
  float3 straw = mix (
    mix (base, ruska, shrubs), float3 { 0.50f, 0.46f, 0.24f }, 0.6f * leaves);
  float3 burnt =
    mix (straw, float3 { 0.502f, 0.248f, 0.182f }, 0.81f * fireweed);
  float3 blade = mix (burnt, float3 { 0.36f, 0.478f, 0.156f }, 0.85f * fen);
  return { leaf, wet,   canopy, riparian, height, clump, blade,
           ling, ferns, bank,   fireweed, osier,  sod };
}
