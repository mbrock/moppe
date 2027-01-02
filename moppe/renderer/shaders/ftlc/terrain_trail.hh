#pragma once

#include "road_colour.hh"
#include "terrain_finish.hh"

struct TreadFrame {
  float4 location; // Station, side, half-width and nine-metre phase.
  float4 history;  // Tangent, past use and upkeep.
  float code, support;
};

inline float path_print (float code) {
  return gpu_max (0.0f, gpu_floor (-0.5f - code));
}

inline TreadFrame worn_way (const float2& position,
                            bool possible,
                            const Uniform<Terrain, 1>& terrain,
                            Storage<float4, 3> road_segments,
                            Storage<unsigned, 4> road_index) {
  float4 found =
    paint_search (terrain, road_segments, road_index, position, possible);
  float4 location = { 0.0f, 0.0f, 0.0f, 0.0f };
  float4 history = { 1.0f, 0.0f, 0.0f, 0.0f };
  float code = 0.0f;
  if (found.w >= 0.0f) {
    PaintRoad road =
      paint_road (terrain, road_segments, road_index, position, found);
    float on = road.along;
    // At a free end the distance becomes radial. Fade the wheel marks.
    float run = road_run (road_index,
                          road_data (terrain.value.roads, unsigned (found.w)));
    float end = run > 0.0f ? gpu_min (on, run - on) : 1.0f;
    float use = road.passage.x * gpu_smoothstep (0.01f, 0.64f, end);
    float half =
      road.footpath > 0.5f && road.bench < 0.5f ? road.half_width : 0.0f;
    location = float4 { on, road.across, half, 9.0f * gpu_fract (on / 9.0f) };
    history = float4 { road.dir.x, road.dir.y, use, road.passage.y };
    code = -1.0f - road.print_style;
  }
  return { location, history, code, 1.0f };
}

// Follow the survey's exact triangle where a drive crosses a graded skirt.
inline TreadFrame carried_tread (const float3& relative,
                                 const float4& paving,
                                 const float4& run,
                                 const float4& way,
                                 bool possible,
                                 const Uniform<Terrain, 1>& terrain,
                                 Storage<float4, 8> nodes) {
  float code = run.w;
  float apron = run.z;
  float edge = gpu_abs (paving.y) - paving.z;
  float4 location = {
    paving.x, paving.y, code < 0.0f ? paving.z : 0.0f, run.y
  };
  float4 history = way;
  float support = apron < 0.0f ? field_agreement (run, way) : 1.0f;
  float4 area = terrain.value.tread_window;
  float pitch = area.z;
  float cells = gpu_floor (0.5f + 2.0f * pitch * terrain.value.road_batter.w);
  float2 p = (swizzle (relative, 0, 2) - swizzle (area, 0, 1)) * pitch;
  float hi = gpu_max (p.x, p.y);
  float lo = gpu_min (p.x, p.y);
  if (cells > 0.0f && possible && code >= 0.0f && apron > 0.0f &&
      edge > 0.70f * apron && lo >= 0.0f && hi < cells) {
    float u = gpu_fract (p.x);
    float v = gpu_fract (p.y);
    unsigned span = unsigned (cells) + 1u;
    unsigned a = unsigned (area.w) + unsigned (p.x) + span * unsigned (p.y);
    unsigned first = 4u * (u + v > 1.0f ? a + span + 1u : a);
    unsigned second = 4u * (a + 1u);
    unsigned third = 4u * (a + span);
    float3 weights = tile_weights (u, v);
    float4 where = tile_value (nodes, first, second, third, weights, 1u);
    float4 sample = tile_value (nodes, first, second, third, weights, 2u);
    history = tile_value (nodes, first, second, third, weights, 3u);
    float fade = gpu_smoothstep (
      0.0f, 0.50f, gpu_min (lo, cells - hi) / gpu_max (pitch, 0.01f));
    support = fade * field_agreement (sample, history) *
              gpu_smoothstep (0.75f * apron, apron + 0.27f, edge);
    location = rgba (rgb (where), sample.y);
    code = sample.w;
  }
  return { location, history, code, support };
}

