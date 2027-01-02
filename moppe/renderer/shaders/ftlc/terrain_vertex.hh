#pragma once

#include "forest_vertex.hh"
#include "ground_height.hh"
#include "shadow_roadbed.hh"

struct Chunk {
  float4 placement, morph;
};

float2 road_seam (const float2& d, const float2& period) {
  return d - period * gpu_floor (d / period + 0.5f);
}

float2 road_arc (float len, const float2& bends, float t) {
  float bend = mix (bends.x, bends.y, t);
  float bow = t * (1.0f - t);
  return { -len * bow * bend,
           (2.0f * t - 1.0f) * bend - bow * (bends.y - bends.x) };
}

// Share of the survey segment and signed distance to its curved centre.
float2 road_coordinates (
  float on, float side, float len, const float2& bends, float kind) {
  float bend = gpu_max (gpu_abs (bends.x), gpu_abs (bends.y));
  float low = gpu_min (gpu_abs (bends.x), gpu_abs (bends.y));
  float bow = 0.25f * low + (4.0f / 27.0f) * (bend - low);
  bool curved =
    bend > 0.0005f &&
    (kind == 1.0f
       ? bend < 0.45f && len >= 0.25f && bow * len < 0.37f
       : kind < 6.0f && bend < 0.18f && len >= 2.25f && bend * len < 2.0f);
  float share = 0.0f;
  float x = on - gpu_clamp (on, 0.0f, len);
  float y = side;
  if (curved) {
    float span = gpu_max (0.25f * len, len - side * (bends.x + bends.y));
    float s = gpu_clamp ((on - side * bends.x) / span, 0.0f, 1.0f);
    float2 first = road_arc (len, bends, s);
    float advance =
      (on - len * s + (side - first.x) * first.y) / (1.0f + first.y * first.y);
    share = gpu_clamp (s + advance / len, 0.0f, 1.0f);
    x = on - len * share;
    y = side - road_arc (len, bends, share).x;
  } else {
    float2 cut = gpu_max (gpu_clamp (side, -6.5f, 6.5f) * bends, 0.0f);
    float span = gpu_max (len - cut.x - cut.y, 0.1f * len);
    share = gpu_clamp ((on - cut.x) / gpu_max (span, 1.0e-6f), 0.0f, 1.0f);
  }
  return { share, (y >= 0.0f ? 1.0f : -1.0f) * gpu_sqrt (x * x + y * y) };
}

float2 apron_pair (unsigned word) {
  return (float2 { float (word % 65536u), float (word / 65536u) } - 32768.0f) /
         32767.0f;
}

