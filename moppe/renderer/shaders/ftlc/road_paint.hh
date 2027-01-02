#pragma once

#include "survey.hh"
#include "terrain_vertex.hh"

struct PaintRoad {
  float found, footpath, bench, bench_height, lip;
  float2 passage;
  float print_style, deck, tunnel, paved, half_width, shoulder;
  float4 ground;
  float2 cover;
  float across, along;
  float2 end_distance, dir;
  float centre;
  float2 slope;
};

struct GradedApron {
  float4 section;
  float flare, polish;
};

inline float2 paint_period (const Uniform<Terrain, 1>& terrain) {
  return swizzle (terrain.value.size, 0, 1) *
         swizzle (terrain.value.scale, 0, 2);
}

// Rank by distance to the tread's edge. Unlike the vertex survey, keep
// the nearest drive's whole turning frame in YZ, even if another road wins.
float4 paint_search (const Uniform<Terrain, 1>& terrain,
                     Storage<float4, 3> segments,
                     Storage<unsigned, 4> index,
                     const float2& xz,
                     bool want) {
  float4 roads = terrain.value.roads;
  float2 period = paint_period (terrain);
  float2 p = wrap_grid (xz, period);
  RoadBucket bucket = survey_bucket (index, p, period, roads, want);
  float4 best = { 1.0e6f, 1.0e6f, 0.0f, -1.0f };
  for (unsigned k = 0u; k < bucket.count; ++k) {
    unsigned s = gpu_load (index, bucket.start + k);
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
      float priority = 0.0f;
      float2 frame = swizzle (best, 1, 2);
      if (kind == 1.0f && dist < 11.5f) {
        unsigned data = road_data (roads, s);
        if (span.z > 2.0f && dist <= span.z && gpu_load (index, data + 2u) > 0u)
          priority = span.z;
        if (more.z == 0.0f && dot (pa, pa) < 121.0f) {
          float start = 0.03125f * float (gpu_load (index, data + 3u) >> 24u);
          if (start > 0.0f) {
            float2 unit = dir / gpu_sqrt (gpu_max (len2, 1.0e-6f));
            float shift = gpu_clamp (start - 2.12f, -1.75f, 4.0f);
            float2 here = { dot (float2 { -unit.y, unit.x }, pa),
                            dot (unit, pa) - shift };
            if (dot (here, here) < dot (frame, frame))
              frame = here;
          }
        }
      }
      bool deck = kind == 2.0f || kind == 6.0f;
      if (deck || kind == 3.0f) {
        float lat = dir.x * pa.y - dir.y * pa.x;
        float lo = gpu_min (0.0f, lat * span.x);
        float hi = len2 - gpu_min (0.0f, lat * span.y);
        if (lon >= lo && lon <= hi && dist <= span.z + span.w)
          priority = deck ? 24.0f : 12.0f;
      }
      float edge = dist - span.z;
      float lip = edge - 0.75f * span.w;
      float rank = gpu_abs (kind - 1.0f) < 0.5f
                     ? edge - priority
                     : lip - priority - (lip <= 0.0f ? 8.0f : 0.0f);
      best = float4 { gpu_min (rank, best.x),
                      frame.x,
                      frame.y,
                      rank < best.x ? float (s) : best.w };
    }
  }
  return best;
}

// Neighbour probes use the formation (not the paint) and no turn-in.
float4 paint_nearest (const Uniform<Terrain, 1>& terrain,
                      Storage<float4, 3> segments,
                      Storage<unsigned, 4> index,
                      const float2& xz,
                      bool want) {
  float4 roads = terrain.value.roads;
  float2 period = paint_period (terrain);
  float2 p = wrap_grid (xz, period);
  RoadBucket bucket = survey_bucket (index, p, period, roads, want);
  float4 hit = search_ribbon (segments,
                              index,
                              p,
                              period,
                              roads,
                              terrain.value.road_shape.w,
                              bucket.start,
                              bucket.count,
                              false);
  return { hit.x, hit.y, 0.0f, hit.w };
}

