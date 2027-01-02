#pragma once

#include "boulder_skin.hh"
#include "enclosed.hh"
#include "ground_detail.hh"
#include "rain.hh"
#include "terrain_finish.hh"

inline float3 stone_phase (const float3& relative, const float3& eye) {
  return relative + 16.0f * gpu_fract (eye * 0.0625f);
}

// The hit stays on the current eye ray. Only its previous UV changes.
inline float2 stone_motion (const float4& here,
                            const float4& then,
                            const StoneHit& hit,
                            const float4x4& previous) {
  float4 past = then;
  if (hit.weight > 0.0f)
    past = then + previous * rgba (hit.shift, 0.0f);
  return clip_uv (past) - clip_uv (here);
}

inline float3
stone_view (const float3& color, const StoneHit& hit, float mode) {
  return mode > 2.5f && mode < 3.5f
           ? float3 { hit.recess, 0.42f * hit.weight, 1.0f - hit.light }
           : color;
}

inline StoneHit join_stone (const StoneHit& a, const StoneHit& b) {
  return { a.tilt + b.tilt,     a.mineral * b.mineral, a.shift + b.shift,
           a.recess + b.recess, a.polish + b.polish,   a.light * b.light,
           a.weight + b.weight };
}

inline float2 shingle_axes (const float2& v, const float2& axis) {
  return { dot (axis, v), axis.x * v.y - axis.y * v.x };
}

namespace stone_detail {
  // All 32 bits are needed: the high byte encodes the dome and dye.
  inline unsigned tree_mix (unsigned value) {
    unsigned a = (value ^ (value >> 16u)) * 0x7feb352du;
    unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
    return b ^ (b >> 16u);
  }
}

struct Pebble {
  float2 p, right, forward;
  float height, dye, reach;
};

inline float2 pebble_space (const Pebble& stone, const float2& v) {
  return stone.right * v.x + stone.forward * v.y;
}

inline float pebble_bits (unsigned seed, unsigned offset, unsigned mask) {
  return float ((seed >> offset) & mask);
}

// The four corners cover the support of every projected ellipsoid.
inline Pebble pebble_at (const float2& p, const float2& corner, unsigned lane) {
  float2 id = gpu_floor (p) + corner;
  unsigned x = lattice_index (id.x) & 31u;
  unsigned z = lattice_index (id.y) & 31u;
  unsigned seed = stone_detail::tree_mix (lane + x + 32u * z);
  float2 offset = gpu_fract (p) - corner;
  float2 jitter =
    float2 { float (seed & 31u), pebble_bits (seed, 5u, 31u) } * 0.016f -
    0.248f;
  float size = 0.245f + 0.00785f * pebble_bits (seed, 10u, 31u);
  float ratio = 0.52f + 0.032f * pebble_bits (seed, 15u, 15u);
  float turn = 0.064f * pebble_bits (seed, 19u, 31u) - 0.992f;
  float2 axis = normalize (float2 { 1.0f - gpu_abs (turn), turn });
  float rx = 1.0f / size;
  float rz = rx / ratio;
  float2 u = { axis.x * rx, -axis.y * rz };
  float2 v = { axis.y * rx, axis.x * rz };
  float2 d = offset - jitter;
  float dome = 0.16f + 0.04f * pebble_bits (seed, 24u, 7u);
  float dye = 0.032258f * float (seed >> 27u);
  float reach =
    1.0f - gpu_smoothstep (
             0.76f, 1.0f, gpu_max (gpu_abs (offset.x), gpu_abs (offset.y)));
  return { u * d.x + v * d.y, u, v, size * dome, dye, reach };
}