// Match road-search :deck. Track the closest deck independently, since a
// triangle may overlap it even when the road at this vertex wins by rank.
template <unsigned Segments, unsigned Index>
float4 search_deck (Storage<float4, Segments> segments,
                    Storage<unsigned, Index> index,
                    const float2& p,
                    const float2& period,
                    const float4& roads,
                    float blend,
                    unsigned start,
                    unsigned count) {
  float4 best = { 1.0e6f, 1.0e6f, 0.0f, -1.0f };
  for (unsigned k = 0u; k < count; ++k) {
    unsigned s = gpu_load (index, start + k);
    float4 ends = gpu_load (segments, s * 3u);
    float4 more = gpu_load (segments, s * 3u + 1u);
    float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float len2 = dot (dir, dir);
    float lon = dot (pa, dir);
    float t = gpu_clamp (lon / gpu_max (len2, 1.0e-6f), 0.0f, 1.0f);
    float2 off = pa - dir * t;
    float dist = gpu_sqrt (dot (off, off));
    if (dist <= 11.5f) {
      float4 span = gpu_load (segments, s * 3u + 2u);
      float kind = more.w;
      bool deck = kind == 2.0f || kind == 6.0f;
      float path = 1.0f - gpu_min (gpu_abs (kind - 1.0f), 1.0f);
      float priority = 0.0f;
      float lat = dir.x * pa.y - dir.y * pa.x;
      if (kind == 1.0f && dist < 11.5f) {
        float extent = span.z + span.w + 1.6f * blend;
        bool bench = gpu_load (index, road_data (roads, s) + 2u) > 0u;
        priority = bench ? (span.z > 2.0f && dist <= extent ? extent : 0.0f)
                         : (span.z < 2.0f ? -6.0f : 0.0f);
      }
      if (deck || kind == 3.0f) {
        float lo = gpu_min (0.0f, lat * span.x);
        float hi = len2 - gpu_min (0.0f, lat * span.y);
        if (lon >= lo && lon <= hi && dist <= span.z + span.w)
          priority = deck ? 24.0f : 12.0f;
      }
      float rank = dist + 7.0f * path - priority;
      float2 nearest = swizzle (best, 1, 2);
      if (deck) {
        float xy =
          gpu_max (gpu_max (gpu_abs (dir.x), gpu_abs (dir.y)), 1.0e-6f);
        float past = gpu_max (0.0f, gpu_max (-lon, lon - len2));
        if (kind == 6.0f) {
          // Cut only at a portal, never down the tunnel bore.
          unsigned flags = gpu_load (index, road_data (roads, s) + 2u) >> 30u;
          past = gpu_min ((flags & 1u) > 0u ? gpu_abs (lon) : 1.0e6f,
                          flags > 1u ? gpu_abs (lon - len2) : 1.0e6f);
        }
        float side =
          gpu_abs (lat) -
          gpu_sqrt (len2) * (span.z + (kind == 6.0f ? 0.0f : span.w));
        float beyond = gpu_max (past / gpu_max (xy, gpu_abs (dir.x - dir.y)),
                                side / gpu_max (xy, gpu_abs (dir.x + dir.y)));
        if (beyond < best.y)
          nearest = float2 { beyond, mix (more.x, more.y, t) };
      }
      best = float4 { gpu_min (rank, best.x),
                      nearest.x,
                      nearest.y,
                      rank < best.x ? float (s) : best.w };
    }
  }
  return best;
}

// At a walking junction all graded arms contribute to the bench.
template <unsigned Segments, unsigned Index>
float2 bench_sum (Storage<float4, Segments> segments,
                  Storage<unsigned, Index> index,
                  const float2& p,
                  const float2& period,
                  const float4& roads,
                  unsigned start,
                  unsigned count) {
  float2 sum = { 0.0f, 0.0f };
  for (unsigned k = 0u; k < count; ++k) {
    unsigned s = gpu_load (index, start + k);
    float4 ends = gpu_load (segments, s * 3u);
    float4 more = gpu_load (segments, s * 3u + 1u);
    float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float len2 = gpu_max (dot (dir, dir), 1.0e-6f);
    float lon = dot (pa, dir);
    float2 off = pa - dir * gpu_clamp (lon / len2, 0.0f, 1.0f);
    float dist = gpu_sqrt (dot (off, off));
    if (gpu_abs (more.w - 1.0f) < 0.5f && dist < 3.75f) {
      float4 shape = gpu_load (segments, s * 3u + 2u);
      unsigned slopes = gpu_load (index, road_data (roads, s) + 2u);
      float len = gpu_sqrt (len2);
      float side = (dir.x * pa.y - dir.y * pa.x) / len;
      float2 coords =
        road_coordinates (lon / len, side, len, swizzle (shape, 0, 1), more.w);
      float2 tilt = apron_pair (slopes);
      float fall = 1.0f - gpu_smoothstep (0.0f, 3.75f, dist);
      float w = slopes > 0u && shape.z <= 2.0f ? fall * fall : 0.0f;
      float h = mix (more.x, more.y, coords.x) +
                mix (tilt.x, tilt.y, coords.x) *
                  gpu_clamp (coords.y, -shape.z, shape.z);
      sum = sum + w * float2 { h, 1.0f };
    }
  }
  return sum;
}

