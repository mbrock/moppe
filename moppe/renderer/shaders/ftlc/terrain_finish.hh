#pragma once

#include "terrain_cache.hh"

struct GroundFinish {
  float3 tint;
  float2 slope;
  float rough_change, sunlight, occlusion;
};

struct GroundPrint {
  float width;
  float2 offset;
};

// Resolve the footprint along its principal axes. Four taps separated by
// twice the offset match a box filter's variance up to 4:1 anisotropy.
inline GroundPrint project_ground (const float2& dx, const float2& dy) {
  float2 x = { dx.x, dy.x };
  float2 z = { dx.y, dy.y };
  float xx = dot (x, x);
  float xz = dot (x, z);
  float zz = dot (z, z);
  float e = xx - zz;
  float major = 0.5f * (xx + zz + gpu_sqrt (e * e + 4.0f * xz * xz));
  float area = x.x * z.y - x.y * z.x;
  float minor = area * area / gpu_max (major, 1.0e-16f);
  float width = gpu_max (minor, 0.0625f * major);
  float2 axis =
    xx >= zz ? float2 { major - zz, xz } : float2 { xz, major - xx };
  float span = gpu_max (0.0f, major - width) /
               (60.0f * gpu_max (1.0e-30f, dot (axis, axis)));
  return { gpu_sqrt (width), axis * gpu_sqrt (span) };
}

inline float deposit_level (const GroundPrint& patch) {
  return 1.442695f * gpu_log (gpu_max (0.25f, 516.0f * patch.width));
}

// The vertex sample_bed only reads height. Here we need all four lanes,
// wrapping each tap separately in its tile even at the atlas seam.
inline float4 sample_bed_rgba (const Texture2D<19>& detail,
                               const Sampler<49>& repeat,
                               const float2& uv,
                               const float2& tile,
                               float lod) {
  return gpu_sample_level (detail, repeat, ground_tile_uv (uv, tile), lod);
}

inline float4 sample_bed (const Texture2D<19>& detail,
                          const Sampler<49>& repeat,
                          const float2& uv,
                          const float2& tile,
                          float lod,
                          const float2& offset) {
  float2 outer = 3.0f * offset;
  return 0.25f * (sample_bed_rgba (detail, repeat, uv - outer, tile, lod) +
                  sample_bed_rgba (detail, repeat, uv - offset, tile, lod) +
                  sample_bed_rgba (detail, repeat, uv + offset, tile, lod) +
                  sample_bed_rgba (detail, repeat, uv + outer, tile, lod));
}

inline float4 grain_mean (const float4& tap, float level) {
  return mix (tap,
              float4 { 0.5f, 0.5f, 0.5f, 0.48f },
              gpu_smoothstep (5.0f, 8.0f, level));
}

// Keep millimetre marks in a nearby, periodic eight-metre cell.
inline float2 grain_phase (const float3& local, const float3& eye) {
  return swizzle (local, 0, 2) +
         8.0f * gpu_fract (swizzle (eye, 0, 2) * 0.125f);
}

inline float2 material_slope (const float4& texel, const float2& axis) {
  float2 d = swizzle (texel, 1, 2) * 2.007874f - 1.007874f;
  return { dot (axis, d), axis.x * d.y - axis.y * d.x };
}

// The rolled course and both grades of loose sediment store signed height,
// slopes in the tile axes, and mineral response (tread.lisp).
inline float4
grain_sample (const float4& texel, const float2& axis, float height_range) {
  float4 d = texel * 255.0f - 128.0f;
  float2 uv = swizzle (d, 1, 2) / 63.0f;
  return { dot (uv, axis),
           axis.x * uv.y - axis.y * uv.x,
           d.x * (height_range / 127.0f),
           d.w / 74.0f };
}

inline float4 grit_at (const float2& phase,
                       float lod,
                       const Texture2D<19>& detail,
                       const Sampler<49>& repeat) {
  float2 uv = turn_uv (phase, 0.875f, 0.5f);
  float4 tap = sample_bed_rgba (detail, repeat, uv, float2 { 2.0f, 0.0f }, lod);
  return grain_sample (tap, float2 { 0.875f, 0.5f }, 0.024f);
}

