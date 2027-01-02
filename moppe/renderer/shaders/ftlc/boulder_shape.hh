#pragma once

#include "terrain_vertex.hh"

struct BoulderShape {
  float3 right, up, stretch, salt;
  unsigned seed;
  float radius;
  bool fixed, wayside;
};

// A wayside chip lies flat. Bedded rocks follow the local strike.
BoulderShape shape_boulder (const float4& rock,
                            const float4& ground,
                            const float4& identity,
                            bool chip) {
  unsigned seed = gpu_as_uint (identity.x);
  float2 strike = swizzle (identity, 1, 2);
  bool fixed = !chip && dot (strike, strike) > 0.5f;
  bool wayside = chip && ground.w < 0.0f;
  float3 up = wayside ? rgb (ground)
                      : normalize (float3 { 0.0f, 1.0f, 0.0f } + rgb (ground));
  float yaw = 6.2831853f * tree_hash (seed, 1u);
  float3 heading = fixed ? float3 { strike.x, 0.0f, strike.y }
                         : float3 { gpu_cos (yaw), 0.0f, gpu_sin (yaw) };
  float3 right = normalize (heading - up * dot (heading, up));
  float size = tree_hash (seed, 2u);
  float elongation = wayside ? 0.87f + 0.48f * size : 0.77f + 0.49f * size;
  float thickness = tree_hash (seed, 3u);
  float3 stretch =
    fixed ? float3 { 1.06f + 0.19f * size, 0.81f, 0.85f }
          : float3 { elongation,
                     wayside ? 0.43f + 0.35f * thickness
                             : 0.7f * (0.85f + 0.39f * thickness),
                     (wayside ? 0.91f : 1.0f) / gpu_sqrt (elongation) };
  float3 salt = float3 { 17.1f, 21.3f, 13.6f } * tree_hash (seed, 36u);
  return { right, up, stretch, salt, seed, rock.w, fixed, wayside };
}

// The same random lanes as the visible stone in boulders.lisp.
float3 rock_direction (unsigned seed, unsigned lane) {
  float z = 2.0f * tree_hash (seed, lane) - 1.0f;
  float a = 6.2831853f * tree_hash (seed, lane + 1u);
  float s = gpu_sqrt (gpu_max (1.0f - z * z, 0.0f));
  return { s * gpu_cos (a), z, s * gpu_sin (a) };
}

float4 cleave_plane (unsigned seed, unsigned k, bool fixed) {
  float yaw = fixed ? -0.30f : 6.2831853f * tree_hash (seed, 10u);
  float angle = yaw + 1.5707963f * float (k) +
                (fixed ? 0.60f : 0.67f) * tree_hash (seed, 11u + k);
  float tilt = 0.02f + (fixed ? 0.54f : 0.76f) * tree_hash (seed, 14u + k);
  float3 face = normalize (float3 { gpu_cos (angle), tilt, gpu_sin (angle) });
  float cut = tree_hash (seed, 20u + k);
  return rgba (face, fixed ? 0.64f + 0.30f * cut : 0.61f + 0.36f * cut);
}

float3 cleave_by (const float3& p, const float4& plane) {
  float reach = dot (p, rgb (plane)) - plane.w;
  return p - rgb (plane) * gpu_max (0.0f, reach) * 0.963f;
}

