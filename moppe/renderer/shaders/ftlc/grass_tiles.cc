#include "grass_medium.hh"
#include "plant_cull.hh"

float lod_band (float wanted) {
  return 0.52f + 0.16f * gpu_max (0.0f, gpu_min (wanted, 64.0f - wanted));
}

float lod_presence (float wanted, float threshold) {
  float band = lod_band (wanted);
  return gpu_smoothstep (threshold - band, threshold + band, wanted) *
         gpu_smoothstep (0.0f, 0.52f, wanted);
}

// Trim the last candidate only if its vertex ramp is already negligible.
unsigned lod_shoots (float wanted, float phase, unsigned cap) {
  float end = wanted + lod_band (wanted) - phase;
  unsigned n = unsigned (-gpu_floor (-gpu_max (end, 0.0f)));
  unsigned count = n < cap ? n : cap;
  unsigned last = count > 0u ? count - 1u : 0u;
  return lod_presence (wanted, float (last) + phase) < 0.0009f ? last : count;
}

unsigned grass_class (unsigned shoots) {
  return (shoots > 1u ? 1u : 0u) + (shoots > 2u ? 1u : 0u) +
         (shoots > 4u ? 1u : 0u) + (shoots > 8u ? 1u : 0u) +
         (shoots > 16u ? 1u : 0u) + (shoots > 32u ? 1u : 0u);
}

void emit_grass (RWStorage<unsigned, 2> tiles,
                 RWStorage<unsigned, 3> arguments,
                 unsigned limit,
                 unsigned pool,
                 unsigned shoots,
                 unsigned fans,
                 float pixels,
                 float heather,
                 float willow_herb,
                 float mound) {
  if (shoots > 0u) {
    // Full and compact meshes fill the same class list from opposite ends.
    bool tips = (gpu_max (heather, willow_herb) > 0.01f && pixels > 0.90f) ||
                (mound > 0.64f && pixels > 1.62f);
    bool compact = !tips && pixels < 0.99f && mound <= 0.64f;
    unsigned size_class = grass_class (shoots);
    unsigned bucket = tips ? 15u : (compact ? size_class + 7u : size_class);
    unsigned list = tips ? 10u : size_class;
    unsigned n = gpu_atomic_add (arguments, bucket * 5u + 1u, 1u);
    unsigned slot = compact ? limit - 1u - n : n;
    gpu_store (tiles, list * limit + slot, pool);
  }
  if (fans > 0u) {
    unsigned slot = gpu_atomic_add (arguments, 71u, fans);
    unsigned first = 7u * limit + slot;
    for (unsigned clump = 0u; clump < fans; ++clump)
      gpu_store (tiles, first + clump, pool * 16u + clump);
  }
}

// The shadow mesh's roadbed() gives the elevation. Grass also needs the
// signed edge, sod, slab and litter of roadbed-at on that same tread.
struct GrassBed {
  float edge, sod, slab, litter;
};

