#pragma once

#include "survey.hh"
#include "terrain_vertex.hh"

struct Asphalt {
  float2 slope;
  float4 look; // Cover, open crack, sealed crack and pothole.
  float4 work; // Polish, repair, tyre distance and side.
  float rough, grit;
};

// Box-filtered coverage of a stripe, in metres in the road frame.
inline float road_cover (float d, float edge, float width) {
  return gpu_clamp ((gpu_min (d + width, edge) - gpu_max (d - width, -edge)) /
                      (2.0f * width),
                    0.0f,
                    1.0f);
}

// Both tyres drift together. Narrow roads share the centre lane.
inline float2 paved_wheel (float along, float across, float half) {
  float lane = half < 2.85f ? 0.0f : gpu_min (2.1f, 0.55f * half);
  float d = (lane > 0.0f ? gpu_abs (across) : across) - lane;
  float2 wheel = { 1.0f, 0.0f };
  if (half >= 1.32f && gpu_abs (gpu_abs (d) - 0.76f) < 0.55f) {
    float drift = 0.083f * gpu_sin (along * 0.131f) +
                  0.055f * gpu_sin (1.37f + along * 0.236f);
    float at = d - drift;
    wheel = float2 { gpu_abs (at) - 0.76f, at < 0.0f ? -1.0f : 1.0f };
  }
  return wheel;
}

// Unlike the height-only shadow pass, keep the slope and rut depth.
inline float3 paved_flow (float along, float across, const float2& wheel) {
  float u = wheel.x / 0.145f;
  float3 flow = { 0.0f, 0.0f, 0.0f };
  if (gpu_abs (u) < 2.0f) {
    float side = across < 0.0f ? -1.0f : 1.0f;
    float depth = 0.0042f + 0.0021f * gpu_sin (along * 0.405f + 0.73f * side) +
                  0.0013f * gpu_sin (along * 1.31f + 1.74f * wheel.y);
    float h = gpu_max (0.0f, 1.0f - u * u);
    float b = 1.0f - 0.25f * u * u;
    flow = depth *
           float3 { b * b - 2.0f * h * h, u * (8.0f * h - b) / 0.145f, 1.0f };
  }
  return flow;
}

inline float2 paved_lane (float along, float across, float half) {
  float2 wheel = paved_wheel (along, across, half);
  float3 flow = paved_flow (along, across, wheel);
  float out = half < 2.85f ? 1.0f : wheel.y;
  return { 0.145f + flow.x, out * flow.y };
}

inline float resolved (float frequency, float footprint) {
  return 1.0f - gpu_smoothstep (0.25f, 0.6f, frequency * footprint);
}

// Keep the gradient in road metres. Unresolved octaves fall to their mean.
inline float3 crack_noise (const float2& on,
                           const float2& freq,
                           const float2& offset,
                           float footprint) {
  float3 a = value_noise_gradient (on * freq + offset);
  float2 f2 = freq * 2.7f;
  float2 f3 = freq * 7.3f;
  float w2 = 0.35f * resolved (f2.y, footprint);
  float w3 = 0.16f * resolved (f3.y, footprint);
  float3 b = value_noise_gradient (on * f2 + float2 { 4.1f, 1.9f } + offset);
  float3 c = value_noise_gradient (on * f3 + float2 { 9.7f, 6.3f } + offset);
  return float3 { a.x, a.y * freq.x, a.z * freq.y } +
         w2 * float3 { b.x - 0.5f, b.y * f2.x, b.z * f2.y } +
         w3 * float3 { c.x - 0.5f, c.y * f3.x, c.z * f3.y };
}

inline float crack_line (const float3& n, float half, float footprint) {
  float2 slope = swizzle (n, 1, 2);
  float dist =
    gpu_abs (n.x - 0.5f) / gpu_max (gpu_sqrt (dot (slope, slope)), 0.001f);
  return road_cover (dist, half, 0.5f * footprint);
}