// The vertex pass reads only heights. The fragment also needs the grade
// across the cut, and the derivatives of each individual tyre block.
inline float bank_grade (const float2& xz,
                         float across,
                         float half_width,
                         const float2& passage,
                         float d) {
  float u = d / gpu_clamp (half_width * 0.185f, 0.09f, 0.185f);
  float cut = gpu_max (0.0f, 1.0f - (u + 0.79f) * (u + 0.79f));
  float heap = gpu_max (0.0f, 1.0f - (u - 0.79f) * (u - 0.79f));
  float rise = 0.137f + 0.103f * passage.x +
               0.165f * (value_noise (xz * 3.75f) - 0.5f) +
               0.092f * (value_noise (xz * 10.25f) - 0.5f);
  return (across < 0.0f ? -4.0f : 4.0f) * rise *
         ((u + 0.79f) * cut - (u - 0.79f) * heap);
}

inline float3
tread_block_gradient (const float2& p, const float2& extent, float rake) {
  float c = 1.0f / gpu_sqrt (1.0f + rake * rake);
  float2 d = turn_uv (p, 1.0f, -rake) * c;
  float2 q = gpu_abs (d) - extent + 0.003f;
  float2 out = gpu_max (q, 0.0f);
  float len = gpu_sqrt (dot (out, out));
  float dist = len + gpu_min (0.0f, gpu_max (q.x, q.y)) - 0.003f;
  float2 n = len > 0.00001f
               ? out / gpu_max (len, 0.00001f)
               : (q.x > q.y ? float2 { 1.0f, 0.0f } : float2 { 0.0f, 1.0f });
  float dx = n.x * (d.x < 0.0f ? -1.0f : 1.0f);
  float dy = n.y * (d.y < 0.0f ? -1.0f : 1.0f);
  return { dist, c * (dx - dy * rake), c * (dy + dx * rake) };
}

inline float3 tyre_face (float along, float side, bool car) {
  float pitch = car ? 0.03813559f : 0.05056180f;
  float turn = along / pitch;
  float sign = side < 0.0f ? -1.0f : 1.0f;
  float row = gpu_floor (turn + 0.5f);
  float trail = turn - row;
  float shift = car ? 0.5f : 0.45f;
  float outer = row + gpu_floor (trail - shift + 0.5f);
  float a = sign * (gpu_fract (row * 0.5f) < 0.5f ? -0.15f : 0.26f);
  float b = sign * (gpu_fract (outer * 0.5f) < 0.5f ? -0.15f : 0.26f);
  float3 centre = tread_block_gradient (
    float2 { pitch * trail, car ? side : side - 0.0166f * sign },
    car ? float2 { 0.0146f, 0.026f } : float2 { 0.013f, 0.013f },
    car ? 0.0f : a);
  float3 block = tread_block_gradient (
    float2 { pitch * (turn - outer - shift),
             side - sign * (car ? 0.061f : 0.0468f) },
    car ? float2 { 0.0146f, 0.027f } : float2 { 0.012f, 0.011f },
    car ? 0.08f * sign : b);
  return centre.x < block.x ? centre : block;
}

inline float3
lug_print_gradient (float station, float side, bool car, float pixel) {
  float3 block = tyre_face (station, side, car);
  float width = 0.0058f + 0.60f * pixel;
  float u = gpu_clamp (0.5f - block.x / (2.0f * width), 0.0f, 1.0f);
  float2 slope = (-3.0f / width) * u * (1.0f - u) * swizzle (block, 1, 2);
  return { slope.x, slope.y, u * u * (3.0f - 2.0f * u) };
}