PaintRoad paint_road (const Uniform<Terrain, 1>& terrain,
                      Storage<float4, 3> segments,
                      Storage<unsigned, 4> index,
                      const float2& xz,
                      const float4& found) {
  float2 period = paint_period (terrain);
  float2 p = wrap_grid (xz, period);
  float4 shape = terrain.value.road_shape;
  bool have = found.w >= 0.0f;
  unsigned s = unsigned (gpu_max (found.w, 0.0f));
  unsigned data = road_data (terrain.value.roads, s);
  RoadPoint road = road_point (segments, p, period, shape, s);
  float trail = 1.0f - gpu_min (gpu_abs (road.kind - 1.0f), 1.0f);
  bool deck = road.kind >= 1.5f && road.kind < 2.5f;
  bool tunnel = road.kind >= 5.5f;
  bool paved = road.kind >= 2.5f && road.kind < 3.5f;
  unsigned banks = 0u;
  unsigned record = 0u;
  if (have) {
    if (trail > 0.5f)
      banks = gpu_load (index, data + 2u);
    record = gpu_load (index, data + 3u);
  }
  bool bench = banks > 0u;
  bool course = bench && road.half > 2.0f;
  float raw = bench && !course ? 0.0f : trail;
  float2 tilts = apron_pair (banks);
  float tilt = mix (tilts.x, tilts.y, road.share);
  float level =
    road.centre + tilt * gpu_clamp (road.across, -road.half, road.half);
  float4 ground = { 0.0f, 0.0f, 0.0f, 0.0f };
  float2 cover = { 0.0f, 0.0f };
  if (have && raw < 0.5f && !paved) {
    ground = bed_reading (index, data + 4u, road.share);
    cover = swizzle (bed_reading (index, data + 5u, road.share), 0, 1);
  }

  // Round only the lit grade near a joint. The surveyed height and
  // tangent still follow the very same chord as the ribbon.
  float4 ends = gpu_load (segments, s * 3u);
  float4 more = gpu_load (segments, s * 3u + 1u);
  float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
  float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
  float grade = (more.y - more.x) / len;
  float span = gpu_min (4.0f, 0.5f * len);
  float to_end = gpu_min (road.end_distance.x, road.end_distance.y);
  float weight = 1.0f - gpu_smoothstep (0.0f, span, to_end);
  if (have && weight > 0.0f) {
    float2 joint = apron_pair (gpu_load (index, data + 1u));
    grade = mix (grade, road.share < 0.5f ? joint.x : joint.y, weight);
  }
  float across = road.across;
  float camber = gpu_abs (across) < road.half
                   ? shape.z * (across >= 0.0f ? -1.0f : 1.0f)
                   : 0.0f;
  float lip = 0.0f;
  if (course) {
    float d = gpu_abs (across) - 1.1f;
    float tread = gpu_clamp (gpu_abs (d) / 0.6f, 0.0f, 1.0f);
    float side = across * d >= 0.0f ? 1.0f : -1.0f;
    lip = -0.065f * (1.0f - gpu_smoothstep (0.0f, 0.6f, gpu_abs (d)));
    tilt += 0.65f * tread * (1.0f - tread) * side;
  }
  float2 left = { -road.dir.y, road.dir.x };
  float2 slope = road.dir * grade + left * (bench ? tilt : camber);
  return { have && !deck && !tunnel ? 1.0f : 0.0f,
           raw,
           bench ? 1.0f : 0.0f,
           level,
           lip,
           swizzle (bed_word (record), 0, 1),
           float ((record >> 16u) & 255u),
           have && deck ? 1.0f : 0.0f,
           have && tunnel ? 1.0f : 0.0f,
           paved ? 1.0f : 0.0f,
           road.half,
           road.shoulder,
           ground,
           cover,
           across,
           road.along,
           road.end_distance,
           road.dir,
           road.centre,
           slope };
}

// The apron is fitted to the top of the finish, before frost damage.
inline float paint_section (const PaintRoad& road, const float4& shape) {
  float tread =
    road.centre - shape.z * gpu_min (gpu_abs (road.across), shape.x);
  float finish = 0.0f;
  if (road.paved > 0.5f)
    finish = paved_section (road.along, road.across, shape.x, shape.y);
  else {
    float4 cover = { road.cover.x, road.cover.y, 0.0f, 0.0f };
    finish =
      roadbed (road.along, road.across, shape.x, shape.y, road.ground, cover).x;
  }
  return tread + finish;
}