// Rotate the icosphere, round it towards a fourth-power surface, then
// cut the crown and four sides. Keep offsets local for the normal samples.
float3 sculpt_point (const float3& unit, const BoulderShape& b) {
  unsigned seed = b.seed;
  bool fixed = b.fixed;
  float3 axis = rock_direction (seed, 4u);
  float angle = 6.2831853f * tree_hash (seed, 6u);
  float c = gpu_cos (angle);
  float s = gpu_sin (angle);
  float k = 1.0f - c;
  float x = axis.x;
  float y = axis.y;
  float z = axis.z;
  float3 tx = { k * x * x + c, k * x * y + s * z, k * x * z - s * y };
  float3 ty = { k * x * y - s * z, k * y * y + c, k * y * z + s * x };
  float3 tz = { k * x * z + s * y, k * y * z - s * x, k * z * z + c };
  float3 turned = tx * unit.x + ty * unit.y + tz * unit.z;
  float p0 = turned.x * 2.3f + 6.28f * tree_hash (seed, 41u);
  float p1 = turned.y * 2.7f + 6.28f * tree_hash (seed, 42u);
  float p2 = turned.z * 2.1f + 6.28f * tree_hash (seed, 43u);
  float3 square = turned * turned;
  float block = 1.0f / gpu_sqrt (gpu_sqrt (dot (square, square)));
  float angular = fixed ? 0.78f : 0.25f + 0.73f * tree_hash (seed, 32u);
  float lobe = 0.12f * gpu_sin (p0) * gpu_cos (p1) +
               0.091f * gpu_cos (p2) * gpu_sin (p0 + p1);
  float crag = 0.078f * gpu_abs (gpu_sin (p0 * 1.4f + p2 * 0.9f)) *
               gpu_cos (p1 * 2.4f + p0 * 1.3f);
  float rad = mix (0.998f, block, angular) + lobe + crag;
  float taper =
    1.06f - (fixed ? 0.23f : 0.31f) * gpu_smoothstep (-0.36f, 1.0f, turned.y);
  float3 lean = { tree_hash (seed, 44u) - 0.5f,
                  0.0f,
                  tree_hash (seed, 45u) - 0.5f };
  float3 shear = lean * ((fixed ? 0.39f : 0.55f) * turned.y);
  float3 p = (turned * float3 { taper, 1.0f, taper } + shear) * rad;
  float3 crown = rock_direction (seed, 8u);
  float3 normal =
    normalize (float3 { 0.0f, 1.0f, 0.0f } + crown * (fixed ? 0.48f : 0.65f));
  float cap = tree_hash (seed, 19u);
  float cut = fixed ? 0.76f + 0.11f * cap : 0.72f + 0.23f * cap;
  p = cleave_by (p, rgba (normal, cut));
  p = cleave_by (p, cleave_plane (seed, 1u, fixed));
  p = cleave_by (p, cleave_plane (seed, 2u, fixed));
  p = cleave_by (p, cleave_plane (seed, 3u, fixed));
  p = cleave_by (p, cleave_plane (seed, 4u, fixed));
  if (fixed)
    p = p * (1.0f + 0.62f * lobe + 0.75f * crag);
  if (p.y < 0.0f)
    p = float3 { p.x, p.y * 1.65f, p.z };
  return p;
}

float3 boulder_offset (const float3& p, const BoulderShape& b) {
  float3 local = p * b.stretch * b.radius;
  return b.right * local.x + b.up * local.y + cross (b.right, b.up) * local.z;
}

float noise_slice (unsigned x, unsigned z, unsigned lane, const float3& u) {
  float a = mix (plant_hash (x, z, lane), plant_hash (x + 1u, z, lane), u.x);
  float b =
    mix (plant_hash (x, z + 1u, lane), plant_hash (x + 1u, z + 1u, lane), u.x);
  return mix (a, b, u.z);
}

float stone_noise (const float3& p) {
  float3 cell = gpu_floor (p);
  float3 f = gpu_fract (p);
  float3 u = f * f * (3.0f - 2.0f * f);
  unsigned x = lattice_index (cell.x);
  unsigned y = lattice_index (cell.y);
  unsigned z = lattice_index (cell.z);
  return mix (noise_slice (x, z, y, u), noise_slice (x, z, y + 1u, u), u.y);
}

float3 boulder_top (const float3& offset,
                    const float3& radial,
                    float radius,
                    float snow,
                    float moss) {
  float cap = snow * gpu_smoothstep (-0.05f, 0.64f, radial.y) *
              gpu_min (0.15f, 0.20f * radius);
  return offset +
         (cap + moss) * (float3 { 0.0f, 0.82f, 0.0f } + 0.18f * radial);
}

float boulder_snow (const float4& rock,
                    const float4& ground,
                    const float2& period,
                    const float4& relief,
                    float winter,
                    const Texture2D<23>& floor_sheet,
                    const Sampler<49>& linear_repeat) {
  float altitude = terrain_rise (rock.y, relief);
  float snow = 0.0f;
  if (gpu_max (altitude, winter) > 0.5f) {
    float4 sheet = gpu_sample_level (
      floor_sheet, linear_repeat, swizzle (rock, 0, 2) / period, 0.0f);
    snow = settled_powder (winter, altitude, rgb (ground), sheet);
  }
  return snow;
}