// Along/across derivatives, signed height and contact. The soil displaced
// by each lug gathers half a pitch ahead, tapering off at the sidewall.
inline float4 rut_section (float station,
                           float side,
                           bool car,
                           float half,
                           float skid,
                           const float2& section,
                           float pixel) {
  float scale = gpu_max (0.02f, half / (car ? 0.101f : 0.065f));
  float px = pixel / scale;
  float u = gpu_abs (side) / half;
  float v = 2.0f * u - 3.0f;
  float q = gpu_max (0.0f, 1.0f - u * u);
  float r = gpu_max (0.0f, 1.0f - v * v);
  float depth = section.x;
  float bank = section.y;
  float visible = (1.0f - skid) * (1.0f - gpu_smoothstep (0.005f, 0.026f, px));
  float3 block = { 0.0f, 0.0f, 0.0f };
  if (u < 1.0f && visible > 0.001f) {
    float on = station / scale;
    float d = side / scale;
    float next = on + (car ? 0.019067795f : 0.02528090f);
    block = visible * (lug_print_gradient (next, d, car, px) -
                       lug_print_gradient (on, d, car, px));
  }
  float push = 0.29f * depth;
  float shoulder = gpu_clamp ((u - 0.49f) / 0.51f, 0.0f, 1.0f);
  float contact = 1.0f - shoulder * shoulder * (3.0f - 2.0f * shoulder);
  float roll = push * block.z;
  float height = -depth * q * q + bank * r * r + roll * contact;
  float slope = (side < 0.0f ? 1.0f : -1.0f) *
                ((-4.0f * depth * u * q + 8.0f * bank * v * r +
                  roll * (6.0f / 0.51f) * shoulder * (1.0f - shoulder)) /
                 half);
  float2 lug = (push / scale) * contact * swizzle (block, 0, 1);
  return { lug.x, slope + lug.y, height, q * q };
}

inline float4 old_wheel (const float2& xz,
                         float line,
                         float across,
                         bool car,
                         float station,
                         const float2& passage,
                         float pixel) {
  float half = car ? 0.101f : 0.065f;
  float4 result = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (gpu_abs (line) < 2.0f * half) {
    float moist = value_noise (xz * 1.375f);
    float crumb = value_noise (xz * 5.0f);
    float left = car && across < 0.0f ? -1.0f : 1.0f;
    float soft = gpu_smoothstep (0.30f, 0.74f, 0.86f * moist + 0.38f * crumb);
    float lay = gpu_smoothstep (0.075f, 0.48f, passage.x) *
                (car ? 0.12f + 0.88f * soft : 1.0f);
    float depth = lay * ((car ? 0.0016f : 0.0036f) + 0.0092f * soft);
    float phase = station + 0.020f * (moist - 0.5f);
    float4 rut = rut_section (phase,
                              line,
                              car,
                              half,
                              0.90f * (1.0f - soft),
                              float2 { depth, 0.39f * depth },
                              pixel + 0.003f * (1.0f - crumb));
    result =
      float4 { rut.x, left * rut.y, rut.z, rut.w * lay * (car ? 0.44f : 1.0f) };
  }
  return result;
}

inline float3 sole_pressure (const float2& point,
                             const float2& radius,
                             float depth,
                             float bars) {
  float2 p = point / radius;
  float2 q = p * p;
  float r = dot (q, q);
  float cup = gpu_max (0.0f, 1.0f - r);
  float rim = gpu_max (0.0f, 1.0f - r / 2.8561f);
  float rise = 0.40f / 1.69f;
  float slope = 8.0f * depth * (cup - (rise / 2.8561f) * rim);
  float height = depth * (rise * rim * rim - cup * cup);
  float phase = 179.52f * point.x;
  float pressure = 1.0f + bars * gpu_sin (phase);
  float rib = height * bars * 179.52f * gpu_cos (phase);
  float2 grade = slope * pressure * (p * q / radius);
  return { grade.x + rib, grade.y, height * pressure };
}

