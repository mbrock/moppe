#pragma once

#include "rain.hh"
#include "road_vertex.hh"
#include "terrain_vertex.hh"

struct RibbonNode {
  float4 location, lane, measure, history;
};

bool road_can_bow (float len, const float2& bends, float kind) {
  float bend = gpu_max (gpu_abs (bends.x), gpu_abs (bends.y));
  float low = gpu_min (gpu_abs (bends.x), gpu_abs (bends.y));
  float bow = 0.25f * low + (4.0f / 27.0f) * (bend - low);
  return bend > 0.0005f &&
         (kind == 1.0f
            ? bend < 0.45f && len >= 0.25f && bow * len < 0.37f
            : kind < 6.0f && bend < 0.18f && len >= 2.25f && bend * len < 2.0f);
}

template <unsigned Index>
float road_run (Storage<unsigned, Index> index, unsigned data) {
  unsigned encoded = gpu_load (index, data);
  return encoded == 2147483647u ? -1.0f : 0.01f * float (encoded);
}

struct RoadBucket {
  unsigned start, count;
};

template <unsigned Index>
RoadBucket survey_bucket (Storage<unsigned, Index> index,
                          const float2& p,
                          const float2& period,
                          const float4& roads,
                          bool want) {
  unsigned start = 0u;
  unsigned count = 0u;
  if (want && roads.w > 0.5f) {
    float2 buckets = swizzle (roads, 1, 2);
    float2 cell = period / gpu_max (buckets, 1.0f);
    float2 bucket = gpu_min (gpu_floor (p / cell), buckets - 1.0f);
    unsigned slot = 2u * unsigned (bucket.y * roads.y + bucket.x);
    start = gpu_load (index, slot);
    count = gpu_load (index, slot + 1u);
    if (count == 0x80000000u) {
      float2 child =
        gpu_clamp (gpu_floor ((p / cell - bucket) * 4.0f), 0.0f, 3.0f);
      unsigned at = start + 2u * unsigned (child.x + 4.0f * child.y);
      start = gpu_load (index, at);
      count = gpu_load (index, at + 1u);
    }
  }
  return { start, count };
}

// X ranks all ways, Y ranks only carriageways. Z retains the strongest
// private turn-in even where the public road wins the search in W.
// The field needs only W, with the paint search's tread-edge ranking.
template <unsigned Segments, unsigned Index>
float4 search_ribbon (Storage<float4, Segments> segments,
                      Storage<unsigned, Index> index,
                      const float2& p,
                      const float2& period,
                      const float4& roads,
                      float blend,
                      unsigned start,
                      unsigned count,
                      bool paint) {
  float4 best = { 1.0e6f, 1.0e6f, 0.0f, -1.0f };
  for (unsigned k = 0u; k < count; ++k) {
    unsigned s = gpu_load (index, start + k);
    float4 ends = gpu_load (segments, s * 3u);
    float4 more = gpu_load (segments, s * 3u + 1u);
    float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float len2 = dot (dir, dir);
    float lon = dot (pa, dir);
    float2 off =
      pa - dir * gpu_clamp (lon / gpu_max (len2, 1.0e-6f), 0.0f, 1.0f);
    float dist = gpu_sqrt (dot (off, off));
    float kind = more.w;
    float path = 1.0f - gpu_min (gpu_abs (kind - 1.0f), 1.0f);
    float priority = 0.0f;
    float turn = best.z;
    if (kind == 1.0f && dist < 11.5f) {
      float4 shape = gpu_load (segments, s * 3u + 2u);
      float extent = paint ? shape.z : shape.z + shape.w + 1.6f * blend;
      unsigned data = road_data (roads, s);
      bool bench = gpu_load (index, data + 2u) > 0u;
      priority = bench ? (shape.z > 2.0f && dist <= extent ? extent : 0.0f)
                       : (!paint && shape.z < 2.0f ? -6.0f : 0.0f);
      if (!paint && more.z == 0.0f && dot (pa, pa) < 121.0f) {
        float drive = 0.03125f * float (gpu_load (index, data + 3u) >> 24u);
        if (drive > 0.0f) {
          float2 unit = dir / gpu_sqrt (gpu_max (len2, 1.0e-6f));
          float shift = gpu_clamp (drive - 2.12f, -1.75f, 4.0f);
          float2 local = { dot (float2 { -unit.y, unit.x }, pa),
                           dot (unit, pa) - shift };
          turn = gpu_max (
            turn, 1.0f - gpu_smoothstep (26.0f, 48.0f, dot (local, local)));
        }
      }
    }
    bool deck = kind == 2.0f || kind == 6.0f;
    if (deck || kind == 3.0f) {
      float4 span = gpu_load (segments, s * 3u + 2u);
      float lat = dir.x * pa.y - dir.y * pa.x;
      float lo = gpu_min (0.0f, lat * span.x);
      float hi = len2 - gpu_min (0.0f, lat * span.y);
      if (lon >= lo && lon <= hi && dist <= span.z + span.w)
        priority = deck ? 24.0f : 12.0f;
    }
    float rank = dist > 11.5f ? 1.0e6f : dist + 7.0f * path - priority;
    if (paint && dist <= 11.5f) {
      float4 widths = gpu_load (segments, s * 3u + 2u);
      float edge = dist - widths.z;
      float lip = edge - 0.75f * widths.w;
      rank = path > 0.5f ? edge - priority
                         : lip - priority - (lip <= 0.0f ? 8.0f : 0.0f);
    }
    best = float4 { gpu_min (rank, best.x),
                    path > 0.5f ? best.y : gpu_min (rank, best.y),
                    turn,
                    rank < best.x ? float (s) : best.w };
  }
  return best;
}

