#include "plant_site.hh"

// Keep just the soil and osier lanes of read-grass-medium. Willows
// need actual turf, while inland scrub can also hold the lichen edge.
float2 shrub_medium (const float2& xz,
                     const float4& ground,
                     float up,
                     float rise,
                     float density,
                     float wet,
                     float canopy,
                     float leaves,
                     float pocket,
                     const float4& plants,
                     float alvar,
                     const float4& scars,
                     float rock,
                     float ling,
                     float snow,
                     float shore) {
  float smothered = 1.0f - 0.45f * gpu_clamp (leaves, 0.0f, 1.0f);
  float clump = 0.55f * value_noise (xz * 0.085f) +
                0.45f * value_noise (xz * 0.021f + float2 { 17.3f, 4.1f });
  float light = gpu_max (0.10f + 0.14f * gpu_smoothstep (0.15f, 0.55f, wet),
                         gpu_pow (1.0f - canopy, 2.8f));
  float damp = 0.75f + 0.25f * gpu_smoothstep (0.02f, 0.48f, wet);
  float standable = gpu_smoothstep (0.52f, 0.78f, up);
  float cleared = (1.0f - gpu_smoothstep (0.80f, 0.86f, ground.z)) *
                  (1.0f - gpu_clamp (ground.w * 1.6f, 0.0f, 1.0f));
  float variation = 0.88f + 0.24f * gpu_smoothstep (0.18f, 0.72f, clump);
  float alpine = 1.0f - gpu_smoothstep (0.50f, 0.67f, rise);
  float riparian =
    gpu_smoothstep (0.35f, 1.15f, shore) *
    (1.0f - gpu_smoothstep (2.0f, 4.6f, shore + 1.4f * (clump - 0.5f))) *
    standable * cleared * alpine * (1.0f - snow);
  float ashore =
    gpu_max (gpu_smoothstep (1.0f, 2.4f, shore + 1.6f * (clump - 0.5f)),
             0.88f * riparian);
  float exposure = rock * (1.0f - 0.92f * gpu_smoothstep (0.80f, 0.958f, up) *
                                    gpu_smoothstep (0.46f, 0.81f, pocket));
  float soil = (1.0f - gpu_smoothstep (0.30f, 0.48f, exposure)) *
               (1.0f - gpu_smoothstep (0.39f, 0.57f, scars.z));
  float rooted = smothered * light * damp * standable * cleared * variation *
                 alpine * (1.0f - snow) * ashore;
  float cover = gpu_clamp (rooted * density, 0.0f, 1.0f);
  float sward = gpu_smoothstep (0.49f, 0.68f, pocket);
  float mat = gpu_smoothstep (0.15f, 0.45f, plants.x);
  float lichen = mat * (1.0f - 0.65f * gpu_smoothstep (0.69f, 0.88f, pocket));
  float holds =
    standable * cleared * alpine * (1.0f - snow) * ashore *
    (1.0f - 0.85f * lichen) *
    (1.0f - 0.60f * gpu_smoothstep (0.15f, 0.45f, plants.w)) *
    placement_mix (1.0f, sward, gpu_smoothstep (0.15f, 0.45f, alvar));
  float edge = placement_mix (0.25f, 0.60f, clump);
  float turf = gpu_smoothstep (edge - 0.05f, edge + 0.05f, holds) *
               placement_mix (0.38f, 1.0f, cover) * (1.0f - 0.36f * mat);
  float haven = turf * soil * cleared * alpine * (1.0f - snow) *
                (1.0f - gpu_smoothstep (0.045f, 0.31f, canopy)) *
                (1.0f - gpu_smoothstep (0.13f, 0.46f, scars.y)) *
                (1.0f - gpu_smoothstep (0.11f, 0.58f, ground.z)) *
                (1.0f - gpu_smoothstep (0.04f, 0.21f, ground.w)) *
                (1.0f - gpu_smoothstep (0.10f, 0.45f, scars.x)) *
                (1.0f - ling) * gpu_smoothstep (0.78f, 0.95f, up) *
                (density >= 0.001f ? 1.0f : 0.0f);
  float osier = 0.0f;
  if (haven > 0.085f)
    osier = haven * willow_stool (xz, wet, clump);
  return { soil * (1.0f - 0.36f * lichen), osier };
}