// Fourteen alternating steps span the repeating nine-metre phase.
inline float4 old_step (const float2& xz,
                        float line,
                        float along,
                        float station,
                        const float2& passage,
                        float pixel) {
  float steps = station * (14.0f / 9.0f);
  float foot = gpu_fract (steps * 0.5f) < 0.5f ? -1.0f : 1.0f;
  float phase = (gpu_fract (steps) - 0.5f) * (9.0f / 14.0f);
  float index = gpu_floor (along * (14.0f / 9.0f));
  float pace = gpu_sin (index * 2.198f);
  float splay = foot * (0.091f + 0.036f * pace);
  float x = phase - 0.035f * pace;
  float y = line - foot * (0.090f + 0.027f * gpu_sin (index * 1.392f));
  float4 result = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (gpu_abs (x) < 0.20f && gpu_abs (y) < 0.11f) {
    float damp = value_noise (xz * 1.375f);
    float crumb = value_noise (xz * 5.0f);
    float soft = gpu_smoothstep (0.31f, 0.84f, damp + 0.32f * crumb);
    float lay = gpu_smoothstep (0.035f, 0.42f, passage.x);
    float clear = 1.0f - gpu_smoothstep (0.013f, 0.032f, pixel);
    float depth = lay * clear * (0.0026f + 0.008f * soft);
    float2 p = { x + splay * y, y - splay * x };
    float bars = 0.24f * (1.0f - gpu_smoothstep (0.004f, 0.018f, pixel));
    float3 heel = sole_pressure (
      p - float2 { -0.085f, 0.0f }, float2 { 0.055f, 0.047f }, depth, bars);
    float3 toe = sole_pressure (p - float2 { 0.052f, -0.006f * foot },
                                float2 { 0.091f, 0.058f },
                                0.82f * depth,
                                bars);
    float3 pad = heel + toe;
    result = float4 { pad.x - splay * pad.y,
                      pad.y + splay * pad.x,
                      pad.z,
                      gpu_clamp (-180.0f * pad.z, 0.0f, 1.0f) };
  }
  return result;
}

inline float4 old_rut (const float2& xz,
                       float along,
                       float across,
                       float half_width,
                       float station,
                       float code,
                       const float2& passage,
                       float pixel) {
  float style = path_print (code);
  float line = wheel_line (along, across, half_width, style);
  float4 mark = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (style == 1.0f)
    mark = old_step (xz, line, along, station, passage, pixel);
  else
    mark = old_wheel (xz, line, across, style > 1.5f, station, passage, pixel);
  return mark;
}

inline float grit_share (float distance, float margin, float wear) {
  float edge = gpu_smoothstep (-0.38f, -0.055f, margin);
  float travel = 1.0f - gpu_smoothstep (0.09f, 0.51f, distance);
  float packed = travel * (0.62f + 0.38f * wear);
  return mix (0.66f - 0.46f * packed, 1.0f, edge) *
         (1.0f - gpu_smoothstep (0.018f, 0.18f, margin));
}

inline float4 turf_sample (const float2& phase,
                           float lod,
                           Texture2D<19> detail,
                           Sampler<49> linear_repeat) {
  return sample_bed_rgba (detail,
                          linear_repeat,
                          turn_uv (phase, 0.375f, 0.125f),
                          float2 { 1.0f, 0.0f },
                          gpu_max (0.0f, lod - 1.35f));
}

inline float turf_layer (float d) {
  return gpu_smoothstep (-0.068f, 0.075f, d) *
         (1.0f - gpu_smoothstep (0.51f, 0.92f, d));
}