GrassBed
grass_bed (const RoadPoint& road, const float4& land, const float4& cover) {
  float along = road.along;
  float across = road.across;
  float half = road.half;
  float track = 1.0f - gpu_smoothstep (2.0f, 2.8f, half);
  float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
  float x = across - wheel_drift (along) * (1.0f + 0.35f * foot);
  float lateral = placement_mix (across, x, foot);
  float damp = gpu_clamp (
    land.x + 0.42f * (bed_wander (0.019f * along, 57u) - 0.5f), 0.0f, 1.0f);
  float stone = gpu_clamp (
    land.y + 0.46f * (bed_wander (0.027f * along, 58u) - 0.5f), 0.0f, 1.0f);
  float graded =
    (1.0f - 0.5f * track) * (1.0f - 0.5f * foot) *
    gpu_smoothstep (
      0.66f, 0.97f, land.z + 0.40f * (bed_wander (0.007f * along, 59u) - 0.5f));
  float wheel = placement_mix (0.95f, 0.78f, track) * (1.0f - foot);
  float2 loc = { along, across };
  float clod = bed_noise (loc * float2 { 2.3f, 2.9f }, 44u) - 0.5f;
  float crumb = bed_noise (loc * float2 { 5.3f, 6.1f }, 55u) - 0.5f;
  float crust = bed_noise (loc * float2 { 12.0f, 13.0f }, 56u) - 0.5f;
  float broad = bed_noise (loc * float2 { 0.61f, 0.97f }, 43u) - 0.5f;
  float rock = cover.x *
               placement_mix (placement_mix (0.50f, 0.57f, track), 1.0f, foot) *
               (1.0f - 0.6f * graded);
  float slab =
    gpu_smoothstep (0.48f, 0.62f, rock + 0.70f * broad + 0.22f * clod);
  float d = gpu_abs (gpu_abs (x) - wheel) + 0.09f * clod + 0.09f * crumb +
            0.05f * crust;
  float trough =
    1.0f -
    gpu_smoothstep (
      placement_mix (0.10f + 0.06f * damp, half * (0.24f + 0.10f * damp), foot),
      placement_mix (0.28f + 0.09f * damp, half * (0.74f + 0.14f * damp), foot),
      d);
  float barren = gpu_smoothstep (0.62f, 1.0f, stone) * (1.0f - damp);
  float skirt = 0.34f * foot * half * gpu_smoothstep (0.50f, 0.95f, damp);
  float creep = placement_mix (bed_wander (0.17f * along, 49u),
                               bed_wander (0.17f * along, 50u),
                               gpu_smoothstep (-0.3f, 0.3f, across));
  float ragged = bed_noise (loc * float2 { 1.25f, 1.7f }, 51u) - 0.5f;
  float v = gpu_abs (lateral) - half - skirt +
            placement_mix (0.30f, 0.0f, track) * (1.0f - 0.8f * graded) +
            placement_mix (placement_mix (0.62f, 0.25f, track), 0.12f, foot) *
              creep * (1.0f - 0.75f * graded) +
            placement_mix (0.46f, 0.28f, foot) * ragged + 0.13f * crumb +
            placement_mix (-0.48f, -0.20f, foot) * barren;
  float turf = (1.0f - slab) * gpu_smoothstep (-0.045f, 0.085f, v);
  float quiet = gpu_smoothstep (0.36f,
                                0.62f,
                                bed_wander (0.043f * along, 54u) +
                                  0.17f * track + 0.60f * (0.72f - land.z) -
                                  0.80f * graded - 0.40f * barren);
  float median =
    gpu_smoothstep (0.22f, 0.52f, 0.80f * quiet + 0.62f * ragged) *
    (1.0f - foot) * (1.0f - slab) *
    (1.0f -
     gpu_smoothstep (-0.06f, 0.09f, gpu_abs (x) - (0.37f + 0.26f * ragged)));
  float tussock =
    foot * (1.0f - slab) * gpu_smoothstep (0.45f, 0.85f, damp) *
    gpu_smoothstep (
      0.13f, 0.56f, 0.55f * broad + clod + 0.30f * crumb + 0.10f * crust);
  float woods = cover.y * placement_mix (0.42f * track, 0.95f, foot) *
                (1.0f - 0.8f * graded) *
                (0.25f + 0.85f * bed_wander (0.11f * along, 63u));
  float bark =
    (1.0f - slab) * gpu_max (bed_root (along, x, half, woods, 0.625f, 61u).x,
                             bed_root (along, x, half, woods, 0.43f, 62u).x);
  float sod =
    gpu_max (gpu_max (turf, median), gpu_smoothstep (0.22f, 0.55f, tussock)) *
    (1.0f - 0.8f * gpu_smoothstep (0.2f, 0.5f, bark));
  return { v - 1.5f * slab,
           sod,
           slab,
           cover.y * (1.0f - slab) * (1.0f - 0.75f * trough) };
}