// Solve |q + vt|² + t² = 1 for the near surface. Its implicit gradient
// supplies both slopes, and the silhouette softens over one pixel.
inline float4
pebble_crossing (const Pebble& stone, const float2& ray, float pixel) {
  float h = stone.height;
  float2 q = stone.p;
  float2 v = h * pebble_space (stone, ray);
  float a = 1.0f + dot (v, v);
  float b = dot (q, v);
  float c = dot (q, q) - 1.0f;
  float disc = b * b - a * c;
  float t0 = (gpu_sqrt (gpu_max (disc, 0.0f)) - b) / a;
  float edge = gpu_smoothstep (0.0f, 4.0f * pixel, disc / a);
  float t1 = edge * gpu_max (0.0f, t0);
  float2 at = q + v * t0;
  float2 g = (-h / gpu_max (0.20f, t0)) *
             float2 { dot (at, stone.right), dot (at, stone.forward) };
  return { g.x, g.y, stone.dye, h * t1 };
}

inline float4 higher_pebble (const float4& a, const float4& b) {
  float4 hit = b;
  if (a.w > b.w)
    hit = a;
  return hit;
}

inline float2 pebble_shadow (const Pebble& stone,
                             const float3& at,
                             const float2& sun,
                             float rise) {
  float2 offset = stone.p + pebble_space (stone, swizzle (at, 0, 1));
  float2 dir = pebble_space (stone, sun);
  float3 q = { offset.x, offset.y, at.z / stone.height };
  float3 v = { dir.x, dir.y, rise / stone.height };
  float b = gpu_min (dot (q, v), 0.0f);
  float rho = dot (q, q);
  float pass = rho - b * b / gpu_max (0.001f, dot (v, v));
  float shade = 1.0f - gpu_smoothstep (0.61f, 0.98f, pass);
  float joint = (1.0f - gpu_smoothstep (0.95f, 3.4f, rho)) *
                (1.0f - gpu_smoothstep (0.08f, 0.91f, q.z));
  return stone.reach * float2 { shade, joint };
}

struct Shoal {
  float4 face;
  float2 shade;
};

inline float2 shingle_corner (unsigned i) {
  return { float (i & 1u), float (i >> 1u) };
}

inline Shoal shingle_layer (const float2& phase,
                            const float2& basis,
                            unsigned lane,
                            const float2& slip,
                            const float2& sun,
                            float rise,
                            float pixel,
                            float floor_m) {
  float2 p = shingle_axes (phase, basis);
  float rate = gpu_sqrt (dot (basis, basis));
  float2 axis = basis / rate;
  float2 ray = shingle_axes (slip, axis);
  float2 day = shingle_axes (sun, axis);
  float f = gpu_max (0.006f, pixel * rate);
  float4 hit = { 0.0f, 0.0f, 0.0f, 0.0f };
  for (unsigned i = 0u; i < 4u; ++i) {
    Pebble stone = pebble_at (p, shingle_corner (i), lane);
    hit = higher_pebble (hit, pebble_crossing (stone, ray, f));
  }
  // Cast from the lower bed when it rises above this layer's edge.
  float y = gpu_max (hit.w, rate * floor_m);
  float3 at = { ray.x * y, ray.y * y, y };
  float2 shade = { 0.0f, 0.0f };
  for (unsigned j = 0u; j < 4u; ++j) {
    Pebble stone = pebble_at (p, shingle_corner (j), lane);
    shade = shade + pebble_shadow (stone, at, day, rise);
  }
  float2 slope = shingle_axes (swizzle (hit, 0, 1), float2 { axis.x, -axis.y });
  return { { slope.x, slope.y, hit.z, hit.w / rate }, gpu_min (shade, 1.0f) };
}

// Return the derivatives of the lateral warp and the silt depth together.
inline float3 shingle_wash (const float2& p, unsigned mask, unsigned lane) {
  float2 id = gpu_floor (p);
  unsigned x = lattice_index (id.x) & mask;
  unsigned y = lattice_index (id.y) & mask;
  unsigned i = (x + 1u) & mask;
  unsigned j = (y + 1u) & mask;
  float a = plant_hash (x, y, lane);
  float b = plant_hash (i, y, lane);
  float c = plant_hash (x, j, lane);
  float d = plant_hash (i, j, lane);
  float2 f = gpu_fract (p);
  float2 u = f * f * (3.0f - 2.0f * f);
  float2 du = 6.0f * f * (1.0f - f);
  float2 g = { b - a, c - a };
  float k = (d + a) - (b + c);
  float2 slope = du * (g + k * swizzle (u, 1, 0));
  return { slope.x, slope.y, a + dot (g, u) + k * u.x * u.y };
}