// The vertex cart_sod returns cover and height; the fragment needs cover
// and the transverse derivative, including the flat tangent at the edge.
inline float2 cart_sod_grade (float on, float ac, float half, float style) {
  float2 result = { 0.0f, 0.0f };
  if (style > 1.5f && half > 1.38f && half < 2.01f && gpu_abs (ac) < 0.72f) {
    float off = ac - track_axis (on, half);
    float pass = value_noise (float2 { 0.47f * on, 7.3f });
    float clumps = value_noise (float2 { 2.26f * on, 5.1f });
    float growth = gpu_smoothstep (2.45f, 5.85f, on) *
                   gpu_smoothstep (0.21f, 0.67f, 0.64f * pass + 0.46f * clumps);
    float width = 0.245f + 0.21f * pass + 0.12f * clumps;
    float u = off / width;
    float h = gpu_max (0.0f, 1.0f - u * u);
    float layer = growth * (0.011f + 0.013f * clumps);
    result = float2 { h * h * growth, -4.0f * layer * (u / width) * h };
  }
  return result;
}

inline GroundFinish close_trail (const float3& base,
                                 const float2& phase,
                                 float foot,
                                 const float4& grain,
                                 const float2& travel,
                                 const float2& normal_axis,
                                 const float3& stamp,
                                 const float2& pos,
                                 float half_width,
                                 float code,
                                 const float2& care,
                                 const GroundPrint& patch,
                                 const float3& sun,
                                 const float3& normal,
                                 Texture2D<19> detail,
                                 Sampler<49> linear_repeat) {
  float on = travel.x;
  float side = travel.y;
  float style = path_print (code);
  float line = wheel_line (on, side, half_width, style);
  float margin = path_margin (pos, side, on, half_width, care);
  float press = 1.0f - gpu_smoothstep (0.08f, 0.5f, gpu_abs (line));
  float bank = gpu_smoothstep (-0.31f, 0.04f, margin);
  float bed = 1.0f - gpu_smoothstep (-0.08f, 0.084f, margin);
  float lod =
    gpu_max (0.0f, 1.442695f * gpu_log (gpu_max (0.25f, 516.0f * foot)));
  float2 p = turn_uv (phase, 0.75f, 0.375f);
  float4 soil = read_grain (detail, linear_repeat, p, lod);
  float pocket = soil.x - 0.5f;
  float bed_lod = deposit_level (patch);
  float4 clast = grit_at (
    phase, gpu_max (0.0f, bed_lod), patch.offset, detail, linear_repeat);
  float4 matrix =
    sand_at (phase, bed_lod + 2.0f, patch.offset, detail, linear_repeat);
  float pore = matrix.z;
  float2 strip = cart_sod_grade (on, side, half_width, style);
  float median = strip.x;
  float loose =
    grit_share (gpu_abs (line), margin, care.x) * (1.0f - 0.77f * median);
  float stone = clast.z;
  float fresh = loose * gpu_smoothstep (0.0004f, 0.0039f, stone);
  float level = 55.0f * loose * stone;
  float grit = clast.w;
  float sand = matrix.w;

  // Compressed clay between the stones is darker and smoother.
  float px = gpu_max (0.0003f, gpu_max (stamp.y, stamp.z));
  float4 mark = old_rut (pos, on, side, half_width, stamp.x, code, care, px);
  float packed = mark.w;
  float fine = 1.0f - 0.25f * press - 0.26f * packed;
  float hole = gpu_max (0.0f, -mark.z) * 54.0f;
  float bead = gpu_max (0.0f, mark.z) * 113.0f;
  float2 left = { -normal_axis.y, normal_axis.x };
  float2 block_n = mark.x * normal_axis + mark.y * left;
  float scarp = bank_grade (pos, side, half_width, care, margin);
  float2 grade = left * (scarp + strip.y) + block_n;
  float sunlight = grit_sun (
    phase, lod, sun, normal, grade, loose, stone, detail, linear_repeat);

  // Root fibres cover the lip; cavities between tufts expose the humus.
  float4 tufts = turf_sample (phase, lod, detail, linear_repeat);
  float lump = tufts.x - 0.388f;
  float blade = tufts.w;
  float edge = margin + 0.088f * lump + 0.092f * pocket + 2.7f * pore;
  float lip = gpu_smoothstep (-0.098f, 0.068f, edge) *
              (1.0f - gpu_smoothstep (0.19f, 0.51f, edge));
  float sod = gpu_max (turf_layer (edge), median);
  float2 slope = grade + loose * swizzle (clast, 0, 1) +
                 fine * (1.0f - 0.7f * fresh) * swizzle (matrix, 0, 1) +
                 (0.05f + 0.16f * bank) *
                   material_slope (soil, float2 { 0.8944f, 0.4472f }) +
                 sod * material_slope (tufts, float2 { 0.94868f, 0.31623f });
  float light =
    gpu_clamp (1.03f + 0.26f * pocket + loose * (0.86f * grit + 0.63f * level) +
                 fine * (0.78f * sand + 205.0f * pore) + 0.22f * bead -
                 0.14f * hole - 0.22f * packed + 1.85f * sod * lump,
               0.36f,
               1.87f);
  float3 clay = base * float3 { 1.023f, 1.036f, 1.058f };
  float3 earth =
    mix (clay, float3 { 0.089f, 0.059f, 0.035f }, bank * bed * 0.37f);
  float3 humus = mix (
    earth, float3 { 0.078f, 0.045f, 0.022f }, lip * (0.40f - 0.44f * lump));
  float3 mineral = fracture_tint (grit - 0.13f, humus);
  float3 soil_tone = mix (humus, mineral, 0.89f * fresh);
  float bare = 1.0f - gpu_smoothstep (-0.12f, 0.08f, lump);
  float3 loam =
    mix (soil_tone, float3 { 0.064f, 0.036f, 0.018f }, 0.49f * bare);
  float3 blade_tip = mix (float3 { 0.128f, 0.136f, 0.032f },
                          float3 { 0.56f, 0.389f, 0.136f },
                          gpu_smoothstep (0.21f, 0.87f, blade));
  float3 live = mix (float3 { 0.106f, 0.091f, 0.034f },
                     float3 { 0.285f, 0.247f, 0.089f },
                     gpu_smoothstep (0.16f, 0.94f, blade));
  float3 pile = mix (
    loam, mix (blade_tip, live, median), gpu_smoothstep (0.08f, 0.84f, blade));
  float3 plain = mix (soil_tone, pile, sod) * light;
  float ao = (1.0f - 0.26f * hole) *
             gpu_clamp (0.98f + level + 0.27f * loose * grit, 0.43f, 1.0f) *
             (1.0f - lip * gpu_clamp (0.38f - 1.5f * lump, 0.1f, 0.72f));
  float near = 1.0f - gpu_smoothstep (0.009f, 0.031f, foot);
  return { mix (base, plain, near),
           near * slope,
           bed * (-0.10f * hole - 0.12f * fresh + 0.046f * bank),
           mix (1.0f, sunlight, near),
           mix (1.0f, ao, near) };
}