float sea_buckthorn_bed (const float2& xz,
                         float above,
                         float shore,
                         const float3& n,
                         float wet,
                         float canopy,
                         float soil,
                         float sediment) {
  float strand = gpu_smoothstep (0.16f, 0.72f, above) *
                 (1.0f - gpu_smoothstep (2.8f, 5.0f, above)) *
                 gpu_smoothstep (0.45f, 1.5f, shore) *
                 (1.0f - gpu_smoothstep (4.0f, 7.9f, shore));
  float sand = gpu_max (gpu_smoothstep (0.18f, 0.55f, sediment),
                        1.0f - gpu_smoothstep (1.0f, 3.0f, above));
  float open = (1.0f - gpu_smoothstep (0.08f, 0.36f, canopy)) *
               gpu_smoothstep (-0.52f, -0.04f, n.z);
  float colony = gpu_smoothstep (0.52f,
                                 0.73f,
                                 0.75f * value_noise (xz * 0.09f) +
                                   0.25f * value_noise (xz * 0.48f));
  return strand * open * colony * soil * (0.54f + 0.46f * sand) *
         gpu_smoothstep (0.78f, 0.94f, n.y) *
         (1.0f - gpu_smoothstep (0.53f, 0.83f, wet));
}

float3 shrub_beds (const float2& xz,
                   const float3& n,
                   float wet,
                   float canopy,
                   float heather,
                   float rise,
                   float soil) {
  float sun = gpu_smoothstep (-0.42f, 0.06f, n.z);
  float roots = soil * gpu_smoothstep (0.70f, 0.94f, n.y);
  float lowland = 1.0f - gpu_smoothstep (0.23f, 0.47f, rise);
  float light = 1.0f - gpu_smoothstep (0.12f, 0.51f, canopy);
  float fresh = gpu_smoothstep (0.06f, 0.24f, wet) *
                (1.0f - gpu_smoothstep (0.43f, 0.69f, wet)) * (1.0f - heather);
  float juniper = light * (1.0f - gpu_smoothstep (0.25f, 0.49f, wet)) *
                  (0.28f + 0.72f * heather) *
                  (1.0f - gpu_smoothstep (0.47f, 0.70f, rise)) *
                  gpu_smoothstep (0.58f, 0.81f, value_noise (xz * 0.11f));
  float hazel =
    lowland * fresh * gpu_smoothstep (0.09f, 0.33f, canopy) *
    (1.0f - gpu_smoothstep (0.62f, 0.87f, canopy)) *
    gpu_smoothstep (
      0.56f, 0.79f, value_noise (xz * 0.15f + float2 { 7.3f, 12.0f }));
  float rose =
    lowland * fresh * light * sun *
    gpu_smoothstep (
      0.64f, 0.87f, value_noise (xz * 0.22f + float2 { 31.0f, 8.5f }));
  return roots * float3 { juniper, hazel, rose };
}

