#pragma once

#include "ground_surface.hh"
#include "haze.hh"
#include "terrain_vertex.hh"

struct Roadbed {
  float height, rut, sod, face, loose, low, edge;
  float damp, stone, graded, lime, slab, root, knot, litter, native;
};

inline float bed_narrow (float half) {
  return 1.0f - gpu_smoothstep (2.0f, 2.8f, half);
}

// The shadow pass keeps only height, raised roots and grit. Carry the
// whole roadbed.lisp section here so colour and rain see those same ruts.
inline Roadbed roadbed_at (float along,
                           float across,
                           float half,
                           float shoulder,
                           const float4& land,
                           const float2& cover) {
  float track = bed_narrow (half);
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

  // The wheel paths deepen independently until they merge on a walk.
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

  // Turf creeps in at the verges and recovers between the wheels.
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

  // Roots stand proud as the surrounding soil wears away.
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
  float face = (1.0f - slab) *
               (1.0f - gpu_smoothstep (0.02f, 0.115f, gpu_abs (v - 0.005f)));
  float loose =
    (1.0f - 0.75f * slab) * (1.0f - 0.5f * foot * (1.0f - stone)) *
    gpu_clamp (0.75f * berm + bed_heap ((v + 0.36f) / 0.42f) +
                 0.55f * (1.0f - foot) *
                   (1.0f - gpu_smoothstep (0.10f, 0.50f, gpu_abs (x))),
               0.0f,
               1.0f);
  float low = 10.0f * gpu_max (0.0f, hollows - roots - stool);
  float litter = cover.y * (1.0f - slab) * (1.0f - 0.75f * trough);
  return { height, trough, sod,    face, loose, low,   v - 1.5f * slab, damp,
           stone,  graded, land.w, slab, bark,  roots, litter,          foot };
}

inline Roadbed roadbed_where (bool test,
                              float along,
                              float across,
                              float half,
                              float shoulder,
                              const float4& land,
                              const float2& cover) {
  Roadbed bed = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                  0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
  if (test)
    bed = roadbed_at (along, across, half, shoulder, land, cover);
  return bed;
}

// Preserve precision at long stations by taking at least a 1/16 m step
// along the road. Only the height from the shadow section is needed.
inline float2 roadbed_grade (float height,
                             float along,
                             float across,
                             float half,
                             float shoulder,
                             const float4& land,
                             const float2& cover,
                             float width) {
  float w = gpu_max (width, 0.03f);
  float stride = w < 0.0625f ? 0.0625f : w;
  float2 grade = { 0.0f, 0.0f };
  for (unsigned tap = 0u; tap < 2u; ++tap) {
    float2 axis = tap == 0u ? float2 { 1.0f, 0.0f } : float2 { 0.0f, 1.0f };
    float h = roadbed (along + stride * axis.x,
                       across + w * axis.y,
                       half,
                       shoulder,
                       land,
                       float4 { cover.x, cover.y, 0.0f, 0.0f })
                .x;
    grade = grade + axis * ((h - height) / (tap == 0u ? stride : w));
  }
  return grade;
}

inline float roadbed_basin (float along, float across, const Roadbed& bed) {
  float stretch = mist_noise (float2 { 0.19f * along, 0.31f * across });
  float shape = mist_noise (float2 { 0.83f * along, 17.0f + 1.45f * across });
  return (1.0f - bed.sod) * (1.0f - 0.94f * bed.slab) *
         gpu_clamp (0.47f * gpu_min (1.3f, bed.low) + 0.30f * stretch +
                      0.15f * shape +
                      mix (0.40f, 0.12f, bed.native) * (bed.damp - 0.42f),
                    0.0f,
                    1.0f);
}