inline float4 grit_at (const float2& phase,
                       float lod,
                       const float2& span,
                       const Texture2D<19>& detail,
                       const Sampler<49>& repeat) {
  float2 uv = turn_uv (phase, 0.875f, 0.5f);
  float4 tap = sample_bed (detail,
                           repeat,
                           uv,
                           float2 { 2.0f, 0.0f },
                           lod,
                           turn_uv (span, 0.875f, 0.5f));
  return grain_sample (tap, float2 { 0.875f, 0.5f }, 0.024f);
}

inline float4 sand_at (const float2& phase,
                       float lod,
                       const float2& span,
                       const Texture2D<19>& detail,
                       const Sampler<49>& repeat) {
  float2 uv = turn_uv (phase, 3.375f, -2.125f);
  float4 tap = sample_bed (detail,
                           repeat,
                           uv,
                           float2 { 2.0f, 1.0f },
                           lod,
                           turn_uv (span, 3.375f, -2.125f));
  return grain_sample (tap, float2 { 0.84375f, -0.53125f }, 0.006f);
}

// Compare two neighbouring chips against the ray through the sloping bed.
inline float grit_sun (const float2& where,
                       float lod,
                       const float3& light,
                       const float3& n,
                       const float2& grade,
                       float coverage,
                       float level,
                       const Texture2D<19>& detail,
                       const Sampler<49>& repeat) {
  float sunlight = 1.0f;
  if (lod < 2.45f && light.y > 0.01f) {
    float2 h = swizzle (light, 0, 2);
    float len = gpu_max (0.015f, gpu_sqrt (dot (h, h)));
    float2 dir = h / len;
    float ray =
      dot (n, light) / (gpu_max (0.35f, n.y) * len) - dot (dir, grade);
    float4 a = grit_at (where + dir * 0.0048f, lod, detail, repeat);
    float4 b = grit_at (where + dir * 0.012f, lod + 0.6f, detail, repeat);
    float rise = gpu_max ((a.z - level) / 0.0048f, (b.z - level) / 0.012f);
    float occ = gpu_smoothstep (-0.06f, 0.28f, coverage * rise - ray);
    sunlight = 1.0f - 0.74f * occ * (1.0f - gpu_smoothstep (1.1f, 2.45f, lod));
  }
  return sunlight;
}

inline float3 fracture_tint (float grit, const float3& tint) {
  float3 ore = mix (float3 { 0.084f, 0.074f, 0.066f },
                    float3 { 0.400f, 0.335f, 0.245f },
                    gpu_smoothstep (-0.52f, 0.77f, grit));
  return mix (tint, ore, 0.77f);
}

inline float roadbed_grit (const Roadbed& bed) {
  return (1.0f - bed.sod) * (1.0f - 0.86f * bed.slab) *
         (1.0f - gpu_smoothstep (0.2f, 0.5f, bed.root)) *
         (1.0f - 0.6f * bed.native * gpu_smoothstep (0.4f, 0.9f, bed.damp)) *
         (mix (mix (0.55f, 0.42f, bed.rut), 0.95f, bed.loose) *
          mix (0.45f, 1.15f, bed.stone));
}

