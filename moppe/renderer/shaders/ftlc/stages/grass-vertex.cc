#include "forest_root_ao.hh"
#include "grass_vertex.hh"
#include "rain.hh"

struct GrassVertex {
  float4 position;
  float3 to_fragment, blade_normal, albedo;
  float exposure;
  Flat<float> dry_stem;
  float4 here, then;
  float petals;
  Flat<float> blade;
  float2 frond_uv;
};

// The camera-local grid in contact.lisp selects candidates. Measure the
// actual distance to the section, trunk root plate or sculpted stone.
float contact_distance (const float3& p,
                        const float4& shape,
                        const float4& axes) {
  float2 d = swizzle (p, 0, 2) - swizzle (shape, 0, 1);
  float w = shape.z;
  float gap = gpu_sqrt (dot (d, d)) - w;
  if (axes.z > 0.0f) {
    float2 uv = { dot (swizzle (axes, 0, 1), d),
                  dot (float2 { -axes.y, axes.x }, d) };
    float2 q = gpu_abs (uv) - float2 { axes.z, w };
    float2 outside = gpu_max (q, 0.0f);
    gap =
      gpu_sqrt (dot (outside, outside)) + gpu_min (0.0f, gpu_max (q.x, q.y));
  }
  float above = p.y - axes.w;
  return shape.w == 0.0f
           ? placement_mix (gap, 0.6f, gpu_smoothstep (0.0f, 0.10f, above))
         : shape.w < 0.0f
           ? placement_mix (gap,
                            0.6f,
                            gpu_smoothstep (2.5f * w,
                                            6.0f * w,
                                            gpu_max (gap, gpu_abs (above))))
           : gap;
}

float root_contact (Storage<float4, 12> contacts,
                    const float2& p,
                    const float4& shape,
                    const float4& axes) {
  float2 d = p - swizzle (shape, 0, 1);
  float2 local = float2 { dot (d, swizzle (axes, 0, 1)),
                          dot (d, float2 { -axes.y, axes.x }) } /
                 shape.z;
  float2 uv = 48.0f + local * (48.0f / axes.w);
  float2 cell = gpu_clamp (gpu_floor (uv), 0.0f, 95.0f);
  float2 f = gpu_clamp (uv - cell, 0.0f, 1.0f);
  unsigned x = unsigned (cell.x);
  unsigned at = unsigned (-axes.z) + x / 2u + 48u * unsigned (cell.y);
  float4 pair = gpu_load (contacts, at);
  float2 bits = x % 2u == 0u ? swizzle (pair, 0, 1) : swizzle (pair, 2, 3);
  float2 hi = gpu_floor (bits / 4096.0f);
  float2 lo = bits - hi * 4096.0f;
  float2 vertical = hi * f.x + lo * (1.0f - f.x);
  float sample = placement_mix (vertical.x, vertical.y, f.y);
  float2 outside = gpu_max (gpu_abs (local) - axes.w, 0.0f);
  return shape.z * (sample / 256.0f - 2.0f + gpu_sqrt (dot (outside, outside)));
}

// Interpolate a cube face's tangent plane and two outer distance fronts.
float stone_level (Storage<float4, 12> contacts,
                   float base,
                   float side,
                   float face,
                   const float3& p,
                   float m) {
  float2 q = swizzle (p, 0, 1) / gpu_max (0.000001f, m);
  float2 uv = (0.5f * side) * (1.0f + q);
  float2 cell = gpu_clamp (gpu_floor (uv), 0.0f, side - 1.0f);
  float2 t = uv - cell;
  float pitch = side + 1.0f;
  float line = face * pitch + cell.y;
  unsigned i = unsigned (base + pitch * line + cell.x);
  unsigned j = i + unsigned (pitch);
  float4 a =
    gpu_load (contacts, i + 1u) * t.x + gpu_load (contacts, i) * (1.0f - t.x);
  float4 b =
    gpu_load (contacts, j + 1u) * t.x + gpu_load (contacts, j) * (1.0f - t.x);
  float4 sample = b * t.y + a * (1.0f - t.y);
  float inv = 1.0f / sample.x;
  float skin = inv * sample.y;
  float2 outer = 1.0f / swizzle (sample, 2, 3);
  float edge =
    gpu_min (skin + 0.06f * inv, placement_mix (skin, outer.x, 0.6f));
  float3 start = { skin, edge, outer.x };
  float3 f = (m - start) / (float3 { edge, outer.x, outer.y } - start);
  return 0.06f * gpu_min (1.0f, f.x) + 0.16f * gpu_clamp (f.y, 0.0f, 1.0f) +
         0.38f * gpu_max (0.0f, f.z);
}

