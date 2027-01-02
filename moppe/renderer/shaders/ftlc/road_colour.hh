#pragma once

#include "ground_surface.hh"
#include "pavement.hh"
#include "plant_cull.hh"
#include "road_paint.hh"
#include "roadbed.hh"

// Keep a distant line about two pixels wide, fading by the square root of
// its true share of that band.
float line_cover (float d, float edge, float width) {
  float drawn = gpu_max (edge, 1.5f * width);
  return road_cover (d, drawn, width) * gpu_sqrt (edge / drawn);
}

// Coarse grit gathers on the rims of the swept wheel lanes.
float3 gravel_grains (
  const float4& micro, float fleck, float along, float across, float is_track) {
  float grain = micro.x;
  float pebble = micro.w;
  float3 stone = mix (float3 { 0.38f, 0.33f, 0.27f },
                      float3 { 0.70f, 0.63f, 0.52f },
                      stone_tone (pebble));
  float shifted = across - wheel_drift (along);
  float wheel = gpu_abs (gpu_abs (shifted) - mix (1.2f, 0.78f, is_track));
  float line = wheel + 0.34f * (fleck - 0.5f) + 0.13f * (grain - 0.5f);
  float worn = 1.0f - gpu_smoothstep (0.12f, 0.51f, line);
  float rim = 1.0f - gpu_smoothstep (0.035f, 0.18f, gpu_abs (line - 0.34f));
  float chips =
    mix (0.235f, 0.047f, worn) + 0.17f * rim * mix (0.3f, 1.5f, grain);
  float3 fines = mix (float3 { 0.45f, 0.375f, 0.290f },
                      float3 { 0.61f, 0.535f, 0.425f },
                      fleck) *
                 mix (0.79f, 1.16f, grain);
  return mix (fines * (1.0f + 0.112f * worn - 0.14f * rim +
                       0.24f * chips * (pebble - 0.48f)),
              stone,
              chips * stone_face (pebble));
}

float3 ballast_color (
  const float4& micro, float fleck, float edge, float paved, float width) {
  float grain = micro.x;
  float pebble = micro.w;
  float3 chip = mix (float3 { 0.36f, 0.32f, 0.27f },
                     float3 { 0.67f, 0.61f, 0.51f },
                     stone_tone (pebble));
  float3 fill = mix (
    float3 { 0.42f, 0.355f, 0.28f }, float3 { 0.59f, 0.515f, 0.41f }, fleck);
  float3 stones = mix (fill * mix (0.77f, 1.14f, grain),
                       chip,
                       mix (0.12f, 0.31f, fleck) * stone_face (pebble));
  float lip = 0.04f + 0.044f * (grain - 0.5f);
  float seam = paved * road_cover (gpu_abs (edge - lip), 0.053f, width);
  return stones *
         mix (float3 { 1.0f, 1.0f, 1.0f },
              float3 { 1.15f, 1.105f, 1.064f },
              paved) *
         (1.0f - seam * 0.23f);
}

float shoulder_cover (float edge, float shoulder, float grain, float fleck) {
  float ragged = 0.86f * (fleck - 0.5f) + 0.38f * (grain - 0.5f);
  return 1.0f - gpu_smoothstep (
                  0.20f, 1.0f, edge / gpu_max (0.01f, shoulder) + ragged);
}

// Turf reclaims the square corners at an open gravel end, not the ruts.
float gravel_end_cover (float along,
                        float across,
                        float half_width,
                        float run,
                        float paved,
                        float track,
                        float grain,
                        float fleck) {
  float gap = gpu_min (along, run - along);
  float cover = 1.0f;
  if (run > 0.0f && gap < 2.0f && paved + track < 0.5f) {
    float outside = gpu_abs (across) - 0.5f * half_width;
    float spread = gap * (1.1f + 0.38f * gap);
    float ragged = 0.68f * (fleck - 0.5f) + 0.34f * (grain - 0.5f);
    cover = 1.0f - gpu_smoothstep (0.0f, 0.5f, outside) *
                     gpu_smoothstep (-0.22f, 0.28f, outside - spread + ragged);
  }
  return cover;
}

