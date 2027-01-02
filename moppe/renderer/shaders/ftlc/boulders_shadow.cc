#include "forest.hh"
#include "shadow_noise.hh"
#include "temporal.hh"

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
float3 sculpt_offset (const float3& unit,
                      unsigned seed,
                      bool fixed,
                      const float3& right,
                      const float3& up,
                      const float3& stretch,
                      float radius) {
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
  float3 local = p * stretch * radius;
  return right * local.x + up * local.y + cross (right, up) * local.z;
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

float3
boulder_top (const float3& offset, float radius, float snow, float moss) {
  float3 radial = normalize (offset);
  float cap = snow * gpu_smoothstep (-0.05f, 0.64f, radial.y) *
              gpu_min (0.15f, 0.20f * radius);
  return offset +
         (cap + moss) * (float3 { 0.0f, 0.82f, 0.0f } + 0.18f * radial);
}

float2 rock_shadow_levels (const float4& projected,
                           float radius,
                           const float4& cull,
                           const float4& window) {
  float2 centre = (swizzle (window, 0, 1) - 0.5f) * float2 { 2.0f, -2.0f };
  float2 extent = 1.0f / swizzle (window, 2, 3);
  float2 d = (gpu_abs (swizzle (projected, 0, 1) - centre) - extent) /
             swizzle (cull, 0, 1);
  float gap = gpu_max (d.x, d.y) - (2.1f * radius + 0.1f);
  float texels = 0.5f * radius * cull.z * cull.w;
  return { texels > 3.75f ? 1.0f : 1.0f - gpu_smoothstep (10.0f, 20.0f, gap),
           texels > 11.0f ? 1.0f : 1.0f - gpu_smoothstep (0.0f, 10.0f, gap) };
}

float4 boulders_shadow_vertex (unsigned index,
                               unsigned instance,
                               Uniform<Caster, 0> caster,
                               Uniform<Forest, 1> forest,
                               Uniform<Draw, 2> draw,
                               Storage<float4, 3> rocks,
                               Storage<unsigned, 4> candidates,
                               Storage<float4, 5> corners,
                               Uniform<Frame, 6> frame,
                               Texture2D<23> floor_sheet,
                               Sampler<49> linear_repeat) {
  float tier = draw.value.class_.y;
  unsigned item = instance;
  if (tier < 1.5f)
    item = gpu_load (candidates, unsigned (draw.value.class_.x) + instance);
  float4 rock = gpu_load (rocks, item * 3u);
  float4 ground = gpu_load (rocks, item * 3u + 1u);
  float4 identity = gpu_load (rocks, item * 3u + 2u);
  float radius = rock.w;
  float2 period = swizzle (forest.value.world, 0, 1);
  float3 focus = rgb (caster.value.focus);
  float2 distance = swizzle (focus, 0, 2) - swizzle (rock, 0, 2);
  float2 shift =
    period * gpu_floor (distance / gpu_max (period, 0.001f) + 0.5f);
  float3 centre = rgb (rock) + float3 { shift.x, 0.0f, shift.y };

  // A wayside chip lies flat. Bedded rocks follow the local strike.
  unsigned seed = gpu_as_uint (identity.x);
  float2 strike = swizzle (identity, 1, 2);
  bool chip = tier > 1.5f;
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
  float4 corner = gpu_load (corners, index);
  float3 unit = normalize (rgb (corner));
  float3 offset = sculpt_offset (unit, seed, fixed, right, up, stretch, radius);
  float4 relief = frame.value.relief;
  float altitude = (rock.y - relief.x) / gpu_max (relief.y, 1.0f);
  float winter = frame.value.ambient.w;
  float snow = 0.0f;
  if (gpu_max (altitude, winter) > 0.5f) {
    float4 sheet = gpu_sample_level (
      floor_sheet, linear_repeat, swizzle (rock, 0, 2) / period, 0.0f);
    float lee = -0.80f * ground.z + 0.60f * ground.x;
    float reach = gpu_smoothstep (0.63f, 0.79f, altitude + 0.06f * lee) *
                  gpu_smoothstep (0.55f, 0.78f, sheet.y);
    snow = gpu_max (winter, reach) * gpu_smoothstep (0.48f, 0.53f, sheet.x) *
           (1.0f - gpu_smoothstep (0.74f, 0.87f, sheet.z)) *
           gpu_smoothstep (0.55f, 0.83f, ground.y);
  }

  float2 levels = rock_shadow_levels (forest.value.view * rgba (centre, 1.0f),
                                      radius,
                                      forest.value.cull,
                                      forest.value.tree_window);
  bool fine = tier == 1.0f;
  float moss = 0.0f;
  if (fine && levels.y > 0.0f && ground.w > 0.15f && snow < 1.0f) {
    // A finite difference across each tangent picks out moist ledges.
    float3 ref = gpu_abs (unit.y) < 0.90f ? float3 { 0.0f, 1.0f, 0.0f }
                                          : float3 { 1.0f, 0.0f, 0.0f };
    float3 t1 = normalize (cross (ref, unit));
    float3 t2 = normalize (cross (unit, t1));
    float3 a = sculpt_offset (
      normalize (unit + t1 * 0.045f), seed, fixed, right, up, stretch, radius);
    float3 b = sculpt_offset (
      normalize (unit + t2 * 0.045f), seed, fixed, right, up, stretch, radius);
    float3 radial = normalize (offset);
    float3 n = cross (a - offset, b - offset);
    float3 raw = dot (n, n) > 1.0e-20f ? normalize (n) : radial;
    float ny = dot (raw, radial) < 0.0f ? -raw.y : raw.y;
    if (ny > 0.46f) {
      float3 salt = float3 { 17.1f, 21.3f, 13.6f } * tree_hash (seed, 36u);
      float noise = stone_noise ((offset + salt) * 2.7f);
      moss = levels.y * gpu_smoothstep (0.46f, 0.94f, ny) *
             gpu_smoothstep (0.55f, 0.84f, noise) *
             gpu_smoothstep (0.15f, 0.66f, ground.w) * (1.0f - snow) *
             gpu_min (0.048f, 0.048f * radius);
    }
  }

  // Start each new edge at the midpoint of the snow-covered parent edge.
  float3 raised = boulder_top (offset, radius, snow, moss);
  bool new_edge = index >= (fine ? 42u : 12u);
  float weight =
    new_edge ? (tier == 0.5f ? levels.x : (fine ? levels.y : 1.0f)) : 1.0f;
  if (weight < 1.0f) {
    unsigned edge = unsigned (corner.w);
    float3 da = normalize (rgb (gpu_load (corners, edge % 256u)));
    float3 db = normalize (rgb (gpu_load (corners, edge / 256u)));
    float3 a = sculpt_offset (da, seed, fixed, right, up, stretch, radius);
    float3 b = sculpt_offset (db, seed, fixed, right, up, stretch, radius);
    float3 parent = 0.5f * (boulder_top (a, radius, snow, 0.0f) +
                            boulder_top (b, radius, snow, 0.0f));
    raised = mix (parent, raised, weight);
  }
  float3 delta = centre - rgb (frame.value.camera_position);
  float reach = forest.value.mode.w;
  float end = reach * mix (0.69f, 1.0f, gpu_smoothstep (0.6f, 3.8f, radius));
  float keep =
    reach > 0.0f
      ? 1.0f - gpu_smoothstep (0.55f * end * end, end * end, dot (delta, delta))
      : 1.0f;
  float3 settled =
    raised * keep - float3 { 0.0f, 0.40f * radius * (1.0f - keep), 0.0f };
  return clip (caster.value.light_view *
               rgba ((centre - focus) + settled, 1.0f));
}
