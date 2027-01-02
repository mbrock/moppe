#pragma once

#include "shadow_noise.hh"

struct Terrain {
  float4 scale, fields, size, roads, road_shape, road_batter;
  float4 tread_window, snow_window;
  float4 thaw_a, thaw_b, thaw_c, thaw_d, thaw_e, thaw_f, thaw_g, thaw_h;
  float4 fine_window, fine_mask;
};

inline unsigned road_data (const float4& roads, unsigned segment) {
  return 2u * unsigned (roads.y) * unsigned (roads.z) + 8u * segment;
}

inline float4 bed_word (unsigned word) {
  return float4 { float (word & 255u),
                  float ((word >> 8u) & 255u),
                  float ((word >> 16u) & 255u),
                  float (word >> 24u) } /
         255.0f;
}

template <unsigned Index>
inline float4
bed_reading (Storage<unsigned, Index> index, unsigned start, float share) {
  return mix (bed_word (gpu_load (index, start)),
              bed_word (gpu_load (index, start + 2u)),
              share);
}

inline float bed_noise (const float2& p, unsigned lane) {
  float2 i = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  unsigned x = lattice_index (i.x);
  unsigned z = lattice_index (i.y);
  float a = mix (plant_hash (x, z, lane), plant_hash (x + 1u, z, lane), u.x);
  float b =
    mix (plant_hash (x, z + 1u, lane), plant_hash (x + 1u, z + 1u, lane), u.x);
  return mix (a, b, u.y);
}

inline float bed_wander (float x, unsigned lane) {
  unsigned i = lattice_index (gpu_floor (x));
  float f = gpu_fract (x);
  float u = f * f * (3.0f - 2.0f * f);
  return mix (plant_hash (i, 0u, lane), plant_hash (i + 1u, 0u, lane), u);
}

inline float bed_heap (float u) {
  float b = gpu_max (0.0f, 1.0f - u * u);
  return b * b;
}

inline float bed_pothole (float along, float x, float wheel, float chance) {
  float cell = gpu_floor (along * 0.3125f);
  unsigned id = lattice_index (cell);
  float reach = 0.24f + 0.30f * plant_hash (id, 0u, 46u);
  float on = along - (3.2f * cell + 0.6f + 2.0f * plant_hash (id, 0u, 47u));
  float which = plant_hash (id, 0u, 48u);
  float side = which < 0.5f ? -1.0f : 1.0f;
  float off = x - side * (wheel - 0.10f + 0.30f * gpu_fract (2.0f * which));
  float u = on / reach;
  float v = off / (0.76f * reach);
  return (chance >= plant_hash (id, 0u, 45u) ? 1.0f : 0.0f) *
         (0.030f + 0.10f * (reach - 0.24f)) *
         (1.0f - gpu_smoothstep (0.22f, 1.0f, u * u + v * v));
}

inline float3 bed_root (
  float along, float x, float half, float chance, float pace, unsigned lane) {
  float turn = pace * along;
  unsigned id = lattice_index (gpu_floor (turn));
  float3 root = { 0.0f, 0.0f, 0.0f };
  if (plant_hash (id, 0u, lane) <= chance) {
    float part = gpu_fract (turn);
    float wander =
      bed_wander (1.7f * x + 31.0f * plant_hash (id, 3u, lane), lane);
    float on = (part - 0.32f - 0.36f * plant_hash (id, 1u, lane)) / pace -
               1.7f * (plant_hash (id, 2u, lane) - 0.5f) * x -
               0.30f * (wander - 0.5f);
    float rim = gpu_min (part, 1.0f - part);
    float from = plant_hash (id, 4u, lane) < 0.5f ? -x : x;
    float thick = plant_hash (id, 5u, lane);
    float girth =
      (0.022f + 0.038f * thick * thick) *
      (1.0f - 0.7f * gpu_smoothstep (-0.5f * half, 1.1f * half, from));
    float cover = bed_heap (on / (2.1f * girth)) *
                  gpu_smoothstep (0.0f, 0.16f, rim) *
                  (1.0f - gpu_smoothstep (1.3f, 1.8f, gpu_abs (x)));
    root = float3 { cover,
                    1.1f * girth,
                    cover * gpu_smoothstep (0.012f, 0.036f, girth) };
  }
  return root;
}

inline float wheel_drift (float along) {
  return 0.13f * gpu_sin (along * 0.11f) +
         0.058f * gpu_sin (1.7f + along * 0.27f);
}