// Probe one metre past the end. A junction can end the run without
// narrowing the carriageway.
bool gravel_meets_track (const Uniform<Terrain, 1>& terrain,
                         Storage<float4, 3> segments,
                         Storage<unsigned, 4> index,
                         const float2& xz,
                         const PaintRoad& road,
                         float run) {
  float2 left = { -road.dir.y, road.dir.x };
  float2 on_line = xz - left * road.across;
  float step =
    road.along < 0.5f * run ? -1.0f - road.along : 1.0f + (run - road.along);
  float2 probe = on_line + road.dir * step;
  float4 ahead = paint_nearest (terrain, segments, index, probe, true);
  unsigned next = unsigned (gpu_max (0.0f, ahead.w));
  float4 row = gpu_load (segments, next * 3u + 1u);
  return ahead.w >= 0.0f && row.w == 4.0f;
}

// The paved road wins to the edge of its shoulder. Find the joining
// lane beyond that edge, then evaluate its gravel at the original point.
float3 junction_mouth (const Uniform<Terrain, 1>& terrain,
                       Storage<float4, 3> segments,
                       Storage<unsigned, 4> index,
                       const float2& xz,
                       const PaintRoad& road,
                       float influence,
                       const float3& earth,
                       const float4& micro,
                       float fleck) {
  float gap = gpu_abs (road.across) - road.half_width;
  float span = road.shoulder;
  float3 result = earth;
  if (influence > 0.01f && road.paved > 0.5f && gap > -0.15f &&
      gap < span + 0.45f) {
    float2 out =
      float2 { -road.dir.y, road.dir.x } * (road.across >= 0.0f ? 1.0f : -1.0f);
    float2 probe = xz + out * (span + 0.27f - gap);
    float4 hit = paint_nearest (terrain, segments, index, probe, true);
    PaintRoad branch = paint_road (terrain, segments, index, xz, hit);
    float angle = gpu_abs (dot (road.dir, branch.dir));
    float flare = 0.72f * (1.0f - gpu_smoothstep (-0.10f, span + 0.35f, gap));
    float margin = gpu_abs (branch.across) - branch.half_width - flare;
    float cover =
      shoulder_cover (margin, 0.15f + branch.shoulder, micro.x, fleck);
    float step_y = gpu_abs (branch.centre - road.centre);
    float mouth = branch.found * (1.0f - branch.footpath) *
                  (1.0f - gpu_smoothstep (1.8f, 2.4f, step_y)) *
                  (1.0f - gpu_smoothstep (0.963f, 0.995f, angle)) *
                  gpu_smoothstep (0.01f, 0.65f, influence) *
                  (1.0f - gpu_smoothstep (span, span + 0.45f, gap)) * cover;
    float3 loose = gravel_grains (micro,
                                  fleck,
                                  branch.along,
                                  branch.across,
                                  bed_narrow (branch.half_width));
    float3 surface =
      mix (loose, loose * float3 { 0.73f, 0.81f, 0.90f }, branch.paved);
    result = mix (earth, surface, mouth);
  }
  return result;
}

float3 road_albedo (const float3& ground,
                    float across,
                    float along,
                    float half_width,
                    float shoulder,
                    float paved,
                    const Roadbed& bed,
                    const float4& look,
                    const float4& work,
                    const float4& micro,
                    const float4& meso,
                    float edge_width,
                    float run,
                    const float2& pixel,
                    float retained) {
  float d = gpu_abs (across);
  float fleck = meso.x;
  float far = gpu_smoothstep (0.3f, 1.5f, edge_width);
  float3 gravel = ground;
  if (paved < 1.0f)
    gravel = roadbed_colour (bed, ground, micro, fleck, far);
  float3 tar = gravel;
  if (paved > 0.0f)
    tar = marked_pavement (pavement_coat (along,
                                          across,
                                          half_width,
                                          look,
                                          work,
                                          micro,
                                          meso,
                                          edge_width,
                                          run,
                                          along,
                                          pixel,
                                          retained));
  float margin = d - half_width;
  float3 ballast = ballast_color (micro, fleck, margin, paved, edge_width);
  float3 lane_top = mix (ballast, tar, look.x);
  float3 carriage = mix (gravel, lane_top, paved);
  float cover =
    mix (1.0f, shoulder_cover (margin, shoulder, micro.x, fleck), paved);
  float3 verge = mix (ground, carriage, mix (cover, 1.0f, far));
  float edge = half_width + shoulder + 0.25f * (fleck - 0.5f);
  return mix (ground, verge, line_cover (d, edge, edge_width));
}