struct RoadPoint {
  float2 dir, end_distance;
  float centre, along, across, half, shoulder, share, kind;
};

template <unsigned Segments>
RoadPoint road_point (Storage<float4, Segments> segments,
                      const float2& p,
                      const float2& period,
                      const float4& shape,
                      unsigned s) {
  float4 ends = gpu_load (segments, s * 3u);
  float4 more = gpu_load (segments, s * 3u + 1u);
  float4 bends = gpu_load (segments, s * 3u + 2u);
  float half = bends.z > 0.0f ? bends.z : shape.x;
  float shoulder =
    more.w == 2.0f || more.w == 6.0f || bends.w > 0.0f ? bends.w : shape.y;
  float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
  float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
  float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
  float2 chord = dir / len;
  float2 normal = { -chord.y, chord.x };
  float2 bend = swizzle (bends, 0, 1);
  float2 coords =
    road_coordinates (dot (pa, chord), dot (pa, normal), len, bend, more.w);
  float t = coords.x;
  float k = road_can_bow (len, bend, more.w) ? road_arc (len, bend, t).y : 0.0f;
  return { (chord + normal * k) / gpu_sqrt (1.0f + k * k),
           float2 { t, 1.0f - t } * len,
           placement_mix (more.x, more.y, t),
           more.z + t * len,
           coords.y,
           half,
           shoulder,
           t,
           more.w };
}

// A paved corner follows both curved arms, not just their survey chords.
template <unsigned Segments, unsigned Index>
float paved_corner (Storage<float4, Segments> segments,
                    Storage<unsigned, Index> index,
                    const float2& p,
                    const float2& period,
                    const float4& roads,
                    const float4& shape,
                    unsigned start,
                    unsigned count,
                    const RoadPoint& arm) {
  float nearest = 1.0e6f;
  float mate = -1.0f;
  for (unsigned k = 0u; k < count; ++k) {
    unsigned s = gpu_load (index, start + k);
    float4 ends = gpu_load (segments, s * 3u);
    float4 more = gpu_load (segments, s * 3u + 1u);
    float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float len2 = dot (dir, dir);
    float t = gpu_clamp (dot (pa, dir) / gpu_max (len2, 1.0e-6f), 0.0f, 1.0f);
    float2 off = pa - dir * t;
    float dist = gpu_sqrt (dot (off, off));
    float d = dot (arm.dir, dir);
    if (more.w == 3.0f && dist < 11.5f && d * d < 0.96f * len2 &&
        dist < nearest) {
      nearest = dist;
      mate = float (s);
    }
  }
  float corner = 0.0f;
  if (mate >= 0.0f) {
    RoadPoint other = road_point (segments, p, period, shape, unsigned (mate));
    float a = gpu_abs (arm.across) - arm.half;
    float b = gpu_abs (other.across) - other.half;
    float shoulder = gpu_min (arm.shoulder, other.shoulder);
    float span = gpu_max (0.01f, gpu_min (3.8f, 3.6f * shoulder));
    float run = road_run (index, road_data (roads, unsigned (mate)));
    float on = run > 0.0f ? gpu_min (other.along, run - other.along) : 3.0f;
    float dh = gpu_abs (arm.centre - other.centre);
    float turn = gpu_smoothstep (0.05f, 2.2f, on) *
                 (1.0f - gpu_smoothstep (1.6f, 3.2f, dh)) *
                 (1.0f - gpu_smoothstep (
                           0.87f, 0.98f, gpu_abs (dot (arm.dir, other.dir))));
    float ease = gpu_max (0.0f, 1.0f - gpu_abs (a - b) / span);
    float patch = gpu_max (0.0f, a - b) + 0.25f * span * ease * ease;
    corner = turn * gpu_min (0.96f * arm.shoulder, patch);
  }
  return corner;
}