float stone_contact (Storage<float4, 12> contacts,
                     const float3& relative,
                     const float4& shape,
                     const float4& axes,
                     float limit) {
  float3 d = relative - float3 { shape.x, axes.w, shape.y };
  float reach = shape.z + limit;
  float r2 = dot (d, d);
  float gap = limit;
  if (reach > 0.0f && r2 < reach * reach) {
    float3 ax = gpu_abs (d);
    float m = gpu_max (ax.x, gpu_max (ax.y, ax.z));
    bool x = m == ax.x;
    bool y = m == ax.y;
    float3 p = x ? swizzle (d, 1, 2, 0) : (y ? swizzle (d, 2, 0, 1) : d);
    float face = (x ? 0.0f : (y ? 2.0f : 4.0f)) + (p.z < 0.0f ? 1.0f : 0.0f);
    gap = stone_level (contacts, axes.x, axes.y, face, p, m);
    float weight = shape.w - 4.0f;
    if (weight > 0.0f) {
      float coarse = axes.x + 6.0f * (axes.y + 1.0f) * (axes.y + 1.0f);
      gap = placement_mix (
        gap, stone_level (contacts, coarse, 12.0f, face, p, m), weight);
    }
    gap = gpu_max (gap, gpu_sqrt (r2) - shape.z);
  }
  return gap;
}

float4 contact_at (Storage<float4, 12> contacts, const float3& position) {
  float4 at = gpu_load (contacts, 0u);
  float2 p = swizzle (position, 0, 2);
  float radius2 = dot (p, p);
  float side = at.y;
  float4 hit = { 1.0f, 0.0f, at.x, 0.0f };
  if (side > 0.0f && radius2 < side * side) {
    float2 cell = gpu_clamp (
      gpu_floor (p * at.z + side * 0.5f), 0.0f, gpu_max (0.0f, side - 1.0f));
    float4 span =
      gpu_load (contacts, unsigned (1.0f + (cell.x + side * cell.y)));
    // Beyond 24 m only the stones at the tail of the span remain.
    float skip = radius2 > 576.0f ? span.y - span.w : 0.0f;
    unsigned base = unsigned (span.x + 2.0f * skip);
    float3 best = { at.w, 0.0f, 1.0f };
    for (unsigned k = 0u; k < unsigned (span.y - skip); ++k) {
      unsigned j = base + k * 2u;
      float4 shape = gpu_load (contacts, j);
      float4 axes = gpu_load (contacts, j + 1u);
      bool rock = shape.w > 3.5f;
      float d = best.x;
      if (rock)
        d = stone_contact (contacts, position, shape, axes, best.x);
      else if (axes.z < 0.0f)
        d = root_contact (contacts, p, shape, axes);
      else
        d = contact_distance (position, shape, axes);
      if (d < best.x) {
        float kind = rock             ? 4.0f + gpu_min (1.0f, shape.z)
                     : shape.w < 0.0f ? -shape.z
                                      : (shape.w == 0.0f ? 3.0f : shape.w);
        best = float3 { d, kind, rock ? axes.z : 1.0f };
      }
    }
    float fade = best.y > 3.5f ? gpu_smoothstep (2916.0f, 3600.0f, radius2)
                               : gpu_smoothstep (324.0f, 576.0f, radius2);
    hit = float4 { best.x, best.y, at.x, best.z * (1.0f - fade) };
  }
  return hit;
}

float contact_cover (const float4& hit) {
  float edge = hit.y < 1.5f ? 0.026f : 0.036f;
  return placement_mix (
    1.0f, gpu_smoothstep (edge, edge + 0.056f, hit.x), hit.w);
}

// Grass needs just the joined margin of the eight flagstone bays.
float flag_margin (const float2& p,
                   const float4& roof,
                   const float4& span,
                   const float4& course) {
  float2 d = p - swizzle (roof, 0, 1);
  float2 axis = swizzle (course, 2, 3);
  float across = span.x - gpu_abs (dot (d, swizzle (roof, 2, 3))) - 0.26f;
  float along = span.y - gpu_abs (d.y * roof.z - d.x * roof.w);
  return dot (axis, axis) > 0.5f ? gpu_min (across, along) : -1.0f;
}