inline float3 broken_turf (const float3& base,
                           const float4& impression,
                           const float4& grain) {
  float relief = impression.w;
  float fibre = grain.x - 0.5f;
  float leaf = 1.0f - gpu_smoothstep (0.017f, 0.06f, base.x - base.y);
  float depth = gpu_smoothstep (0.0014f, 0.0068f, -relief + fibre * 0.0025f);
  float grip = gpu_smoothstep (0.37f, 0.66f, grain.w);
  float bank = grip * gpu_smoothstep (0.0013f, 0.0040f, relief);
  float solid = dot (base, float3 { 1.85f, 3.8f, 2.1f }) + 0.77f * fibre;
  float3 clod =
    float3 { 0.134f, 0.085f, 0.047f } * gpu_clamp (0.19f + solid, 0.43f, 2.4f);
  return mix (base, clod, (0.34f + 0.64f * leaf) * (depth + 0.46f * bank));
}

inline float4 rolled_soil (float length,
                           float side,
                           float half,
                           const float2& section,
                           float px,
                           float grain) {
  float d = section.x;
  float slip =
    gpu_clamp ((section.y / gpu_max (0.000001f, d) - 0.4f) / 0.3f, 0.0f, 1.0f);
  float4 print = rut_section (length, side, false, half, slip, section, px);
  float hold = gpu_smoothstep (0.0002f, 0.004f, d);
  float sink = gpu_clamp (-print.z / gpu_max (0.006f, d), -0.5f, 1.5f);
  float tone =
    hold * (print.w * (0.096f + 0.19f * slip + 0.12f * grain) + 0.161f * sink);
  return { print.x, print.y, tone, print.z };
}