// Carry the height adjustment, share of the old ruts removed and flare.
// Only the fragment pass needs the gradient and polish of the apron.
float3 road_apron (Storage<float4, 3> segments,
                   Storage<unsigned, 4> index,
                   const float2& point,
                   const float2& period,
                   const float4& roads,
                   const float4& shape,
                   unsigned start,
                   unsigned count,
                   const RoadPoint& road,
                   unsigned data,
                   float raw,
                   bool paved) {
  float d = gpu_abs (road.across);
  float edge = gpu_clamp ((d - (road.half + road.shoulder)) / 1.5f, 0.0f, 1.0f);
  float hold = 1.0f - gpu_smoothstep (0.0f, 1.0f, edge);
  float change = 0.0f;
  float fade = 0.0f;
  float flare = 0.0f;
  unsigned flags = data >> 30u;
  if (flags > 0u) {
    float2 dist = road.end_distance;
    float span = gpu_clamp (dist.x + dist.y, 0.01f, 4.0f);
    float run =
      flags == 3u
        ? 0.0f
        : gpu_clamp ((flags == 1u ? dist.x : dist.y) / span, 0.0f, 1.0f);
    float rim =
      gpu_clamp ((d - road.half - road.shoulder) / shape.w, 0.0f, 1.0f);
    fade = (1.0f - gpu_smoothstep (0.0f, 1.0f, run)) *
           (1.0f - gpu_smoothstep (0.0f, 1.0f, rim));
    float layer =
      paved ? 0.145f
            : placement_mix (
                0.030f, 0.015f, 1.0f - gpu_smoothstep (2.0f, 2.8f, road.half));
    change = (road.centre + layer - raw) * fade;
  }
  unsigned link = data & 0x3fffffffu;
  unsigned patches = 0u;
  if (link > 0u)
    patches = gpu_load (index, link);
  for (unsigned j = 0u; j < patches; ++j) {
    unsigned at = link + 1u + 5u * j;
    unsigned ref = gpu_load (index, at);
    bool rear = ref % 2u == 1u;
    unsigned segment = 3u * (ref / 2u);
    float4 ends = gpu_load (segments, segment);
    float2 base = rear ? swizzle (ends, 2, 3) : swizzle (ends, 0, 1);
    float2 p = road_seam (point - base, period);
    float r = gpu_sqrt (dot (p, p));
    unsigned word = gpu_load (index, at + 4u);
    float inner = float ((word >> 12u) & 1023u) / 32.0f;
    float outer = float (word >> 22u) / 16.0f;
    if (r < outer) {
      float4 heights = gpu_load (segments, segment + 1u);
      float h = rear ? heights.y : heights.x;
      float2 axis = apron_pair (gpu_load (index, at + 1u));
      float2 grades = apron_pair (gpu_load (index, at + 2u));
      float2 fan = apron_pair (gpu_load (index, at + 3u));
      float width = float ((word >> 2u) & 1023u) / 64.0f;
      unsigned kind = word % 4u;
      float layer = kind == 1u ? 0.145f : (kind == 2u ? 0.015f : 0.030f);
      float station = dot (axis, p);
      float s = dot (float2 { -axis.y, axis.x }, p);
      float gain = s > 0.0f ? fan.y : fan.x;
      float rise = apron_ramp (station, 3.0f);
      float fan_rise =
        apron_ramp (gpu_max (0.0f, gpu_abs (s) - 0.35f * width), width);
      float across = gpu_sqrt (s * s + 0.0225f) - 0.15f;
      float cap = across - width;
      float fall = 0.5f * (across + width - gpu_sqrt (cap * cap + 0.04f));
      float target = h + layer + station * grades.x + grades.y * rise +
                     gain * fan_rise - shape.z * fall;
      float w = (1.0f - gpu_smoothstep (inner, outer, r)) * hold;
      if (kind == 1u && paved && gpu_abs (d - road.half) < 1.8f && w > 0.66f) {
        float corner = paved_corner (
          segments, index, point, period, roads, shape, start, count, road);
        flare = gpu_max (flare, corner * gpu_smoothstep (0.66f, 1.0f, w));
      }
      change += (target - (raw + change)) * w;
      fade = placement_mix (fade, 1.0f, w);
    }
  }
  return { change, fade, flare };
}

