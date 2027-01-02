#pragma once

#include "plant_site.hh"
#include "survey.hh"

// For paint, rank the two treads by distance to their edges. The height
// survey instead lets a formed bank win all the way to its foot.
float search_paint (Storage<float4, 5> segments,
                    Storage<unsigned, 6> index,
                    const float2& p,
                    const float2& period,
                    const float4& roads) {
  RoadBucket bucket = survey_bucket (index, p, period, roads, true);
  return search_ribbon (segments,
                        index,
                        p,
                        period,
                        roads,
                        0.0f,
                        bucket.start,
                        bucket.count,
                        true)
    .w;
}

float2 earthwork_faces (const float2& xz,
                        float rise,
                        float out,
                        const float4& batter) {
  float run = gpu_max (out, 0.0f);
  float patch = value_noise (xz * 0.23f);
  float ragged = 0.2f * (value_noise (xz * 0.9f) - 0.5f);
  float ditch = 0.55f / gpu_max (batter.y, 0.1f) + 1.5f;
  float cut_run = gpu_max (run - ditch, 0.0f);
  float cut = gpu_smoothstep (0.08f, 0.3f, rise) *
              gpu_smoothstep (0.5f + ragged,
                              0.75f + ragged,
                              (rise + 0.55f) / (cut_run * batter.x + 0.3f));
  float fill = gpu_smoothstep (0.60f, 0.85f, -rise) *
               gpu_smoothstep (0.5f + ragged,
                               0.75f + ragged,
                               -rise / (run * batter.y + 0.3f));
  return { cut * (1.0f - 0.35f * gpu_smoothstep (0.62f, 0.80f, patch)),
           fill * (1.0f - 0.8f * gpu_smoothstep (0.36f, 0.64f, patch)) };
}

float4 planting_road (const float2& xz,
                      float height,
                      const Uniform<Terrain, 4>& terrain,
                      Storage<float4, 5> segments,
                      Storage<unsigned, 6> index) {
  float4 roads = terrain.value.roads;
  float4 shape = terrain.value.road_shape;
  float4 scale = terrain.value.scale;
  float2 period = swizzle (terrain.value.size, 0, 1) * swizzle (scale, 0, 2);
  float2 p = wrap_grid (xz, period);
  float found = search_paint (segments, index, p, period, roads);
  float4 result = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (found >= 0.0f) {
    unsigned s = unsigned (found);
    unsigned data = road_data (roads, s);
    RoadPoint road = road_point (segments, p, period, shape, s);
    float kind = road.kind;
    float half = road.half;
    float shoulder = road.shoulder;
    float d = gpu_abs (road.across);
    float centre = road.centre;
    bool bench = kind == 1.0f && gpu_load (index, data + 2u) > 0u;
    bool path = kind == 1.0f && (!bench || half > 2.0f);
    bool built = kind != 2.0f && kind != 6.0f && !path;
    float tread = half + shoulder;
    float formation = gpu_max (tread, 1.01f * scale.x);
    float2 faces = { 0.0f, 0.0f };
    if (built && !bench)
      faces = gpu_smoothstep (0.0f, 0.85f, d - formation) *
              (1.0f - gpu_smoothstep (9.0f, 11.5f, d)) *
              earthwork_faces (xz,
                               height - (centre - shape.z * half),
                               d - formation,
                               terrain.value.road_batter);
    float2 use = swizzle (bed_word (gpu_load (index, data + 3u)), 0, 1);
    float inward = tread - 0.05f - d;
    if (path)
      inward = (half >= 2.01f ? 0.95f : 0.0f) -
               path_margin (xz, road.across, road.along, half, use);
    float clear = kind != 6.0f && inward >= 0.0f ? 1.0f : 0.0f;
    float narrow = 1.0f - gpu_smoothstep (2.0f, 2.8f, half);
    float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
    float mow = (1.0f - 0.55f * narrow) * (1.0f - 0.93f * foot) *
                placement_mix (0.36f, 1.0f, use.y);
    float fray = 0.9f * (value_noise (xz * 0.7f) - 0.5f);
    float verge =
      built
        ? mow * (1.0f - gpu_smoothstep (tread + (kind == 3.0f ? 1.6f : 0.25f),
                                        tread + (kind == 3.0f ? 3.0f : 1.30f),
                                        d + fray))
        : 0.0f;
    float hw = gpu_max (half, 3.2f);
    float u = gpu_clamp (d / hw, 0.0f, 1.0f);
    float vault = 2.7f + 2.7f * (1.0f - u * u) + shoulder;
    bool portal = kind == 6.0f && d < hw + 1.2f && height > centre - 2.8f &&
                  height < centre + vault + 1.4f;
    result = portal ? float4 { 1.0f, 1.0f, 1.0f, 0.0f }
                    : float4 { faces.x, faces.y, clear, verge };
  }
  return result;
}