float paved_section (float along, float across, float half, float shoulder) {
  float edge = gpu_abs (across) - half;
  float outer = gpu_max (0.055f, shoulder);
  float h = 0.0f;
  if (edge <= -0.055f)
    h = 0.145f + paved_flow (along, across, half);
  else if (edge < outer) {
    float3 stone = shoulder_stone (along, across, outer);
    h = (0.080f - stone.y) * (1.0f - gpu_smoothstep (0.05f, outer, edge)) +
        (stone.x + stone.y) * (1.0f - gpu_smoothstep (0.05f, stone.z, edge)) +
        (0.065f - stone.x) * (1.0f - gpu_smoothstep (-0.055f, 0.055f, edge));
  }
  return h;
}

float apron_ramp (float p, float span) {
  return p * (p / gpu_sqrt (p * p + span * span));
}

// Height component of the shared graded apron. The lit gradient, flare
// and polish are not used by the shadow pass.
template <unsigned Segments, unsigned Index>
float apron_height (Storage<float4, Segments> segments,
                    Storage<unsigned, Index> index,
                    const float2& point,
                    const float2& period,
                    unsigned data,
                    float raw,
                    float crown,
                    float edge,
                    float ramp) {
  unsigned link = data & 0x3fffffffu;
  unsigned count = 0u;
  if (link > 0u)
    count = gpu_load (index, link);
  float hold =
    1.0f - gpu_smoothstep (0.0f, 1.0f, gpu_clamp (edge / 1.5f, 0.0f, 1.0f));
  float change = ramp;
  for (unsigned j = 0u; j < count; ++j) {
    unsigned at = link + 1u + 5u * j;
    unsigned ref = gpu_load (index, at);
    bool rear = ref % 2u == 1u;
    unsigned segment = 3u * (ref / 2u);
    float4 ends = gpu_load (segments, segment);
    float2 base = rear ? swizzle (ends, 2, 3) : swizzle (ends, 0, 1);
    float2 p = road_seam (point - base, period);
    float r = gpu_sqrt (dot (p, p));
    unsigned shape = gpu_load (index, at + 4u);
    float inner = float ((shape >> 12u) & 1023u) / 32.0f;
    float outer = float (shape >> 22u) / 16.0f;
    if (r < outer) {
      float4 heights = gpu_load (segments, segment + 1u);
      float h = rear ? heights.y : heights.x;
      float2 axis = apron_pair (gpu_load (index, at + 1u));
      float2 grades = apron_pair (gpu_load (index, at + 2u));
      float2 fan = apron_pair (gpu_load (index, at + 3u));
      float width = float ((shape >> 2u) & 1023u) / 64.0f;
      unsigned kind = shape % 4u;
      float layer = kind == 1u ? 0.145f : (kind == 2u ? 0.015f : 0.030f);
      float station = dot (axis, p);
      float s = dot (float2 { -axis.y, axis.x }, p);
      float gain = s > 0.0f ? fan.y : fan.x;
      float rise = apron_ramp (station, 3.0f);
      float flare =
        apron_ramp (gpu_max (0.0f, gpu_abs (s) - 0.35f * width), width);
      float across = gpu_sqrt (s * s + 0.0225f) - 0.15f;
      float cap = across - width;
      float fall = 0.5f * (across + width - gpu_sqrt (cap * cap + 0.04f));
      float target = h + layer + station * grades.x + grades.y * rise +
                     gain * flare - crown * fall;
      float w = (1.0f - gpu_smoothstep (inner, outer, r)) * hold;
      change += (target - (raw + change)) * w;
    }
  }
  return change;
}

struct TerrainVertex {
  float4 position;
  float3 world, local_position;
  float2 field_uv;
  float4 here, then;
};