inline GroundFinish close_gravel (const float3& base,
                                  const float2& phase,
                                  float foot,
                                  const GroundPrint& patch,
                                  const Roadbed& worn,
                                  const float3& sun,
                                  const float3& normal,
                                  const float4& paving,
                                  const Texture2D<19>& detail,
                                  const Sampler<49>& repeat) {
  float scale_lod = 1.442695f * gpu_log (gpu_max (0.25f, 516.0f * foot));
  float lod = gpu_max (0.0f, scale_lod);
  float bed_lod = deposit_level (patch);
  float4 chips =
    grit_at (phase, gpu_max (0.0f, bed_lod), patch.offset, detail, repeat);
  float4 fines = sand_at (phase, bed_lod + 2.0f, patch.offset, detail, repeat);
  float lifted = chips.z;
  float tone = chips.w;
  float cover = gpu_smoothstep (0.012f, 0.062f, base.y - 0.9f * base.x);
  float bare = roadbed_grit (worn) * (1.0f - 0.9f * cover);
  float fresh = bare * gpu_smoothstep (0.0004f, 0.0039f, lifted);
  float sunlight = grit_sun (phase,
                             lod,
                             sun,
                             normal,
                             float2 { 0.0f, 0.0f },
                             bare,
                             lifted,
                             detail,
                             repeat);
  float ao =
    gpu_clamp (0.97f + bare * (71.0f * lifted + 0.36f * tone), 0.29f, 1.0f);
  float light = gpu_clamp (1.015f + bare * (1.08f * tone + 45.0f * lifted) +
                             0.94f * fines.w + 212.0f * fines.z,
                           0.34f,
                           2.04f);
  float3 mixing = mix (
    base, fracture_tint (tone, base), fresh * (paving.w > 0.0f ? 1.0f : 0.62f));
  float2 slope = bare * swizzle (chips, 0, 1) +
                 0.86f * (1.0f - 0.7f * fresh) * swizzle (fines, 0, 1);
  return { mixing * light, slope, -0.14f * fresh, sunlight, ao };
}

inline float4 rolled_at (const float2& uv,
                         float lod,
                         const Texture2D<19>& detail,
                         const Sampler<49>& repeat) {
  float4 stone =
    sample_bed_rgba (detail, repeat, uv, float2 { 3.0f, 0.0f }, lod);
  return grain_sample (stone, float2 { 0.875f, 0.5f }, 0.012f);
}

inline float4 rolled_at (const float2& uv,
                         float lod,
                         const float2& span,
                         const Texture2D<19>& detail,
                         const Sampler<49>& repeat) {
  float4 stone =
    sample_bed (detail, repeat, uv, float2 { 3.0f, 0.0f }, lod, span);
  return grain_sample (stone, float2 { 0.875f, 0.5f }, 0.012f);
}

inline float4 marking_at (const float2& uv,
                          float lod,
                          const float2& span,
                          const Texture2D<19>& detail,
                          const Sampler<49>& repeat) {
  float4 film =
    sample_bed (detail, repeat, uv, float2 { 3.0f, 1.0f }, lod, span);
  float4 slope = grain_sample (film, float2 { 0.875f, 0.5f }, 0.002f);
  return { slope.x, slope.y, 0.002f * film.x, film.w };
}

// The marking lies on the exposed chips. Both gradients are in road metres.
inline GroundFinish close_pavement (const float4& coat,
                                    const float2& phase,
                                    float foot,
                                    const Asphalt& state,
                                    float wear,
                                    const GroundPrint& patch,
                                    const Texture2D<19>& detail,
                                    const Sampler<49>& repeat) {
  float2 uv = turn_uv (phase, 1.75f, 1.0f);
  float2 spread = turn_uv (patch.offset, 1.75f, 1.0f);
  float level = deposit_level (patch) + 1.0f;
  float lod = gpu_max (0.0f, level);
  float4 stone = rolled_at (uv, lod, spread, detail, repeat);
  float4 fines = sand_at (phase, level + 1.0f, patch.offset, detail, repeat);
  float tone = stone.w;
  float rise = stone.z;
  float dust = fines.w;
  float top = gpu_smoothstep (-0.00017f, 0.00084f, rise);
  float4 look = state.look;
  float3 tar = rgb (coat);
  float4 film = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (coat.w > 0.001f)
    film = marking_at (uv, lod, spread, detail, repeat);
  float paint = coat.w * film.w;
  float solid = (1.0f - look.w) * (1.0f - look.z);
  float fresh = solid * top * gpu_smoothstep (-0.38f, 0.53f, tone);
  float crack = look.y * 0.215f;
  float light = gpu_clamp (1.012f + 0.91f * tone + 296.0f * rise +
                             0.53f * dust + 144.0f * fines.z,
                           0.39f,
                           1.84f);
  float3 rock = mix (tar, float3 { 0.721f, 0.693f, 0.643f }, 0.39f * fresh);
  float3 black =
    mix (tar, rock * light * (1.0f - crack), mix (0.15f, 0.87f, solid));
  float3 white =
    float3 { 0.957f, 0.902f, 0.792f } *
    gpu_clamp (
      0.956f + 0.31f * tone + 0.25f * dust + 61.0f * film.z, 0.60f, 1.10f);
  float3 colour = mix (black, white, paint);
  float2 grade = swizzle (stone, 0, 1) + coat.w * swizzle (film, 0, 1) +
                 0.28f * swizzle (fines, 0, 1);
  float packed = 1.0f - 0.48f * wear;
  float shading = gpu_clamp (1.0f + 0.39f * tone + 131.0f * rise, 0.57f, 1.0f);
  float finish = 1.0f - gpu_smoothstep (0.009f, 0.037f, foot);
  return { mix (marked_pavement (coat), colour, finish),
           solid * packed * grade,
           -0.14f * fresh - 0.08f * paint,
           1.0f + 0.46f * (shading - 1.0f),
           shading };
}

