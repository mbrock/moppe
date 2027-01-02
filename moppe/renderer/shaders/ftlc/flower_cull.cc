#include "plant_cull.hh"

float flag_cover (const float3& point, const Uniform<Weather, 8>& w) {
  float cover = 1.0f;
  if (w.value.rain.y > 0.5f) {
    float margin = flag_margin (swizzle (point, 0, 2), w);
    float distance = gpu_sqrt (dot (point, point));
    cover = gpu_max (gpu_smoothstep (16.0f, 22.0f, distance),
                     1.0f - gpu_smoothstep (-0.22f, 0.02f, margin));
  }
  return cover;
}

// Only the lanes of read-grass-medium that affect flowering and litter.
struct GrassMedium {
  float moisture, forest_cover, heather, leaf_area, soil, fireweed, berry;
};

GrassMedium flower_medium (const float2& xz,
                           const float4& land,
                           const float4& flr,
                           float up,
                           float rise,
                           float density,
                           const float2& stand,
                           float snow,
                           float shore,
                           float pocket,
                           const float4& plants,
                           float alvar,
                           const float4& scars,
                           float rock) {
  float wet = gpu_clamp (land.x, 0.0f, 1.0f);
  float canopy = gpu_clamp (stand.x, 0.0f, 1.0f);
  float smothered = 1.0f - 0.45f * gpu_clamp (stand.y, 0.0f, 1.0f);
  float clump = 0.55f * value_noise (xz * 0.085f) +
                0.45f * value_noise (xz * 0.021f + float2 { 17.3f, 4.1f });
  float light = gpu_max (0.10f + 0.14f * gpu_smoothstep (0.15f, 0.55f, wet),
                         gpu_pow (1.0f - canopy, 2.8f));
  float damp = 0.75f + 0.25f * gpu_smoothstep (0.02f, 0.48f, wet);
  float standable = gpu_smoothstep (0.52f, 0.78f, up);
  float cleared = (1.0f - gpu_smoothstep (0.80f, 0.86f, flr.z)) *
                  (1.0f - gpu_clamp (flr.w * 1.6f, 0.0f, 1.0f));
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
  float fireweed = gpu_smoothstep (0.10f, 0.45f, scars.x);
  float ling = gpu_smoothstep (0.15f, 0.45f, plants.y);
  float enabled = density >= 0.001f ? 1.0f : 0.0f;
  float berry =
    gpu_smoothstep (0.12f, 0.74f, plants.z) *
    gpu_smoothstep (0.08f, 0.45f, gpu_max (canopy, 0.85f * land.w)) *
    gpu_smoothstep (0.69f, 0.92f, up) * cleared * alpine * ashore * soil *
    (1.0f - fireweed) * (1.0f - snow) * (1.0f - ling) * enabled;
  float edge = placement_mix (0.25f, 0.60f, clump);
  float turf = gpu_smoothstep (edge - 0.05f, edge + 0.05f, holds) *
               placement_mix (0.38f, 1.0f, cover) * (1.0f - 0.36f * mat);
  float heath = standable * cleared * ashore *
                (1.0f - gpu_smoothstep (0.58f, 0.72f, rise)) *
                (1.0f - gpu_smoothstep (0.0f, 0.15f, snow));
  float area =
    soil * enabled *
    gpu_max (gpu_max (turf, 0.82f * riparian),
             0.95f * ling * gpu_smoothstep (edge - 0.05f, edge + 0.05f, heath));
  return { wet,      canopy, ling, area, soil * (1.0f - 0.36f * lichen),
           fireweed, berry };
}

struct FlowerDrift {
  float presence, diameter;
  unsigned species;
};