struct RockCorner {
  float3 point, radial, raised, normal;
};

RockCorner rock_morph (const BoulderShape& shape,
                       unsigned index,
                       Storage<float4, 5> corners,
                       float tier,
                       const float2& levels,
                       float moist,
                       float snow,
                       bool visible) {
  float4 corner = gpu_load (corners, index);
  float3 unit = normalize (rgb (corner));
  float3 p = sculpt_point (unit, shape);
  float3 off = boulder_offset (p, shape);
  // A flattened flake needs the inverse stretch for its visible normal.
  float3 radial =
    normalize (visible && shape.wayside
                 ? boulder_offset (p / (shape.stretch * shape.stretch), shape)
                 : off);
  bool fine = tier == 1.0f;
  float detail = fine ? levels.y : 0.0f;
  bool mossy = detail > 0.0f && moist > 0.15f && snow < 1.0f;
  float3 normal = radial;
  if ((visible && fine) || mossy) {
    // A finite difference across each tangent picks out moist ledges.
    float3 ref = gpu_abs (unit.y) < 0.90f ? float3 { 0.0f, 1.0f, 0.0f }
                                          : float3 { 1.0f, 0.0f, 0.0f };
    float3 t1 = normalize (cross (ref, unit));
    float3 t2 = normalize (cross (unit, t1));
    float3 a = boulder_offset (
      sculpt_point (normalize (unit + t1 * 0.045f), shape), shape);
    float3 b = boulder_offset (
      sculpt_point (normalize (unit + t2 * 0.045f), shape), shape);
    float3 n = cross (a - off, b - off);
    float3 raw = dot (n, n) > 1.0e-20f ? normalize (n) : radial;
    normal = dot (raw, radial) < 0.0f ? -raw : raw;
  }
  float moss = 0.0f;
  if (mossy && normal.y > 0.46f) {
    float noise = stone_noise ((off + shape.salt) * 2.7f);
    moss = detail * gpu_smoothstep (0.46f, 0.94f, normal.y) *
           gpu_smoothstep (0.55f, 0.84f, noise) *
           gpu_smoothstep (0.15f, 0.66f, moist) * (1.0f - snow) *
           gpu_min (0.048f, 0.048f * shape.radius);
  }
  float3 raised = boulder_top (off, radial, shape.radius, snow, moss);
  // Carry both sculpted endpoints, normals and snow through the split.
  bool new_edge = index >= (fine ? 42u : 12u);
  float weight =
    new_edge ? (tier == 0.5f ? levels.x : (fine ? levels.y : 1.0f)) : 1.0f;
  if (weight < 1.0f) {
    unsigned edge = unsigned (corner.w);
    float3 da = normalize (rgb (gpu_load (corners, edge % 256u)));
    float3 db = normalize (rgb (gpu_load (corners, edge / 256u)));
    float3 a = sculpt_point (da, shape);
    float3 b = sculpt_point (db, shape);
    float3 oa = boulder_offset (a, shape);
    float3 ob = boulder_offset (b, shape);
    float3 na = normalize (oa);
    float3 nb = normalize (ob);
    float3 parent = 0.5f * (boulder_top (oa, na, shape.radius, snow, 0.0f) +
                            boulder_top (ob, nb, shape.radius, snow, 0.0f));
    p = mix (0.5f * (a + b), p, weight);
    radial = mix (0.5f * (na + nb), radial, weight);
    raised = mix (parent, raised, weight);
  }
  return { p, radial, raised, mix (radial, normal, detail) };
}

float rock_presence (const float3& delta, float radius, float reach) {
  float end = reach * mix (0.69f, 1.0f, gpu_smoothstep (0.6f, 3.8f, radius));
  return reach > 0.0f
           ? 1.0f -
               gpu_smoothstep (0.55f * end * end, end * end, dot (delta, delta))
           : 1.0f;
}

float3 settle_rock (const float3& raised, float radius, float keep) {
  return raised * keep - float3 { 0.0f, 0.40f * radius * (1.0f - keep), 0.0f };
}