inline Shoal shingle_bed (const float2& phase,
                          const float2& slip,
                          const float3& sun,
                          float rise,
                          float pixel) {
  float3 run = shingle_wash (phase * 2.0f, 15u, 1u);
  float3 worn = shingle_wash (phase * 16.0f, 127u, 6u);
  float2 wash =
    phase + 0.061f * swizzle (run, 0, 1) + 0.0039f * swizzle (worn, 0, 1);
  float amount = 1.0f - gpu_smoothstep (0.0025f, 0.0105f, pixel);
  unsigned count = amount > 0.005f ? 2u : 1u;
  Shoal bed = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f } };
  for (unsigned i = 0u; i < count; ++i) {
    bool fine = i + 1u < count;
    float2 basis = fine ? float2 { 20.0f, -12.0f } : float2 { 8.0f, 4.0f };
    unsigned lane = fine ? 138303u : 57731u;
    float lo = bed.face.w;
    Shoal layer = shingle_layer (
      wash, basis, lane, slip, swizzle (sun, 0, 2), rise, pixel, lo);
    float w = fine ? amount : 1.0f;
    float4 hit = layer.face * float4 { 1.0f, 1.0f, 1.0f, w };
    float light = 1.0f - gpu_smoothstep (0.0f, 0.008f, hit.w - lo);
    bed = Shoal { higher_pebble (hit, bed.face),
                  w * layer.shade + light * bed.shade };
  }
  float bury = gpu_smoothstep (0.10f, 0.47f, run.z + 0.42f * (worn.z - 0.5f));
  float expose = mix (0.19f, 1.0f, bury);
  return { bed.face * float4 { expose, expose, 1.0f, expose },
           expose * gpu_min (bed.shade, 1.0f) };
}