// Only the height, raised root and grit share of roadbed.lisp affect
// silhouettes. The terrain apron uses the first, close tiles use all three.
inline float3 roadbed (float along,
                       float across,
                       float half,
                       float shoulder,
                       const float4& land,
                       const float4& cover) {
  float track = 1.0f - gpu_smoothstep (2.0f, 2.8f, half);
  float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
  float x = across - wheel_drift (along) * (1.0f + 0.35f * foot);
  float lateral = mix (across, x, foot);
  float damp = gpu_clamp (
    land.x + 0.42f * (bed_wander (0.019f * along, 57u) - 0.5f), 0.0f, 1.0f);
  float stone = gpu_clamp (
    land.y + 0.46f * (bed_wander (0.027f * along, 58u) - 0.5f), 0.0f, 1.0f);
  float graded =
    (1.0f - 0.5f * track) * (1.0f - 0.5f * foot) *
    gpu_smoothstep (
      0.66f, 0.97f, land.z + 0.40f * (bed_wander (0.007f * along, 59u) - 0.5f));
  float wheel = mix (0.95f, 0.78f, track) * (1.0f - foot);
  float2 loc = { along, across };
  float clod = bed_noise (loc * float2 { 2.3f, 2.9f }, 44u) - 0.5f;
  float crumb = bed_noise (loc * float2 { 5.3f, 6.1f }, 55u) - 0.5f;
  float crust = bed_noise (loc * float2 { 12.0f, 13.0f }, 56u) - 0.5f;
  float broad = bed_noise (loc * float2 { 0.61f, 0.97f }, 43u) - 0.5f;
  float rock = cover.x * mix (mix (0.50f, 0.57f, track), 1.0f, foot) *
               (1.0f - 0.6f * graded);
  float slab =
    gpu_smoothstep (0.48f, 0.62f, rock + 0.70f * broad + 0.22f * clod);
  float sandy = (1.0f - damp) * (1.0f - gpu_smoothstep (0.14f, 0.42f, stone));

  // Wheel paths merge into one trough as the way narrows.
  float d = gpu_abs (gpu_abs (x) - wheel) + 0.09f * clod + 0.09f * crumb +
            0.05f * crust;
  float wear = mix (bed_wander (0.13f * along, x < 0.0f ? 41u : 42u),
                    bed_wander (0.13f * along, 41u),
                    foot);
  float give = (0.62f + 1.45f * damp + 0.55f * sandy) * (1.0f - 0.62f * stone) *
               (1.0f - 0.74f * graded) * (1.0f - 0.94f * slab);
  float depth = gpu_min (mix (0.21f, 0.16f, foot),
                         mix (mix (0.115f, 0.098f, track), 0.088f, foot) *
                           give * (mix (0.18f, 0.06f, foot) + 0.95f * wear));
  float trough =
    1.0f - gpu_smoothstep (
             mix (0.10f + 0.06f * damp, half * (0.24f + 0.10f * damp), foot),
             mix (0.28f + 0.09f * damp, half * (0.74f + 0.14f * damp), foot),
             d);
  float berm = bed_heap ((d - mix (0.45f, 0.98f * half, foot)) /
                         mix (0.21f, 0.28f * half, foot));
  float rough = (0.72f + 0.80f * stone) * (1.0f - 0.55f * graded) *
                (1.0f - 0.25f * foot) * (1.0f - 0.7f * slab);
  float lumps = rough * (0.044f * broad + 0.026f * clod + 0.017f * crumb) *
                  (1.0f - 0.65f * trough) +
                slab * (0.050f * broad + 0.010f * crumb);
  float crumbs = 0.011f * crust * (1.0f - 0.4f * trough) * (1.0f - 0.6f * slab);
  float hole = (1.0f - 0.45f * foot) * (1.0f - slab) *
               bed_pothole (along, x, wheel, 0.14f + 0.66f * damp);

  float barren = gpu_smoothstep (0.62f, 1.0f, stone) * (1.0f - damp);
  float skirt = 0.34f * foot * half * gpu_smoothstep (0.50f, 0.95f, damp);
  float creep = mix (bed_wander (0.17f * along, 49u),
                     bed_wander (0.17f * along, 50u),
                     gpu_smoothstep (-0.3f, 0.3f, across));
  float ragged = bed_noise (loc * float2 { 1.25f, 1.7f }, 51u) - 0.5f;
  float v = gpu_abs (lateral) - half - skirt +
            mix (0.30f, 0.0f, track) * (1.0f - 0.8f * graded) +
            mix (mix (0.62f, 0.25f, track), 0.12f, foot) * creep *
              (1.0f - 0.75f * graded) +
            mix (0.46f, 0.28f, foot) * ragged + 0.13f * crumb +
            mix (-0.48f, -0.20f, foot) * barren;
  float mat =
    (1.0f - 0.4f * foot) *
    (0.055f + 0.075f * bed_wander (0.41f * along, across < 0.0f ? 52u : 53u));
  float turf = (1.0f - slab) * gpu_smoothstep (-0.045f, 0.085f, v);
  float windrow = bed_heap ((v + 0.36f) / 0.30f) * (1.0f - 0.75f * foot) *
                  (0.022f + 0.026f * clod + 0.030f * graded);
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
  float stool = tussock * (0.060f + 1.05f * depth * trough);
  float apron =
    1.0f -
    gpu_smoothstep (0.0f, gpu_max (shoulder, 0.01f), gpu_abs (across) - half);
  float layer = mix (0.030f, 0.015f, track) * (1.0f - foot);
  float woods = cover.y * mix (0.42f * track, 0.95f, foot) *
                (1.0f - 0.8f * graded) *
                (0.25f + 0.85f * bed_wander (0.11f * along, 63u));
  float3 a = bed_root (along, x, half, woods, 0.625f, 61u);
  float3 b = bed_root (along, x, half, woods, 0.43f, 62u);
  float stand = 0.45f * depth * trough;
  float roots =
    (1.0f - slab) * gpu_max (a.z * (a.y + stand), b.z * (b.y + stand));
  float bark = (1.0f - slab) * gpu_max (a.x, b.x);
  float heaps =
    mix (0.30f, 0.16f, foot) * depth * berm + 0.036f * median + stool + roots;
  float hollows = depth * trough + hole;
  float height =
    apron * (layer + mat * turf + windrow + lumps + crumbs) + heaps - hollows;
  float sod =
    gpu_max (gpu_max (turf, median), gpu_smoothstep (0.22f, 0.55f, tussock)) *
    (1.0f - 0.8f * gpu_smoothstep (0.2f, 0.5f, bark));
  float loose =
    (1.0f - 0.75f * slab) * (1.0f - 0.5f * foot * (1.0f - stone)) *
    gpu_clamp (0.75f * berm + bed_heap ((v + 0.36f) / 0.42f) +
                 0.55f * (1.0f - foot) *
                   (1.0f - gpu_smoothstep (0.10f, 0.50f, gpu_abs (x))),
               0.0f,
               1.0f);
  float grit = (1.0f - sod) * (1.0f - 0.86f * slab) *
               (1.0f - gpu_smoothstep (0.2f, 0.5f, bark)) *
               (1.0f - 0.6f * foot * gpu_smoothstep (0.4f, 0.9f, damp)) *
               (mix (mix (0.55f, 0.42f, trough), 0.95f, loose) *
                mix (0.45f, 1.15f, stone));
  return { height, roots, grit };
}