float flag_cover (const Uniform<Weather, 8>& w,
                  const float3& offset,
                  float distance) {
  float cover = 1.0f;
  if (w.value.rain.y > 0.5f) {
    float2 p = swizzle (offset, 0, 2);
    float a = flag_margin (p, w.value.roof_a, w.value.span_a, w.value.course_a);
    float b = flag_margin (p, w.value.roof_b, w.value.span_b, w.value.course_b);
    float c = flag_margin (p, w.value.roof_c, w.value.span_c, w.value.course_c);
    float d = flag_margin (p, w.value.roof_d, w.value.span_d, w.value.course_d);
    float e = flag_margin (p, w.value.roof_e, w.value.span_e, w.value.course_e);
    float f = flag_margin (p, w.value.roof_f, w.value.span_f, w.value.course_f);
    float g = flag_margin (p, w.value.roof_g, w.value.span_g, w.value.course_g);
    float h = flag_margin (p, w.value.roof_h, w.value.span_h, w.value.course_h);
    float margin = gpu_max (gpu_max (gpu_max (a, b), gpu_max (c, d)),
                            gpu_max (gpu_max (e, f), gpu_max (g, h)));
    cover = gpu_max (gpu_smoothstep (16.0f, 22.0f, distance),
                     1.0f - gpu_smoothstep (-0.22f, 0.02f, margin));
  }
  return cover;
}

float3 value_noise_gradient (const float2& p) {
  float2 i = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  float2 du = f * f * (f * (f - 2.0f) + 1.0f) * 30.0f;
  float a = wind_hash (i);
  float b = wind_hash (i + float2 { 1.0f, 0.0f });
  float c = wind_hash (i + float2 { 0.0f, 1.0f });
  float d = wind_hash (i + float2 { 1.0f, 1.0f });
  float k1 = b - a;
  float k2 = c - a;
  float k3 = a - b - c + d;
  return { a + k1 * u.x + k2 * u.y + k3 * u.x * u.y,
           du.x * (k1 + k3 * u.y),
           du.y * (k2 + k3 * u.x) };
}

float3 ling_profile (const float2& xz) {
  float3 a = value_noise_gradient (xz * 1.24f);
  float2 u = { 0.8f, -0.6f };
  float2 v = { 0.6f, 0.8f };
  float3 b = value_noise_gradient (float2 { dot (xz, u), dot (xz, v) } * 3.18f);
  float2 slope = u * b.y + v * b.z;
  float2 gradient = swizzle (a, 1, 2) * 1.0168f + slope * 1.0812f;
  return { 0.82f * a.x + 0.34f * b.x - 0.08f, gradient.x, gradient.y };
}

float lod_presence (float wanted, float threshold) {
  float band = 0.52f + 0.16f * gpu_max (0.0f, gpu_min (wanted, 64.0f - wanted));
  return gpu_smoothstep (threshold - band, threshold + band, wanted) *
         gpu_smoothstep (0.0f, 0.52f, wanted);
}

float2 bank_crown (const float2& site,
                   const float2& outward,
                   float margin,
                   float age,
                   float tile) {
  float d = margin + tile * dot (site - 0.5f, outward);
  float lip = placement_mix (0.046f, 0.184f, age);
  float pull = 0.78f * (1.0f - gpu_smoothstep (0.10f, 0.36f, d));
  float shift = gpu_clamp (pull * (lip - d), -0.07f, 0.12f);
  return site + outward * (shift / tile);
}

float3 bank_leaf_tint (const float3& grass, float dry, float vigour, float t) {
  float3 living =
    mix (float3 { 0.371f, 0.406f, 0.18f }, grass, 0.26f + 0.32f * vigour);
  float bleached = gpu_smoothstep (0.15f, 0.92f, t);
  float3 tip = mix (living, float3 { 0.697f, 0.64f, 0.314f }, 0.52f * bleached);
  float3 straw = mix (float3 { 0.606f, 0.47f, 0.26f },
                      float3 { 0.947f, 0.849f, 0.645f },
                      0.71f * bleached + 0.29f * vigour);
  return mix (float3 { 0.397f, 0.331f, 0.164f },
              mix (tip, straw, dry),
              gpu_smoothstep (0.0f, 0.29f, t));
}

float3 fern_tint (float age, float t) {
  float3 green = mix (float3 { 0.271f, 0.34f, 0.145f },
                      float3 { 0.557f, 0.543f, 0.218f },
                      gpu_clamp (0.65f * t + 0.35f * age, 0.0f, 1.0f));
  float3 rust = mix (float3 { 0.72f, 0.56f, 0.20f },
                     float3 { 0.58f, 0.32f, 0.13f },
                     gpu_smoothstep (0.66f, 1.0f, age));
  return mix (
    green, rust, gpu_smoothstep (0.42f, 0.62f, age) * (0.62f + 0.38f * t));
}