inline StoneHit washed_stones (const float2& phase,
                               const float3& n,
                               const float3& view,
                               const float3& sun,
                               float pixel,
                               const float4& grain,
                               float w,
                               float mode,
                               const float3& base,
                               float wet,
                               Texture2D<19> detail,
                               Sampler<49> repeat) {
  float nv = gpu_max (0.0f, dot (n, view));
  float up = gpu_max (0.5f, n.y);
  float3 ray = mode > 3.5f ? float3 { 0.0f, 0.0f, 0.0f }
                           : view * (up / gpu_max (nv, 0.50f));
  Shoal layer =
    shingle_bed (phase, swizzle (ray, 0, 2), sun, dot (sun, n) / up, pixel);
  float4 hit = layer.face;
  float h = hit.w;
  float2 pos = phase + h * swizzle (ray, 0, 2);
  float cover = gpu_smoothstep (0.0f, 0.0014f + 0.47f * pixel, h);
  float dye = hit.z;
  float lod = 1.442695f * gpu_log (gpu_max (1.0f, 1060.0f * pixel));
  float4 sand = read_grain (detail, repeat, turn_uv (pos, 1.75f, 1.125f), lod);
  float4 chips = read_grain (
    detail, repeat, turn_uv (pos, 0.625f, 0.5f), gpu_max (0.0f, lod - 1.28f));
  float fine = 1.0f - gpu_smoothstep (0.0025f, 0.010f, pixel);
  float near = 1.0f - gpu_smoothstep (0.0007f, 0.0039f, pixel);
  float3 fleck = { 0.0f, 0.0f, 0.5f };
  float3 dust = { 0.0f, 0.0f, 0.5f };
  if (fine > 0.0f)
    fleck =
      shingle_wash (128.0f * (pos + h * float2 { 0.21f, 0.33f }), 1023u, 17u);
  if (near > 0.0f)
    dust =
      shingle_wash (512.0f * (pos - h * float2 { 0.47f, 0.09f }), 4095u, 27u);
  float grit =
    0.5f + 0.59f * fine * (fleck.z - 0.5f) + 0.69f * near * (dust.z - 0.5f);
  // Rotate the mineral seam with the dye, retaining integral frequencies.
  float2 direction = gpu_floor (float2 { 26.0f, 24.0f } *
                                  gpu_fract (dye * float2 { 11.31f, 27.01f }) -
                                float2 { 13.0f, 12.0f });
  float seam = stone_fold (dot (direction, pos) + dye + 3.0f * h +
                           0.16f * grit + 0.074f * chips.x);
  float thread = cover * gpu_smoothstep (0.65f, 0.9f, gpu_fract (dye * 6.82f)) *
                 (1.0f - gpu_smoothstep (0.01f, 0.049f, seam)) *
                 (1.0f - gpu_smoothstep (0.001f, 0.007f, pixel));
  float warm = gpu_smoothstep (0.12f, 0.83f, gpu_fract (dye * 13.07f));
  float tone =
    0.027f + 0.094f * dye * dye + 0.105f * gpu_smoothstep (0.78f, 1.0f, dye);
  float3 cap =
    tone *
    mix (float3 { 0.79f, 0.91f, 1.045f }, float3 { 1.31f, 1.02f, 0.78f }, warm);
  float sandstone = 0.42f + 0.71f * chips.x + 0.35f * sand.w;
  float3 silt = float3 { 0.092f, 0.073f, 0.058f } * sandstone *
                (0.26f + 1.36f * grain.x) * (0.56f + 0.82f * chips.w);
  float3 glaze = mix (
    float3 { 0.18f, 0.16f, 0.14f }, float3 { 0.25f, 0.26f, 0.28f }, grain.w);
  float3 mineral =
    mix (mix (silt, cap, cover),
         glaze,
         gpu_max (0.55f * thread, 0.35f * gpu_smoothstep (0.75f, 1.0f, grit)));
  float polish = mix (1.26f, 0.72f, cover);
  float3 tint = mineral * (0.55f + 0.63f * sand.x + 0.29f * chips.x) *
                (0.72f + 0.64f * grain.x) *
                gpu_max (0.28f, 1.0f + polish * (grit - 0.5f));
  float3 scale = tint * (1.0f - 0.40f * wet) / gpu_max (base, 0.018f);
  float2 g = cover * swizzle (hit, 0, 1) +
             0.13f * material_slope (chips, float2 { 0.78087f, 0.624695f }) +
             0.22f * material_slope (sand, float2 { 0.84118f, 0.54076f }) +
             polish * 0.125f *
               (near * swizzle (dust, 0, 1) + fine * swizzle (fleck, 0, 1));
  float3 tilt =
    (-w / gpu_sqrt (1.0f + 0.24f * dot (g, g))) * float3 { g.x, 0.0f, g.y };
  float dark = w * layer.shade.y;
  float blocked = w * layer.shade.x * (mode > 3.5f ? 0.0f : 1.0f);
  return { tilt,
           mix (float3 { 1.0f, 1.0f, 1.0f }, scale, w),
           ray * (w * h),
           0.43f * dark,
           0.0f,
           1.0f - 0.92f * blocked,
           w };
}

struct FlagBed {
  float margin;
  float4 bond;
};

inline float2 street_axes (const float2& p, const float2& across) {
  return shingle_axes (p, across);
}

// The bents set the boundary, but the bond follows one common datum.
inline FlagBed flag_bay (const float3& p,
                         const float4& frame,
                         const float4& span,
                         const float4& course) {
  float2 d = swizzle (p, 0, 2) - swizzle (frame, 0, 1);
  float2 uv = gpu_abs (street_axes (d, swizzle (frame, 2, 3)));
  float2 axis = swizzle (course, 2, 3);
  float across = span.x - uv.x - 0.26f;
  float along = span.y - uv.y;
  float2 here = swizzle (p, 0, 2) - swizzle (course, 0, 1);
  float2 bond = street_axes (here, axis);
  return { dot (axis, axis) > 0.5f ? gpu_min (across, along) : -1.0f,
           { bond.x, bond.y, axis.x, axis.y } };
}