inline GroundFinish read_pavement (const float3& base,
                                   const float2& phase,
                                   float foot,
                                   const GroundPrint& patch,
                                   float share,
                                   const Asphalt& tar,
                                   const float4& micro,
                                   const float2& field_uv,
                                   float metres,
                                   const float4& paving,
                                   const float4& run_info,
                                   const float2& pixel,
                                   float retained,
                                   float edge,
                                   const Texture2D<19>& detail,
                                   const Sampler<49>& repeat) {
  GroundFinish course = { base, { 0.0f, 0.0f }, 0.0f, 1.0f, 1.0f };
  if (share > 0.01f) {
    float4 meso = micro;
    if (tar.look.w > 0.0f)
      meso = read_detail (
        detail, repeat, field_uv, float2 { 263.0f, 129.0f }, metres, foot);
    float4 laid = pavement_coat (paving.x,
                                 paving.y,
                                 paving.z,
                                 tar.look,
                                 tar.work,
                                 micro,
                                 meso,
                                 gpu_max (0.75f * foot, 0.003f),
                                 run_info.x,
                                 run_info.y,
                                 pixel,
                                 retained);
    float4 coat = mix (laid,
                       rgba (base, 0.0f),
                       gpu_max (0.0f, run_info.w) *
                         (1.0f - gpu_smoothstep (-1.2f, -0.56f, edge)));
    if (foot < 0.037f)
      course = close_pavement (
        coat, phase, foot, tar, tar.work.x, patch, detail, repeat);
    else
      course = GroundFinish {
        marked_pavement (coat), { 0.0f, 0.0f }, 0.0f, 1.0f, 1.0f
      };
  }
  return course;
}

// Low vegetation scatters warm light into the shade above the horizon.
inline float3 ground_fill (const float3& sky,
                           const float3& sun,
                           float altitude,
                           float direct,
                           float horizon,
                           float rough,
                           float up,
                           float snow,
                           float occlusion,
                           float compaction) {
  float open = gpu_smoothstep (-0.02f, 0.30f, altitude) * horizon *
               gpu_smoothstep (0.34f, 0.86f, up) * (1.0f - snow) *
               (1.0f - gpu_smoothstep (0.62f, 0.96f, compaction));
  float soft = gpu_smoothstep (0.65f, 0.90f, rough);
  float3 return_light = mix (
    float3 { 0.022f, 0.014f, 0.008f }, float3 { 0.111f, 0.103f, 0.080f }, soft);
  float3 filtered = sky * float3 { 1.025f, 0.97f, 0.84f };
  return mix (sky,
              filtered +
                sun * return_light * occlusion * (1.0f - 0.72f * direct),
              open);
}