// The visible surface needs the formation's weight as well as its height:
// suppress the snow cover over a road, but not under a bridge.
template <unsigned Segments, unsigned Index, unsigned Block>
inline float2 terrain_road_height (Storage<float4, Segments> segments,
                                   Storage<unsigned, Index> index,
                                   const float2& xz,
                                   const float2& eye,
                                   const Uniform<Terrain, Block>& terrain,
                                   float stride,
                                   float field) {
  float4 scale = terrain.value.scale;
  float4 roads = terrain.value.roads;
  float4 shape = terrain.value.road_shape;
  float2 period = swizzle (terrain.value.size, 0, 1) * swizzle (scale, 0, 2);
  float2 p = wrap_grid (xz, period);
  float2 buckets = swizzle (roads, 1, 2);
  float2 cell = period / gpu_max (buckets, 1.0f);
  float2 bucket = gpu_min (gpu_floor (p / cell), buckets - 1.0f);
  unsigned slot = 2u * unsigned (bucket.y * roads.y + bucket.x);
  unsigned start = gpu_load (index, slot);
  unsigned count = gpu_load (index, slot + 1u);
  if (count == 0x80000000u) {
    float2 child =
      gpu_clamp (gpu_floor ((p / cell - bucket) * 4.0f), 0.0f, 3.0f);
    unsigned at = start + 2u * unsigned (child.x + 4.0f * child.y);
    start = gpu_load (index, at);
    count = gpu_load (index, at + 1u);
  }
  float4 found =
    search_deck (segments, index, p, period, roads, shape.w, start, count);
  float h = field;
  float weight = 0.0f;
  if (found.w >= 0.0f) {
    unsigned s = unsigned (found.w);
    unsigned data = road_data (roads, s);
    float4 ends = gpu_load (segments, s * 3u);
    float4 more = gpu_load (segments, s * 3u + 1u);
    float4 bends = gpu_load (segments, s * 3u + 2u);
    float kind = more.w;
    float half = bends.z > 0.0f ? bends.z : shape.x;
    float shoulder =
      kind == 2.0f || kind == 6.0f || bends.w > 0.0f ? bends.w : shape.y;
    float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
    float2 chord = dir / len;
    float2 coords = road_coordinates (dot (pa, chord),
                                      dot (pa, float2 { -chord.y, chord.x }),
                                      len,
                                      swizzle (bends, 0, 1),
                                      kind);
    float share = coords.x;
    float across = coords.y;
    float d = gpu_abs (across);
    float along = more.z + share * len;
    float centre = placement_mix (more.x, more.y, share);
    unsigned link = gpu_load (index, data + 2u);
    bool bench = kind == 1.0f && link > 0u;
    bool paved = kind == 3.0f;
    bool formed = kind != 2.0f && kind != 6.0f && (kind != 1.0f || bench);
    float width = half + shoulder;
    float blend =
      gpu_max (shape.w * (bench ? 1.6f : 1.0f), 1.45f * stride * scale.x);
    weight = formed ? 1.0f - gpu_smoothstep (width, width + blend, d) : 0.0f;
    // Ease out the cut over one cell at each free end of the ribbon.
    float pitch = stride * scale.x;
    unsigned encoded = gpu_load (index, data);
    float run = encoded == 2147483647u ? -1.0f : 0.01f * float (encoded);
    float covered =
      run > 0.0f ? gpu_smoothstep (0.0f, pitch, gpu_min (along, run - along))
                 : 1.0f;
    float cut = covered * gpu_min (1.0f, 0.12f * pitch) *
                (1.0f - gpu_smoothstep (half - 0.3f, half + 0.7f * pitch, d));
    float2 delta = xz - eye;
    float near = 1.0f - gpu_smoothstep (0.60f * roads.x,
                                        0.86f * roads.x,
                                        gpu_sqrt (dot (delta, delta)));
    if (bench) {
      float2 tilt = apron_pair (link);
      float level = centre + placement_mix (tilt.x, tilt.y, share) *
                               gpu_clamp (across, -half, half);
      if (half > 2.0f)
        level +=
          -0.065f * (1.0f - gpu_smoothstep (0.0f, 0.6f, gpu_abs (d - 1.1f)));
      else if (d < 3.75f) {
        float2 sum =
          bench_sum (segments, index, p, period, roads, start, count);
        if (sum.y > 0.0001f)
          level = sum.x / sum.y;
      }
      h = placement_mix (field, (level - near * cut) / scale.y, weight);
    } else if (formed) {
      float sink =
        near * weight *
        (cut + 0.05f * (1.0f - gpu_smoothstep (half - 1.0f, half - 0.4f, d)));
      float tread = centre - shape.z * gpu_min (d, half);
      float surface =
        paved ? paved_section (along, across, half, shoulder) : 0.0f;
      float apron = 0.0f;
      if (link > 0u && d < width + 1.5f) {
        float raw = tread + surface;
        if (!paved) {
          float4 land = bed_reading (index, data + 4u, share);
          float4 cover = bed_reading (index, data + 5u, share);
          raw += roadbed (along, across, half, shoulder, land, cover).x;
        }
        float ramp = 0.0f;
        unsigned flags = link >> 30u;
        if (flags > 0u) {
          float2 dist = float2 { share, 1.0f - share } * len;
          float span = gpu_clamp (dist.x + dist.y, 0.01f, 4.0f);
          float t =
            flags == 3u
              ? 0.0f
              : gpu_clamp ((flags == 1u ? dist.x : dist.y) / span, 0.0f, 1.0f);
          float rim = gpu_clamp ((d - half - shoulder) / shape.w, 0.0f, 1.0f);
          float w = (1.0f - gpu_smoothstep (0.0f, 1.0f, t)) *
                    (1.0f - gpu_smoothstep (0.0f, 1.0f, rim));
          float layer =
            paved ? 0.145f
                  : placement_mix (
                      0.030f, 0.015f, 1.0f - gpu_smoothstep (2.0f, 2.8f, half));
          ramp = (centre + layer - raw) * w;
        }
        apron = apron_height (
          segments, index, p, period, link, raw, shape.z, d - width, ramp);
      }
      h = placement_mix (field,
                         (apron + tread + surface * (1.0f - near) - sink) /
                           scale.y,
                         weight);
    }
    // A deck can cut an overlapping bank even where another road wins.
    float clip_deck = 1.0f - gpu_smoothstep (0.72f * pitch, pitch, found.y);
    h = placement_mix (h, gpu_min (h, (found.z - 0.26f) / scale.y), clip_deck);
  }
  return { h, weight };
}