// Both the profile and its normal flatten at the abutment. Two flags
// mean the whole short segment links two decks.
inline float4
paint_approach (const PaintRoad& road, unsigned flags, float raw, float width) {
  float2 dir = road.dir;
  float2 side = { -dir.y, dir.x };
  float2 dist = road.end_distance;
  bool start = flags == 1u;
  float span = gpu_clamp (dist.x + dist.y, 0.01f, 4.0f);
  float run = flags == 3u
                ? 0.0f
                : gpu_clamp ((start ? dist.x : dist.y) / span, 0.0f, 1.0f);
  float rim = gpu_clamp (
    (gpu_abs (road.across) - road.half_width - road.shoulder) / width,
    0.0f,
    1.0f);
  float flat = 1.0f - gpu_smoothstep (0.0f, 1.0f, run);
  float hold = 1.0f - gpu_smoothstep (0.0f, 1.0f, rim);
  float w = flat * hold;
  float narrow = 1.0f - gpu_smoothstep (2.0f, 2.8f, road.half_width);
  float layer = road.paved > 0.5f ? 0.145f : mix (0.030f, 0.015f, narrow);
  float rise = road.centre + layer - raw;
  float2 dr = dir * ((start ? -6.0f : 6.0f) / span) * run * (1.0f - run) * hold;
  float2 ds = side * ((road.across > 0.0f ? -6.0f : 6.0f) / width) * rim *
              (1.0f - rim) * flat;
  float2 slope =
    mix (road.slope, dir * dot (dir, road.slope), w) + rise * (dr + ds);
  return { rise * w, slope.x, slope.y, w };
}

// Wheel marks follow the circle tangent to both roads until they meet
// either straight lane. See turn-distance and apron-polish in pavement.lisp.
inline float turn_distance (
  const float2& p, const float2& u, const float2& v, float radius, float sine) {
  float2 q = p - (u + v) * (radius / sine);
  float ahead = gpu_max (0.0f, gpu_max (dot (q, u), dot (q, v)));
  return radius - gpu_sqrt (gpu_max (0.0f, dot (q, q) - ahead * ahead));
}

inline float axle_pass (float dist, float lane) {
  float d = gpu_abs (gpu_abs (gpu_abs (dist) - lane) - 0.76f);
  return 1.0f - gpu_smoothstep (0.045f, 0.54f, d);
}

inline float apron_polish (const float2& p,
                           const float2& axis,
                           float half,
                           const float2& arm,
                           bool paved) {
  float lane = half < 2.85f ? 0.0f : gpu_min (2.1f, 0.55f * half);
  float cosine = dot (axis, arm);
  float sine = gpu_sqrt (gpu_max (0.01f, 1.0f - cosine * cosine));
  float across = axis.x * p.y - axis.y * p.x;
  float turn = 0.0f;
  if (paved && sine > 0.28f) {
    float radius = gpu_max (5.2f, 1.74f * half);
    float a = turn_distance (p, axis, arm, radius, sine);
    float b = turn_distance (p, -axis, arm, radius, sine);
    turn = 0.36f * gpu_max (axle_pass (a, lane), axle_pass (b, lane)) *
           gpu_smoothstep (0.28f, 0.55f, sine);
  }
  return gpu_max (0.63f * axle_pass (across, lane), turn);
}

// As apron_ramp, retaining the derivative for the lit gradient.
inline float2 lit_ramp (float p, float span) {
  float t = p / gpu_sqrt (p * p + span * span);
  return { p * t, t * (2.0f - t * t) };
}