// Warp the 11 m lattice before choosing the species. A whole drift is
// oxeye daisies, buttercups, harebells or red campion, even at its edge.
FlowerDrift
flower_drift (const float2& xz, float wet, float canopy, float area) {
  float wander = value_noise (xz * 0.117f);
  float2 warped = xz + float2 { 7.9f, -6.1f } * (wander - 0.5f);
  float2 cell = gpu_floor (warped / 11.0f);
  unsigned x = lattice_index (cell.x);
  unsigned z = lattice_index (cell.y);
  float choice = plant_hash (x, z, 29u);
  float rich = plant_hash (x, z, 31u);
  float colony = gpu_smoothstep (placement_mix (0.62f, 0.28f, rich),
                                 placement_mix (0.81f, 0.49f, rich),
                                 value_noise (warped * 0.22f));
  float sky = 1.0f - gpu_smoothstep (0.20f, 0.68f, canopy);
  float damp = gpu_smoothstep (0.06f, 0.20f, wet) *
               (1.0f - gpu_smoothstep (0.82f, 0.99f, wet));
  float presence = colony * sky * damp * gpu_smoothstep (0.12f, 0.40f, area);
  float diameter = choice < 0.30f   ? 0.105f
                   : choice < 0.56f ? 0.058f
                   : choice < 0.80f ? 0.044f
                                    : 0.066f;
  unsigned species = choice < 0.30f   ? 0u
                     : choice < 0.56f ? 1u
                     : choice < 0.80f ? 2u
                                      : 3u;
  return { presence, diameter, species };
}

// The first three shoots compete for living ground. The last candidate
// is independent litter and may lie even on slopes too steep for roots.
struct FlowerPatch {
  float presence, bed, red_share, duff, leaves;
  float diameter;
  unsigned species;
};

FlowerPatch flower_patch (const float2& centre,
                          const float4& flr,
                          const GrassMedium& medium,
                          float litter,
                          float up,
                          float rise,
                          float snow,
                          float shore,
                          float density,
                          float cover) {
  float wet = medium.moisture;
  float canopy = medium.forest_cover;
  float heather = medium.heather;
  FlowerDrift drift =
    flower_drift (centre, wet, canopy, medium.leaf_area * (1.0f - heather));
  // Wood anemones take over from meadow species on moist woodland floors.
  float2 warp =
    centre + float2 { 5.3f, -4.7f } * (value_noise (centre * 0.14f) - 0.5f);
  float patch = gpu_smoothstep (0.52f, 0.78f, value_noise (warp * 0.28f));
  float shore_ok = gpu_smoothstep (0.40f, 1.20f, shore);
  float anemone = patch * medium.soil * gpu_smoothstep (0.16f, 0.42f, canopy) *
                  (1.0f - gpu_smoothstep (0.78f, 0.96f, canopy)) *
                  gpu_smoothstep (0.14f, 0.36f, wet) *
                  gpu_smoothstep (0.65f, 0.88f, up) * (1.0f - heather) *
                  (1.0f - snow) * shore_ok *
                  (1.0f - gpu_smoothstep (0.45f, 0.62f, rise));
  float meadow = drift.presence * (1.0f - heather);
  bool woodland = anemone > 0.14f && anemone > meadow * 1.15f;
  float presence = cover * (woodland ? anemone : meadow);
  float duff = cover * (density >= 0.001f ? 1.0f : 0.0f) * (1.0f - snow) *
               shore_ok * (1.0f - medium.fireweed) *
               gpu_smoothstep (0.78f, 0.95f, up) *
               gpu_smoothstep (0.07f, 0.52f, canopy) *
               (1.0f - gpu_smoothstep (0.41f, 0.94f, flr.z)) *
               (1.0f - gpu_smoothstep (0.16f, 0.58f, flr.w));
  float leaves = 0.75f * gpu_smoothstep (0.01f, 0.47f, litter);
  float bed = cover * medium.berry *
              gpu_smoothstep (0.27f, 0.63f, value_noise (warp * 0.47f));
  float red = gpu_smoothstep (
    0.44f, 0.81f, value_noise (centre * 0.27f) + 1.34f * (0.23f - wet));
  return { presence,
           bed,
           red,
           duff,
           leaves,
           woodland ? 0.071f : drift.diameter,
           woodland ? 4u : drift.species };
}