// The contact grid is relative to the eye. Resolve a single closest
// capsule before shading, so adjacent end caps do not double the load.
inline float4 tyre_contact (const float3& relative,
                            float pixel,
                            float grain,
                            float held,
                            const Uniform<Terrain, 1>& terrain,
                            Storage<float4, 12> contacts) {
  float header = terrain.value.road_batter.z;
  float2 p = swizzle (relative, 0, 2);
  float radius2 = dot (p, p);
  float4 hit = { 1.0f, 0.0f, 0.0f, 0.0f };
  if (header > 0.0f && radius2 < 576.0f && pixel < 0.14f && held > 0.0f) {
    unsigned start = unsigned (header);
    float4 area = gpu_load (contacts, start);
    float2 cell = gpu_floor (p - swizzle (area, 0, 1));
    bool inside =
      cell.x >= 0.0f && cell.y >= 0.0f && cell.x < area.z && cell.y < area.w;
    float slot = inside ? cell.x + cell.y * area.z : 0.0f;
    // Row zero is the only valid row on the first frame.
    float4 span =
      gpu_load (contacts, inside ? start + 1u + unsigned (slot) : 0u);
    unsigned count = inside ? unsigned (span.y) : 0u;
    for (unsigned k = 0u; k < count; ++k) {
      unsigned i = unsigned (span.x) + k * 3u;
      float4 a = gpu_load (contacts, i);
      float4 b = gpu_load (contacts, i + 1u);
      float2 d = p - swizzle (a, 0, 1);
      float2 axis = swizzle (a, 2, 3);
      float s = gpu_clamp (dot (d, axis), 0.0f, b.x);
      float2 delta = d - s * axis;
      float side = d.y * axis.x - d.x * axis.y;
      float gap = gpu_sqrt (dot (delta, delta)) - b.z;
      if (gap < hit.x && gap < b.z)
        hit = float4 { gap, float (i), s, side };
    }
  }
  float4 trace = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (hit.y > 0.0f) {
    unsigned i = unsigned (hit.y);
    float2 axis = swizzle (gpu_load (contacts, i), 2, 3);
    float2 left = { -axis.y, axis.x };
    float4 b = gpu_load (contacts, i > 0u ? i + 1u : 0u);
    float4 c = gpu_load (contacts, i > 0u ? i + 2u : 0u);
    float along = hit.z;
    float half = gpu_max (0.0001f, b.z);
    float2 section = mix (
      swizzle (c, 0, 1), swizzle (c, 2, 3), along / gpu_max (0.0001f, b.x));
    float radius = hit.x + half;
    float side = hit.w < 0.0f ? -radius : radius;
    float4 depth = rolled_soil (along + b.y, side, half, section, pixel, grain);
    float cover = held * (1.0f - gpu_smoothstep (324.0f, 576.0f, radius2)) *
                  (1.0f - gpu_smoothstep (0.03f, 0.14f, pixel));
    float2 grade = axis * depth.x + left * depth.y;
    trace = cover * float4 { grade.x, grade.y, depth.z, depth.w };
  }
  return trace;
}