float floor_cover (const float2& xz, const float4& frame, const float4& dims) {
  float2 d = xz - swizzle (frame, 0, 1);
  float2 local = { gpu_abs (dot (d, swizzle (frame, 2, 3))),
                   gpu_abs (d.y * frame.z - d.x * frame.w) };
  float2 over = local - swizzle (dims, 0, 1);
  float2 outside = gpu_max (over, 0.0f);
  float distance = gpu_sqrt (dot (outside, outside));
  float t = gpu_smoothstep (0.0f, gpu_max (dims.z, 0.001f), distance);
  float margin = dims.z > 0.0f ? placement_mix (0.12f, 1.0f, t) : 1.0f;
  return gpu_max (over.x, over.y) >= 0.0f ? margin : 0.0f;
}

float yard_cover (const float2& xz, const Uniform<Grass, 1>& grass) {
  float4 fire = grass.value.hearth;
  float2 d = xz - swizzle (fire, 0, 2);
  float yards = 1.0f;
  if (grass.value.size_a.x > 0.0f)
    yards = gpu_min (
      floor_cover (xz, grass.value.floor_a, grass.value.size_a),
      gpu_min (floor_cover (xz, grass.value.floor_b, grass.value.size_b),
               floor_cover (xz, grass.value.floor_c, grass.value.size_c)));
  return dot (d, d) >= fire.w * fire.w ? yards : 0.0f;
}

bool plant_in_view (const float4& clip, float radius, const float4& scales) {
  return clip.w > -radius && gpu_abs (clip.x) < clip.w + radius * scales.x &&
         gpu_abs (clip.y) < clip.w + radius * scales.y;
}

float2 wind_gust (const float2& xz, float time) {
  float down = dot (xz, float2 { 0.83f, 0.56f });
  float across = dot (xz, float2 { -0.56f, 0.83f });
  float broad = wind_pressure (xz, time);
  float2 p = { down * 0.212f - time * 0.69f, across * 0.102f + 0.65f * broad };
  float front = gpu_smoothstep (0.34f, 0.84f, value_noise (p));
  float2 q = { down * 0.56f - time * 1.17f,
               across * 0.53f + 0.38f * front + time * 0.19f };
  float pulse = value_noise (q);
  float surge = 0.09f + 0.42f * broad + 0.34f * front + 0.066f * pulse;
  return { surge, (pulse - 0.5f) * (0.04f + 0.15f * surge) };
}

float shoot_wind (const float2& xz, float time, float slope) {
  float2 gust = wind_gust (xz, time);
  float tilt = gpu_floor (255.5f + 255.0f * gpu_clamp (slope, -1.0f, 1.0f));
  return 32768.0f * tilt + 64.0f * gpu_floor (0.5f + 500.0f * gust.x) +
         gpu_floor (31.5f + 250.0f * gust.y);
}

// As in grass-vertex, measure a section, the actual trunk root plate or
// the sculpted stone surface. Only the coverage reaches the cull test.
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

float contact_cover (Storage<float4, 12> contacts, const float3& position) {
  float4 at = gpu_load (contacts, 0u);
  float2 p = swizzle (position, 0, 2);
  float radius2 = dot (p, p);
  float side = at.y;
  float cover = 1.0f;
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
    float edge = best.y < 1.5f ? 0.026f : 0.036f;
    cover = placement_mix (1.0f,
                           gpu_smoothstep (edge, edge + 0.056f, best.x),
                           best.z * (1.0f - fade));
  }
  return cover;
}

unsigned botanical_base (unsigned slice) {
  unsigned crowns = slice < 32u ? 0u : (slice < 39u ? slice - 32u : 7u);
  return (slice - crowns) * 8192u + crowns * 32768u;
}

float pack_plant_fade (float hue, float share) {
  float mask = 1.0f + gpu_floor (0.5f + 1023.0f * gpu_abs (share));
  float packed = (share < 0.0f ? -1.0f : 1.0f) *
                 (gpu_floor (hue * 8192.0f) + 8192.0f * mask);
  return share >= 1.0f ? hue : packed;
}