// A cutting exposes till scored by rills; a fill is looser made ground.
float3 earthwork_albedo (const float3& ground,
                         const float4& faces,
                         const float4& micro,
                         const float4& meso) {
  float stones =
    stone_face (micro.w) * gpu_smoothstep (0.40f, 0.60f, stone_tone (micro.w));
  float rill = gpu_smoothstep (
    0.55f, 0.85f, value_noise (float2 { faces.z * 1.3f, faces.w * 0.12f }));
  float grain = mix (0.88f, 1.06f, micro.x);
  float3 till = mix (mix (float3 { 0.60f, 0.50f, 0.37f },
                          float3 { 0.70f, 0.61f, 0.46f },
                          meso.x) *
                       grain * (1.0f - 0.22f * rill),
                     float3 { 0.60f, 0.59f, 0.55f },
                     0.8f * stones);
  float3 made = mix (float3 { 0.50f, 0.42f, 0.32f } * grain,
                     float3 { 0.56f, 0.54f, 0.50f },
                     0.7f * stones);
  return mix (mix (ground, till, faces.x), made, faces.y);
}

// Cut, fill and road coordinates. Use the same batters as plant culling.
float4 road_earthwork (const Uniform<Terrain, 1>& terrain,
                       Storage<float4, 3>,
                       Storage<unsigned, 4>,
                       const PaintRoad& road,
                       const float2& xz,
                       float height) {
  float across = gpu_abs (road.across);
  float formation =
    gpu_max (road.half_width + road.shoulder, 1.01f * terrain.value.scale.x);
  float rise =
    height - (road.centre - terrain.value.road_shape.z * road.half_width);
  float2 faces =
    road.found * (1.0f - gpu_max (road.footpath, road.bench)) *
    gpu_smoothstep (0.0f, 0.85f, across - formation) *
    (1.0f - gpu_smoothstep (9.0f, 11.5f, across)) *
    earthwork_faces (xz, rise, across - formation, terrain.value.road_batter);
  return { faces.x, faces.y, road.along, across };
}

// Tread and deck clearance, then the mown verge beyond the shoulder.
float2 road_margins (const PaintRoad& road, const float2& xz) {
  float d = gpu_abs (road.across);
  float built = road.found * (1.0f - road.footpath);
  float half = road.half_width;
  float tread = half + road.shoulder;
  float fray = 0.9f * (value_noise (xz * 0.7f) - 0.5f);
  float inward = tread - 0.05f - d;
  if (road.footpath > 0.5f)
    inward = (half >= 2.01f ? 0.95f : 0.0f) -
             path_margin (xz, road.across, road.along, half, road.passage);
  float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
  float mow = (1.0f - 0.55f * bed_narrow (half)) * (1.0f - 0.93f * foot) *
              mix (0.36f, 1.0f, road.passage.y);
  float edge = gpu_smoothstep (tread + mix (0.25f, 1.6f, road.paved),
                               tread + mix (1.30f, 3.0f, road.paved),
                               d + fray);
  return { gpu_max (road.found, road.deck) * (inward >= 0.0f ? 1.0f : 0.0f),
           built * mow * (1.0f - edge) };
}

// The two turns into a drive sweep 4.2 m arcs, the tyres 1.6 m apart.
float3 drive_sweep (const float2& gate) {
  float3 fan = { 0.0f, 0.0f, 0.0f };
  if (dot (gate, gate) < 56.0f) {
    float x = gpu_abs (gate.x);
    float z = gate.y;
    float p = gpu_max (0.0f, 4.2f - x);
    float q = gpu_max (0.0f, 4.2f - z);
    float near = gpu_sqrt (p * p + q * q) - 4.2f;
    float far = gpu_sqrt ((4.2f + x) * (4.2f + x) + q * q) - 4.2f;
    float rut =
      gpu_min (gpu_abs (gpu_abs (near) - 0.80f), gpu_abs (far - 0.80f));
    float tyre = 1.0f - gpu_smoothstep (0.064f, 0.55f, rut);
    float edge = gpu_smoothstep (1.38f, 1.96f, gpu_abs (near));
    float wide = gpu_smoothstep (-1.32f, 0.78f, z) *
                 (1.0f - gpu_smoothstep (2.85f, 4.92f, x)) *
                 (1.0f - gpu_smoothstep (2.85f, 5.2f, z));
    fan = float3 { wide * (1.0f - edge), tyre, edge };
  }
  return fan;
}