inline float2 step_slope (const float3& n, float low, float high) {
  float k = gpu_clamp ((n.x - low) / (high - low), 0.0f, 1.0f);
  return (6.0f * k * (1.0f - k) / (high - low)) * swizzle (n, 1, 2);
}

// Signed gap, half-opening and remaining length of a construction joint.
inline float3 road_split (float along,
                          float across,
                          float half_width,
                          float old,
                          float half,
                          float footprint) {
  float d = gpu_abs (across);
  float edge = d - (half_width - 0.456f);
  bool centre = d < 0.18f;
  float gap = centre ? across : edge;
  float reach = 0.113f + half + 0.5f * footprint;
  float3 split = { 1.0f, 0.001f, 0.0f };
  if (gpu_abs (gap) < reach && (centre || old > 0.0f)) {
    float k = centre ? 2.2f : (across < 0.0f ? 4.7f : 5.5f);
    float bow = value_noise (float2 { 0.351f * along, k }) - 0.5f;
    float n = value_noise (float2 { 2.21f * along, k }) - 0.5f;
    float chip = value_noise (float2 { 13.5f * along, k }) - 0.5f;
    float age = value_noise (float2 { along * 0.206f, k + 1.37f });
    float end = centre ? gpu_smoothstep (0.63f, 0.79f, age)
                       : old * gpu_smoothstep (0.205f, 0.55f, age + n * 0.33f);
    float shift =
      0.155f * bow + 0.041f * n + 0.016f * chip * resolved (13.5f, footprint);
    float width = half * (0.84f + 0.74f * chip + 0.50f * n);
    split = float3 { gap - shift, width, end };
  }
  return split;
}

// Use the short paint station to locate millimetre-wide transverse cracks.
inline float
slab_break (float along, float across, float station, float half, float pixel) {
  float k = gpu_floor (along / 4.5f);
  float step = 4.5f * gpu_fract (station / 4.5f) - 2.25f;
  float seed = value_noise (float2 { k, 14.0f });
  float dist = step - 2.67f * (seed - 0.5f);
  float line = 0.0f;
  if (gpu_abs (dist) < 0.69f + pixel) {
    float n = value_noise (float2 { k, across * 2.45f });
    float tip = value_noise (float2 { 0.18f * across, k });
    float jag = value_noise (float2 { k, across * 16.0f });
    float angle =
      (seed - 0.5f) * 0.8f * gpu_clamp (0.32f * across, -1.0f, 1.0f);
    float shift = angle + 0.21f * (n - 0.5f) +
                  0.041f * (jag - 0.5f) * resolved (16.0f, pixel);
    float open = gpu_smoothstep (0.31f, 0.57f, tip + 0.23f * (n - 0.5f));
    float width = half * (0.65f + 0.63f * jag);
    line = open * road_cover (dist - shift, width, 0.5f * pixel);
  }
  return line;
}

inline float wearing_edge (float along, float across) {
  float a = value_noise (float2 { 0.81f * along, 0.71f * across });
  float b = value_noise (float2 { 4.93f * along, 0.38f * across });
  float c = value_noise (float2 { 16.8f * along, 0.52f * across });
  return 0.036f * (a - 0.5f) + 0.020f * (b - 0.5f) + 0.010f * (c - 0.5f);
}