void write_shoot (RWStorage<float4, 2> instances,
                  RWStorage<unsigned, 3> arguments,
                  unsigned slice,
                  const float4& pose,
                  const float3& motion,
                  float hue,
                  float share) {
  // One reservation counter per slice follows 44 five-word draws. Count
  // the plant in the indirect draw only after its reservation succeeds.
  unsigned slot = gpu_atomic_add (arguments, 220u + slice, 1u);
  unsigned limit = slice >= 32u && slice < 39u ? 32768u : 8192u;
  if (slot < limit) {
    unsigned dst = (botanical_base (slice) + slot) * 2u;
    gpu_atomic_add (arguments, slice * 5u + 1u, 1u);
    gpu_store (instances, dst, pose);
    gpu_store (
      instances, dst + 1u, rgba (motion, pack_plant_fade (hue, share)));
  }
}

void flower_shoots (const FlowerPatch& patch,
                    const ShrubCell& id,
                    bool occupied,
                    float distance,
                    const float3& normal,
                    const Uniform<Frame, 0>& frame,
                    const Uniform<Grass, 1>& grass,
                    RWStorage<float4, 2> instances,
                    RWStorage<unsigned, 3> arguments,
                    const Uniform<Terrain, 4>& terrain,
                    Storage<float4, 5> road_segments,
                    Storage<unsigned, 6> road_index,
                    const Uniform<Weather, 8>& weather,
                    Storage<float4, 12> contacts,
                    Texture2D<16> heights,
                    Texture2D<18> fine_heights) {
  float3 eye = rgb (frame.value.camera_position);
  float tile = grass.value.window.w;
  float reach = grass.value.habitat.x;
  float focal = grass.value.habitat.w;
  float pixels = patch.diameter * focal / gpu_max (distance, 0.5f);
  float bush_px = 0.32f * focal / gpu_max (distance, 0.5f);
  float bush_keep = gpu_smoothstep (1.15f, 3.8f, bush_px);
  float fade = 1.0f - gpu_smoothstep (0.75f * reach, reach, distance);
  if (fade > 0.0f &&
      ((patch.duff > 0.02f && distance < 12.0f) || patch.bed > 0.02f ||
       (patch.presence > 0.08f && pixels > 0.25f))) {
    bool woodland = patch.species == 4u;
    float chance = patch.presence * (woodland ? 0.95f : 1.34f);
    float debris = patch.duff * (0.24f + patch.leaves) *
                   (1.0f - gpu_smoothstep (6.0f, 12.0f, distance));
    unsigned limit = debris > 0.0f ? 4u : 3u;
    for (unsigned i = occupied ? 1u : 0u; i < limit; ++i) {
      unsigned x = id.x + i * 374761393u;
      unsigned z = id.z + i * 668265263u;
      bool fallen = i == 3u;
      bool bush = plant_hash (x, z, 9u) < patch.bed;
      float vigor = plant_hash (x, z, 4u);
      float growth =
        fallen ? 0.48f + 1.12f * vigor
               : (bush ? 0.92f : (woodland ? 0.78f : 0.96f)) + 0.52f * vigor;
      float px = pixels * growth;
      float keep =
        fade * (bush ? bush_keep : gpu_smoothstep (0.36f, 1.02f, px));
      float pick = plant_hash (x, z, 7u);
      float rank = 0.80f * pick;
      float share = gpu_smoothstep (rank, rank + 0.20f, keep);
      bool flower = patch.presence > 0.08f && plant_hash (x, z, 1u) < chance;
      if (fallen ? pick < debris : (bush || flower) && share > 0.0f) {
        float lod = plant_hash (x, z, 8u);
        bool fine = px > 4.1f + 3.2f * lod && distance < 25.0f - 9.0f * lod;
        bool red = plant_hash (x, z, 10u) < patch.red_share;
        bool close =
          bush_px > 36.0f + 32.0f * lod && distance < 2.8f + 2.1f * lod;
        bool twig = (0.24f + patch.leaves) * plant_hash (x, z, 11u) < 0.14f;
        unsigned kind = red ? 17u : 16u;
        float fold =
          fallen || !bush
            ? 0.0f
            : gpu_max (gpu_smoothstep (
                         7.0f + 2.0f * lod, 13.0f + 3.0f * lod, distance),
                       1.0f - gpu_smoothstep (4.0f, 10.0f, bush_px));
        unsigned live =
          bush ? kind + (close ? 0u : 7u) : patch.species + (fine ? 0u : 5u);
        unsigned slice = fallen ? (twig ? 30u : 31u) : live;
        float2 jitter = { plant_hash (x, z, 2u), plant_hash (x, z, 3u) };
        float2 xz = id.cell * tile + (0.1f + jitter * 0.8f) * tile;
        float3 plane = survey_plane (xz,
                                     swizzle (eye, 0, 2),
                                     terrain,
                                     road_segments,
                                     road_index,
                                     heights,
                                     fine_heights);
        float3 root = { xz.x, plane.x, xz.y };
        float2 grade = swizzle (plane, 1, 2);
        float hold = gpu_smoothstep (
          0.63f, 0.78f, 1.0f / gpu_sqrt (1.0f + dot (grade, grade)));
        float3 d = root - eye;
        bool grows = fallen || hold > plant_hash (x, z, 29u);
        if (grows &&
            contact_cover (contacts, d) * flag_cover (d, weather) > 0.5f) {
          float yaw = 6.2831853f * plant_hash (x, z, 5u);
          float2 wind =
            fallen ? grade
                   : float2 { shoot_wind (
                                xz, frame.value.camera_position.w, normal.x),
                              shoot_wind (xz, frame.value.relief.z, normal.z) };
          float hue = plant_hash (x, z, 6u);
          float4 pose = rgba (root, growth);
          float3 motion = { yaw, wind.x, wind.y };
          // Opposite sides of the same coverage mask during the handoff.
          if (fold < 1.0f)
            write_shoot (instances,
                         arguments,
                         slice,
                         pose,
                         motion,
                         hue,
                         fallen ? 1.0f : share * (1.0f - fold));
          if (fold > 0.0f)
            write_shoot (instances,
                         arguments,
                         kind - 16u + 32u,
                         pose,
                         motion,
                         hue,
                         fold < 1.0f ? fold - 1.0f : share);
        }
      }
    }
  }
}