// Quintic noise with its two derivatives, for box filtering the holes.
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

float3 hole_noise (const float2& on, float footprint) {
  float2 offset = { 1.3f, 7.7f };
  float f = 0.9f;
  float f2 = f * 2.7f;
  float f3 = f * 7.3f;
  float w2 = 0.35f * (1.0f - gpu_smoothstep (0.25f, 0.6f, f2 * footprint));
  float w3 = 0.16f * (1.0f - gpu_smoothstep (0.25f, 0.6f, f3 * footprint));
  float3 a = value_noise_gradient (on * f + offset);
  float3 b = value_noise_gradient (on * f2 + float2 { 4.1f, 1.9f } + offset);
  float3 c = value_noise_gradient (on * f3 + float2 { 9.7f, 6.3f } + offset);
  return float3 { a.x, a.y * f, a.z * f } +
         w2 * float3 { b.x - 0.5f, b.y * f2, b.z * f2 } +
         w3 * float3 { c.x - 0.5f, c.y * f3, c.z * f3 };
}

// Only cover and potholes from asphalt-look affect the survey height.
float2 paved_relief (float along, float across, float half, float shoulder) {
  float level = paved_section (along, across, half, shoulder);
  float2 on = { along, across };
  float d = gpu_abs (across);
  float old = gpu_smoothstep (
    0.35f, 0.55f, value_noise (on * 0.08f + float2 { 3.7f, 9.1f }));
  float lane = half < 2.85f ? 0.0f : gpu_min (2.1f, 0.55f * half);
  float side = (lane > 0.0f ? d : across) - lane;
  float wheel = 1.0f;
  if (half >= 1.32f && gpu_abs (gpu_abs (side) - 0.76f) < 0.55f) {
    float drift = 0.083f * gpu_sin (along * 0.131f) +
                  0.055f * gpu_sin (1.37f + along * 0.236f);
    wheel = gpu_abs (side - drift) - 0.76f;
  }
  float wear = 1.0f - gpu_smoothstep (0.062f, 0.41f, gpu_abs (wheel));
  float shift = 0.0f;
  if (gpu_abs (d - half) < 0.68f) {
    float a = value_noise (on * float2 { 0.81f, 0.71f });
    float b = value_noise (on * float2 { 4.93f, 0.38f });
    float c = value_noise (on * float2 { 16.8f, 0.52f });
    shift = 0.036f * (a - 0.5f) + 0.020f * (b - 0.5f) + 0.010f * (c - 0.5f);
  }
  float crumble = half + shift;
  float footprint = 0.06f;
  float width = gpu_max (0.5f * footprint, 0.007f);
  float cover =
    gpu_clamp ((gpu_min (d + width, crumble) - gpu_max (d - width, -crumble)) /
                 (2.0f * width),
               0.0f,
               1.0f);
  float3 pn =
    value_noise_gradient (on * float2 { 0.07f, 0.3f } + float2 { 5.1f, 2.3f });
  float patch = gpu_smoothstep (0.68f, 0.74f, pn.x);
  float where = gpu_max (wear, gpu_smoothstep (half - 1.0f, half - 0.3f, d)) *
                old * (1.0f - patch);
  float hole = 0.0f;
  if (where > 0.0f) {
    float3 hn = hole_noise (on, footprint);
    float2 slope = swizzle (hn, 1, 2);
    float edge =
      gpu_max (0.5f * footprint * gpu_sqrt (dot (slope, slope)), 0.006f);
    hole = where * gpu_smoothstep (0.93f - edge, 0.93f + edge, hn.x);
  }
  float heave = 0.006f * (value_noise (on * float2 { 0.21f, 0.5f }) - 0.5f);
  float bump = cover * (heave + -0.034f * hole);
  return { level + bump, d <= half - 0.055f ? level - 0.145f : 0.0f };
}