// Where a grader cut out the old lane, its weathering goes with it.
inline Asphalt asphalt (float along,
                        float across,
                        float half,
                        float station,
                        float footprint,
                        float retained) {
  float2 on = { along, across };
  float d = gpu_abs (across);
  float old = gpu_smoothstep (
    0.35f, 0.55f, value_noise (on * 0.08f + float2 { 3.7f, 9.1f }));
  float2 wheel = paved_wheel (along, across, half);
  float wear =
    retained * (1.0f - gpu_smoothstep (0.062f, 0.41f, gpu_abs (wheel.x)));
  float crumble = half;
  if (gpu_abs (d - half) < 0.68f)
    crumble += wearing_edge (along, across);
  float cover = road_cover (d, crumble, gpu_max (0.5f * footprint, 0.007f));
  float ravel = retained * (1.0f - gpu_smoothstep (0.1f, 0.6f, crumble - d)) *
                (0.4f + 0.6f * old);

  // Patches stand proud. Holes break through ageing wheel paths and edges.
  float3 pn =
    value_noise_gradient (on * float2 { 0.07f, 0.3f } + float2 { 5.1f, 2.3f });
  pn = float3 { pn.x, pn.y * 0.07f, pn.z * 0.3f };
  float patch = retained * gpu_smoothstep (0.68f, 0.74f, pn.x);
  float2 patch_slope = retained * 0.006f * step_slope (pn, 0.68f, 0.74f);
  float where = gpu_max (wear, gpu_smoothstep (half - 1.0f, half - 0.3f, d)) *
                retained * old * (1.0f - patch);
  float3 hn = { 0.0f, 0.0f, 0.0f };
  if (where > 0.0f)
    hn = hole_noise (on, footprint);
  float2 slope = swizzle (hn, 1, 2);
  float edge =
    gpu_max (0.5f * footprint * gpu_sqrt (dot (slope, slope)), 0.006f);
  float hole = where * gpu_smoothstep (0.93f - edge, 0.93f + edge, hn.x);
  float2 hole_slope = -0.12f * where * step_slope (hn, 0.91f, 0.95f) *
                      (1.0f - gpu_smoothstep (0.05f, 0.2f, footprint));

  // Bitumen seals both the joints and the finer cracks in the wheel paths.
  float seal =
    gpu_smoothstep (0.68f, 0.74f, value_noise (float2 { along * 0.02f, 1.7f }));
  float width =
    mix (0.0025f, mix (0.008f, 0.016f, value_noise (on * 1.3f)), seal);
  float blocks = 0.0f;
  if (old * retained > 0.0f)
    blocks = old * old * slab_break (along, across, station, width, footprint) *
             resolved (0.9f, footprint);
  float alligator = 0.0f;
  if (old > 0.1f && wear > 0.1f) {
    float3 n = crack_noise (
      on, float2 { 1.28f, 2.4f }, float2 { 2.9f, 6.1f }, footprint);
    alligator = old * wear * wear * crack_line (n, 0.80f * width, footprint) *
                resolved (2.4f, footprint);
  }
  float3 split = road_split (along, across, half, old, width, footprint);
  float joint = split.z * road_cover (split.x, split.y, 0.5f * footprint);
  float crack = retained * (1.0f - hole) * (1.0f - patch) * cover *
                gpu_max (gpu_max (blocks, alligator), joint);
  float polish = wear * (0.29f + 0.28f * old + 0.31f * pn.x +
                         0.20f * value_noise (on * float2 { 1.28f, 5.2f }));
  float binder = mix (0.748f, 0.79f, retained);
  float rough =
    mix (mix (mix (binder, 0.487f, polish), 0.62f, patch), 0.88f, ravel);
  rough = mix (mix (rough, 0.32f, crack * seal), 0.92f, hole);
  float grit =
    (1.0f + 1.5f * ravel - 0.5f * wear - 0.4f * patch + hole) * cover;
  return { (patch_slope + hole_slope) * cover,
           float4 { cover, crack * (1.0f - seal), crack * seal, hole },
           float4 { wear, patch, wheel.x, wheel.y },
           mix (0.9f, rough, cover),
           grit };
}

inline Asphalt asphalt_where (bool test,
                              float along,
                              float across,
                              float half,
                              float station,
                              float footprint,
                              float retained) {
  Asphalt finish = { float2 { 0.0f, 0.0f },
                     float4 { 0.0f, 0.0f, 0.0f, 0.0f },
                     float4 { 0.0f, 0.0f, 1.0f, 0.0f },
                     0.9f,
                     0.0f };
  if (test)
    finish = asphalt (along, across, half, station, footprint, retained);
  return finish;
}