void flower_cull_compute (Invocation<64> lane,
                          Uniform<Frame, 0> frame,
                          Uniform<Grass, 1> grass,
                          RWStorage<float4, 2> instances,
                          RWStorage<unsigned, 3> arguments,
                          Uniform<Terrain, 4> terrain,
                          Storage<float4, 5> road_segments,
                          Storage<unsigned, 6> road_index,
                          Storage<float, 7> sites,
                          Uniform<Weather, 8> weather,
                          Storage<float4, 12> contacts,
                          Texture2D<16> heights,
                          Texture2D<17> normals,
                          Texture2D<18> fine_heights,
                          Texture2D<19> detail,
                          Texture2D<20> more_plants,
                          Texture2D<21> plants,
                          Texture2D<22> landscape,
                          Texture2D<23> ground,
                          Texture2D<25> closure,
                          Texture2D<26> litter,
                          Texture2D<27> scars,
                          Texture2D<28> bedrock,
                          Texture2D<30> water_levels,
                          Sampler<49> linear_repeat) {
  float4 window = grass.value.window;
  unsigned side = unsigned (window.z);
  if (lane.x < side * side) {
    ShrubCell id = shrub_cell (window, lane.x);
    float2 centre = (id.cell + 0.5f) * window.w;
    float3 eye = rgb (frame.value.camera_position);
    float2 across = centre - swizzle (eye, 0, 2);
    float horizontal = gpu_sqrt (dot (across, across));
    float4 habitat = grass.value.habitat;
    if (horizontal < habitat.x) {
      float4 lattice = grass.value.lattice;
      float2 grid = centre * swizzle (lattice, 0, 1);
      float h = ground_height_between (heights,
                                       fine_heights,
                                       grid,
                                       float2 { lattice.w, lattice.w },
                                       terrain.value.fine_window,
                                       terrain.value.fine_mask) *
                lattice.z;
      float3 delta = float3 { centre.x, h + 0.25f, centre.y } - eye;
      float4 clip = frame.value.view_proj * rgba (delta, 1.0f);
      float radius = 0.85f * window.w + 3.2f;
      if (plant_in_view (clip, radius, grass.value.interaction)) {
        float2 field = field_uv (centre, lattice);
        float2 uv = field + 0.5f / lattice.w;
        float3 normal = normalize (normal_at (normals, linear_repeat, uv));
        float4 land = gpu_sample_level (landscape, linear_repeat, uv, 0.0f);
        float4 flr = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
        float rise = terrain_rise (h, frame.value.relief);
        float snow = gpu_smoothstep (0.63f, 0.79f, rise + 0.13f * land.z) *
                     gpu_smoothstep (0.55f, 0.78f, flr.y);
        float shore = (flr.x * 2.0f - 1.0f) * 8.0f;
        float4 stand_field = grass.value.stand_field;
        float2 forest = centre * swizzle (stand_field, 1, 2);
        float canopy =
          gpu_sample_level (closure, linear_repeat, forest, 0.0f).x;
        float leaves = gpu_sample_level (litter, linear_repeat, forest, 0.0f).x;
        float2 stand = { placement_mix (land.w, canopy, stand_field.x),
                         leaves * stand_field.x };
        float span = lattice.w / lattice.x;
        float2 heath =
          field * gpu_max (1.0f, gpu_floor (span / 5000.0f + 0.5f));
        float2 tile = { 0.0f, 0.0f };
        float drift = sample_bed (
          detail, linear_repeat, turn_uv (heath, 6.0f, 4.0f), tile, 0.0f);
        float patch = sample_bed (
          detail, linear_repeat, turn_uv (heath, 40.0f, 21.0f), tile, 0.0f);
        float pocket = pavement_soil (
          centre, gpu_clamp (land.x, 0.0f, 1.0f), patch, drift, normal.y);
        GrassMedium medium = flower_medium (
          centre,
          land,
          flr,
          normal.y,
          rise,
          habitat.y,
          stand,
          snow,
          shore,
          pocket,
          gpu_sample_level (plants, linear_repeat, uv, 0.0f),
          gpu_sample_level (more_plants, linear_repeat, uv, 0.0f).z,
          gpu_sample_level (scars, linear_repeat, uv, 0.0f),
          gpu_sample_level (bedrock, linear_repeat, uv, 0.0f).x);
        float4 road = { 0.0f, 0.0f, 0.0f, 0.0f };
        if (horizontal < 400.0f)
          road = planting_road (centre, h, terrain, road_segments, road_index);
        float dry = dry_shoots (heights,
                                water_levels,
                                grid,
                                swizzle (terrain.value.size, 0, 1),
                                terrain.value.scale.y,
                                h);
        float cover = yard_cover (centre, grass) *
                      (1.0f - gpu_max (road.x, road.y)) * (1.0f - road.z) * dry;
        // A woody root claims the first candidate at its exact shrub site.
        float woody = gpu_smoothstep (0.82f, 0.99f, cover) *
                      (1.0f - gpu_smoothstep (0.04f, 0.32f, road.w));
        bool occupied = gpu_load (sites, id.address) > 0.0f &&
                        plant_hash (id.x, id.z, 48u) < woody;
        FlowerPatch flowers = flower_patch (centre,
                                            flr,
                                            medium,
                                            stand.y,
                                            normal.y,
                                            rise,
                                            snow,
                                            shore,
                                            habitat.y,
                                            cover);
        flower_shoots (flowers,
                       id,
                       occupied,
                       gpu_sqrt (dot (delta, delta)),
                       normal,
                       frame,
                       grass,
                       instances,
                       arguments,
                       terrain,
                       road_segments,
                       road_index,
                       weather,
                       contacts,
                       heights,
                       fine_heights);
      }
    }
  }
}