float flag_bay (const float2& p,
                const float4& frame,
                const float4& span,
                const float4& course) {
  float2 d = p - swizzle (frame, 0, 1);
  float2 axis = swizzle (course, 2, 3);
  float across = span.x - gpu_abs (dot (d, swizzle (frame, 2, 3))) - 0.26f;
  float along = span.y - gpu_abs (d.y * frame.z - d.x * frame.w);
  return dot (axis, axis) > 0.5f ? gpu_min (across, along) : -1.0f;
}

template <unsigned Binding>
float flag_margin (const float2& p, const Uniform<Weather, Binding>& w) {
  float a = flag_bay (p, w.value.roof_a, w.value.span_a, w.value.course_a);
  float b = flag_bay (p, w.value.roof_b, w.value.span_b, w.value.course_b);
  float c = flag_bay (p, w.value.roof_c, w.value.span_c, w.value.course_c);
  float d = flag_bay (p, w.value.roof_d, w.value.span_d, w.value.course_d);
  float e = flag_bay (p, w.value.roof_e, w.value.span_e, w.value.course_e);
  float f = flag_bay (p, w.value.roof_f, w.value.span_f, w.value.course_f);
  float g = flag_bay (p, w.value.roof_g, w.value.span_g, w.value.course_g);
  float h = flag_bay (p, w.value.roof_h, w.value.span_h, w.value.course_h);
  return gpu_max (gpu_max (gpu_max (a, b), gpu_max (c, d)),
                  gpu_max (gpu_max (e, f), gpu_max (g, h)));
}

// Both the bank and the field start with the same graded quarter-grid.
// Only the field adds the weather layer, weighted by the second lane.
template <unsigned Block, unsigned Segments, unsigned Index>
inline float2 survey_height (const float2& node,
                             const float2& eye,
                             const Uniform<Terrain, Block>& terrain,
                             Storage<float4, Segments> segments,
                             Storage<unsigned, Index> index,
                             const Texture2D<16>& heights,
                             const Texture2D<18>& fine_heights) {
  float4 scale = terrain.value.scale;
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float field = ground_height_between (heights,
                                       fine_heights,
                                       node,
                                       extent,
                                       terrain.value.fine_window,
                                       terrain.value.fine_mask);
  float2 formed = { field, 0.0f };
  if (terrain.value.roads.w > 0.5f)
    formed = terrain_road_height (segments,
                                  index,
                                  node * swizzle (scale, 0, 2),
                                  eye,
                                  terrain,
                                  0.25f,
                                  field);
  return { formed.x * scale.y, formed.y };
}

// Stones, stems and litter sit on the same graded triangle. The first
// lane is the height at xz, the other two give its slope along x and z.
template <unsigned Block, unsigned Segments, unsigned Index>
float3 survey_plane (const float2& xz,
                     const float2& eye,
                     const Uniform<Terrain, Block>& terrain,
                     Storage<float4, Segments> segments,
                     Storage<unsigned, Index> index,
                     const Texture2D<16>& heights,
                     const Texture2D<18>& fine) {
  float2 step = swizzle (terrain.value.scale, 0, 2) * 0.25f;
  float2 grid = xz / step;
  float2 f = gpu_fract (grid);
  bool upper = f.x + f.y > 1.0f;
  float flip = upper ? -1.0f : 1.0f;
  float2 origin = gpu_floor (grid) + (upper ? 1.0f : 0.0f);
  float2 phase = (grid - origin) * flip;
  float3 h = { 0.0f, 0.0f, 0.0f };
  for (unsigned k = 0u; k < 3u; ++k) {
    float2 corner = { k == 1u ? 1.0f : 0.0f, k == 2u ? 1.0f : 0.0f };
    float2 g = (origin + corner * flip) * 0.25f;
    float y = survey_height (g, eye, terrain, segments, index, heights, fine).x;
    h = h + y * float3 { k == 0u ? 1.0f : 0.0f, corner.x, corner.y };
  }
  float2 delta = swizzle (h, 1, 2) - h.x;
  float2 slope = delta * flip / step;
  return { h.x + dot (phase, delta), slope.x, slope.y };
}