inline FlagBed join_bays (const FlagBed& a, const FlagBed& b) {
  return { gpu_max (a.margin, b.margin),
           a.margin > b.margin ? a.bond : b.bond };
}

inline FlagBed flag_street (const float3& p, const Uniform<Weather, 7>& w) {
  FlagBed a = flag_bay (p, w.value.roof_a, w.value.span_a, w.value.course_a);
  FlagBed b = flag_bay (p, w.value.roof_b, w.value.span_b, w.value.course_b);
  FlagBed c = flag_bay (p, w.value.roof_c, w.value.span_c, w.value.course_c);
  FlagBed d = flag_bay (p, w.value.roof_d, w.value.span_d, w.value.course_d);
  FlagBed e = flag_bay (p, w.value.roof_e, w.value.span_e, w.value.course_e);
  FlagBed f = flag_bay (p, w.value.roof_f, w.value.span_f, w.value.course_f);
  FlagBed g = flag_bay (p, w.value.roof_g, w.value.span_g, w.value.course_g);
  FlagBed h = flag_bay (p, w.value.roof_h, w.value.span_h, w.value.course_h);
  return join_bays (join_bays (join_bays (a, b), join_bays (c, d)),
                    join_bays (join_bays (e, f), join_bays (g, h)));
}

inline float flag_split (float i, unsigned lane, float swing) {
  return i + swing * (2.0f * plant_hash (lattice_index (i), lane, 167u) - 1.0f);
}

// Move each joint once for both neighbours, then find the opposite edge.
inline float3 flag_run (float p, float step_m, float sway, unsigned lane) {
  float q = p / step_m;
  float i = 1.0f + gpu_floor (q - sway);
  float split = flag_split (i, lane, sway);
  float side = q < split ? -1.0f : 1.0f;
  float end = flag_split (i + side, lane, sway);
  return { p - 0.5f * step_m * (end + split),
           0.5f * step_m * gpu_abs (end - split),
           q < split ? i - 1.0f : i };
}

struct FlagCut {
  float4 face;
  float until;
};

// The quadratic bevel continues below the bedding plane for the eye ray.
inline FlagCut flag_bevel (const float2& p, float wear, const float2& ray) {
  float3 course = flag_run (p.y, 0.458f, 0.144f, 341u);
  unsigned lane = lattice_index (course.z);
  float offset = 0.67f * plant_hash (lane, 61u, 73u);
  float pitch = 0.515f + 0.199f * gpu_fract (17.0f * offset);
  float3 stone = flag_run (p.x + offset, pitch, 0.24f, lane);
  float dye = plant_hash (lattice_index (stone.z), lane, 419u);
  float r = 0.028f + 0.065f * gpu_fract (dye * 13.1f);
  float2 d = { stone.x, course.x };
  float2 half = { stone.y, course.y };
  float2 edge = gpu_abs (d) - half + r;
  float2 corner = gpu_max (0.0f, edge);
  float l = gpu_sqrt (dot (corner, corner));
  float2 major =
    edge.x > edge.y ? float2 { 1.0f, 0.0f } : float2 { 0.0f, 1.0f };
  float2 normal = l > 0.00001f ? corner / gpu_max (0.00001f, l) : major;
  float2 signs = { d.x < 0.0f ? -1.0f : 1.0f, d.y < 0.0f ? -1.0f : 1.0f };
  float distance = r - l - gpu_min (0.0f, gpu_max (edge.x, edge.y));
  float joint = 0.006f + wear;
  float lip = gpu_max (0.0f, (joint + 0.024f - distance) / 0.024f);
  float rise = 0.0155f + 0.0044f * gpu_fract (dye * 7.3f);
  float slope = (2.0f / 0.024f) * lip * rise;
  float2 outward = { ray.x < 0.0f ? -1.0f : 1.0f, ray.y < 0.0f ? -1.0f : 1.0f };
  float2 end = (half - d * outward + joint) / gpu_max (gpu_abs (ray), 0.001f);
  float2 g = normal * signs * slope;
  return { { g.x, g.y, dye, 0.021f - rise * (1.0f - lip * lip) },
           gpu_min (end.x, end.y) };
}