// World-locked strokes follow the height, not the pixel normal. Keep the
// macro and regional lattices in phase with the cached material.
inline float3 ground_colour_variation (float span,
                                       float footprint,
                                       float rough,
                                       float compact,
                                       float canopy,
                                       float snow_share,
                                       float puddle,
                                       float steep,
                                       const float2& field_uv,
                                       const float3& world,
                                       float distance,
                                       const Texture2D<19>& detail,
                                       const Sampler<49>& repeat) {
  float open = (1.0f - compact) * (1.0f - snow_share) * (1.0f - puddle) *
               (1.0f - steep) * gpu_smoothstep (0.50f, 0.88f, rough);
  float wind = open * (1.0f - gpu_smoothstep (0.24f, 0.76f, footprint));
  float stroke = 0.0f;
  if (wind > 0.01f) {
    float2 comb = turn_uv (field_uv, 223.0f, -91.0f) * float2 { 1.0f, 3.0f } *
                  detail_world_scale (span);
    float2 bend = { 0.0f, world.y * 0.084f };
    float lod = 1.442695f * gpu_log (gpu_max (1.0f, 68.0f * footprint));
    float4 mark = read_grain (detail, repeat, comb + bend, lod);
    stroke = wind * (mark.x - 0.5f);
  }
  float hill = open * (1.0f - 0.74f * gpu_smoothstep (0.06f, 0.52f, canopy));
  float w1 = hill * gpu_smoothstep (23.0f, 70.0f, distance) *
             (1.0f - gpu_smoothstep (3.5f, 9.0f, footprint));
  float w2 = hill * gpu_smoothstep (170.0f, 790.0f, distance) *
             (1.0f - gpu_smoothstep (17.0f, 50.0f, footprint));
  float clump = 0.0f;
  if (w1 > 0.01f)
    clump =
      w1 *
      (read_detail (
         detail, repeat, field_uv, float2 { 40.0f, 21.0f }, span, footprint)
         .x -
       0.5f);
  float wash = 0.0f;
  if (w2 > 0.01f)
    wash =
      w2 * (read_detail (
              detail, repeat, field_uv, float2 { 6.0f, 4.0f }, span, footprint)
              .x -
            0.5f);
  return float3 { 1.0f, 1.0f, 1.0f } + float3 { 0.52f, 0.34f, 0.07f } * stroke +
         float3 { 0.65f, 0.60f, 0.48f } * clump +
         float3 { 0.45f, 0.36f, 0.25f } * wash;
}

// Recover thin seams and the opposing slopes of each granite joint.
inline float4 joint_detail (const float4& rock,
                            float grain,
                            float foot,
                            const float2& field_uv,
                            float metres,
                            const float2& xz,
                            const Texture2D<19>& detail,
                            const Sampler<49>& repeat) {
  float patch =
    read_detail (
      detail, repeat, field_uv, float2 { 40.0f, 21.0f }, metres, foot)
      .x;
  float drift =
    read_detail (detail, repeat, field_uv, float2 { 6.0f, 4.0f }, metres, foot)
      .x;
  float fleck =
    read_detail (
      detail, repeat, field_uv, float2 { 263.0f, 129.0f }, metres, foot)
      .x;
  float4 j = granite_joints (xz, patch, drift, fleck, grain);
  float2 side = swizzle (j, 0, 1) + 0.030f * (rock.x - 0.51f);
  float2 gap = gpu_abs (side);
  float rad = 0.013f + 0.018f * fleck;
  float aa = 0.003f + 0.50f * foot;
  float2 jaw =
    (1.0f - gpu_smoothstep (rad - aa, rad + aa, gap)) * swizzle (j, 2, 3);
  float2 bevel = (1.0f - gpu_smoothstep (0.0f, 0.09f, gap)) * swizzle (j, 2, 3);
  float2 incline = bevel * gpu_clamp (side * 40.0f, -1.0f, 1.0f);
  float2 slope =
    float2 { 0.94f, 0.34f } * incline.x + float2 { -0.30f, 0.95f } * incline.y;
  return {
    slope.x, slope.y, gpu_max (jaw.x, jaw.y), gpu_max (bevel.x, bevel.y)
  };
}