// search_ribbon retains the winning paint segment, but a private turn-in
// can clear grass even when it loses that competition.
float drive_sweep (Storage<float4, 5> segments,
                   Storage<unsigned, 6> index,
                   const float2& p,
                   const float2& period,
                   const float4& roads,
                   const RoadBucket& bucket) {
  float2 gate = { 1.0e6f, 0.0f };
  for (unsigned k = 0u; k < bucket.count; ++k) {
    unsigned s = gpu_load (index, bucket.start + k);
    float4 more = gpu_load (segments, 3u * s + 1u);
    if (more.w == 1.0f && more.z == 0.0f) {
      float4 ends = gpu_load (segments, 3u * s);
      float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
      float drive =
        0.03125f * float (gpu_load (index, road_data (roads, s) + 3u) >> 24u);
      if (dot (pa, pa) < 121.0f && drive > 0.0f) {
        float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
        float2 unit = dir / gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
        float shift = gpu_clamp (drive - 2.12f, -1.75f, 4.0f);
        float2 here = { dot (float2 { -unit.y, unit.x }, pa),
                        dot (unit, pa) - shift };
        if (dot (here, here) < dot (gate, gate))
          gate = here;
      }
    }
  }
  float turn = 0.0f;
  if (dot (gate, gate) < 56.0f) {
    float x = gpu_abs (gate.x);
    float z = gate.y;
    float a = gpu_max (0.0f, 4.2f - x);
    float b = gpu_max (0.0f, 4.2f - z);
    float near = gpu_sqrt (a * a + b * b) - 4.2f;
    float wide = gpu_smoothstep (-1.32f, 0.78f, z) *
                 (1.0f - gpu_smoothstep (2.85f, 4.92f, x)) *
                 (1.0f - gpu_smoothstep (2.85f, 5.2f, z));
    turn = wide * (1.0f - gpu_smoothstep (1.38f, 1.96f, gpu_abs (near)));
  }
  return turn;
}

float2 road_margins (const float2& xz,
                     const RoadPoint& road,
                     const float2& passage,
                     bool path,
                     bool deck,
                     bool paved) {
  float d = gpu_abs (road.across);
  float half = road.half;
  float tread = half + road.shoulder;
  float inward = tread - 0.05f - d;
  if (path)
    inward = (half >= 2.01f ? 0.95f : 0.0f) -
             path_margin (xz, road.across, road.along, half, passage);
  float narrow = 1.0f - gpu_smoothstep (2.0f, 2.8f, half);
  float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
  float mow = (1.0f - 0.55f * narrow) * (1.0f - 0.93f * foot) *
              placement_mix (0.36f, 1.0f, passage.y);
  float fray = 0.9f * (value_noise (xz * 0.7f) - 0.5f);
  float verge = mow * (1.0f - gpu_smoothstep (tread + (paved ? 1.6f : 0.25f),
                                              tread + (paved ? 3.0f : 1.30f),
                                              d + fray));
  return { inward >= 0.0f ? 1.0f : 0.0f, path || deck ? 0.0f : verge };
}

float2 road_earthwork (const float2& xz,
                       float height,
                       const RoadPoint& road,
                       const Uniform<Terrain, 4>& terrain) {
  float4 batter = terrain.value.road_batter;
  float d = gpu_abs (road.across);
  float out =
    d - gpu_max (road.half + road.shoulder, 1.01f * terrain.value.scale.x);
  float rise = height - (road.centre - terrain.value.road_shape.z * road.half);
  return gpu_smoothstep (0.0f, 0.85f, out) *
         (1.0f - gpu_smoothstep (9.0f, 11.5f, d)) *
         earthwork_faces (xz, rise, out, batter);
}