// All arms read the same patches in the same order. X adjusts height,
// YZ is the lit gradient and W fades the old ruts.
GradedApron paint_apron (const Uniform<Terrain, 1>& terrain,
                         Storage<float4, 3> segments,
                         Storage<unsigned, 4> index,
                         const float2& xz,
                         const float4& found,
                         const PaintRoad& road,
                         const float4& shape) {
  float4 section = { 0.0f, road.slope.x, road.slope.y, 0.0f };
  float flare = 0.0f;
  float polish = 0.0f;
  float4 roads = terrain.value.roads;
  float d = gpu_abs (road.across);
  float outer_edge = road.half_width + road.shoulder;
  unsigned data = 0u;
  if (road.found > 0.5f && gpu_max (road.footpath, road.bench) < 0.5f &&
      d < outer_edge + 1.5f) {
    unsigned s = unsigned (gpu_max (0.0f, found.w));
    data = gpu_load (index, road_data (roads, s) + 2u);
  }
  if (data > 0u) {
    float4 defaults = terrain.value.road_shape;
    float2 period = paint_period (terrain);
    float2 point = wrap_grid (xz, period);
    float raw = paint_section (road, shape);
    float edge = gpu_clamp ((d - outer_edge) / 1.5f, 0.0f, 1.0f);
    float hold = 1.0f - gpu_smoothstep (0.0f, 1.0f, edge);
    unsigned flags = data >> 30u;
    if (flags > 0u)
      section = paint_approach (road, flags, raw, defaults.w);
    unsigned link = data & 0x3fffffffu;
    unsigned count = 0u;
    if (link > 0u)
      count = gpu_load (index, link);
    for (unsigned j = 0u; j < count; ++j) {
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
        float2 side = { -axis.y, axis.x };
        float2 grades = apron_pair (gpu_load (index, at + 2u));
        float2 fan = apron_pair (gpu_load (index, at + 3u));
        float width = float ((word >> 2u) & 1023u) / 64.0f;
        unsigned kind = word % 4u;
        float layer = kind == 1u ? 0.145f : (kind == 2u ? 0.015f : 0.030f);
        float station = dot (axis, p);
        float s = dot (side, p);
        float gain = s > 0.0f ? fan.y : fan.x;
        float2 rise = lit_ramp (station, 3.0f);
        float2 fan_rise =
          lit_ramp (gpu_max (0.0f, gpu_abs (s) - 0.35f * width), width);
        float rim = gpu_sqrt (s * s + 0.0225f);
        float across = rim - 0.15f;
        float cap = across - width;
        float rounded = gpu_sqrt (cap * cap + 0.04f);
        float fall = 0.5f * (across + width - rounded);
        float crown = defaults.z;
        float target = h + layer + station * grades.x + grades.y * rise.x +
                       gain * fan_rise.x - crown * fall;
        float amount = 1.0f - gpu_smoothstep (inner, outer, r);
        float w = amount * hold;
        float change = target - (raw + section.x);

        // Differentiate the radial and verge tapers as well as the crown.
        float x = grades.x + grades.y * rise.y;
        float z = gain * fan_rise.y * (s >= 0.0f ? 1.0f : -1.0f) -
                  crown * 0.5f * (s / rim) * (1.0f - cap / rounded);
        float2 fit = axis * x + side * z;
        float k = gpu_clamp ((r - inner) / (outer - inner), 0.0f, 1.0f);
        float2 dr = p * ((-6.0f * k * (1.0f - k) * hold) /
                         ((outer - inner) * gpu_max (r, 0.01f)));
        float2 left = { -road.dir.y, road.dir.x };
        float2 ds = left * -4.0f * edge * (1.0f - edge) * amount *
                    (road.across >= 0.0f ? 1.0f : -1.0f);
        float2 slope =
          mix (swizzle (section, 1, 2), fit, w) + change * (dr + ds);
        section = float4 {
          section.x + change * w, slope.x, slope.y, mix (section.w, 1.0f, w)
        };

        float work = 0.0f;
        if (kind == 1u) {
          float2 tip = rear ? swizzle (ends, 0, 1) : swizzle (ends, 2, 3);
          work = apron_polish (
            p, axis, width, normalize (tip - base), heights.w == 3.0f);
          if (road.paved > 0.5f && gpu_abs (d - road.half_width) < 1.8f &&
              w > 0.66f) {
            RoadBucket bucket =
              survey_bucket (index, point, period, roads, true);
            // The corner uses the arm's geometry, not its segment share.
            RoadPoint arm = { road.dir,      road.end_distance,
                              road.centre,   road.along,
                              road.across,   road.half_width,
                              road.shoulder, 0.0f,
                              3.0f };
            float corner = paved_corner (segments,
                                         index,
                                         point,
                                         period,
                                         roads,
                                         defaults,
                                         bucket.start,
                                         bucket.count,
                                         arm);
            flare = gpu_max (flare, corner * gpu_smoothstep (0.66f, 1.0f, w));
          }
        }
        polish = mix (polish, work, w);
      }
    }
  }
  return { section, flare, polish };
}