inline GroundFinish close_ground (const float3& base,
                                  const float2& phase,
                                  float foot,
                                  const float3& view,
                                  const float4& grain,
                                  float stone,
                                  float burn,
                                  float canopy,
                                  const GroundPrint& patch,
                                  const float2& field_uv,
                                  float metres,
                                  const float2& xz,
                                  const Texture2D<19>& detail,
                                  const Sampler<49>& repeat) {
  // One bounded parallax step seats litter in the clods. The uncovered
  // granite and the mineral flecks within it stay in their original phase.
  float2 span = patch.offset;
  float lod = 1.442695f * gpu_log (gpu_max (0.25f, patch.width * 143.1f));
  float2 earth_uv = turn_uv (phase, 0.375f, 0.125f);
  float4 first_tap = { 0.388f, 0.5f, 0.5f, 0.191f };
  if (foot < 0.025f)
    first_tap = sample_bed_rgba (detail,
                                 repeat,
                                 earth_uv,
                                 float2 { 1.0f, 0.0f },
                                 gpu_max (0.0f, lod + 0.5f));
  float lift = (first_tap.x - 0.388f) * 0.019842f * (1.0f - stone) *
               (1.0f - gpu_smoothstep (0.006f, 0.025f, foot));
  float2 offset =
    swizzle (view, 0, 2) * (lift / gpu_max (gpu_abs (view.y), 0.48f));
  float2 point = phase + offset;
  float4 soil = first_tap;
  if (stone < 0.99f)
    soil = sample_bed (detail,
                       repeat,
                       turn_uv (point, 0.375f, 0.125f),
                       float2 { 1.0f, 0.0f },
                       gpu_max (0.0f, lod + 0.5f),
                       turn_uv (span, 0.375f, 0.125f));
  float4 rock = { 0.5f, 0.5f, 0.5f, 0.0f };
  if (stone > 0.002f)
    rock = sample_bed (detail,
                       repeat,
                       turn_uv (phase, 0.125f, 0.125f),
                       float2 { 0.0f, 1.0f },
                       gpu_max (0.0f, lod - 0.66f),
                       turn_uv (span, 0.125f, 0.125f));
  float4 bits = sample_bed (detail,
                            repeat,
                            turn_uv (point, 0.25f, -0.125f),
                            float2 { 1.0f, 1.0f },
                            gpu_max (0.0f, lod),
                            turn_uv (span, 0.25f, -0.125f));
  float g = grain.x;
  float clump = gpu_smoothstep (0.22f, 0.66f, g);
  float duff =
    gpu_smoothstep (0.08f, 0.56f, canopy) * (1.0f - stone) * (1.0f - burn);
  float twig =
    bits.y * (1.0f - stone) * mix (0.16f + 0.83f * clump, 1.0f, duff);
  float chip_face = bits.z;
  float sharp = 1.0f - gpu_smoothstep (0.006f, 0.026f, foot);
  float high =
    gpu_smoothstep (0.16f, 0.69f, chip_face + 0.35f * (0.42f - soil.x));
  float chip = mix (chip_face, high, sharp) * (1.0f - stone) *
               (1.0f - 0.72f * clump) * (1.0f - 0.67f * duff);
  float leaf =
    bits.x * (1.0f - burn) * gpu_smoothstep (0.19f, 0.68f, 0.82f * canopy + g);
  float4 crack = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (stone > 0.04f)
    crack = joint_detail (rock, g, foot, field_uv, metres, xz, detail, repeat);
  float seam = crack.z;
  float bevel = crack.w;
  float lichen =
    rock.w * stone * (1.0f - bevel) * gpu_smoothstep (0.07f, 0.40f, g);
  float age = gpu_smoothstep (0.57f, 0.92f, rock.w);
  float3 powdery = mix (
    float3 { 0.239f, 0.194f, 0.109f }, float3 { 0.52f, 0.451f, 0.243f }, age);
  float grit = soil.x - 0.388f;
  float stone_light =
    gpu_clamp (1.0f + 1.34f * (rock.x - 0.51f) + 0.68f * grit, 0.44f, 1.68f);
  float4 flecks = { 0.5f, 0.5f, 0.5f, 0.0f };
  if (stone > 0.02f && foot < 0.031f)
    flecks = sample_bed (detail,
                         repeat,
                         turn_uv (phase, 0.5f, -0.375f),
                         float2 { 0.0f, 1.0f },
                         gpu_max (0.0f, lod + 1.16f),
                         turn_uv (span, 0.5f, -0.375f));
  float fresh = 1.0f - gpu_smoothstep (0.008f, 0.031f, foot);
  float mica = flecks.x + 0.35f * (rock.x - 0.5f);
  float spark = gpu_smoothstep (0.61f, 0.85f, mica) * fresh;
  float dark = (1.0f - gpu_smoothstep (0.24f, 0.42f, mica)) * fresh;
  float3 iron = mix (float3 { 0.58f, 0.53f, 0.42f },
                     float3 { 0.62f, 0.36f, 0.21f },
                     gpu_smoothstep (0.2f, 0.84f, rock.x));
  float3 vein =
    mix (base * stone_light, iron, 0.74f * spark) * (1.0f - 0.64f * dark);
  float3 crust = mix (vein, powdery * mix (0.78f, 1.08f, stone_light), lichen);
  float lichen_edge = gpu_smoothstep (0.32f, 0.62f, g + 0.8f * grit);
  float3 lip =
    mix (crust, float3 { 0.104f, 0.11f, 0.032f }, 0.82f * bevel * lichen_edge);
  float3 stone_colour =
    mix (lip, float3 { 0.052f, 0.045f, 0.034f } * stone_light, seam * 0.91f);

  // Dry stalks stay in the mat longer than the green fibres. Sheltered
  // hollows collect humus and needles, exposed clumps bleach to straw.
  float h = soil.x;
  float grain_light = gpu_clamp (1.04f + 1.78f * grit, 0.36f, 1.76f);
  float green = base.y - 0.83f * base.x;
  float verdant = gpu_smoothstep (0.012f, 0.065f, green);
  float dry = gpu_smoothstep (-0.035f, 0.018f, green);
  float mat = gpu_max (dry, verdant) * (1.0f - burn);
  float moss = verdant * (1.0f - burn);
  float tip = soil.w;
  float tuft =
    moss * gpu_smoothstep (0.34f, 0.61f, h + 0.39f * tip + 0.32f * (g - 0.5f));
  float3 root = base * (1.0f - 0.34f * mat * (1.0f - tuft) *
                                 (1.0f - gpu_smoothstep (0.22f, 0.55f, h)));
  float3 pile = mix (root, float3 { 0.227f, 0.245f, 0.062f }, 0.5f * tuft);
  float3 leaf_green = mix (
    float3 { 0.155f, 0.185f, 0.032f }, float3 { 0.44f, 0.402f, 0.117f }, g);
  float3 blade = mix (mix (float3 { 0.146f, 0.095f, 0.030f },
                           float3 { 0.571f, 0.411f, 0.132f },
                           gpu_smoothstep (0.16f, 0.78f, tip)),
                      leaf_green,
                      verdant);
  float humus =
    duff * (1.0f - gpu_smoothstep (
                     0.13f, 0.64f, h + 0.32f * (g - 0.5f) + 0.26f * tip));
  float3 litter_bed =
    mix (pile, float3 { 0.125f, 0.065f, 0.027f }, 0.78f * humus);
  float3 soil_colour =
    mix (litter_bed * grain_light,
         blade,
         mat * gpu_smoothstep (0.03f, 0.85f, tip) * (1.0f - humus));
  float3 mineral = mix (mix (float3 { 0.178f, 0.152f, 0.119f },
                             float3 { 0.467f, 0.384f, 0.274f },
                             chip_face),
                        float3 { 0.356f, 0.319f, 0.274f },
                        burn);
  float3 straw = mix (
    float3 { 0.42f, 0.273f, 0.107f }, float3 { 0.018f, 0.012f, 0.010f }, burn);
  float3 stalk =
    mix (straw, float3 { 0.377f, 0.182f, 0.068f } * grain_light, duff);
  float3 bed = mix (mix (mix (soil_colour, stone_colour, stone), mineral, chip),
                    stalk,
                    twig * (1.0f - chip));
  float3 tint = mix (
    bed,
    mix (float3 { 0.38f, 0.126f, 0.027f }, float3 { 0.69f, 0.36f, 0.064f }, g),
    leaf);
  float contact = bits.w * (1.0f - 0.93f * stone);
  float cavity = (1.0f - stone) * (1.0f - gpu_smoothstep (0.17f, 0.43f, h));
  float occlusion =
    gpu_clamp (1.0f - contact * 0.87f - 0.29f * cavity - 0.37f * stone * seam,
               0.20f,
               1.0f);
  float2 earth_slope = material_slope (soil, float2 { 0.94868f, 0.31623f });
  float2 slab_slope = material_slope (rock, float2 { 0.707107f, 0.707107f });
  float2 slope =
    mix (earth_slope * mix (0.46f, 1.0f, mat) * (1.0f - 0.79f * chip),
         slab_slope * 0.29f + 0.51f * swizzle (crack, 0, 1) +
           fresh * 0.23f * material_slope (flecks, float2 { 0.80f, -0.60f }),
         stone);
  float rough_change = 0.24f * lichen - 0.08f * leaf - 0.18f * chip -
                       0.28f * grit * (1.0f - stone);
  return {
    tint * mix (0.54f, 1.0f, occlusion), slope, rough_change, 1.0f, occlusion
  };
}