inline float3 roadbed_colour (const Roadbed& bed,
                              const float3& ground,
                              const float4& micro,
                              float fleck,
                              float far) {
  float grain = micro.x;
  float pebble = micro.w;
  float rut = bed.rut;
  float loose = bed.loose;
  float native = bed.native;
  float3 white = { 1.0f, 1.0f, 1.0f };

  // Rust-brown heath sand, grey till and bone-white limestone.
  float3 soil = mix (mix (float3 { 1.09f, 0.99f, 0.84f },
                          float3 { 0.93f, 0.98f, 1.06f },
                          bed.stone),
                     float3 { 1.16f, 1.26f, 1.42f },
                     0.8f * bed.lime);
  soil = soil * (1.06f - 0.31f * gpu_smoothstep (0.35f, 0.95f, bed.damp)) *
         mix (white, float3 { 0.93f, 1.02f, 1.16f }, bed.damp) *
         mix (1.0f, 1.12f, bed.graded);
  float3 stone = mix (float3 { 0.35f, 0.305f, 0.255f },
                      float3 { 0.575f, 0.52f, 0.44f },
                      stone_tone (pebble)) *
                 mix (white, soil, 0.5f);
  float sand = native * (1.0f - gpu_smoothstep (0.05f, 0.35f, bed.damp)) *
               (1.0f - gpu_smoothstep (0.16f, 0.42f, bed.stone));
  float dry =
    gpu_clamp (0.10f + 0.28f * sand + mix (0.55f, 0.26f, native) * fleck +
                 0.13f * native + 0.34f * loose + 0.42f * (grain - 0.5f) -
                 0.22f * bed.low - 0.35f * (bed.damp - 0.4f),
               0.0f,
               1.0f);
  float3 fines = soil *
                 mix (float3 { 0.405f, 0.318f, 0.230f },
                      float3 { 0.635f, 0.535f, 0.410f },
                      dry) *
                 mix (0.74f, 1.24f, grain);
  float chips =
    mix (mix (0.20f, 0.50f, loose), 0.07f, rut) * stone_face (pebble);
  float3 bare =
    mix (fines, stone, chips) * (1.0f - 0.08f * gpu_min (1.0f, bed.low));
  float3 humus = float3 { 0.255f, 0.190f, 0.135f } * mix (0.72f, 1.25f, grain);
  float3 grass = mix (ground, float3 { 0.37f, 0.375f, 0.142f }, 0.30f);
  float sod = gpu_smoothstep (
    0.30f, 0.62f, bed.sod + 0.34f * (grain - 0.5f) + 0.20f * (fleck - 0.5f));
  float3 lane = mix (bare, humus, 0.88f * bed.face);
  float3 plain = soil * float3 { 0.525f, 0.455f, 0.360f } *
                 mix (0.94f, 1.04f, fleck) * (1.0f - 0.16f * rut);
  float3 earth = mix (lane, plain, far);

  // Footpaths expose the native peat, sand and rotted needles.
  float peat = gpu_smoothstep (0.42f, 0.86f, bed.damp - 0.4f * bed.stone);
  earth = earth * mix (white, float3 { 0.56f, 0.51f, 0.50f }, native * peat);
  earth = earth * mix (white, float3 { 1.19f, 1.15f, 1.07f }, sand);
  float3 mould = float3 { 0.330f, 0.225f, 0.140f } * mix (0.70f, 1.28f, grain) *
                 mix (0.86f, 1.14f, fleck);
  float litter =
    gpu_smoothstep (mix (0.24f, 0.04f, native),
                    mix (0.66f, 1.0f, native),
                    0.62f * fleck + 0.30f * grain + 0.22f * bed.litter);
  earth =
    mix (earth, mould, 0.80f * bed.litter * mix (0.45f, 1.0f, native) * litter);

  // Wheels rub the lichen off bare slab and polish the backs of roots.
  float3 scour = mix (float3 { 0.565f, 0.53f, 0.50f },
                      float3 { 0.66f, 0.62f, 0.575f },
                      native) *
                 mix (0.80f, 1.16f, grain) * mix (0.90f, 1.08f, fleck);
  float rubbed = mix (rut, gpu_smoothstep (0.06f, 0.62f, rut), native);
  float3 stoneface =
    mix (ground,
         scour,
         gpu_min (0.92f,
                  mix (0.03f, mix (0.66f, 0.90f, native), rubbed) *
                    mix (mix (0.72f, 0.84f, native), 1.12f, fleck)));
  earth = mix (earth, stoneface, bed.slab);
  float3 bark =
    mix (float3 { 0.300f, 0.225f, 0.170f },
         float3 { 0.56f, 0.485f, 0.40f },
         mix (0.45f, 1.0f, rut) * gpu_smoothstep (0.45f, 0.98f, bed.root)) *
    mix (0.80f, 1.16f, grain);
  earth = earth * (1.0f - 0.55f * gpu_smoothstep (0.0f, 0.18f, bed.root));
  earth = mix (earth, bark, gpu_smoothstep (0.16f, 0.40f, bed.root));
  return mix (earth, grass, mix (sod, bed.sod, far));
}