inline float3 normal_at (const Texture2D<17>& normals,
                         const Sampler<49>& repeat,
                         const float2& uv) {
  float2 n = swizzle (gpu_sample_level (normals, repeat, uv, 0.0f), 0, 1);
  return { n.x, gpu_sqrt (gpu_max (1.0f - dot (n, n), 0.0f)), n.y };
}

// Central differences of the refined surface are reliable only when the
// entire stencil is resident. Feather them into the coarse normal at the rim.
inline float3 ground_normal_at (const Texture2D<16>& heights,
                                const Texture2D<18>& fine,
                                const float2& grid,
                                const Uniform<Terrain, 1>& terrain,
                                const float3& coarse) {
  float3 normal = coarse;
  float4 window = terrain.value.fine_window;
  if (window.w > 0.5f) {
    float4 mask = terrain.value.fine_mask;
    float2 size = swizzle (terrain.value.size, 0, 1);
    float tile = window.z * 4.0f;
    float2 tiles = size / gpu_max (window.z, 1.0f);
    float2 a = wrap_grid ((grid - 0.25f) * 4.0f + 1.5f, size * 4.0f);
    float2 b = wrap_grid ((grid + 0.25f) * 4.0f + 1.5f, size * 4.0f);
    float2 first = gpu_floor (a / tile);
    float2 last = gpu_floor (b / tile);
    if (fine_slot_valid (first, tiles, window, mask) &&
        fine_slot_valid (float2 { last.x, first.y }, tiles, window, mask) &&
        fine_slot_valid (float2 { first.x, last.y }, tiles, window, mask) &&
        fine_slot_valid (last, tiles, window, mask)) {
      float2 x = { 0.25f, 0.0f };
      float2 z = { 0.0f, 0.25f };
      float hx0 =
        ground_height_between (heights, fine, grid - x, size, window, mask);
      float hx1 =
        ground_height_between (heights, fine, grid + x, size, window, mask);
      float hz0 =
        ground_height_between (heights, fine, grid - z, size, window, mask);
      float hz1 =
        ground_height_between (heights, fine, grid + z, size, window, mask);
      float4 scale = terrain.value.scale;
      float dx = (hx1 - hx0) * scale.y / (0.5f * scale.x);
      float dz = (hz1 - hz0) * scale.y / (0.5f * scale.z);
      float3 refined = normalize (float3 { -dx, 1.0f, -dz });
      float weight = fine_window_weight (grid, size, window, mask);
      normal = normalize (refined * weight + coarse * (1.0f - weight));
    }
  }
  return normal;
}