inline float4 flag_section (const float2& p, float wear) {
  float4 f = flag_bevel (p, wear, float2 { 0.0f, 0.0f }).face;
  return f.w < 0.021f ? f : float4 { 0.0f, 0.0f, f.z, 0.021f };
}

// Stop each tangent step at the next possible bevel, even around corners.
inline float flag_crossing (const float2& p, const float2& ray, float wear) {
  float t = 0.0011f;
  bool active = true;
  for (unsigned i = 0u; i < 9u; ++i) {
    if (active) {
      FlagCut cut = flag_bevel (p + ray * t, wear, ray);
      float gap = cut.face.w - t;
      float speed = 1.0f - dot (swizzle (cut.face, 0, 1), ray);
      float advance =
        gpu_min (gpu_max (0.0f, gap) / gpu_max (0.000001f, speed), cut.until);
      t = gpu_min (0.021f, t + advance);
      active = t < 0.021f && gap > 0.00000012f;
    }
  }
  return t;
}

inline StoneHit lay_flags (const FlagBed& bed,
                           const float3& n,
                           const float3& view,
                           const float3& sun,
                           float pixel,
                           const float4& grain,
                           float wet,
                           float weight,
                           float mode,
                           Texture2D<19> detail,
                           Sampler<49> repeat) {
  float2 uv = swizzle (bed.bond, 0, 1);
  float2 axis = swizzle (bed.bond, 2, 3);
  float lod = 1.442695f * gpu_log (gpu_max (1.0f, 718.0f * pixel));
  float4 warp = read_grain (
    detail, repeat, turn_uv (uv, 0.183f, 0.106f), gpu_max (0.0f, lod - 2.6f));
  float3 bow = shingle_wash (uv * 2.23f, 511u, 317u);
  float3 dent = shingle_wash (uv * 9.18f, 511u, 318u);
  float2 p = uv + 0.014f * swizzle (bow, 0, 1) + 0.004f * swizzle (dent, 0, 1) +
             0.005f * (swizzle (warp, 0, 3) - 0.5f);
  float wear = 0.007f * (dent.z - 0.38f) + 0.004f * (grain.w - 0.46f);
  float up = gpu_max (0.5f, n.y);
  float nv = gpu_max (0.0f, dot (view, n));
  float close = (1.0f - gpu_smoothstep (0.008f, 0.022f, pixel)) *
                gpu_smoothstep (0.08f, 0.20f, nv);
  bool live = mode > 1.5f && mode < 3.5f && close > 0.005f;
  float3 slip = view * (-close * up / gpu_max (nv, 0.20f));
  float2 ray = street_axes (swizzle (slip, 0, 2), axis);
  float t0 = 0.0f;
  if (live)
    t0 = flag_crossing (p, ray, wear);
  float2 point = p + ray * t0;
  float4 face = flag_section (point, wear);
  float depth = face.w;
  float dye = face.z;
  float rise = dot (sun, n) / up;
  float shade = 0.0f;
  if (live && rise > 0.0f && depth > 0.007f) {
    float2 toward = street_axes (swizzle (sun, 0, 2), axis);
    float2 q = point + 0.018f * toward;
    float h = flag_section (q, wear).w;
    shade = gpu_smoothstep (0.0f, 0.004f, depth - h - 0.018f * rise);
  }
  float silt = gpu_smoothstep (0.0105f, 0.0205f, depth);
  float seam = gpu_smoothstep (0.006f, 0.0195f, depth);
  float2 at = point + float2 { 3.8f * dye, 7.4f * dye };
  float4 sand = read_grain (detail, repeat, turn_uv (at, 1.125f, 0.875f), lod);
  float4 chips = read_grain (
    detail, repeat, turn_uv (at, 0.43f, 0.13f), gpu_max (0.0f, lod - 1.5f));
  float fine = 1.0f - gpu_smoothstep (0.002f, 0.010f, pixel);
  float3 fleck = { 0.0f, 0.0f, 0.5f };
  if (fine > 0.0f)
    fleck = shingle_wash (212.0f * at, 2047u, 44u);
  float tone = 0.065f + 0.083f * dye;
  float warm = gpu_smoothstep (0.16f, 0.80f, gpu_fract (dye * 15.9f));
  float3 rock =
    tone *
    mix (float3 { 0.78f, 0.90f, 1.03f }, float3 { 1.14f, 1.05f, 0.87f }, warm);
  float moss = gpu_smoothstep (0.35f, 0.66f, warp.w + 0.27f * (sand.x - 0.5f));
  float3 humus = mix (
    float3 { 0.042f, 0.030f, 0.021f }, float3 { 0.046f, 0.075f, 0.021f }, moss);
  float grit = 1.0f + 0.53f * (sand.x - 0.5f) + 0.48f * (chips.w - 0.5f) +
               0.89f * fine * (fleck.z - 0.5f);
  float facets = 1.0f - 0.43f * wet;
  float3 stone = grit * mix (rock, humus, silt) * facets;
  float2 slope =
    swizzle (face, 0, 1) * (1.0f - gpu_smoothstep (0.012f, 0.049f, pixel)) +
    facets * 0.087f * material_slope (sand, float2 { 0.789f, 0.614f }) +
    facets * 0.113f * material_slope (chips, float2 { 0.957f, 0.289f }) +
    facets * 0.087f * fine * swizzle (fleck, 0, 1);
  float2 world_slope = street_axes (slope, float2 { axis.x, -axis.y });
  return { weight * float3 { world_slope.x, 0.0f, world_slope.y },
           stone,
           weight * slip * t0,
           weight * 0.68f * seam,
           weight * 0.80f * (1.0f - seam),
           1.0f - weight * 0.92f * shade,
           weight };
}

