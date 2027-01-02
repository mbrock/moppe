#pragma once

#include "grass_medium.hh"
#include "ground_detail.hh"
#include "shadow_noise.hh"

struct GroundSurface {
  float3 albedo; // Display space; the caller decodes it.
  float2 powder; // Snow share and windward drift slope.
  float relief, rough;
  float substrate; // Ash -1, soil 0, granite +1.
  float2 extra_slope;
  float cobble_mask;
};

inline float shore_metres (float lane) {
  return (lane * 2.0f - 1.0f) * 8.0f;
}

// A material boundary is never narrower than one pixel of its field.
inline float ground_band (float value, float threshold) {
  float width = gpu_max (gpu_fwidth (value), 0.04f);
  return gpu_smoothstep (threshold - width, threshold + width, value);
}

inline float stone_tone (float stone) {
  return gpu_clamp ((stone - 0.4f) / 0.6f, 0.0f, 1.0f);
}

// Signed distances to two families of joints and how open they are.
inline float4 granite_joints (
  const float2& xz, float patch, float drift, float fleck, float grain) {
  float a = dot (xz, float2 { 0.1786f, 0.0646f }) + 0.35f * patch +
            0.012f * (grain - 0.5f);
  float b = dot (xz, float2 { -0.039f, 0.1236f }) + 0.45f * drift +
            0.082f * fleck + 0.009f * (grain - 0.5f);
  float2 side = (gpu_fract (float2 { a, b }) - 0.5f) * float2 { 5.26f, 7.72f };
  return { side.x,
           side.y,
           gpu_smoothstep (0.35f, 0.60f, fleck),
           gpu_smoothstep (0.45f, 0.70f, patch) };
}

// The same two octaves as the sward's ling_profile. The soil only needs
// the height, not the slope that turns the stems.
inline float ground_ling_crown (const float2& xz) {
  float2 p = { dot (xz, float2 { 0.8f, -0.6f }),
               dot (xz, float2 { 0.6f, 0.8f }) };
  float a = value_noise_gradient (xz * 1.24f).x;
  float b = value_noise_gradient (p * 3.18f).x;
  return 0.82f * a + 0.34f * b - 0.08f;
}

inline float3 ling_colour (float bloom, float fleck, float grain) {
  float3 foliage =
    mix (float3 { 0.19f, 0.21f, 0.11f }, float3 { 0.29f, 0.22f, 0.14f }, grain);
  float3 faded = mix (float3 { 0.39f, 0.26f, 0.34f },
                      float3 { 0.38f, 0.25f, 0.22f },
                      gpu_smoothstep (0.50f, 0.90f, fleck));
  float3 flowers = mix (
    faded,
    float3 { 0.50f, 0.46f, 0.44f },
    0.7f * gpu_smoothstep (0.55f, 0.95f, 1.0f - bloom + 0.4f * (grain - 0.5f)));
  return mix (foliage,
              flowers,
              mix (0.30f, 0.60f, bloom) * gpu_smoothstep (0.35f, 0.65f, grain));
}

inline float3 pavement_sward (float soil, float moisture) {
  float depth =
    gpu_smoothstep (0.51f, 0.90f, soil + 0.43f * (moisture - 0.24f));
  return mix (
    float3 { 0.565f, 0.465f, 0.254f }, float3 { 0.295f, 0.36f, 0.147f }, depth);
}

inline float exposed_granite (float rock, float pocket, float up) {
  return rock * (1.0f - 0.92f * gpu_smoothstep (0.80f, 0.958f, up) *
                          gpu_smoothstep (0.46f, 0.81f, pocket));
}

inline float3 turf_colour (float lush, float grazed) {
  return mix (mix (float3 { 0.49f, 0.43f, 0.27f },
                   float3 { 0.345f, 0.375f, 0.195f },
                   lush),
              float3 { 0.47f, 0.44f, 0.26f },
              0.5f * grazed);
}

inline float3 burn_colour (float patch, float fleck, float grain) {
  float ash = gpu_smoothstep (
    0.47f, 0.69f, 0.56f * fleck + 0.27f * grain + 0.17f * patch);
  float3 coal = mix (
    float3 { 0.223f, 0.196f, 0.172f }, float3 { 0.345f, 0.29f, 0.238f }, patch);
  return mix (coal, float3 { 0.46f, 0.43f, 0.40f }, ash);
}

// Unlike plant placement, the ground includes lee shelter and local drift.
inline float snow_coverage (float winter,
                            const float3& normal,
                            float rise,
                            float support,
                            float shelter,
                            float drift,
                            float edge) {
  float lee = -0.80f * normal.z + 0.60f * normal.x;
  float wander = 0.10f * (drift - 0.5f);
  float reach =
    gpu_max (winter,
             gpu_smoothstep (
               0.63f, 0.79f, rise + 0.06f * lee + 0.13f * shelter + wander) *
               gpu_smoothstep (0.55f, 0.78f, support));
  return gpu_smoothstep (0.29f, 0.68f, reach + 0.52f * edge);
}

inline float2 snow_tone (const float3& world, float patch, float fleck) {
  float phase = 1.35f * world.x + 0.48f * world.z + 6.0f * patch + 0.8f * fleck;
  float tone =
    0.48f + 0.26f * patch + 0.14f * gpu_sin (phase) + 0.12f * (fleck - 0.5f);
  return { gpu_clamp (tone, 0.0f, 1.0f), 0.045f * gpu_cos (phase) };
}