float3 ling_tint (
  unsigned x, unsigned z, float old, float young, float rise, float t) {
  float bloom = gpu_clamp (
    1.0f - gpu_smoothstep (0.45f, 0.90f, rise) + 0.5f * young, 0.0f, 1.0f);
  float3 leaf = mix (mix (float3 { 0.28f, 0.31f, 0.17f },
                          float3 { 0.40f, 0.33f, 0.21f },
                          plant_hash (x, z, 31u)),
                     float3 { 0.40f, 0.38f, 0.35f },
                     0.6f * gpu_smoothstep (0.70f, 0.85f, old));
  float3 spike =
    mix (mix (float3 { 0.58f, 0.40f, 0.54f },
              float3 { 0.43f, 0.27f, 0.24f },
              gpu_smoothstep (0.65f, 0.95f, plant_hash (x, z, 33u))),
         float3 { 0.52f, 0.48f, 0.46f },
         gpu_smoothstep (bloom - 0.15f, bloom + 0.15f, plant_hash (x, z, 37u)));
  return mix (leaf, spike, gpu_smoothstep (0.44f, 0.82f, t));
}

// Project the middle of a quarter-blade's quadratic spine onto its chord,
// in half widths. Fade the correction on unresolved or edge-on leaves.
float blade_bow (const float3& offset,
                 const float3& tangent,
                 const float3& edge,
                 const float3& a,
                 float width,
                 float detail) {
  float3 normal = cross (tangent, offset);
  float side = dot (edge, normal);
  float projection =
    side * dot (a, normal) /
    gpu_max (0.000001f, side * side + 0.06f * dot (normal, normal));
  return detail * gpu_clamp (projection / (-64.0f * gpu_max (width, 0.001f)),
                             -1.3f,
                             1.3f);
}