// A mirror ray meets the parabolic soffit from below at the larger root.
// Rationalise it for positive b, including a straight axial ray.
inline float4 soffit_ray (const float3& p,
                          const float3& ray,
                          const float4& frame,
                          const float4& span) {
  float4 hit = { 0.0f, 0.0f, 24.0f, 0.0f };
  float half = span.x;
  if (half > 0.0f) {
    float2 axis = swizzle (frame, 2, 3);
    float2 local = swizzle (p, 0, 2) - swizzle (frame, 0, 1);
    float x = dot (local, axis);
    float v = dot (swizzle (ray, 0, 2), axis);
    float q = span.w / (half * half);
    float a = q * v * v;
    float b = ray.y + 2.0f * q * x * v;
    float c = p.y + q * x * x - span.z;
    float disc = b * b - 4.0f * a * c;
    float root = gpu_sqrt (gpu_max (0.0f, disc));
    float t0 = b > 0.0f ? -2.0f * c / gpu_max (0.000001f, b + root)
                        : (root - b) / gpu_max (0.000001f, 2.0f * a);
    float2 at = local + t0 * swizzle (ray, 0, 2);
    float across = dot (at, axis);
    float along = at.x * axis.y - at.y * axis.x;
    float margin = gpu_min (half - gpu_abs (across), span.y - gpu_abs (along));
    float soft = gpu_clamp (0.025f + t0 * 0.026f, 0.025f, 0.18f);
    float w = gpu_smoothstep (-soft, soft, margin) *
              (1.0f - gpu_smoothstep (10.0f, 16.0f, t0));
    if (disc > 0.0f && t0 > 0.04f && w > 0.001f) {
      float2 slope = -2.0f * axis * q * across;
      hit = float4 { slope.x, slope.y, t0, w };
    }
  }
  return hit;
}