void shrub_seed_compute (Invocation<64> lane,
                         Uniform<Frame, 0> frame,
                         Uniform<Grass, 1> grass,
                         RWStorage<float, 2> sites,
                         Texture2D<16> heights,
                         Texture2D<17> normals,
                         Texture2D<19> detail,
                         Texture2D<20> more_plants,
                         Texture2D<21> plants,
                         Texture2D<22> landscape,
                         Texture2D<23> ground,
                         Texture2D<25> closure,
                         Texture2D<26> litter,
                         Texture2D<27> scars,
                         Texture2D<28> bedrock,
                         Sampler<49> linear_repeat) {
  float4 window = grass.value.window;
  if (lane.x < unsigned (window.z) * unsigned (window.w)) {
    ShrubCell id = shrub_cell (window, lane.x);
    float4 lattice = grass.value.lattice;
    float4 habitat = grass.value.habitat;
    float2 centre = (id.cell + 0.5f) * habitat.z;
    // A cached site must not depend on which fine tiles were resident.
    float2 grid = centre * swizzle (lattice, 0, 1);
    float2 extent = { lattice.w, lattice.w };
    float2 cell = gpu_floor (grid);
    float h = bilinear_height (heights,
                               wrap_grid (cell, extent),
                               wrap_grid (cell + 1.0f, extent),
                               gpu_fract (grid)) *
              lattice.z;
    float2 field = field_uv (centre, lattice);
    float2 uv = field + 0.5f / lattice.w;
    float4 land = gpu_sample_level (landscape, linear_repeat, uv, 0.0f);
    float4 flr = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
    float above = h - frame.value.relief.x;
    float rise = terrain_rise (h, frame.value.relief);
    float snow = gpu_smoothstep (0.63f, 0.79f, rise + 0.13f * land.z) *
                 gpu_smoothstep (0.55f, 0.78f, flr.y);
    float shore = (flr.x * 2.0f - 1.0f) * 8.0f;
    float margin = (1.0f - snow) * (habitat.y >= 0.001f ? 1.0f : 0.0f) *
                   (1.0f - gpu_smoothstep (0.41f, 0.94f, flr.z)) *
                   (1.0f - gpu_smoothstep (0.16f, 0.58f, flr.w));
    float3 g = normalize (normal_at (normals, linear_repeat, uv));
    float4 stand = grass.value.stand_field;
    float2 forest = centre * swizzle (stand, 1, 2);
    float cover = gpu_sample_level (closure, linear_repeat, forest, 0.0f).x;
    float leaves = gpu_sample_level (litter, linear_repeat, forest, 0.0f).x;
    float wet = gpu_clamp (land.x, 0.0f, 1.0f);
    float canopy =
      gpu_clamp (placement_mix (land.w, cover, stand.x), 0.0f, 1.0f);
    float span = lattice.w / lattice.x;
    float2 heath = field * gpu_max (1.0f, gpu_floor (span / 5000.0f + 0.5f));
    float2 tile = { 0.0f, 0.0f };
    float drift = sample_bed (
      detail, linear_repeat, turn_uv (heath, 6.0f, 4.0f), tile, 0.0f);
    float patch = sample_bed (
      detail, linear_repeat, turn_uv (heath, 40.0f, 21.0f), tile, 0.0f);
    float pocket = pavement_soil (centre, wet, patch, drift, g.y);
    float4 herbs = gpu_sample_level (plants, linear_repeat, uv, 0.0f);
    float alvar = gpu_sample_level (more_plants, linear_repeat, uv, 0.0f).z;
    float rock = gpu_sample_level (bedrock, linear_repeat, uv, 0.0f).x;
    float ling = gpu_smoothstep (0.15f, 0.45f, herbs.y);
    float2 medium =
      shrub_medium (centre,
                    flr,
                    g.y,
                    rise,
                    habitat.y,
                    wet,
                    canopy,
                    leaves * stand.x,
                    pocket,
                    herbs,
                    alvar,
                    gpu_sample_level (scars, linear_repeat, uv, 0.0f),
                    rock,
                    ling,
                    snow,
                    shore);
    float soil = medium.x;
    float osier = medium.y;
    bool stool = osier > 0.085f &&
                 plant_hash (id.x, id.z, 12u) < gpu_min (0.97f, osier * 1.82f);
    float strand =
      margin *
      sea_buckthorn_bed (centre, above, shore, g, wet, canopy, soil, land.z);
    bool thorn = plant_hash (id.x, id.z, 13u) < 0.52f * strand;
    float3 scrub = shrub_beds (centre, g, wet, canopy, ling, rise, soil) *
                   float3 { 0.13f, 0.065f, 0.095f } * margin *
                   gpu_smoothstep (0.40f, 1.20f, shore);
    bool thicket = id.pick < dot (scrub, float3 { 1.0f, 1.0f, 1.0f });
    float inland =
      id.pick < scrub.x ? 20.0f : (id.pick < scrub.x + scrub.y ? 21.0f : 22.0f);
    float kind = thorn ? 19.0f : (thicket ? inland : 18.0f);
    float vigor = plant_hash (id.x, id.z, 4u);
    float growth = thorn ? 0.66f + 0.73f * vigor
                   : thicket
                     ? 0.62f + 0.66f * vigor
                     : 0.56f + 0.72f * osier + 0.26f * wet + 0.51f * vigor;
    // Empty cells must also overwrite the previous turn of the torus.
    gpu_store (sites,
               id.address,
               thorn || thicket || stool ? kind + growth * 0.25f : 0.0f);
  }
}