// Follow the actual terrain triangle under the batter, not a bilinear
// interpolation of the four corners or the field before cutting the road.
float ribbon_bank_height (const float2& xz,
                          const float2& eye,
                          const Uniform<Terrain, 1>& terrain,
                          Storage<float4, 3> segments,
                          Storage<unsigned, 4> index,
                          const Texture2D<16>& heights,
                          const Texture2D<18>& fine_heights) {
  float2 spacing = swizzle (terrain.value.scale, 0, 2);
  float stride = 0.25f;
  float2 local = xz / (stride * spacing);
  float2 cell = gpu_floor (local);
  float2 f = gpu_fract (local);
  bool upper = f.x + f.y > 1.0f;
  float wx = upper ? 1.0f - f.y : f.x;
  float wz = upper ? 1.0f - f.x : f.y;
  float y = 0.0f;
  for (unsigned k = 0u; k < 3u; ++k) {
    float2 corner = k == 0u   ? float2 { 1.0f, 0.0f }
                    : k == 1u ? float2 { 0.0f, 1.0f }
                    : upper   ? float2 { 1.0f, 1.0f }
                              : float2 { 0.0f, 0.0f };
    float weight = k == 0u ? wx : (k == 1u ? wz : 1.0f - wx - wz);
    float2 node = (cell + corner) * stride;
    float2 top = survey_height (
      node, eye, terrain, segments, index, heights, fine_heights);
    y += weight * top.x;
  }
  return y;
}