inline float thaw_range (const float2& xz, const float4& hearth) {
  float2 d = (xz - swizzle (hearth, 0, 1)) * hearth.z;
  return dot (d, d);
}

// The active hearths are packed at the front. The warmest pool wins.
inline float snow_remaining (const float2& xz, const Uniform<Terrain, 1>& t) {
  float r2 = 1.0f;
  if (t.value.thaw_a.z > 0.0f) {
    r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_a));
    if (t.value.thaw_b.z > 0.0f) {
      r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_b));
      if (t.value.thaw_c.z > 0.0f) {
        r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_c));
        if (t.value.thaw_d.z > 0.0f) {
          r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_d));
          if (t.value.thaw_e.z > 0.0f) {
            r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_e));
            if (t.value.thaw_f.z > 0.0f) {
              r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_f));
              if (t.value.thaw_g.z > 0.0f) {
                r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_g));
                if (t.value.thaw_h.z > 0.0f)
                  r2 = gpu_min (r2, thaw_range (xz, t.value.thaw_h));
              }
            }
          }
        }
      }
    }
  }
  return r2 < 1.0f ? gpu_smoothstep (0.72f, 1.0f, gpu_sqrt (r2)) : 1.0f;
}

inline float settled_powder (float winter,
                             float rise,
                             const float3& n,
                             const float4& ground) {
  float lee = -0.80f * n.z + 0.60f * n.x;
  float reach = gpu_smoothstep (0.63f, 0.79f, rise + 0.06f * lee) *
                gpu_smoothstep (0.55f, 0.78f, ground.y);
  return gpu_max (winter, reach) * gpu_smoothstep (0.48f, 0.53f, ground.x) *
         (1.0f - gpu_smoothstep (0.74f, 0.87f, ground.z)) *
         gpu_smoothstep (0.55f, 0.83f, n.y);
}

inline float drift_height (const float2& xz) {
  float a = dot (xz, float2 { 0.86f, 0.32f });
  float b = dot (xz, float2 { -0.14f, 0.31f });
  float c = dot (xz, float2 { 0.18f, -0.09f });
  float phase = a + 1.65f * gpu_sin (b);
  float crest = 0.50f + 0.34f * gpu_sin (phase) + 0.16f * gpu_sin (c);
  return 0.035f + 0.14f * crest * crest;
}

inline float powder_height (const Texture2D<29>& pack,
                            const Sampler<49>& repeat,
                            const float2& xz,
                            const float4& window) {
  float2 uv = (xz - swizzle (window, 0, 1)) * window.z;
  float2 edge = gpu_abs (uv - 0.5f);
  float fade = 1.0f - gpu_smoothstep (0.415f, 0.492f, gpu_max (edge.x, edge.y));
  float height = 0.0f;
  if (window.z > 0.0f && fade > 0.0f) {
    float packed = gpu_sample_level (pack, repeat, uv, 0.0f).x;
    height = (packed * 2.007874f - 1.007874f) * window.w * fade;
  }
  return height;
}