float3 turn_in_soil (const float3& base,
                     const float3& fan,
                     const PaintRoad& road,
                     const float4& micro,
                     float fleck) {
  float3 result = base;
  float reach = fan.x;
  if (reach > 0.001f && road.found > 0.5f) {
    float edge = gpu_abs (road.across) - road.half_width;
    float keep = gpu_max (bed_narrow (road.half_width), road.footpath);
    float stone = mix (gpu_smoothstep (-1.05f, 0.42f, edge),
                       gpu_smoothstep (0.05f, 0.61f, edge),
                       road.paved);
    float bare = mix (stone, 1.0f, keep);
    float grit = gpu_smoothstep (0.49f, 0.78f, micro.w);
    float3 till = mix (float3 { 0.465f, 0.396f, 0.318f },
                       float3 { 0.597f, 0.523f, 0.44f },
                       fan.y);
    float3 stones = mix (till, float3 { 0.60f, 0.553f, 0.49f }, grit * 0.30f);
    float light = 1.0f + 0.25f * (micro.x - 0.5f) + 0.22f * (fleck - 0.5f);
    float spread = gpu_clamp (
      reach + 0.61f * (fleck - 0.5f) * reach * (1.0f - reach), 0.0f, 1.0f);
    result = mix (base, stones * light, bare * spread);
  }
  return result;
}

float wheel_line (float along,
                  float across,
                  float half_width,
                  float print_style) {
  float off = across - track_axis (along, half_width);
  return print_style > 1.5f ? gpu_abs (off) - 0.80f
                            : (half_width > 2.01f ? off - 1.10f : off);
}

float3 footpath_albedo (const float3& ground,
                        const float2& xz,
                        float across,
                        float along,
                        float half_width,
                        float print_style,
                        const float2& passage,
                        const float4& micro,
                        const float4& meso,
                        float edge_width) {
  float fleck = meso.x - 0.5f;
  float grain = micro.x - 0.5f;
  float wear = passage.x;
  float margin = path_margin (xz, across, along, half_width, passage);
  float rag = 0.13f * grain + 0.058f * (micro.w - 0.48f);
  float face = margin + rag;
  float half = gpu_min (half_width, 1.5f);
  float rim = gpu_smoothstep (-0.55f * half, 0.02f, face);
  float line = wheel_line (along, across, half_width, print_style);
  float rut = gpu_abs (line + 0.13f * fleck + 0.087f * grain);
  float press =
    1.0f - gpu_smoothstep (0.05f, gpu_min (0.84f, 0.90f * half), rut);
  float kept = press * (0.5f + 0.5f * wear);
  float3 till = mix (
    float3 { 0.428f, 0.361f, 0.286f }, float3 { 0.562f, 0.481f, 0.38f }, kept);
  bool pair = print_style > 1.5f;
  if (pair)
    till = mix (till, float3 { 0.632f, 0.547f, 0.436f }, 0.59f * press);
  float3 clay = mix (till,
                     float3 { 0.94f, 0.74f, 0.54f } * till,
                     half_width >= 2.01f ? 1.0f : 0.0f);
  float3 soil = mix (clay, float3 { 0.312f, 0.239f, 0.169f }, 0.64f * rim);
  float loose = gpu_max (0.89f * rim, 0.60f * (1.0f - press));
  float stone =
    gpu_smoothstep (0.51f, 0.77f, micro.w) * (0.025f + 0.24f * loose);
  float3 dust = mix (soil, float3 { 0.556f, 0.519f, 0.465f }, stone) *
                (1.0f + mix (0.36f, 0.19f, kept) * grain + 0.18f * fleck);
  float scuff = line_cover (rut, 0.078f, gpu_max (0.026f, edge_width)) *
                gpu_smoothstep (0.18f, 0.61f, wear + 0.75f * fleck);
  float3 earth = dust * (1.0f - (pair ? 0.051f : 0.088f) * scuff);

  // Grass returns through neglected tread and on the cart track's crown.
  float crown = 0.52f * cart_sod (along, across, half_width, print_style).x;
  float keep = gpu_max (0.30f * wear, passage.y);
  float roots = (1.0f - gpu_smoothstep (0.16f, 0.59f, keep)) *
                gpu_smoothstep (0.15f, 0.57f, 0.24f * loose + grain + fleck) *
                (1.0f - 0.86f * press);
  float cover = line_cover (gpu_max (0.0f, half_width + face),
                            half_width,
                            gpu_max (0.014f, edge_width));
  return mix (ground, earth, cover * (1.0f - gpu_max (crown, roots)));
}