inline float paved_flow (float along, float across, float half) {
  float lane = half < 2.85f ? 0.0f : gpu_min (2.1f, 0.55f * half);
  float d = (lane > 0.0f ? gpu_abs (across) : across) - lane;
  float flow = 0.0f;
  if (half >= 1.32f && gpu_abs (gpu_abs (d) - 0.76f) < 0.55f) {
    float drift = 0.083f * gpu_sin (along * 0.131f) +
                  0.055f * gpu_sin (1.37f + along * 0.236f);
    float at = d - drift;
    float u = (gpu_abs (at) - 0.76f) / 0.145f;
    if (gpu_abs (u) < 2.0f) {
      float side = across < 0.0f ? -1.0f : 1.0f;
      float depth =
        0.0042f + 0.0021f * gpu_sin (along * 0.405f + 0.73f * side) +
        0.0013f * gpu_sin (along * 1.31f + 1.74f * (at < 0.0f ? -1.0f : 1.0f));
      float h = gpu_max (0.0f, 1.0f - u * u);
      float b = 1.0f - 0.25f * u * u;
      flow = depth * (b * b - 2.0f * h * h);
    }
  }
  return flow;
}

inline float3 shoulder_stone (float along, float across, float width) {
  float knee = 0.05f + 0.38f * (width - 0.05f);
  float factor = (knee + 0.05f) / (width - knee);
  float side = across > 0.0f ? 1.0f : -1.0f;
  float stone = 0.040f + 0.012f * gpu_sin (along * 0.73f + 2.31f * side) +
                0.006f * gpu_sin (along * 2.65f + 1.07f * side);
  float fill = gpu_min (stone, 0.056f / factor);
  return { fill, fill * factor, knee };
}