// The ordinary ribbon projects this node directly. The tread survey
// stores it for subdivision, using a per-instance grid instead.
inline RibbonNode ribbon_control (unsigned index,
                                  unsigned instance,
                                  const Uniform<Frame, 0>& frame,
                                  const Uniform<Terrain, 1>& terrain,
                                  const float4& grid,
                                  Storage<float4, 3> road_segments,
                                  Storage<unsigned, 4> road_index,
                                  Storage<float4, 6> ribbon_instances,
                                  const Uniform<Weather, 7>& weather,
                                  const Texture2D<16>& heights,
                                  const Texture2D<18>& fine_heights) {
  unsigned columns = unsigned (grid.y);
  float t = float (index / columns) / (grid.x - 1.0f);
  float column = float (index % columns);
  float4 inst = gpu_load (ribbon_instances, instance);
  unsigned base = unsigned (inst.x) * 3u;
  float4 ends = gpu_load (road_segments, base);
  float4 info = gpu_load (road_segments, base + 1u);
  float4 bends = gpu_load (road_segments, base + 2u);
  float4 shape = terrain.value.road_shape;
  float half = bends.z > 0.0f ? bends.z : shape.x;
  float shoulder = bends.w > 0.0f ? bends.w : shape.y;
  float span = half + shoulder;
  bool on_deck = info.w == 2.0f;
  bool path = inst.w == 1.0f;
  bool tar = inst.w == 3.0f;

  // Reserve one interval for the asphalt face, four for the shoulder and
  // three for the bank. A benched trail has six columns and no kerb.
  float side = 1.0f - 2.0f * (column / (grid.y - 1.0f));
  float half_columns = 0.5f * (grid.y - 1.0f);
  float station = gpu_abs (side) * half_columns;
  float top_end = half_columns - 8.0f;
  float bevel = gpu_clamp (station - top_end, 0.0f, 1.0f);
  float shoulder_t = gpu_clamp ((station - top_end - 1.0f) / 4.0f, 0.0f, 1.0f);
  float steps = path ? 6.0f : 3.0f;
  float tread_end = half_columns - steps;
  float batter_t =
    on_deck ? 0.0f : gpu_clamp ((station - tread_end) / steps, 0.0f, 1.0f);
  float blend = shape.w;
  float batter_out = blend * (path ? 1.6f : 1.0f) * batter_t;
  float paved_across = gpu_min (station / top_end, 1.0f) * (half - 0.055f) +
                       bevel * 0.11f + shoulder_t * (shoulder - 0.055f) +
                       batter_out;
  float gravel_across = span * gpu_min (1.0f, station / tread_end) + batter_out;
  float across =
    (side >= 0.0f ? 1.0f : -1.0f) *
    (tar ? paved_across : (on_deck ? gpu_abs (side) * span : gravel_across));

  // Keep the full mitre at both ends, even where only one chord can bow.
  float2 origin = swizzle (ends, 0, 1);
  float2 dir = swizzle (ends, 2, 3) - origin;
  float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-12f));
  float2 unit = dir / len;
  float2 left = { -unit.y, unit.x };
  float2 bend = swizzle (bends, 0, 1);
  float2 arc = { 0.0f, 0.0f };
  float2 normal = left;
  if (road_can_bow (len, bend, inst.w)) {
    arc = road_arc (len, bend, t);
    float2 axis = left - unit * arc.y;
    normal = mix (axis,
                  normalize (axis),
                  gpu_smoothstep (0.0f, 0.36f, gpu_min (t, 1.0f - t)));
  } else {
    float2 a = normalize (left + unit * bends.x);
    float2 b = normalize (left - unit * bends.y);
    float2 mitre = normalize (mix (a, b, t));
    normal = mitre / gpu_max (dot (mitre, left), 0.5f);
  }
  float2 local = dir * t + left * arc.x + normal * across;
  float2 xz = origin + local + swizzle (inst, 1, 2);

  // Reuse this bucket for the crossing partner and walking junction.
  float4 roads = terrain.value.roads;
  float2 period =
    swizzle (terrain.value.size, 0, 1) * swizzle (terrain.value.scale, 0, 2);
  float2 p = wrap_grid (xz, period);
  RoadBucket bucket = survey_bucket (road_index, p, period, roads, !on_deck);
  unsigned start = bucket.start;
  unsigned count = bucket.count;
  float4 found = search_ribbon (
    road_segments, road_index, p, period, roads, blend, start, count, false);
  bool have = found.w >= 0.0f;
  unsigned s = unsigned (gpu_max (found.w, 0.0f));
  unsigned data = road_data (roads, s);
  RoadPoint road = road_point (road_segments, p, period, shape, s);
  float d = gpu_abs (road.across);
  float trail = 1.0f - gpu_min (gpu_abs (road.kind - 1.0f), 1.0f);
  bool deck =
    have && ((road.kind >= 1.5f && road.kind < 2.5f) || road.kind >= 5.5f);
  bool paved = road.kind >= 2.5f && road.kind < 3.5f;
  unsigned banks = 0u;
  if (have && trail > 0.5f)
    banks = gpu_load (road_index, data + 2u);
  bool bench = banks > 0u;
  float footpath = bench && road.half <= 2.0f ? 0.0f : trail;
  float built = have && !deck ? 1.0f - footpath : 0.0f;
  float course = bench ? footpath : 0.0f;
  float2 surface = { 0.0f, 0.0f };
  if (paved) {
    surface = paved_relief (road.along, road.across, road.half, road.shoulder);
  } else {
    float4 land = { 0.0f, 0.0f, 0.0f, 0.0f };
    float4 cover = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (have && footpath < 0.5f) {
      land = bed_reading (road_index, data + 4u, road.share);
      cover = bed_reading (road_index, data + 5u, road.share);
    }
    float3 bed =
      roadbed (road.along, road.across, road.half, road.shoulder, land, cover);
    surface = float2 { bed.x - bed.y, 0.0f };
  }
  float relief = surface.x;
  float tread_edge = road.half + road.shoulder;
  float section = road.centre - shape.z * gpu_min (d, road.half) + relief;
  float3 apron = { 0.0f, 0.0f, 0.0f };
  if (have && !deck && !bench && footpath < 0.5f && d < tread_edge + 1.5f) {
    unsigned link = gpu_load (road_index, data + 2u);
    if (link > 0u)
      apron = road_apron (road_segments,
                          road_index,
                          p,
                          period,
                          roads,
                          shape,
                          start,
                          count,
                          road,
                          link,
                          section,
                          paved);
  }
  float tread = section + apron.x;
  float support = 1.0f;
  if (bench) {
    float2 tilt = apron_pair (banks);
    float level =
      road.centre + placement_mix (tilt.x, tilt.y, road.share) *
                      gpu_clamp (road.across, -road.half, road.half);
    if (road.half > 2.0f)
      level +=
        -0.065f * (1.0f - gpu_smoothstep (0.0f, 0.6f, gpu_abs (d - 1.1f)));
    else if (d < 3.75f) {
      float2 sum =
        bench_sum (road_segments, road_index, p, period, roads, start, count);
      if (sum.y > 0.0001f)
        level = sum.x / sum.y;
    }
    tread = level + relief * (1.0f - course);
    float run = road_run (road_index, data);
    float to_end = run > 0.0f ? gpu_min (road.along, run - road.along) : 1.0e6f;
    support = gpu_smoothstep (0.0f, blend, gpu_min (found.y - found.x, to_end));
  }

  // Taper the bank to the abutment, taking the approach's flags even
  // where the deck itself won the tie in the road query.
  unsigned own = road_data (roads, unsigned (inst.x));
  float return_edge = 1.0f;
  if (!path && !on_deck && batter_t > 0.0f) {
    unsigned join = gpu_load (road_index, own + 2u) >> 30u;
    float first = (join & 1u) == 1u ? t : 1.0f;
    float last = join >= 2u ? 1.0f - t : 1.0f;
    float reach = gpu_max (0.001f, gpu_min (len, 2.0f));
    float away = gpu_smoothstep (0.0f, reach, len * gpu_min (first, last));
    return_edge = placement_mix (
      1.0f - gpu_smoothstep (0.0f, 0.5f, batter_out), 1.0f, away);
  }
  float toe = blend * (bench ? 1.6f : 1.0f);
  float hold =
    return_edge * support * (1.0f - gpu_smoothstep (0.0f, toe, d - tread_edge));
  float3 eye = rgb (frame.value.camera_position);
  float joint = 0.0f;
  if (path && weather.value.rain.y > 0.5f) {
    float3 point = float3 { xz.x, tread, xz.y } - eye;
    float margin = flag_margin (swizzle (point, 0, 2), weather);
    joint =
      gpu_smoothstep (-0.78f, -0.01f, margin) *
      (1.0f - gpu_smoothstep (16.0f, 22.0f, gpu_sqrt (dot (point, point))));
  }
  float seated = tread;
  if (!on_deck && (hold < 0.9999f || joint > 0.0f)) {
    float bank = ribbon_bank_height (xz,
                                     swizzle (eye, 0, 2),
                                     terrain,
                                     road_segments,
                                     road_index,
                                     heights,
                                     fine_heights);
    float path_y = placement_mix (bank - 0.06f, tread, hold);
    float delta = path_y - bank;
    seated = path_y - joint * (1.0f - gpu_smoothstep (0.12f, 0.22f, delta)) *
                        gpu_clamp (delta + 0.007f, 0.0f, 0.091f);
  }
  float deck_y = placement_mix (info.x, info.y, t);
  bool abutting = deck && (t == 0.0f || t == 1.0f) &&
                  gpu_abs (across) <= span &&
                  gpu_abs (road.centre - deck_y) < 0.20f;
  float height = on_deck ? deck_y : (abutting ? road.centre : seated);
  float3 point = { xz.x, height, xz.y };
  float lift =
    on_deck ? 1.0f
            : (abutting ? 0.01f
                        : placement_mix (-1.0f,
                                         gpu_max (relief, 0.01f),
                                         gpu_max (built, bench ? 1.0f : 0.0f)));
  float layer = 0.0f;
  if (on_deck || abutting)
    layer = tar ? 1.0f : -1.0f;
  else if (dot (unit, road.dir) > 0.85f)
    layer =
      tar ? built * (paved ? 1.0f : 0.0f) : -built * (paved ? 0.0f : 1.0f);
  float crossing = tar && layer == 0.0f && built > 0.5f && paved
                     ? gpu_smoothstep (0.45f, 0.95f, apron.y)
                     : 0.0f;
  float seal = d - road.half;
  float wider = gpu_max (0.0f, gpu_abs (across) - half - seal);
  float width = half + apron.z + crossing * wider;
  float kept = abutting || on_deck || layer <= 0.0f ? 0.0f : 1.0f - apron.y;

  // Unwrap the nine-metre paint phase on this one chord. Gravel stores
  // the known relief with its share in eighths, asphalt in 8 mm units.
  float along = found.w == inst.x ? road.along : info.z + t * len;
  float4 lane = { along, across, width, layer + crossing };
  float tag = tar ? crossing : inst.x;
  float2 history = { 125.0f * kept * surface.y, kept };
  if (course > 0.5f) {
    unsigned passage = gpu_load (road_index, own + 3u);
    tag = -1.0f - float ((passage >> 16u) & 255u);
    history = swizzle (bed_word (passage), 0, 1);
  } else if (layer < 0.0f) {
    float share =
      on_deck || abutting || found.w != inst.x ? 0.0f : hold * (1.0f - apron.y);
    float packed =
      2.0f * gpu_floor (0.5f + 8.0f * gpu_clamp (share, 0.0f, 1.0f)) + 0.5f +
      gpu_clamp (relief, -0.45f, 0.45f);
    history = float2 { packed, !on_deck ? found.z : kept };
  }
  float4 measure = { road_run (road_index, own),
                     9.0f * gpu_fract (info.z / 9.0f) + t * len,
                     shoulder,
                     tag };
  float4 way = { road.dir.x, road.dir.y, history.x, history.y };
  return { rgba (point - eye, lift), lane, measure, way };
}