inline float2
terrain_grid (unsigned index, const float4& origin, const float4& placement) {
  unsigned row = unsigned (placement.w);
  return swizzle (origin, 0, 1) +
         float2 { float (index % row), float (index / row) } * placement.z;
}

inline float terrain_rise (float height, const float4& relief) {
  return (height - relief.x) / gpu_max (1.0f, relief.y);
}

inline float terrain_blend (const float2& xz,
                            float y,
                            const float3& eye,
                            float stride,
                            const float4& morph) {
  float3 d = float3 { xz.x, y, xz.y } - eye;
  float morphing =
    stride <= morph.z - 0.001f && morph.x <= morph.y - 0.001f ? 1.0f : 0.0f;
  return morphing * gpu_smoothstep (morph.x, morph.y, gpu_sqrt (dot (d, d)));
}

// A subdivided patch replaces just the interior of the parent lattice.
inline float field_clearance (
  const float2& xz, const float2& eye, float stride, float pitch, float reach) {
  float clearance = 0.0f;
  if (stride == 0.25f && reach > 0.0f) {
    float2 span = gpu_abs (xz - gpu_floor (eye / pitch + 0.5f) * pitch);
    if (gpu_max (span.x, span.y) <= reach - 0.5f * pitch)
      clearance = 0.075f;
  }
  return clearance;
}

// Parent nodes use the coarse height and normal, including their own snow.
// Re-evaluating the drift at a child midpoint would crack the shared edge.
inline float parent_elevation (const float2& site,
                               const float2& offset,
                               const Uniform<Frame, 0>& frame,
                               const Uniform<Terrain, 1>& terrain,
                               const Texture2D<16>& heights,
                               const Texture2D<17>& normals,
                               const Texture2D<23>& ground,
                               const Sampler<49>& repeat) {
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float4 scale = terrain.value.scale;
  float height = height_at (heights, site, extent) * scale.y;
  float rise = terrain_rise (height, frame.value.relief);
  float winter = frame.value.ambient.w;
  float snow = 0.0f;
  if (gpu_max (rise, winter) > 0.50f) {
    float2 uv = (site + 0.5f) / extent;
    float3 n = normal_at (normals, repeat, uv);
    float4 sheet = gpu_sample_level (ground, repeat, uv, 0.0f);
    float2 xz = site * swizzle (scale, 0, 2) + offset;
    snow = settled_powder (winter, rise, n, sheet) *
           snow_remaining (xz, terrain) * drift_height (xz);
  }
  return height + snow;
}