// Land: moisture, erosion, deposition, forest cover. Floor: shore, snow
// support, trail, home base. Stand: canopy closure and fallen birch leaves.
inline GroundSurface ground_surface (float winter,
                                     const float3& world,
                                     const float3& normal,
                                     const float4& land,
                                     const float4& floor,
                                     float rise,
                                     float above_sea,
                                     const float2& stand,
                                     const float4& plants,
                                     const float4& more,
                                     const float4& scars,
                                     const float4& bedrock,
                                     const float4& micro,
                                     const float4& meso,
                                     const float4& macro,
                                     const float4& region) {
  float2 xz = swizzle (world, 0, 2);
  float up = normal.y;
  float moisture = land.x;
  float grain = micro.x;
  float fleck = meso.x;
  float patch = macro.x;
  float drift = region.x;
  // Break boundaries at every scale, from across a valley to a step away.
  float edge =
    0.45f * (patch - 0.5f) + 0.35f * (fleck - 0.5f) + 0.20f * (grain - 0.5f);
  float mottle = (0.92f + 0.16f * fleck) *
                 mix (0.94f, 1.06f, gpu_smoothstep (0.28f, 0.72f, grain)) *
                 (0.91f + 0.18f * patch);
  float shore = shore_metres (floor.x);
  float sunk = gpu_smoothstep (0.0f, 0.5f, -shore);

  // A bed of cobbles shows the whole mosaic; stony soil only the palest
  // cell in five.
  float pebble = micro.w;
  float block = meso.w;
  float pebble_tone = stone_tone (pebble);
  float3 pebble_hue = mix (mix (float3 { 0.31f, 0.29f, 0.26f },
                                float3 { 0.52f, 0.46f, 0.38f },
                                gpu_smoothstep (0.0f, 0.55f, pebble_tone)),
                           float3 { 0.66f, 0.61f, 0.52f },
                           gpu_smoothstep (0.45f, 1.0f, pebble_tone));
  float3 cobbles = mix (float3 { 0.20f, 0.19f, 0.18f },
                        pebble_hue * mix (0.90f, 1.08f, grain),
                        stone_face (pebble));
  float pebbled =
    stone_face (pebble) * gpu_smoothstep (0.74f, 0.80f, pebble_tone);
  float3 pale_pebble = mix (float3 { 0.47f, 0.46f, 0.45f },
                            float3 { 0.66f, 0.64f, 0.58f },
                            gpu_smoothstep (0.80f, 1.0f, pebble_tone));
  float sprig = 1.0f - gpu_smoothstep (0.17f, 0.27f, grain);
  float flagged =
    stone_face (block) * gpu_smoothstep (0.76f, 0.82f, stone_tone (block));
  float3 flagstone = mix (float3 { 0.43f, 0.43f, 0.44f },
                          float3 { 0.58f, 0.56f, 0.52f },
                          gpu_smoothstep (0.82f, 1.0f, stone_tone (block)));

  // Turf and the competing field layers, each a frayed patch over the last.
  float lush = gpu_clamp (gpu_smoothstep (0.08f, 0.62f, moisture) +
                            0.55f * (patch - 0.5f) + 0.35f * (drift - 0.5f),
                          0.0f,
                          1.0f);
  float3 turf = turf_colour (lush, scars.y);
  float lichen_share = plants.x;
  float heather_share = plants.y;
  float bilberry_share = plants.z;
  float sphagnum_share = plants.w;
  float dwarf_share = more.x;
  float sedge_share = more.y;
  float alvar_share = more.z;
  float rock_share = bedrock.x;
  float fen_share = bedrock.y;
  float shrub = 0.45f * patch + 0.25f * drift + 0.22f * fleck + 0.08f * grain;
  float3 heath_mix =
    heath_colour (shrub, moisture, gpu_max (gpu_fwidth (shrub), 0.04f));

  // Old ling cushions open up at the crown; young ones flower latest.
  float ling_crown = 0.5f;
  if (heather_share > 0.19f)
    ling_crown = ground_ling_crown (xz);
  float ling_old = value_noise (xz * 0.065f + float2 { 31.7f, 5.3f });
  float ling_young = 1.0f - gpu_smoothstep (0.25f, 0.40f, ling_old);
  float ling_cushion = gpu_smoothstep (0.30f, 0.75f, ling_crown) *
                       (1.0f - 0.85f * gpu_smoothstep (0.70f, 0.85f, ling_old) *
                                 gpu_smoothstep (0.80f, 0.93f, ling_crown));
  float ling_cover = ground_band (ling_cushion, 0.30f);
  float3 ling_gap = mix (mix (mix (float3 { 0.15f, 0.11f, 0.08f },
                                   float3 { 0.12f, 0.16f, 0.08f },
                                   gpu_smoothstep (0.45f, 0.55f, grain)),
                              float3 { 0.44f, 0.14f, 0.10f },
                              gpu_smoothstep (0.55f, 0.70f, fleck)),
                         float3 { 0.74f, 0.73f, 0.60f },
                         gpu_smoothstep (0.90f, 0.96f, fleck + 0.3f * grain));
  float bloom = gpu_clamp (1.0f - gpu_smoothstep (0.45f, 0.90f, rise) +
                             0.5f * (drift - 0.5f),
                           0.0f,
                           1.0f);
  float3 ling =
    mix (ling_gap,
         ling_colour (
           gpu_clamp (bloom + 0.5f * ling_young, 0.0f, 1.0f), fleck, grain),
         mix (0.55f, 1.0f, ling_cover));
  float3 heather =
    mix (heath_mix, ling, 0.85f * gpu_smoothstep (0.20f, 0.50f, heather_share));

  // Ruska: bilberry goes crimson and dwarf birch gold, the higher the sooner.
  float turned = gpu_smoothstep (0.28f, 0.68f, rise + 0.25f * (drift - 0.5f));
  float3 bilberry = mix (
    mix (float3 { 0.32f, 0.37f, 0.18f },
         float3 { 0.42f, 0.30f, 0.15f },
         0.6f * turned),
    mix (float3 { 0.50f, 0.15f, 0.11f }, float3 { 0.36f, 0.10f, 0.10f }, grain),
    turned * gpu_smoothstep (0.35f, 0.65f, fleck) *
      gpu_smoothstep (0.25f, 0.55f, grain));
  float3 dwarf_birch = mix (mix (float3 { 0.42f, 0.48f, 0.18f },
                                 float3 { 0.78f, 0.56f, 0.18f },
                                 turned),
                            float3 { 0.66f, 0.30f, 0.12f },
                            turned * gpu_smoothstep (0.55f, 0.85f, patch));

  // Pale reindeer lichen, worn through to humus in the hollows.
  float pocket = pavement_soil (xz, moisture, patch, drift, up);
  float hollow = gpu_smoothstep (0.69f, 0.88f, pocket);
  float lichen_cover = ground_band (lichen_share + 0.5f * edge, 0.30f);
  float tuft = 0.64f * fleck + 0.22f * grain + 0.14f * patch - 0.21f * hollow;
  float tips = gpu_smoothstep (0.30f, 0.54f, tuft);
  float rim_lichen = gpu_smoothstep (0.27f, 0.38f, tuft) *
                     (1.0f - gpu_smoothstep (0.39f, 0.51f, tuft));
  float3 under =
    mix (float3 { 0.48f, 0.405f, 0.292f },
         float3 { 0.40f, 0.43f, 0.24f },
         gpu_smoothstep (0.32f, 0.74f, patch + 0.32f * (grain - 0.5f)));
  float3 lichen =
    mix (under,
         mix (float3 { 0.60f, 0.63f, 0.47f },
              float3 { 0.84f, 0.82f, 0.71f },
              gpu_smoothstep (0.30f, 0.70f, tuft + 0.12f * sprig)),
         tips) *
    (1.0f - 0.12f * rim_lichen);
  float3 sedge =
    mix (float3 { 0.62f, 0.60f, 0.30f }, float3 { 0.48f, 0.50f, 0.24f }, grain);

  // Sphagnum hummocks with black water standing between them.
  float hummock = 0.49f * fleck + 0.31f * grain + 0.20f * patch;
  float3 peat =
    mix (float3 { 0.398f, 0.367f, 0.32f },
         float3 { 0.51f, 0.466f, 0.383f },
         gpu_smoothstep (0.20f, 0.68f, grain + 0.20f * (patch - 0.5f)));
  float3 sphagnum = mix (mix (float3 { 0.346f, 0.403f, 0.212f },
                              float3 { 0.51f, 0.508f, 0.262f },
                              gpu_smoothstep (0.35f, 0.76f, grain)),
                         float3 { 0.50f, 0.405f, 0.245f },
                         ground_band (fleck + 0.55f * (patch - 0.5f), 0.70f));
  float bog_pool = gpu_smoothstep (0.76f, 0.96f, sphagnum_share) *
                   (1.0f - gpu_smoothstep (0.18f, 0.27f, hummock));
  float peat_mat = ground_band (hummock, 0.46f);
  float peat_rim = (1.0f - peat_mat) * gpu_smoothstep (0.37f, 0.46f, hummock);
  float3 bog = mix (mix (peat * (1.0f - 0.21f * peat_rim), sphagnum, peat_mat),
                    float3 { 0.16f, 0.135f, 0.115f },
                    bog_pool);

  // Limestone pavement. Measure the footprint before wrapping so the
  // phase seam stays invisible. Fade joints as a pixel spans a slab.
  float ka =
    dot (xz, float2 { 0.2948f, 0.1662f }) + 0.76f * patch + 0.12f * fleck;
  float kb = dot (xz, float2 { -0.0848f, 0.2266f }) + 0.84f * drift -
             0.49f * patch + 0.13f * fleck;
  float ka_signed = gpu_fract (ka) - 0.5f;
  float kb_signed = gpu_fract (kb) - 0.5f;
  float ka_dist = gpu_abs (ka_signed);
  float kb_dist = gpu_abs (kb_signed);
  float ka_size = gpu_max (gpu_abs (gpu_ddx (ka)), gpu_abs (gpu_ddy (ka)));
  float kb_size = gpu_max (gpu_abs (gpu_ddx (kb)), gpu_abs (gpu_ddy (kb)));
  float ka_open =
    gpu_smoothstep (0.41f, 0.72f, fleck + 0.32f * (drift - 0.5f)) *
    (1.0f - gpu_smoothstep (0.05f, 0.30f, ka_size));
  float kb_open =
    gpu_smoothstep (0.32f, 0.61f, patch + 0.57f * (0.5f - fleck)) *
    (1.0f - gpu_smoothstep (0.05f, 0.30f, kb_size));
  float alvar_grike =
    gpu_max ((1.0f - gpu_smoothstep (0.014f, 0.052f, ka_dist)) * ka_open,
             (1.0f - gpu_smoothstep (0.012f, 0.044f, kb_dist)) * kb_open);
  float alvar_grike_halo =
    gpu_max ((1.0f - gpu_smoothstep (0.030f, 0.095f, ka_dist)) * ka_open,
             (1.0f - gpu_smoothstep (0.024f, 0.082f, kb_dist)) * kb_open);
  float ka_bevel = (ka_signed >= 0.0f ? 1.0f : -1.0f) *
                   gpu_smoothstep (0.012f, 0.036f, ka_dist) *
                   (1.0f - gpu_smoothstep (0.036f, 0.080f, ka_dist)) * ka_open *
                   0.24f;
  float kb_bevel = (kb_signed >= 0.0f ? 1.0f : -1.0f) *
                   gpu_smoothstep (0.010f, 0.032f, kb_dist) *
                   (1.0f - gpu_smoothstep (0.032f, 0.072f, kb_dist)) * kb_open *
                   0.22f;
  float2 alvar_joint_raw =
    float2 { 0.87f, 0.49f } * ka_bevel + float2 { -0.35f, 0.94f } * kb_bevel;
  float3 alvar_slab_base =
    mix (float3 { 0.62f, 0.61f, 0.56f },
         float3 { 0.76f, 0.74f, 0.68f },
         gpu_smoothstep (
           0.22f, 0.78f, 0.55f * patch + 0.30f * drift + 0.15f * fleck)) *
    mix (0.92f, 1.06f, grain);
  float3 alvar_lichen =
    mix (mix (alvar_slab_base,
              float3 { 0.72f, 0.72f, 0.67f },
              0.45f * gpu_smoothstep (0.58f, 0.80f, fleck)),
         float3 { 0.65f, 0.57f, 0.34f },
         0.42f * gpu_smoothstep (0.82f, 0.94f, 0.65f * fleck + 0.35f * grain));

  // Soil gathers at the seams, with a dark line at the toe of the turf.
  float alvar_bed = pocket + 0.36f * (fleck - 0.5f) + 0.19f * (grain - 0.5f) +
                    0.095f * alvar_grike_halo - 0.06f * alvar_grike;
  float alvar_turf = ground_band (alvar_bed, 0.50f);
  float alvar_fringe = gpu_smoothstep (0.34f, 0.48f, alvar_bed) *
                       (1.0f - gpu_smoothstep (0.48f, 0.59f, alvar_bed));
  float dry_sward = gpu_smoothstep (
    0.38f, 0.76f, 0.62f * fleck + 0.38f * grain - 0.24f * alvar_grike_halo);
  float3 alvar_turf_col = pavement_sward (pocket, moisture) *
                          mix (0.87f, 1.14f, dry_sward) *
                          (1.0f - 0.18f * sprig);
  float3 grike_fill = mix (float3 { 0.245f, 0.218f, 0.16f },
                           alvar_turf_col,
                           gpu_smoothstep (0.35f, 0.70f, patch));
  float3 pavement = mix (alvar_lichen * (1.0f - 0.21f * alvar_grike_halo),
                         grike_fill,
                         0.94f * alvar_grike);
  float3 alvar =
    mix (pavement, alvar_turf_col, alvar_turf) * (1.0f - 0.20f * alvar_fringe);

  // Spring fen: vivid green moss and ochre runnels where iron settles out.
  float runnel =
    gpu_smoothstep (0.45f, 0.75f, fen_share) *
    gpu_smoothstep (0.50f, 0.65f, patch) *
    (1.0f - gpu_smoothstep (
              0.025f, 0.06f, gpu_abs (fleck + 0.5f * (patch - 0.5f) - 0.5f)));
  float3 fen = mix (mix (mix (float3 { 0.293f, 0.402f, 0.136f },
                              float3 { 0.436f, 0.511f, 0.177f },
                              gpu_smoothstep (0.3f, 0.7f, grain)),
                         float3 { 0.50f, 0.54f, 0.22f },
                         0.5f * gpu_smoothstep (0.55f, 0.85f, patch)),
                    mix (float3 { 0.16f, 0.15f, 0.10f },
                         float3 { 0.56f, 0.32f, 0.11f },
                         gpu_smoothstep (0.55f, 0.85f, patch)),
                    0.6f * runnel);
  float bog_cover = ground_band (sphagnum_share + 0.5f * edge, 0.30f);
  float alvar_cover = ground_band (alvar_share + 0.5f * edge, 0.30f);
  float bilberry_cover = ground_band (bilberry_share + 0.5f * edge, 0.30f);
  float3 field_cover =
    mix (turf, sedge, ground_band (sedge_share + 0.5f * edge, 0.30f));
  field_cover = mix (
    field_cover, heather, ground_band (heather_share + 0.5f * edge, 0.30f));
  field_cover = mix (
    field_cover, dwarf_birch, ground_band (dwarf_share + 0.5f * edge, 0.30f));
  field_cover = mix (field_cover, bilberry, bilberry_cover);
  field_cover = mix (field_cover, lichen, lichen_cover);
  field_cover = mix (field_cover, bog, bog_cover);
  field_cover = mix (field_cover, alvar, alvar_cover);
  float fen_cover = ground_band (fen_share + 0.5f * edge, 0.26f);
  float3 field_layer = mix (field_cover, fen, fen_cover);

  // Fireweed in openings, its white seed blowing from split pods.
  float3 fireweed = mix (
    mix (float3 { 0.36f, 0.22f, 0.16f }, float3 { 0.51f, 0.30f, 0.19f }, grain),
    float3 { 0.80f, 0.78f, 0.74f },
    0.7f * gpu_smoothstep (0.76f, 0.92f, fleck));
  float3 opened = mix (field_layer,
                       fireweed,
                       gpu_smoothstep (0.10f, 0.54f, scars.x + 0.30f * edge) *
                         mix (0.55f, 1.0f, sprig));
  float fell = gpu_clamp (heather_share + dwarf_share, 0.0f, 1.0f);

  // Higher still, plants give out on frost-shattered ground.
  float3 scree =
    mix (mix (float3 { 0.45f, 0.42f, 0.37f }, pale_pebble, pebbled),
         flagstone,
         flagged);
  float barren = ground_band (
    gpu_smoothstep (0.62f, 0.92f, rise) + 0.9f * edge + 0.25f * land.y, 0.55f);
  float3 upland = mix (opened, scree, barren);

  // A raised mat over the ochre soil. In open turf the same hollows
  // that break up the mat become paths of exposed earth.
  float mat =
    0.54f * fleck + 0.28f * grain + 0.18f * patch + 0.15f * (moisture - 0.42f);
  float lip = ground_band (mat, 0.43f);
  float rim = (1.0f - lip) * gpu_smoothstep (0.32f, 0.43f, mat);
  float3 humus =
    mix (float3 { 0.372f, 0.32f, 0.25f },
         float3 { 0.53f, 0.459f, 0.366f },
         gpu_smoothstep (0.22f, 0.66f, patch + 0.30f * (grain - 0.5f)));
  float3 moss =
    mix (float3 { 0.30f, 0.325f, 0.15f },
         float3 { 0.47f, 0.465f, 0.21f },
         gpu_smoothstep (0.37f, 0.77f, grain + 0.36f * (fleck - 0.5f)));
  float3 litter = mix (humus * (1.0f - 0.22f * rim), moss, lip);
  float litter_cover = ground_band (stand.x + 0.42f * edge, 0.56f);
  float worn = (1.0f - gpu_smoothstep (0.25f, 0.38f, mat)) *
               (1.0f - gpu_smoothstep (0.08f,
                                       0.48f,
                                       fell + barren + fen_cover + alvar_cover +
                                         sphagnum_share + lichen_share));
  float3 forest_floor =
    mix (mix (upland, humus, 0.82f * worn), litter, litter_cover);

  // Cache the wash of colour under birches, not the individual leaves.
  float leaves_cover = ground_band (stand.y + 0.60f * edge, 0.24f);
  float3 leaves = mix (forest_floor,
                       mix (float3 { 0.62f, 0.485f, 0.27f },
                            float3 { 0.51f, 0.35f, 0.20f },
                            grain),
                       0.64f * leaves_cover);
  float burn = ground_band (scars.z + 0.54f * edge, 0.55f);
  float3 charred = mix (leaves, burn_colour (patch, fleck, grain), burn);
  float3 understory =
    mix (charred, bilberry, 0.8f * bilberry_cover * stand.x * (1.0f - burn));

  // Erosion strips the slope, leaving bare soil and the odd stone.
  float shedding = 1.0f - gpu_smoothstep (0.80f, 0.92f, up);
  float3 dirt = mix (float3 { 0.39f, 0.32f, 0.25f }, pale_pebble, pebbled);
  float3 soil = mix (
    understory, dirt, ground_band (land.y * shedding + 0.7f * edge, 0.45f));

  // Pink-grey granite scoured bare by ice, split by dark joints. Their
  // shoulders hold moss; lichen tarnishes the soil-collecting pockets.
  float3 granite =
    mix (float3 { 0.463f, 0.426f, 0.398f },
         float3 { 0.635f, 0.555f, 0.508f },
         gpu_smoothstep (0.20f, 0.80f, patch + 0.22f * (drift - 0.5f)));
  float4 crack = granite_joints (xz, patch, drift, fleck, grain);
  float2 width = gpu_abs (swizzle (crack, 0, 1));
  float opened_joint =
    gpu_max ((1.0f - gpu_smoothstep (0.008f, 0.055f, width.x)) * crack.z,
             (1.0f - gpu_smoothstep (0.012f, 0.062f, width.y)) * crack.w);
  float joint_halo =
    gpu_max ((1.0f - gpu_smoothstep (0.02f, 0.14f, width.x)) * crack.z,
             (1.0f - gpu_smoothstep (0.03f, 0.16f, width.y)) * crack.w);
  float joint_moss =
    joint_halo * gpu_smoothstep (0.56f, 0.75f, fleck + 0.26f * grain);
  float crust = gpu_smoothstep (
    0.47f, 0.70f, pocket + 0.25f * (fleck - 0.5f) + 0.13f * (grain - 0.5f));
  float3 tarnish = mix (float3 { 0.374f, 0.353f, 0.263f },
                        float3 { 0.497f, 0.517f, 0.395f },
                        gpu_smoothstep (0.33f, 0.72f, fleck));
  float3 weathered = mix (granite, tarnish, 0.59f * crust);
  float3 lip_rock =
    mix (weathered, float3 { 0.30f, 0.315f, 0.15f }, 0.45f * joint_moss);
  float3 jointed = mix (lip_rock * (1.0f - 0.20f * joint_halo),
                        float3 { 0.21f, 0.195f, 0.15f },
                        0.48f * opened_joint);
  float bare_rock = ground_band (exposed_granite (rock_share, pocket, up) +
                                   0.50f * edge - 0.12f * (mat - 0.50f),
                                 0.45f);
  float3 scoured = mix (soil, jointed, bare_rock);
  float channel = 1.0f - gpu_smoothstep (2.0f, 6.0f, gpu_abs (shore));
  float channel_cobbles = ground_band (land.z * channel + 0.7f * edge, 0.50f);
  float3 gravel = mix (scoured, cobbles, channel_cobbles);

  // Sand along the sea and where water laid fine sediment, warm loam and
  // moss on low stream banks, and silt in the deep.
  float level = gpu_smoothstep (0.74f, 0.90f, up);
  float strand = gpu_max (
    sunk,
    level *
      gpu_max (1.0f - gpu_smoothstep (1.4f, 3.4f, shore + 3.0f * edge),
               1.0f - gpu_smoothstep (0.9f, 2.4f, above_sea + 2.0f * edge)));
  float3 sand = mix (float3 { 0.74f, 0.67f, 0.50f },
                     float3 { 0.80f, 0.75f, 0.60f },
                     fleck) *
                mix (0.84f, 1.0f, gpu_smoothstep (0.25f, 0.45f, grain));
  float sand_bed = ground_band (
    land.z + 0.5f * edge + (1.0f - gpu_smoothstep (1.0f, 3.0f, above_sea)),
    0.42f);
  float3 bank_earth =
    mix (float3 { 0.36f, 0.28f, 0.20f },
         float3 { 0.22f, 0.29f, 0.13f },
         gpu_smoothstep (0.38f, 0.72f, fleck + 0.35f * moisture));
  float bank_height = shore + 0.92f * edge;
  float bank_margin = (1.0f - sunk) *
                      gpu_smoothstep (-0.05f, 1.18f, bank_height) *
                      (1.0f - gpu_smoothstep (2.3f, 3.6f, bank_height));
  float3 beach = mix (mix (cobbles, bank_earth, 0.78f * bank_margin),
                      mix (sand, pale_pebble, 0.7f * pebbled),
                      sand_bed);
  float3 bed = mix (beach,
                    float3 { 0.33f, 0.30f, 0.23f },
                    gpu_smoothstep (2.0f, 7.0f, 2.0f * edge - shore));
  float strand_band = ground_band (strand, 0.5f);
  float3 shoreline = mix (gravel, bed, strand_band);

  // Project fractures on (x+z, y) so the wall of a canyon doesn't stretch
  // the planar ground detail vertically.
  float cliff = 1.0f - gpu_smoothstep (0.60f, 0.80f, up + 0.14f * edge);
  float2 wall_uv = { (world.x + world.z) * 0.085f, world.y * 0.14f };
  float wall_broad = value_noise (wall_uv);
  float wall_crag = value_noise (wall_uv * float2 { 3.1f, 2.7f });
  float wall_crack =
    1.0f - gpu_smoothstep (
             0.03f,
             0.14f,
             gpu_abs (value_noise (wall_uv * float2 { 2.2f, 0.9f }) - 0.5f));
  float gneiss_tone =
    0.45f * wall_broad + 0.30f * wall_crag + 0.15f * patch + 0.10f * grain;
  float foliation = gpu_sin (world.y * 0.22f + world.x * 0.09f +
                             4.0f * wall_broad + 3.0f * drift);
  float3 gneiss_cliff =
    mix (mix (float3 { 0.30f, 0.30f, 0.33f },
              float3 { 0.51f, 0.49f, 0.45f },
              gpu_smoothstep (0.20f, 0.85f, gneiss_tone)) *
           (0.90f + 0.09f * foliation + 0.16f * (wall_crag - 0.5f)),
         float3 { 0.15f, 0.14f, 0.14f },
         gpu_max (0.55f * opened_joint, 0.48f * wall_crack));
  float bed_phase = world.y * 0.34f + 4.5f * drift + 2.5f * patch;
  float bed_fine = world.y * 0.95f + 6.0f * patch + 3.5f * drift;
  float bed_tone = 0.65f * gpu_sin (bed_phase) + 0.35f * gpu_sin (bed_fine);
  float bed_seam =
    1.0f - gpu_smoothstep (0.02f,
                           0.11f,
                           gpu_abs (gpu_fract (world.y * 0.18f + 0.65f * drift +
                                               0.30f * patch) -
                                    0.5f));
  float3 limestone_base =
    mix (float3 { 0.54f, 0.52f, 0.47f },
         float3 { 0.67f, 0.64f, 0.57f },
         gpu_smoothstep (-1.0f,
                         1.0f,
                         0.45f * bed_tone + 0.8f * (patch - 0.5f) +
                           0.4f * (drift - 0.5f))) *
    (0.93f + 0.14f * (grain - 0.5f)) * (1.0f - 0.14f * bed_seam);
  float3 limestone_cliff =
    mix (limestone_base, float3 { 0.34f, 0.32f, 0.29f }, 0.45f * opened_joint);
  float3 cliff_rock = mix (gneiss_cliff, limestone_cliff, more.w);
  // Chalk and desert are disjoint. Their common part marks glacier ice.
  float tongue = gpu_min (bedrock.z, bedrock.w);
  float chalk = gpu_smoothstep (.42f, .58f, bedrock.z - tongue + .70f * edge) *
                (1.f - gpu_smoothstep (.76f, .87f, up + .15f * edge));
  float3 white = float3 { .96f, .93f, .84f } * (1.f - .14f * bed_seam) *
                 (1.f - .31f * opened_joint) * (.87f + .13f * patch);
  float3 headland = mix (mix (shoreline, cliff_rock, cliff), white, chalk);
  float desert = gpu_smoothstep (.38f, .62f, bedrock.w - tongue + .72f * edge);
  float3 dune_sand = mix (float3 { .66f, .46f, .29f },
                          float3 { .91f, .77f, .55f },
                          .78f * drift + .22f * patch);
  float3 dune = mix (dune_sand,
                     pale_pebble * float3 { .78f, .69f, .59f },
                     gpu_smoothstep (.49f, .72f, patch + .27f * edge) *
                       gpu_smoothstep (.28f, .73f, fleck));
  float3 red_bed = mix (float3 { .48f, .32f, .23f },
                        float3 { .74f, .52f, .36f },
                        gpu_smoothstep (-.7f, .8f, bed_tone)) *
                   (1.f - .25f * bed_seam) * (1.f - .19f * opened_joint);
  float mesa = gpu_max (
    cliff,
    (1.f - gpu_smoothstep (.9f, 1.f, up)) *
      gpu_smoothstep (.4f, .58f, rock_share + .55f * edge - .35f * land.z));
  float3 rocky = mix (headland, mix (dune, red_bed, mesa), desert);

  float trail_w = ground_band (floor.z + 0.12f * edge, 0.87f);
  float3 trail_earth = mix (mix (float3 { 0.44f, 0.34f, 0.22f },
                                 float3 { 0.35f, 0.26f, 0.17f },
                                 gpu_smoothstep (0.25f, 0.75f, fleck)),
                            pale_pebble * float3 { 1.04f, 0.96f, 0.82f },
                            0.45f * pebbled);
  float3 trodden = mix (rocky, trail_earth, trail_w);

  // Crowns intercept snow. Break through to last year's litter in low
  // woods, leaving deeper pockets in gaps and lee hollows.
  float frozen_shore = gpu_max (winter, gpu_smoothstep (0.56f, 0.68f, rise));
  float snow_sunk =
    mix (sunk, gpu_smoothstep (0.35f, 1.10f, -shore), frozen_shore);
  float woods = winter * (1.0f - gpu_smoothstep (0.20f, 0.57f, rise)) *
                gpu_smoothstep (0.02f, 0.39f, gpu_max (stand.x, land.w));
  float opening = gpu_smoothstep (-0.06f,
                                  0.05f,
                                  edge + 0.22f * (drift - 0.5f) +
                                    0.08f * woods - 0.10f * land.z);
  float margin = tongue + .6f * edge;
  float outlet =
    gpu_smoothstep (.02f, .23f, tongue) * gpu_smoothstep (.04f, .27f, margin);
  float glaze = gpu_smoothstep (.33f, .63f, margin);
  // Tension opens transverse cracks on the steep ice. The two lips tip
  // in opposite directions; a sheltered pocket keeps its powder.
  float fold = dot (xz, float2 { .112f, .021f }) + 2.4f * drift + .68f * patch +
               .16f * fleck;
  float vein = gpu_sin (fold);
  float strain = gpu_smoothstep (.25f, .69f, patch + .9f * (1.f - up));
  float split = (1.f - gpu_smoothstep (.04f, .31f, gpu_abs (vein))) * strain;
  float3 flour = mix (float3 { .24f, .58f, .69f },
                      float3 { .73f, .88f, .91f },
                      gpu_smoothstep (.24f, .84f, drift + .18f * edge));
  float3 blue = mix (flour, float3 { .046f, .21f, .32f }, split);
  float rime =
    (1.f - split) * gpu_smoothstep (.49f,
                                    .88f,
                                    .66f * patch + .34f * fleck + .22f * edge +
                                      .32f * (up - 1.f));
  float3 ice_bed = mix (gneiss_cliff * (.58f + .6f * block),
                        mix (blue, float3 { .91f, .94f, .94f }, rime),
                        glaze);
  float snow =
    snow_coverage (winter, normal, rise, floor.y, land.z, drift, edge) *
    (1.f - outlet * (1.f - gpu_smoothstep (880.f, 1210.f, above_sea))) *
    (1.0f - gpu_smoothstep (0.0f, 0.55f, woods) * opening) * (1.0f - cliff) *
    (1.0f - snow_sunk) * (1.0f - ground_band (floor.z, 0.80f));
  float2 wind_snow = snow_tone (world, patch, fleck);
  float3 winter_bed =
    mix (trodden,
         mix (0.74f * humus, litter, 0.32f),
         woods * (1.0f - gpu_max (gpu_max (cliff, trail_w), burn)));
  float3 snowy = mix (mix (winter_bed, ice_bed, outlet),
                      mix (float3 { 0.90f, 0.95f, 1.0f },
                           float3 { 0.995f, 0.998f, 1.0f },
                           wind_snow.x),
                      snow);

  // A wet line only where liquid water laps the bank. Frozen alpine tarns
  // meet clean snowbanks instead of muddy wet gravel.
  float swash = (1.0f - gpu_smoothstep (-0.08f, 1.12f, bank_height)) *
                gpu_max (sunk, gpu_smoothstep (0.42f, 0.62f, up)) *
                (1.0f - frozen_shore);
  float stony = gpu_max (cliff, barren * (1.0f - snow));
  float cobble_cover =
    gpu_max (channel_cobbles, strand_band * (1.0f - sand_bed)) *
    (1.0f - cliff) * (1.0f - snow);
  float sand_ripple_w =
    gpu_max (strand_band * sand_bed, desert * (1.f - mesa)) * (1.0f - cliff) *
    (1.0f - snow);
  float ripple_ph = 16.0f * dot (xz, float2 { 0.78f, 0.62f }) + 2.5f * fleck;
  float2 sand_ripple_slope =
    float2 { 0.78f, 0.62f } * gpu_cos (ripple_ph) * 0.055f * sand_ripple_w;

  // Only bare limestone gets grike bevels, never the plants or soil above.
  float alvar_exposed = alvar_cover * (1.0f - alvar_turf) * (1.0f - fen_cover) *
                        (1.0f - barren) * (1.0f - litter_cover) *
                        (1.0f - leaves_cover) * (1.0f - bare_rock) *
                        (1.0f - strand_band) * (1.0f - cliff) * (1.0f - snow);
  float2 alvar_joint_slope = alvar_joint_raw * alvar_exposed;
  float smooth = gpu_max (snow, sand_ripple_w);
  float cushion = gpu_max (litter_cover, bog_cover) * (1.0f - leaves_cover) *
                  (1.0f - burn) * (1.0f - bare_rock) * (1.0f - bog_pool);
  float cushion_edge = gpu_smoothstep (0.30f, 0.46f, hummock) *
                       (1.0f - gpu_smoothstep (0.46f, 0.61f, hummock));
  float granite_rough = mix (0.62f, 0.91f, gpu_max (joint_moss, opened_joint));
  float exposed = (1.0f - trail_w) * (1.0f - cliff) * (1.0f - strand_band) *
                  (1.0f - channel_cobbles) * (1.0f - snow);
  float tuft_edge = lichen_cover * (1.0f - litter_cover) *
                    (1.0f - alvar_cover) * (1.0f - bare_rock) *
                    (1.0f - leaves_cover) * (1.0f - burn) * (1.0f - barren) *
                    (1.0f - fen_cover) * (1.0f - bog_cover) *
                    gpu_smoothstep (0.32f, 0.43f, tuft) *
                    (1.0f - gpu_smoothstep (0.45f, 0.56f, tuft));
  float2 mat_slope = (0.06f * detail_slope (meso, float2 { 263.0f, 129.0f }) +
                      0.14f * detail_slope (micro, float2 { 1851.0f, 0.0f })) *
                     exposed * gpu_max (tuft_edge, cushion_edge * cushion);

  float3 albedo = mix (snowy, snowy * float3 { 0.62f, 0.60f, 0.56f }, swash) *
                  mix (mottle, 1.0f, gpu_max (0.65f * smooth, 0.98f * snow));
  float2 powder = { snow, snow * wind_snow.y };
  float relief = 0.15f + 0.06f * fell + 0.20f * stony + 0.16f * cobble_cover -
                 0.09f * smooth - 0.04f * alvar_exposed - 0.08f * bog_pool -
                 0.11f * bare_rock * exposed - 0.06f * fen_cover;
  float rough = mix (0.95f, 0.78f, stony);
  rough = mix (rough, 0.84f, alvar_exposed);
  rough = mix (rough, granite_rough, bare_rock);
  rough = mix (rough, 0.60f, snow);
  rough = mix (rough, 0.39f, swash);
  rough = mix (rough, 0.08f, bog_pool);
  rough = mix (rough,
               0.12f,
               gpu_max (runnel * fen_cover,
                        outlet * glaze * (1.f - snow) * (1.f - .68f * rime)));
  float substrate = exposed * mix (0.0f - burn, 1.0f, bare_rock);
  float ice_lip = outlet * glaze * (1.f - snow) * split * vein * gpu_cos (fold);
  float2 extra_slope = alvar_joint_slope + sand_ripple_slope + mat_slope +
                       float2 { 3.7f, .69f } * ice_lip;
  float cobble_mask = gpu_clamp (
    cobble_cover + 0.45f * barren * (1.0f - cliff) * (1.0f - snow), 0.0f, 1.0f);
  return { albedo, powder, relief, rough, substrate, extra_slope, cobble_mask };
}