// Recover water-worn faces and their finer grit. Take matched differences
// rather than screen derivatives inside this non-uniform branch.
inline GroundFinish close_shingle (const float3& base,
                                   const float2& phase,
                                   float foot,
                                   const float3& view,
                                   const float4& grain,
                                   const Texture2D<19>& detail,
                                   const Sampler<49>& repeat) {
  float d = gpu_max (0.0039f, gpu_min (foot, 0.025f));
  float lod = 1.442695f * gpu_log (gpu_max (1.0f, 192.0f * foot));
  float2 p0 = 0.375f * phase;
  float lift =
    (grain.w - 0.42f) * 0.016f * (1.0f - gpu_smoothstep (0.006f, 0.024f, foot));
  float2 p = p0 + swizzle (view, 0, 2) *
                    (lift * 0.375f / gpu_max (0.5f, gpu_abs (view.y)));
  float4 c = read_grain (detail, repeat, p, lod);
  float u = 0.375f * d;
  float4 cx = read_grain (detail, repeat, p + float2 { u, 0.0f }, lod);
  float4 cz = read_grain (detail, repeat, p + float2 { 0.0f, u }, lod);
  float4 fine =
    read_grain (detail, repeat, turn_uv (phase, 0.75f, 0.375f), lod + 0.91f);
  float4 plate = sample_bed_rgba (detail,
                                  repeat,
                                  turn_uv (phase, 0.125f, 0.125f),
                                  float2 { 0.0f, 1.0f },
                                  gpu_max (0.0f, lod - 0.81f));
  float pebble = c.w;
  float age = c.x;
  float quartz = fine.w;
  float4 stream =
    read_grain (detail, repeat, 0.125f * phase, gpu_max (0.0f, lod - 1.54f));
  float sheet = 0.58f * plate.x + 0.42f * age;
  float island = 0.41f * sheet + 0.59f * stream.x;
  float show = gpu_smoothstep (0.37f, 0.76f, island + 0.58f * (pebble - 0.48f));
  float face =
    show * gpu_smoothstep (0.24f, 0.58f, pebble + 0.18f * (age - 0.5f));
  float tone = stone_tone (pebble);
  float warm = gpu_smoothstep (0.18f, 0.63f, age) *
               (1.0f - gpu_smoothstep (0.54f, 0.92f, tone));
  float3 mineral =
    mix (float3 { 0.97f, 1.0f, 1.045f }, float3 { 1.29f, 1.06f, 0.82f }, warm);
  float highlight = gpu_smoothstep (0.68f, 0.92f, quartz);
  float3 colour = base * mineral * (0.82f + 0.99f * tone);
  float3 silt =
    base * float3 { 1.34f, 1.08f, 0.84f } *
    gpu_clamp (
      1.01f + 0.61f * (quartz - 0.5f) + 1.83f * (sheet - 0.51f), 0.39f, 1.59f);
  float3 chip = mix (silt, colour, face);
  float3 glint =
    float3 { 0.079f, 0.071f, 0.06f } * highlight * (0.44f + 0.94f * stream.w);
  float2 slope = float2 { cx.w - pebble, cz.w - pebble } * (0.0081f / d) * show;
  return { chip + glint,
           slope + 0.16f * detail_slope (fine, float2 { 1851.0f, 0.0f }) +
             0.34f * material_slope (plate, float2 { 0.707107f, 0.707107f }),
           0.17f * (1.0f - face),
           1.0f,
           mix (0.81f, 1.0f, face) };
}