// Only a carriageway or a surveyed walking bench (half-width <= 2 m)
// can reach here. Both use roadbed relief; wider racing paths have no
// strip and never raise a tile above the field.
float3 shoot_plane (const float3& field,
                    const float2& p,
                    const float2& period,
                    const RoadPoint& road,
                    const RoadBucket& bucket,
                    unsigned s,
                    unsigned banks,
                    const float2& outward,
                    bool strip,
                    const Uniform<Terrain, 4>& terrain,
                    Storage<float4, 5> segments,
                    Storage<unsigned, 6> index) {
  float4 shape = terrain.value.road_shape;
  float4 roads = terrain.value.roads;
  unsigned data = road_data (roads, s);
  float4 ends = gpu_load (segments, 3u * s);
  float4 more = gpu_load (segments, 3u * s + 1u);
  float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
  float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
  float grade = (more.y - more.x) / len;
  float dist = len * gpu_min (road.share, 1.0f - road.share);
  float weight = 1.0f - gpu_smoothstep (0.0f, gpu_min (4.0f, 0.5f * len), dist);
  if (weight > 0.0f) {
    float2 grades = apron_pair (gpu_load (index, data + 1u));
    grade =
      placement_mix (grade, road.share < 0.5f ? grades.x : grades.y, weight);
  }
  float ac = road.across;
  float d = gpu_abs (ac);
  float half = road.half;
  float fall = d < half ? (ac < 0.0f ? shape.z : -shape.z) : 0.0f;
  float level = road.centre - shape.z * gpu_min (d, half);
  if (banks > 0u) {
    float2 tilt = apron_pair (banks);
    fall = placement_mix (tilt.x, tilt.y, road.share);
    level = road.centre + fall * gpu_clamp (ac, -half, half);
    if (d < 3.75f) {
      float2 sum = bench_sum (
        segments, index, p, period, roads, bucket.start, bucket.count);
      if (sum.y > 0.0001f)
        level = sum.x / sum.y;
    }
  }
  float2 slope = road.dir * grade + float2 { -road.dir.y, road.dir.x } * fall;
  float4 land = bed_reading (index, data + 4u, road.share);
  float4 cover = bed_reading (index, data + 5u, road.share);
  float tread =
    level + roadbed (road.along, ac, half, road.shoulder, land, cover).x;
  float3 plane = field;
  if (strip) {
    plane = float3 { tread - 0.013f, slope.x, slope.y };
  } else {
    // Paint and the actual cut can choose different roads at a junction.
    float4 hit = search_ribbon (segments,
                                index,
                                p,
                                period,
                                roads,
                                shape.w,
                                bucket.start,
                                bucket.count,
                                false);
    float run = road_run (index, data);
    float end = run > 0.0f ? gpu_min (road.along, run - road.along) : 1.0e6f;
    float support =
      gpu_smoothstep (0.0f, shape.w, gpu_min (hit.y - hit.x, end));
    if (hit.w == float (s) && support > 0.0f) {
      float toe = 1.6f * shape.w;
      float out = d - half - road.shoulder;
      float f = gpu_clamp (out / toe, 0.0f, 1.0f);
      float hold = support * (1.0f - gpu_smoothstep (0.0f, toe, out));
      float delta = tread + 0.06f - field.x;
      float lift = hold * delta - 0.06f;
      if (lift > 0.0f) {
        float grade_out = -6.0f * f * (1.0f - f) * delta * support / toe;
        float2 bank =
          mix (swizzle (field, 1, 2), slope, hold) + outward * grade_out;
        plane = float3 { field.x + lift, bank.x, bank.y };
      }
    }
  }
  return plane;
}

float fern_patch (const float2& xz) {
  float clump = value_noise (xz * 0.46f + float2 { 9.2f, -4.7f });
  float glade = value_noise (xz * 0.075f + float2 { -3.1f, 21.7f });
  return gpu_max (gpu_smoothstep (0.45f, 0.77f, clump),
                  0.92f * gpu_smoothstep (0.50f, 0.66f, glade));
}

float tussock_field (const float2& xz) {
  float swale = value_noise (xz * 0.82f + float2 { 3.8f, 7.1f });
  float2 across = { dot (xz, float2 { 0.60f, 0.80f }),
                    dot (xz, float2 { -0.80f, 0.60f }) };
  return 0.64f * swale + 0.36f * value_noise (across * 2.45f);
}