GrassVertex shader_entry (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Grass, 1> grass,
                          Storage<unsigned, 2> tiles,
                          Uniform<Draw, 3> draw,
                          Storage<float4, 5> tile_data,
                          Uniform<Weather, 8> weather,
                          Storage<float4, 12> contacts) {
  unsigned slot =
    draw.value.class_.z > 0.5f ? 131072u - 1u - instance : instance;
  unsigned entry = gpu_load (tiles, unsigned (draw.value.class_.x) + slot);
  bool fern = draw.value.class_.y > 0.5f;
  unsigned base = (fern ? entry / 16u : entry) * 5u;
  float4 d0 = gpu_load (tile_data, base);
  unsigned shoot = index / 10u + (fern ? (entry % 16u) * 6u : 0u);
  float4 position = { 0.0f, 0.0f, 2.0f, 1.0f };
  float3 current = { 0.0f, 0.0f, 0.0f };
  float3 normal = { 0.0f, 1.0f, 0.0f };
  float3 albedo = { 0.0f, 0.0f, 0.0f };
  float light = 0.0f;
  float dry_stem = 0.0f;
  float4 here = { 0.0f, 0.0f, 0.0f, 1.0f };
  float4 then = here;
  float petals = 0.0f;
  float blade = 1.0f;
  float2 uv = { 0.0f, -1.0f };
  if (fern || shoot < unsigned (d0.z)) {
    float2 cell = swizzle (d0, 0, 1);
    float mound = 2.0f * gpu_fract (d0.z);
    float4 d1 = gpu_load (tile_data, base + 1u);
    float4 d2 = gpu_load (tile_data, base + 2u);
    float4 d3 = gpu_load (tile_data, base + 3u);
    float wet = d1.y;
    float canopy = d1.z;
    bool path = d1.w < 0.0f;
    float field = gpu_max (d1.w, 0.0f) / 256.0f;
    float riparian = gpu_fract (field) * (256.0f / 255.0f);
    float fireweed = gpu_floor (field) / 255.0f;
    float3 blade_tint = rgb (d2);
    float heather = path ? 0.0f : d3.x;
    float2 grade = swizzle (d3, 1, 2);
    float3 ground = normalize (float3 { -grade.x, 1.0f, -grade.y });
    unsigned ix = lattice_index (cell.x);
    unsigned iz = lattice_index (cell.y);
    unsigned clump = shoot / 6u;
    float threshold =
      float (fern ? clump : shoot) + plant_hash (ix, iz, 0x51a7u);
    unsigned cx = ix * 2654435761u + clump;
    unsigned cz = iz * 2246822519u + clump * 3266489917u;
    unsigned x = ix * 73856093u + shoot;
    unsigned z = iz * 19349663u + shoot * 83492791u;
    unsigned tuft = path ? shoot / 8u : shoot / 4u;
    unsigned tx = ix * 2654435761u + tuft;
    unsigned tz = iz * 2246822519u + tuft * 3266489917u;
    float2 cluster = { 0.14f + 0.72f * plant_hash (tx, tz, 1u),
                       0.14f + 0.72f * plant_hash (tx, tz, 2u) };
    float2 jitter = { plant_hash (x, z, 1u) - 0.5f,
                      plant_hash (x, z, 2u) - 0.5f };
    float age = plant_hash (tx, tz, 6u);
    float2 outside = swizzle (d3, 0, 3);
    float tile_margin = -2.0f - d1.w;
    float tile = grass.value.window.w;
    if (path)
      cluster =
        bank_crown (cluster * 1.11f - 0.055f, outside, tile_margin, age, tile);
    float scatter = path ? placement_mix (0.067f, 0.194f, age) : 0.34f;
    float2 root_xz = cell * tile + (cluster + jitter * scatter) * tile;
    float2 clump_xz =
      cell * tile + float2 { 0.18f + 0.64f * plant_hash (cx, cz, 3u),
                             0.18f + 0.64f * plant_hash (cx, cz, 4u) } *
                      tile;
    float2 plant = fern ? clump_xz + jitter * 0.06f : root_xz;
    float2 local = plant - (cell + 0.5f) * tile;
    float margin = path ? tile_margin + dot (local, outside) : 1.0f;
    float3 root = { plant.x, d0.w + dot (grade, local), plant.y };
    float3 offset = root - rgb (frame.value.camera_position);
    float distance = gpu_sqrt (dot (offset, offset));
    float focal = grass.value.habitat.w;
    float pixels = 0.018f * focal / gpu_max (distance, 0.5f);
    float resolved = gpu_smoothstep (0.225f, 1.16f, pixels);
    float micro = gpu_smoothstep (1.5f, 4.0f, pixels);
    bool ling = !fern && heather > 0.001f && plant_hash (x, z, 7u) < heather;
    bool sedge = !fern && !ling && riparian > 0.22f &&
                 plant_hash (x, z, 9u) < 0.72f * riparian;
    float3 crown = { 0.5f, 0.0f, 0.0f };
    float old = 0.0f;
    float cushion = 1.0f;
    if (ling) {
      crown = ling_profile (root_xz);
      old = root_noise (root_xz * 0.065f + float2 { 31.7f, 5.3f });
      cushion = gpu_smoothstep (0.30f, 0.75f, crown.x) *
                (1.0f - 0.85f * gpu_smoothstep (0.70f, 0.85f, old) *
                          gpu_smoothstep (0.80f, 0.93f, crown.x));
    }
    float young = 1.0f - gpu_smoothstep (0.25f, 0.40f, old);
    float bloom_rise =
      (root.y - frame.value.relief.x) / gpu_max (frame.value.relief.y, 1.0f);
    // Use the cull's budget. Every vertex in a strip shares its presence.
    float patch = ling ? gpu_smoothstep (0.10f, 0.35f, cushion) : 1.0f;
    float4 foot = contact_at (contacts, offset);
    float free = contact_cover (foot) * flag_cover (weather, offset, distance) *
                 gpu_smoothstep (-0.016f, 0.028f, margin);
    float presence =
      free * lod_presence (fern ? d3.w : d1.x * patch, threshold);
    if (presence > 0.001f) {
      float vigour = plant_hash (x, z, 4u);
      float layer = plant_hash (x, z, 14u);
      bool rootlet = margin < 0.093f && layer < 0.19f;
      bool is_grass = !fern && !ling && !sedge;
      bool lawny = is_grass && layer < 0.54f - 0.29f * mound;
      bool willow =
        is_grass && !lawny && plant_hash (x, z, 38u) < 0.49f * fireweed;
      float crest = gpu_smoothstep (0.64f, 0.97f, mound) *
                    gpu_smoothstep (0.16f, 0.80f, age);
      bool seed = is_grass && !willow && layer > 1.0f - crest * 0.425f &&
                  canopy < 0.43f + 0.30f * crest;
      float size = gpu_sqrt (presence);
      float scale = size * (0.60f + 0.35f * wet + 0.08f * (1.0f - canopy)) *
                    (0.65f + 0.65f * vigour * vigour) *
                    (1.0f - 0.32f * gpu_smoothstep (0.40f, 0.95f, canopy));
      float upright = ling ? 0.82f : 0.72f;
      float3 up = normalize (float3 { 0.0f, 1.0f, 0.0f } * upright +
                             ground * (1.0f - upright));
      float turn = fern ? 6.2831853f * plant_hash (cx, cz, 5u) +
                            float (shoot % 6u) * 1.256637f +
                            0.34f * (plant_hash (x, z, 6u) - 0.5f)
                        : 6.2831853f * plant_hash (x, z, 5u) +
                            0.55f * (plant_hash (x, z, 6u) - 0.5f);
      if (path)
        turn = 6.2831853f * age + 0.21f * turn + 2.399963f * float (shoot % 8u);
      float3 sideways = normalize (cross (up, float3 { 0.0f, 0.0f, 1.0f }) +
                                   float3 { 0.001f, 0.0f, 0.0f });
      float3 along = normalize (cross (sideways, up));
      float3 out =
        normalize (sideways * gpu_cos (turn) + along * gpu_sin (turn));
      if (ling) {
        float3 downhill = { -crown.y, 0.0f, -crown.z };
        float fall = gpu_sqrt (dot (downhill, downhill));
        out = normalize (out + downhill / gpu_max (fall, 0.001f) * 0.7f *
                                 gpu_smoothstep (0.05f, 0.40f, fall));
      }
      if (rootlet)
        out = normalize (out * 0.58f - float3 { outside.x, 0.0f, outside.y });
      float spread = 0.78f + 0.46f * plant_hash (x, z, 11u);
      float elongation = 0.85f + 0.30f * plant_hash (x, z, 12u);
      float fern_size =
        (0.78f + 0.72f * plant_hash (cx, cz, 6u)) * elongation * size;
      float reach = fern ? 0.45f * fern_size
                         : scale * spread *
                             (ling    ? 0.15f * (1.25f - cushion)
                              : sedge ? 0.34f
                              : lawny ? 0.125f
                              : seed  ? 0.14f
                                      : 0.21f);
      float climb =
        fern ? 0.47f * fern_size
        : ling
          ? scale * 0.46f * (0.25f + 0.75f * cushion) * (1.0f - 0.40f * young) *
              (1.0f - 0.45f * gpu_smoothstep (0.45f, 0.80f, bloom_rise)) *
              elongation
          : size * d2.w * (0.62f + 0.58f * vigour * vigour) * spread *
              (sedge    ? 2.15f
               : lawny  ? 0.74f
               : seed   ? 1.71f + 0.76f * age
               : willow ? 1.50f
                        : 1.13f);

      // A blade pointing along the path has more room to unroll than one
      // caught under a passing wheel. Limit its height in proportion.
      float straw = plant_hash (x, z, 19u);
      float dry = 0.0f;
      float laid = 0.0f;
      if (path) {
        if (!rootlet)
          dry =
            gpu_smoothstep (0.32f,
                            0.91f,
                            0.62f * age + 0.28f * straw + 0.40f * layer +
                              0.085f * vigour - 0.46f * wet - 0.31f * canopy);
        laid = gpu_smoothstep (0.19f, 0.95f, straw);
        float toward = -dot (outside, swizzle (out, 0, 2));
        float room = (margin + 0.071f) / gpu_max (0.25f, toward);
        float span = size * spread * (0.095f + 0.11f * vigour + 0.068f * laid);
        reach = gpu_min (room, rootlet ? 0.60f * span : span);
        float high = size * d2.w * (0.21f + 0.25f * vigour + 0.19f * dry) *
                     (1.0f - 0.40f * laid);
        climb = rootlet ? 0.082f * scale
                        : gpu_min (high, reach * (0.49f + 0.39f * dry));
      }
      // Only shoots within reach of a solid need a second contact query.
      float nearby = foot.w * (1.0f - gpu_smoothstep (9.0f, 18.0f, distance));
      float obstruction = 0.0f;
      if (nearby > 0.0f && foot.x < 0.057f + reach) {
        float3 tip = offset + out * reach + up * gpu_min (0.13f, climb * 0.58f);
        float gap = contact_at (contacts, tip).x;
        obstruction = nearby * (1.0f - gpu_smoothstep (-0.024f, 0.057f, gap));
      }
      float deflect = obstruction * (layer < 0.5f ? -1.0f : 1.0f);
      out = normalize (out * (1.0f - 0.91f * obstruction) +
                       cross (up, out) * deflect);
      climb = climb + 0.38f * reach * obstruction;
      reach = reach * (1.0f - 0.48f * obstruction);
      float far_w =
        placement_mix (1.0f, 1.25f, gpu_smoothstep (6.0f, 24.0f, distance));
      float width = fern ? 0.104f * fern_size
                         : scale * far_w *
                             (ling     ? 0.033f
                              : willow ? 0.042f
                              : sedge  ? 0.017f
                              : lawny  ? 0.0092f
                              : seed   ? 0.0040f
                                       : 0.0105f);
      float lift = fern             ? 1.46f
                   : ling           ? 1.0f
                   : sedge          ? 1.38f
                   : willow || seed ? 1.42f
                   : lawny          ? 1.35f
                                    : 1.60f;
      float arch = fern             ? 0.82f
                   : ling           ? 0.06f
                   : sedge          ? 0.52f
                   : willow || seed ? 0.47f
                   : lawny          ? 0.52f
                                    : 0.74f;
      if (path) {
        width =
          width *
          (rootlet
             ? 0.43f
             : placement_mix (0.89f, placement_mix (0.51f, 0.29f, micro), dry));
        float turn_down = 1.56f + 0.31f * age + 0.30f * laid;
        lift = 2.0f * turn_down;
        arch = turn_down * turn_down;
      }

      // Collapse the two intermediate rows before the index list drops them.
      unsigned corner = index % 10u;
      float section = float (corner / 2u);
      float right = corner % 2u == 1u ? 1.0f : -1.0f;
      float collapse = fern || mound > 0.64f
                         ? 0.0f
                         : 1.0f - gpu_smoothstep (1.075f, 1.35f, pixels);
      float odd = float ((corner / 2u) % 2u);
      float t = seed ? (section < 2.0f ? section * 0.38f
                                       : 0.63f + (section - 2.0f) * 0.185f)
                     : (section - odd * collapse) * 0.25f;
      float rise = lift * t - arch * t * t;
      float seat = path ? 0.044f * gpu_max (0.0f, 1.0f - 4.0f * t) : 0.0f;
      float2 delta = plant - swizzle (grass.value.interaction, 0, 2);
      float dist = gpu_sqrt (dot (delta, delta));
      float response = mover_response (grass.value.interaction.w, dist);
      float2 away = delta / gpu_max (dist, 0.08f);
      float upper = gpu_smoothstep (0.0f, 0.58f, t) * response;
      float lean = placement_mix (0.81f, 1.21f, laid);
      float reach_t = path           ? t * placement_mix (lean, 1.0f, t)
                      : fern || ling ? t
                                     : gpu_pow (gpu_max (t, 0.0001f), 1.32f);
      float droop = seed ? (0.087f + 0.236f * age) * t * t * t * climb : 0.0f;
      // Keep the ribbon and gust local to the stem: at 70 km a world
      // position would advance by more than the width of a narrow tip.
      float3 spine = out * (reach * reach_t) + up * (climb * rise - seat) +
                     float3 { 0.83f, -0.12f, 0.56f } * droop +
                     float3 { away.x, 0.0f, away.y } * (0.42f * upper) -
                     up * (climb * rise * 0.72f * response);
      float plume = seed     ? placement_mix (0.89f,
                                          6.35f + 4.65f * vigour,
                                          gpu_smoothstep (0.63f, 0.815f, t))
                    : willow ? 0.46f + 0.75f * gpu_smoothstep (0.04f, 0.34f, t)
                             : 1.0f;
      float half_width =
        fern ? width * (0.14f +
                        0.86f * gpu_sin (3.1415927f *
                                         gpu_pow (gpu_max (t, 0.001f), 0.78f)))
             : width * plume *
                 (ling ? (0.65f + 0.41f * gpu_sin (t * 3.14f)) *
                           (1.0f - 0.70f * gpu_smoothstep (0.68f, 1.0f, t))
                  : t >= 0.999f
                    ? 0.0f
                    : gpu_pow (gpu_max (1.0f - 0.96f * t, 0.0f), 0.62f));

      // Differentiate all three offsets of the curled spine. Roll the edges
      // about the tangent but light the folded sides of a leaf together.
      float twist = 6.2831853f * plant_hash (x, z, 23u) + 2.2f * t;
      float olive = plant_hash (x, z, 17u) - 0.5f;
      float3 side = normalize (cross (out, up));
      float curl = path ? olive * reach * t * (2.51f - 2.09f * t) : 0.0f;
      float3 tangent = out;
      if (path)
        tangent = normalize (out * reach * (lean + 2.0f * (1.0f - lean) * t) +
                             up * climb * (lift - 2.0f * arch * t) +
                             side * olive * reach * (2.51f - 4.18f * t));
      float3 face =
        path
          ? normalize (cross (side, tangent) + side * (0.49f * gpu_sin (twist)))
          : normalize (up + out * (0.55f * rise) +
                       side * (0.12f * gpu_sin (twist)));
      float3 edge = normalize (cross (face, tangent));
      normal = path ? normalize (up + face * (0.38f + 0.31f * t)) : face;

      // Leave room to integrate coverage beyond the original u = +/-1.
      float skirt = fern
                      ? 1.0f
                      : 1.0f + gpu_min (1.25f,
                                        0.47f * distance /
                                          gpu_max (0.001f, half_width * focal));
      float bow = 0.0f;
      if (path && micro > 0.0f) {
        float3 a = out * reach * (1.0f - lean) - up * climb * arch -
                   side * 2.09f * olive * reach;
        bow = blade_bow (offset, tangent, edge, a, half_width, micro);
      }
      float across = right * (skirt + 0.5f * gpu_abs (bow)) + 0.5f * bow;
      float3 rest = spine + edge * (half_width * across) + side * curl;
      float stiff = gpu_smoothstep (0.0f, 0.32f, climb) *
                    (path ? (rootlet ? 0.0f : placement_mix (0.58f, 0.81f, dry))
                     : ling  ? 0.28f
                     : lawny ? 0.62f
                     : seed  ? 1.49f
                             : 1.02f);
      float t2 = t * t;
      float bend = stiff * 0.62f * t2;
      float flutter = stiff * 0.22f * t2 * t * micro;
      float3 now = rest;
      float3 before = rest;
      if (t > 0.001f) {
        float4 gust = gpu_load (tile_data, base + 4u);
        now = rest + blade_sway_gust (root, bend, flutter, gust.x, gust.y);
        before = rest + blade_sway_gust (root, bend, flutter, gust.z, gust.w);
      }
      light = mix (
        0.72f, t, gpu_smoothstep (0.30f, 0.92f, ling ? pixels * 2.3f : pixels));
      if (path)
        light = mix (light,
                     gpu_smoothstep (0.0f, 0.083f, climb * rise) *
                       (0.36f + 0.64f * t),
                     resolved);

      float3 color = blade_tint;
      if (fern) {
        color = fern_tint (plant_hash (cx, cz, 7u), t);
      } else if (sedge) {
        float3 sedge_tint = mix (float3 { 0.20f, 0.33f, 0.12f },
                                 float3 { 0.46f, 0.45f, 0.18f },
                                 gpu_smoothstep (0.55f, 1.0f, t));
        color = mix (blade_tint, sedge_tint, resolved);
      } else if (ling) {
        color = ling_tint (x, z, old, young, bloom_rise, t);
      } else if (willow) {
        color = mix (mix (float3 { 0.35f, 0.294f, 0.125f },
                          blade_tint,
                          gpu_smoothstep (0.04f, 0.61f, t)),
                     mix (float3 { 0.616f, 0.297f, 0.293f },
                          float3 { 0.81f, 0.56f, 0.49f },
                          vigour),
                     gpu_smoothstep (0.59f, 0.91f, t));
      } else {
        float3 own =
          blade_tint *
          float3 { 1.0f + 0.18f * olive, 1.0f, 1.0f - 0.16f * olive } *
          (0.96f + 0.11f * straw);
        float3 tint = mix (blade_tint, own, resolved);
        color =
          lawny ? tint * float3 { 0.88f, 0.98f, 0.86f }
          : seed
            ? mix (tint,
                   mix (float3 { 0.59f, 0.422f, 0.218f },
                        float3 { 0.99f, 0.879f, 0.63f },
                        0.62f * vigour + 0.38f * age),
                   gpu_smoothstep (0.44f, 0.87f, t))
            : mix (tint, float3 { 0.60f, 0.53f, 0.225f }, mound * vigour * t);
        if (path)
          color = rootlet ? mix (float3 { 0.425f, 0.31f, 0.16f },
                                 float3 { 0.78f, 0.66f, 0.39f },
                                 vigour)
                          : bank_leaf_tint (color, dry, vigour, t);
      }
      current = offset + now;
      albedo = gpu_pow (color, 2.2f);
      dry_stem = path ? mix (0.10f, 1.0f, dry) : 0.0f;
      petals = path             ? bow - 2.0f
               : ling || willow ? gpu_smoothstep (0.45f, 0.86f, t)
                                : 0.0f;
      blade = fern ? 0.0f : 1.0f;
      uv = float2 { across,
                    fern || ling || willow ? t
                    : seed                 ? 2.0f + t
                    : path                 ? -1.0f - t
                                           : -1.0f };
      here = frame.value.view_proj * rgba (current, 1.0f);
      position = forest_clip (here, frame.value.temporal);
      float3 previous =
        (root - rgb (frame.value.previous_camera_position)) + before;
      then = frame.value.previous_view_proj * rgba (previous, 1.0f);
    }
  }
  return { position, current, normal, albedo,    light, { dry_stem },
           here,     then,    petals, { blade }, uv };
}