inline TerrainVertex project_terrain (const Uniform<Frame, 0>& frame,
                                      const Uniform<Terrain, 1>& terrain,
                                      const Uniform<Chunk, 2>& chunk,
                                      const Texture2D<16>& heights,
                                      const Texture2D<17>& normals,
                                      const Texture2D<23>& ground,
                                      const Texture2D<29>& snow_pack,
                                      const Sampler<49>& repeat,
                                      const float2& grid,
                                      const float2& offset,
                                      const float2& xz,
                                      float own_y,
                                      float blend,
                                      float mantle,
                                      float road_weight,
                                      float clearance) {
  float parent_y = own_y;
  if (blend > 0.0f) {
    float parent = chunk.value.morph.z;
    float2 cell = gpu_floor (grid / parent) * parent;
    float2 f = gpu_clamp ((grid - cell) / parent, 0.0f, 1.0f);
    // Both triangles share the strip diagonal. Only sample the third
    // corner on our side, keeping the parent's interpolation order.
    bool lower = f.x + f.y <= 1.0f;
    float2 corner = lower ? cell : cell + parent;
    float2 right = cell + float2 { parent, 0.0f };
    float2 bottom = cell + float2 { 0.0f, parent };
    float a = parent_elevation (
      corner, offset, frame, terrain, heights, normals, ground, repeat);
    float b = parent_elevation (
      right, offset, frame, terrain, heights, normals, ground, repeat);
    float c = parent_elevation (
      bottom, offset, frame, terrain, heights, normals, ground, repeat);
    float2 weights = lower ? f : float2 { 1.0f - f.y, 1.0f - f.x };
    parent_y = a + weights.x * (b - a) + weights.y * (c - a);
  }

  // Only close, small triangles can carry individual tracks.
  float pitch = chunk.value.placement.z * terrain.value.scale.x;
  float press = 0.0f;
  if (pitch < 0.26f)
    press = powder_height (snow_pack, repeat, xz, terrain.value.snow_window) *
            (1.0f - gpu_smoothstep (0.06f, 0.26f, pitch));
  float weathered = own_y + (mantle + press) * (1.0f - road_weight) *
                              snow_remaining (xz, terrain);
  float y = placement_mix (weathered, parent_y, blend) - clearance;
  float3 world = { xz.x, y, xz.y };
  float3 local = world - rgb (frame.value.camera_position);
  float3 previous = world - rgb (frame.value.previous_camera_position);
  float4 here = frame.value.view_proj * rgba (local, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (previous, 1.0f);
  return { forest_clip (here, frame.value.temporal),  world, local,
           grid / swizzle (terrain.value.size, 0, 1), here,  then };
}

inline TerrainVertex near_terrain (unsigned index,
                                   unsigned instance,
                                   const Uniform<Frame, 0>& frame,
                                   const Uniform<Terrain, 1>& terrain,
                                   const Uniform<Chunk, 2>& chunk,
                                   Storage<float4, 3> road_segments,
                                   Storage<unsigned, 4> road_index,
                                   Storage<float4, 6> chunk_origins,
                                   const Texture2D<16>& heights,
                                   const Texture2D<17>& normals,
                                   const Texture2D<18>& fine_heights,
                                   const Texture2D<23>& ground,
                                   const Texture2D<29>& snow_pack,
                                   const Sampler<49>& repeat,
                                   bool live) {
  float stride = chunk.value.placement.z;
  float4 origin = gpu_load (chunk_origins, instance);
  float2 grid = terrain_grid (index, origin, chunk.value.placement);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float4 scale = terrain.value.scale;
  float2 offset = swizzle (origin, 2, 3);
  float2 xz = grid * swizzle (scale, 0, 2) + offset;
  float3 eye = rgb (frame.value.camera_position);
  float2 camera = swizzle (eye, 0, 2);
  // The live material also covers the native and coarser grids.
  float field = live && stride >= 1.0f
                  ? height_at (heights, grid, extent)
                  : ground_height_between (heights,
                                           fine_heights,
                                           grid,
                                           extent,
                                           terrain.value.fine_window,
                                           terrain.value.fine_mask);
  float2 surface = { field, 0.0f };
  if (stride < 1.0f && terrain.value.roads.w > 0.5f)
    surface = terrain_road_height (
      road_segments, road_index, xz, camera, terrain, stride, field);
  float y = surface.x * scale.y;
  float blend = terrain_blend (xz, y, eye, stride, chunk.value.morph);
  float rise = terrain_rise (y, frame.value.relief);
  float winter = frame.value.ambient.w;
  float mantle = 0.0f;
  if (blend < 1.0f && gpu_max (rise, winter) > 0.50f) {
    float2 uv = (grid + 0.5f) / extent;
    float3 coarse = normal_at (normals, repeat, uv);
    float3 n = ground_normal_at (heights, fine_heights, grid, terrain, coarse);
    float4 sheet = gpu_sample_level (ground, repeat, uv, 0.0f);
    mantle = settled_powder (winter, rise, n, sheet) * drift_height (xz);
  }
  float clearance = field_clearance (
    xz, camera, stride, stride * scale.x, terrain.value.road_batter.w);
  return project_terrain (frame,
                          terrain,
                          chunk,
                          heights,
                          normals,
                          ground,
                          snow_pack,
                          repeat,
                          grid,
                          offset,
                          xz,
                          y,
                          blend,
                          mantle,
                          surface.y,
                          clearance);
}