void grass_tiles_compute (Invocation<64> lane,
                          Uniform<Frame, 0> frame,
                          Uniform<Grass, 1> grass,
                          RWStorage<unsigned, 2> tiles,
                          RWStorage<unsigned, 3> arguments,
                          Uniform<Terrain, 4> terrain,
                          Storage<float4, 5> road_segments,
                          Storage<unsigned, 6> road_index,
                          RWStorage<float4, 7> tile_data,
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
    float2 cell = swizzle (window, 0, 1) +
                  float2 { float (lane.x % side), float (lane.x / side) };
    float2 centre = (cell + 0.5f) * window.w;
    float3 eye = rgb (frame.value.camera_position);
    float2 across = centre - swizzle (eye, 0, 2);
    float horizontal = gpu_sqrt (dot (across, across));
    float4 habitat = grass.value.habitat;
    float4 lattice = grass.value.lattice;
    float2 grid = centre * swizzle (lattice, 0, 1);
    float height = ground_height_between (heights,
                                          fine_heights,
                                          grid,
                                          float2 { lattice.w, lattice.w },
                                          terrain.value.fine_window,
                                          terrain.value.fine_mask) *
                   lattice.z;
    float3 position = { centre.x, height + 0.5f, centre.y };
    float4 clip = frame.value.view_proj * rgba (position - eye, 1.0f);
    float radius = 0.75f * window.w + 1.25f;
    float3 offset = float3 { centre.x, height, centre.y } - eye;
    float distance = gpu_max (gpu_sqrt (dot (offset, offset)), 0.5f);
    float pixels = 0.018f * habitat.w / distance;
    float fade =
      1.0f - gpu_smoothstep (0.84f * habitat.x, 0.99f * habitat.x, horizontal);
    float fronds = gpu_smoothstep (0.35f, 1.55f, 0.048f * habitat.w / distance);
    float bells = gpu_smoothstep (0.225f, 1.16f, 1.53f * pixels);

    // Cull the whole wind-blown tile before reading its material sheets.
    if (fade > 0.0f && (fronds > 0.0f || bells > 0.0f) &&
        plant_in_view (clip, radius, grass.value.interaction)) {
      float2 field = field_uv (centre, lattice);
      float2 uv = field + 0.5f / lattice.w;
      float3 normal = normalize (normal_at (normals, linear_repeat, uv));
      float4 scale = terrain.value.scale;
      float2 extent = swizzle (terrain.value.size, 0, 1);
      float2 period = extent * swizzle (scale, 0, 2);
      float2 p = wrap_grid (centre, period);
      float4 shape = terrain.value.road_shape;
      float4 roads = terrain.value.roads;
      RoadBucket bucket =
        survey_bucket (road_index, p, period, roads, horizontal < 300.0f);
      float4 paint = search_ribbon (road_segments,
                                    road_index,
                                    p,
                                    period,
                                    roads,
                                    shape.w,
                                    bucket.start,
                                    bucket.count,
                                    true);
      unsigned s = unsigned (gpu_max (paint.w, 0.0f));
      RoadPoint road = road_point (road_segments, p, period, shape, s);
      float2 outward = (road.across < 0.0f ? -1.0f : 1.0f) *
                       float2 { -road.dir.y, road.dir.x };
      unsigned banks = 0u;
      bool bench = false;
      float2 passage = { 0.0f, 0.0f };
      GrassBed bed = { 0.0f, 0.0f, 0.0f, 0.0f };
      float margin = 2.0f;
      float2 verge = { 0.0f, 0.0f };
      float2 faces = { 0.0f, 0.0f };
      float strip = 0.0f;
      float tunnel_mouth = 1.0f;
      if (paint.w >= 0.0f) {
        unsigned data = road_data (roads, s);
        passage = swizzle (bed_word (gpu_load (road_index, data + 3u)), 0, 1);
        float d = gpu_abs (road.across);
        float span = road.half + road.shoulder;
        if (road.kind == 1.0f)
          banks = gpu_load (road_index, data + 2u);
        bool path = road.kind == 1.0f && (banks == 0u || road.half > 2.0f);
        bool deck = road.kind >= 1.5f && road.kind < 2.5f;
        bool paved = road.kind >= 2.5f && road.kind < 3.5f;
        bool tunnel = road.kind >= 5.5f;
        bool built = !deck && !tunnel && !path;
        bench = banks > 0u && road.half <= 2.0f && d < span + 1.6f * shape.w;
        bool surveyed = built && !paved && d < span + 1.0f;
        if (surveyed)
          bed = grass_bed (road,
                           bed_reading (road_index, data + 4u, road.share),
                           bed_reading (road_index, data + 5u, road.share));
        if (bench) {
          margin = surveyed
                     ? bed.edge
                     : path_margin (
                         centre, road.across, road.along, road.half, passage);
          verge = float2 { margin <= -0.22f ? 1.0f : 0.0f, 0.0f };
        } else if (!tunnel) {
          verge = road_margins (centre, road, passage, path, deck, paved);
        }
        if (built && !paved)
          strip = verge.x;
        if (built && banks == 0u)
          faces = road_earthwork (centre, height, road, terrain);
        if (tunnel) {
          float hw = gpu_max (road.half, 3.2f);
          float u = gpu_clamp (d / hw, 0.0f, 1.0f);
          float vault = 2.7f + 2.7f * (1.0f - u * u) + road.shoulder;
          if (d < hw + 1.2f && height > road.centre - 2.8f &&
              height < road.centre + vault + 1.4f)
            tunnel_mouth = 0.0f;
        }
      }

      bool path_edge = margin > -0.22f && margin < 0.96f;
      float4 land = gpu_sample_level (landscape, linear_repeat, uv, 0.0f);
      float4 soil = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
      float rim = local_shore (heights,
                               water_levels,
                               soil.x,
                               field * extent,
                               height,
                               normal,
                               extent,
                               scale);
      float rise = terrain_rise (height, frame.value.relief);
      float4 stand = grass.value.stand_field;
      float2 forest = centre * swizzle (stand, 1, 2);
      float cover = gpu_sample_level (closure, linear_repeat, forest, 0.0f).x;
      float leaves = gpu_sample_level (litter, linear_repeat, forest, 0.0f).x;
      float2 canopy = { placement_mix (land.w, cover, stand.x),
                        leaves * stand.x };
      float keep = 1.0f - verge.y;
      GrassMedium medium = read_grass_medium (
        centre,
        land,
        float4 { rim, soil.y, soil.z * keep, soil.w },
        normal.y,
        rise,
        habitat.y,
        canopy,
        read_heath (detail, linear_repeat, field, lattice),
        gpu_sample_level (plants, linear_repeat, uv, 0.0f) * keep,
        gpu_sample_level (more_plants, linear_repeat, uv, 0.0f) *
          float4 { keep, keep, keep, 1.0f },
        gpu_sample_level (scars, linear_repeat, uv, 0.0f) *
          float4 { keep, 1.0f, 1.0f, 1.0f },
        gpu_sample_level (bedrock, linear_repeat, uv, 0.0f));
      float patch_fern = 0.0f;
      if (fronds > 0.0f && medium.fern > 0.01f)
        patch_fern = fern_patch (centre);
      float patch = 0.0f;
      if (path_edge || medium.bank > 0.01f)
        patch = tussock_field (centre);
      float mound = medium.bank * gpu_smoothstep (0.25f, 0.735f, patch);
      float site = medium.fern * patch_fern * (1.0f - 0.79f * mound);
      float turf = medium.leaf_area;
      float leaf =
        gpu_max (turf, 0.63f * mound) * (1.0f - 0.61f * site * fronds);
      float yard = yard_cover (centre, grass);
      float clear =
        dry_shoots (heights, water_levels, grid, extent, scale.y, height) *
        (1.0f - gpu_max (faces.x, faces.y)) * (1.0f - verge.x) * yard *
        tunnel_mouth;
      float crop = 0.0f;
      if (strip > 0.5f)
        crop = bed.sod * (1.0f - snow_reach (rise, normal.y, land.z)) *
               dry_shoots (
                 heights, water_levels, grid, extent, scale.y, road.centre) *
               gpu_clamp (habitat.y, 0.0f, 1.0f) * yard;
      float growth = gpu_smoothstep (0.24f, 0.69f, patch);
      float heap = 1.0f - gpu_smoothstep (0.13f, 0.49f, gpu_abs (margin));
      float sod =
        gpu_min (1.0f,
                 medium.sod * placement_mix (0.37f, 1.0f, growth) *
                   (0.73f + 4.62f * heap) * (1.0f - bed.slab) *
                   (1.0f - 0.72f * bed.litter) * (1.0f - 0.22f * passage.y));
      float cropped = 1.0f - gpu_smoothstep (0.33f, 0.96f, margin);
      float turn =
        drive_sweep (road_segments, road_index, p, period, roads, bucket);
      float open = 1.0f - gpu_smoothstep (0.06f, 0.72f, turn);
      float area = open * (placement_mix (leaf, sod, cropped) * clear + crop);
      float heather = path_edge ? 0.0f : (1.0f - strip) * medium.heather;
      float blades = gpu_smoothstep (0.225f, 1.16f, pixels);
      float resolved = placement_mix (
        blades, 0.78f * placement_mix (blades, bells, 0.28f), heather);
      float wanted = area * resolved * fade * 64.0f;
      float fans =
        path_edge ? 0.0f : 2.15f * site * fade * fronds * clear * open;
      float phase =
        plant_hash (lattice_index (cell.x), lattice_index (cell.y), 0x51a7u);
      if (lod_presence (gpu_max (wanted, fans), phase) > 0.0008f) {
        // Measure the real grade before counts diverge from the vertex ramps.
        float3 plane = { 0.0f, 0.0f, 0.0f };
        if (strip <= 0.5f)
          plane = survey_plane (centre,
                                swizzle (eye, 0, 2),
                                terrain,
                                road_segments,
                                road_index,
                                heights,
                                fine_heights);
        if (strip > 0.5f || bench)
          plane = shoot_plane (plane,
                               p,
                               period,
                               road,
                               bucket,
                               s,
                               banks,
                               outward,
                               strip > 0.5f,
                               terrain,
                               road_segments,
                               road_index);
        float2 slope = swizzle (plane, 1, 2);
        float hold = gpu_smoothstep (
          0.63f, 0.78f, 1.0f / gpu_sqrt (1.0f + dot (slope, slope)));
        wanted *= hold;
        fans *= hold;
        unsigned shoots = lod_shoots (wanted, phase, 64u);
        unsigned fan_count = lod_shoots (fans, phase, 3u);
        if (fan_count > 0u || shoots > 0u) {
          unsigned limit = 131072u;
          unsigned pool = gpu_atomic_add (arguments, 80u, 1u);
          if (pool < limit) {
            float reeds =
              gpu_floor (0.5f + 255.0f * (1.0f - strip) * medium.riparian);
            float willow_herb =
              path_edge ? 0.0f : (1.0f - strip) * medium.fireweed;
            float2 now = wind_gust (centre, frame.value.camera_position.w);
            float2 previous = wind_gust (centre, frame.value.relief.z);
            float3 tint = mix (medium.blade_tint,
                               float3 { 0.56f, 0.524f, 0.244f },
                               0.53f * mound * (1.0f - medium.osier));
            float fringe = placement_mix (0.112f, 0.44f, mound * mound * mound);
            float tuft = placement_mix (fringe,
                                        gpu_max (medium.canopy_height, fringe),
                                        gpu_smoothstep (0.02f, 0.42f, turf));
            tint = mix (tint, float3 { 0.58f, 0.525f, 0.231f }, 0.71f * strip);
            tuft = placement_mix (tuft, 0.105f + 0.102f * crop, strip);
            float clipped = (0.154f + 0.181f * growth + 0.042f * heap) *
                            (1.0f - 0.25f * passage.y);
            tuft = placement_mix (tuft, clipped, cropped);
            float ripe =
              gpu_smoothstep (0.26f, 0.71f, medium.bank - 0.57f * medium.osier);
            mound = placement_mix (
              mound * (0.80f + 0.20f * ripe), 0.84f * crop, strip);
            if (path_edge)
              mound = 0.60f * growth;

            // A cropped edge repurposes the packed species and fern lanes
            // for its signed margin and outward normal, still five rows.
            float packed =
              reeds + 256.0f * gpu_floor (0.5f + 255.0f * willow_herb);
            float count_mound = float (shoots) + 0.5f * mound;
            unsigned base = pool * 5u;
            gpu_store (
              tile_data, base, float4 { cell.x, cell.y, count_mound, plane.x });
            gpu_store (tile_data,
                       base + 1u,
                       float4 { wanted,
                                medium.moisture,
                                medium.forest_cover,
                                path_edge ? -2.0f - margin : packed });
            gpu_store (tile_data, base + 2u, rgba (tint, tuft));
            gpu_store (tile_data,
                       base + 3u,
                       float4 { path_edge ? outward.x : heather,
                                plane.y,
                                plane.z,
                                path_edge ? outward.y : fans });
            gpu_store (tile_data,
                       base + 4u,
                       float4 { now.x, now.y, previous.x, previous.y });
            emit_grass (tiles,
                        arguments,
                        limit,
                        pool,
                        shoots,
                        fan_count,
                        pixels,
                        heather,
                        willow_herb,
                        mound);
          }
        }
      }
    }
  }
}