// Filter along and across separately: a single pixel may span a metre
// along the lane yet only centimetres across it.
inline float road_marking (float along,
                           float across,
                           float half,
                           float run,
                           float paint_on,
                           const float2& paint_pixel,
                           float retained) {
  float d = gpu_abs (across);
  float painted = run > 0.0f
                    ? gpu_smoothstep (7.0f, 9.0f, gpu_min (along, run - along))
                    : 1.0f;
  float edge_paint = gpu_max (painted, 1.0f - retained);
  float highway = gpu_smoothstep (3.5f, 3.9f, half);
  float across_px = gpu_max (0.0025f, paint_pixel.y);
  float along_px = gpu_max (0.004f, paint_pixel.x);
  float dash = gpu_abs (9.0f * gpu_fract (paint_on / 9.0f) - 1.75f);
  float ends = mix (road_cover (dash, 1.50f, along_px),
                    0.33333f,
                    gpu_smoothstep (0.75f, 2.6f, along_px));
  float centre = run < 0.0f ? 0.0f : ends * road_cover (d, 0.075f, across_px);
  float edge = road_cover (gpu_abs (d - (half - 0.32f)), 0.060f, across_px);
  float stripe = gpu_max (painted * centre, 0.98f * edge_paint * edge);
  return highway * stripe * (1.0f - gpu_smoothstep (0.28f, 0.85f, across_px));
}

// RGB holds the unmarked pavement. W is the mean paint coverage.
inline float4 pavement_coat (float along,
                             float across,
                             float half,
                             const float4& look,
                             const float4& work,
                             const float4& micro,
                             const float4& meso,
                             float edge_width,
                             float run,
                             float paint_on,
                             const float2& paint_pixel,
                             float retained) {
  float grain = micro.x;
  float fleck = meso.x;
  float wear = work.x;
  float2 on = { along, across };
  float tone =
    mix (0.44f + 0.31f * (grain - 0.5f), value_noise (on * 0.35f), retained);
  float mended = 0.8f * work.y;
  float3 tar = mix (mix (float3 { 0.353f, 0.317f, 0.271f },
                         float3 { 0.422f, 0.385f, 0.335f },
                         tone) *
                      mix (0.97f, 1.025f, grain) * (1.0f + 0.074f * wear),
                    float3 { 0.269f, 0.251f, 0.228f },
                    0.7f * mended);
  float crown = micro.w - 0.48f;
  float exposed = (1.0f - mended) * (0.052f + 0.028f * wear);
  tar = tar * (1.0f + exposed * crown + 0.108f * (grain - 0.5f));
  tar = tar * (1.0f - 0.22f * look.y);
  tar = mix (tar, float3 { 0.24f, 0.235f, 0.225f }, 0.8f * look.z);

  // A pothole's broken rim shadows the dusty base course inside it.
  float3 base = mix (float3 { 0.29f, 0.27f, 0.23f },
                     float3 { 0.35f, 0.33f, 0.29f },
                     fleck) *
                mix (0.85f, 1.12f, grain) *
                (1.0f - 0.45f * (1.0f - gpu_smoothstep (0.3f, 1.0f, look.w)));
  tar = mix (tar, base, look.w);
  float stripe =
    road_marking (along, across, half, run, paint_on, paint_pixel, retained);
  float scuff = 0.0f;
  if (stripe > 0.0f)
    scuff = mix (0.82f, 0.99f, value_noise (on * float2 { 0.42f, 2.8f }));
  float pit = gpu_smoothstep (0.60f, 0.87f, grain + 0.16f * fleck) *
              (1.0f - gpu_smoothstep (0.02f, 0.095f, edge_width));
  float paint_fade = (1.0f - look.w) * scuff * (1.0f - 0.38f * pit);
  return rgba (tar, stripe * paint_fade);
}

inline float3 marked_pavement (const float4& coat) {
  return mix (rgb (coat), float3 { 0.945f, 0.898f, 0.799f }, 0.882f * coat.w);
}