inline float4 nearer_soffit (const float4& a, const float4& b) {
  float4 hit = b;
  if (a.w > b.w || (a.w == b.w && a.z < b.z))
    hit = a;
  return hit;
}

inline float4 trace_soffits (const float3& p,
                             const float3& ray,
                             const Uniform<Weather, 7>& w) {
  float4 a = soffit_ray (p, ray, w.value.roof_a, w.value.span_a);
  float4 b = soffit_ray (p, ray, w.value.roof_b, w.value.span_b);
  float4 c = soffit_ray (p, ray, w.value.roof_c, w.value.span_c);
  float4 d = soffit_ray (p, ray, w.value.roof_d, w.value.span_d);
  float4 e = soffit_ray (p, ray, w.value.roof_e, w.value.span_e);
  float4 f = soffit_ray (p, ray, w.value.roof_f, w.value.span_f);
  float4 g = soffit_ray (p, ray, w.value.roof_g, w.value.span_g);
  float4 h = soffit_ray (p, ray, w.value.roof_h, w.value.span_h);
  return nearer_soffit (
    nearer_soffit (nearer_soffit (a, b), nearer_soffit (c, d)),
    nearer_soffit (nearer_soffit (e, f), nearer_soffit (g, h)));
}

// The underside sees only the grid bulbs, with no wet sheen or fire light.
inline float3 soffit_lamps (const float3& at,
                            const float3& face,
                            const float4& grid,
                            Storage<float4, 11> data) {
  float2 cell = gpu_floor (0.5f * grid.x - swizzle (-at, 0, 2) * grid.y);
  float3 fill = { 0.0f, 0.0f, 0.0f };
  if (gpu_min (cell.x, cell.y) >= 0.0f && gpu_max (cell.x, cell.y) < grid.x) {
    float4 span = gpu_load (data, unsigned (cell.x + grid.x * cell.y));
    for (unsigned i = 0u; i < unsigned (span.y); ++i) {
      float4 entry = gpu_load (data, i + unsigned (span.x));
      unsigned base = unsigned (entry.x);
      float4 source = gpu_load (data, base);
      float4 axis = gpu_load (data, base + 1u);
      float3 color = rgb (gpu_load (data, base + 2u));
      float4 beam = local_beam (at - rgb (source), source, axis);
      fill = fill +
             color * (beam.w * gpu_max (0.0f, 0.25f - dot (face, rgb (beam))));
    }
  }
  return fill;
}

inline float4 reflect_soffit (const float3& p,
                              const float3& n,
                              const float3& v,
                              float rough,
                              float shelter,
                              const Uniform<Frame, 0>& frame,
                              const Uniform<Weather, 7>& weather,
                              Storage<float4, 11> light_data) {
  float4 reflected = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (weather.value.span_a.x > 0.0f && shelter > 0.0f && rough < 0.79f) {
    float3 dir = 2.0f * gpu_max (0.0f, dot (n, v)) * n - v;
    if (dir.y > 0.04f) {
      float4 hit = trace_soffits (p, dir, weather);
      float w = hit.w * shelter * gpu_smoothstep (0.04f, 0.18f, dir.y) *
                (1.0f - gpu_smoothstep (0.46f, 0.79f, rough));
      if (w > 0.0f) {
        float3 at = p + dir * hit.z;
        float3 face = normalize (float3 { hit.x, -1.0f, hit.y });
        float3 lamps =
          soffit_lamps (at, face, frame.value.light_grid, light_data);
        float3 lit = float3 { 0.67f, 0.45f, 0.23f } *
                     (lamps + 0.23f * rgb (frame.value.ambient));
        reflected = rgba (w * lit, w);
      }
    }
  }
  return reflected;
}
