#pragma once

#include "forest_vertex.hh"
#include "shadow_roadbed.hh"
#include "temporal.hh"

struct Ribbon {
  float4 grid;
};

float value_noise (const float2& p) {
  float2 cell = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * (f * (3.0f - f * 2.0f));
  float a = wind_hash (cell);
  float b = wind_hash (cell + float2 { 1.0f, 0.0f });
  float c = wind_hash (cell + float2 { 0.0f, 1.0f });
  float d = wind_hash (cell + float2 { 1.0f, 1.0f });
  return mix (mix (a, b, u.x), mix (c, d, u.x), u.y);
}

// The paths in tread.lisp use world-locked noise for the bank and
// weathering, but the fine grains below use camera-relative phase.
float path_margin (const float2& xz,
                   float side,
                   float along,
                   float half,
                   const float2& passage) {
  float width = gpu_min (1.0f, 1.5f * half);
  float sweep =
    0.078f * gpu_sin (along * 0.83f) + 0.035f * gpu_sin (1.8f + along * 1.94f);
  float reach =
    half >= 1.99f ? 1.0f : 0.74f + 0.15f * passage.x + 0.10f * passage.y;
  float d = gpu_abs (side) - half * reach - width * sweep;
  float root = 0.0f;
  if (gpu_abs (d) < 0.47f)
    root = 0.85f * (value_noise (xz * 0.75f) - 0.5f) +
           0.34f * (value_noise (xz * 3.25f) - 0.5f) +
           0.17f * (value_noise (xz * 9.125f) - 0.5f);
  return d + mix (0.45f, 0.26f, passage.y) * width * root *
               (1.0f - gpu_smoothstep (0.27f, 0.47f, gpu_abs (d)));
}

float bank_height (const float2& xz, float half, float wear, float d) {
  float width = gpu_clamp (half * 0.185f, 0.09f, 0.185f);
  float u = d / width;
  float knots = value_noise (xz * 3.75f) - 0.5f;
  float lump = value_noise (xz * 10.25f) - 0.5f;
  float edge = 1.0f - gpu_smoothstep (0.0f, 0.39f, gpu_abs (d));
  float turf = gpu_smoothstep (-0.02f, 0.15f, d) *
               (1.0f - gpu_smoothstep (0.41f, 0.92f, d));
  float rise = 0.137f + 0.103f * wear + 0.165f * knots + 0.092f * lump;
  return width * rise * (bed_heap (u - 0.79f) - bed_heap (u + 0.79f)) +
         (knots * 0.016f + lump * 0.011f) *
           ((1.0f - gpu_smoothstep (-0.22f, 0.05f, d)) *
              (0.66f - 0.41f * wear) +
            1.32f * edge + 1.82f * turf);
}

float tread_block (const float2& p, const float2& extent, float rake) {
  float c = 1.0f / gpu_sqrt (1.0f + rake * rake);
  float2 d = float2 { p.x + rake * p.y, p.y - rake * p.x } * c;
  float2 q = gpu_abs (d) - extent + 0.003f;
  float2 outside = gpu_max (q, 0.0f);
  return gpu_sqrt (dot (outside, outside)) +
         gpu_min (0.0f, gpu_max (q.x, q.y)) - 0.003f;
}

float lug_print (float station, float side, bool car, float pixel) {
  float pitch = car ? 0.03813559f : 0.05056180f;
  float turn = station / pitch;
  float sign = side < 0.0f ? -1.0f : 1.0f;
  float row = gpu_floor (turn + 0.5f);
  float trail = turn - row;
  float shift = car ? 0.5f : 0.45f;
  float outer = row + gpu_floor (trail - shift + 0.5f);
  float a = sign * (gpu_fract (row * 0.5f) < 0.5f ? -0.15f : 0.26f);
  float b = sign * (gpu_fract (outer * 0.5f) < 0.5f ? -0.15f : 0.26f);
  float centre =
    tread_block (float2 { pitch * trail, car ? side : side - 0.0166f * sign },
                 car ? float2 { 0.0146f, 0.026f } : float2 { 0.013f, 0.013f },
                 car ? 0.0f : a);
  float block =
    tread_block (float2 { pitch * (turn - outer - shift),
                          side - sign * (car ? 0.061f : 0.0468f) },
                 car ? float2 { 0.0146f, 0.027f } : float2 { 0.012f, 0.011f },
                 car ? 0.08f * sign : b);
  float width = 0.0058f + 0.60f * pixel;
  float u =
    gpu_clamp (0.5f - gpu_min (centre, block) / (2.0f * width), 0.0f, 1.0f);
  return u * u * (3.0f - 2.0f * u);
}

float rut_height (float station,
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
  float visible = (1.0f - skid) * (1.0f - gpu_smoothstep (0.005f, 0.026f, px));
  float block = 0.0f;
  if (u < 1.0f && visible > 0.001f) {
    float on = station / scale;
    float d = side / scale;
    block = visible *
            (lug_print (on + (car ? 0.019067795f : 0.02528090f), d, car, px) -
             lug_print (on, d, car, px));
  }
  float shoulder = gpu_clamp ((u - 0.49f) / 0.51f, 0.0f, 1.0f);
  float contact = 1.0f - shoulder * shoulder * (3.0f - 2.0f * shoulder);
  return -section.x * q * q + section.y * r * r +
         0.29f * section.x * block * contact;
}

float sole_pressure (const float2& point, const float2& radius, float depth) {
  float2 p = point / radius;
  float2 q = p * p;
  float r = dot (q, q);
  float cup = gpu_max (0.0f, 1.0f - r);
  float rim = gpu_max (0.0f, 1.0f - r / 2.8561f);
  float height = depth * ((0.40f / 1.69f) * rim * rim - cup * cup);
  return height * (1.0f + 0.24f * gpu_sin (179.52f * point.x));
}

float old_rut (const float2& xz,
               float along,
               float line,
               float station,
               float style,
               float wear) {
  float damp = value_noise (xz * 1.375f);
  float crumb = value_noise (xz * 5.0f);
  float height = 0.0f;
  if (style == 1.0f) {
    float steps = station * (14.0f / 9.0f);
    float foot = gpu_fract (steps * 0.5f) < 0.5f ? -1.0f : 1.0f;
    float phase = (gpu_fract (steps) - 0.5f) * (9.0f / 14.0f);
    float index = gpu_floor (along * (14.0f / 9.0f));
    float pace = gpu_sin (index * 2.198f);
    float splay = foot * (0.091f + 0.036f * pace);
    float x = phase - 0.035f * pace;
    float y = line - foot * (0.090f + 0.027f * gpu_sin (index * 1.392f));
    if (gpu_abs (x) < 0.20f && gpu_abs (y) < 0.11f) {
      float soft = gpu_smoothstep (0.31f, 0.84f, damp + 0.32f * crumb);
      float depth =
        gpu_smoothstep (0.035f, 0.42f, wear) * (0.0026f + 0.008f * soft);
      float2 p = { x + splay * y, y - splay * x };
      height = sole_pressure (p - float2 { -0.085f, 0.0f },
                              float2 { 0.055f, 0.047f },
                              depth) +
               sole_pressure (p - float2 { 0.052f, -0.006f * foot },
                              float2 { 0.091f, 0.058f },
                              0.82f * depth);
    }
  } else {
    bool car = style > 1.5f;
    float half = car ? 0.101f : 0.065f;
    if (gpu_abs (line) < 2.0f * half) {
      float soft = gpu_smoothstep (0.30f, 0.74f, 0.86f * damp + 0.38f * crumb);
      float lay = gpu_smoothstep (0.075f, 0.48f, wear) *
                  (car ? 0.12f + 0.88f * soft : 1.0f);
      float depth = lay * ((car ? 0.0016f : 0.0036f) + 0.0092f * soft);
      float phase = station + 0.020f * (damp - 0.5f);
      height = rut_height (phase,
                           line,
                           car,
                           half,
                           0.90f * (1.0f - soft),
                           float2 { depth, 0.39f * depth },
                           0.003f * (1.0f - crumb));
    }
  }
  return height;
}

// The close tile calls tyre-contact with zero pixel width and full hold.
// Choose the closest segment before pressing the rolling section into it.
float tyre_contact (Storage<float4, 12> contacts,
                    float header,
                    const float2& p) {
  float4 hit = { 1.0f, 0.0f, 0.0f, 0.0f };
  if (header > 0.0f) {
    unsigned start = unsigned (header);
    float4 area = gpu_load (contacts, start);
    float2 cell = gpu_floor (p - swizzle (area, 0, 1));
    if (cell.x >= 0.0f && cell.y >= 0.0f && cell.x < area.z &&
        cell.y < area.w) {
      unsigned slot = unsigned (cell.x + cell.y * area.z);
      float4 span = gpu_load (contacts, start + 1u + slot);
      for (unsigned k = 0u; k < unsigned (span.y); ++k) {
        unsigned i = unsigned (span.x) + k * 3u;
        float4 a = gpu_load (contacts, i);
        float4 b = gpu_load (contacts, i + 1u);
        float2 d = p - swizzle (a, 0, 1);
        float2 axis = swizzle (a, 2, 3);
        float s = gpu_clamp (dot (d, axis), 0.0f, b.x);
        float2 delta = d - s * axis;
        float gap = gpu_sqrt (dot (delta, delta)) - b.z;
        if (gap < hit.x && gap < b.z)
          hit = float4 { gap, float (i), s, d.y * axis.x - d.x * axis.y };
      }
    }
  }
  float height = 0.0f;
  if (hit.y > 0.0f) {
    unsigned i = unsigned (hit.y);
    float4 b = gpu_load (contacts, i + 1u);
    float4 c = gpu_load (contacts, i + 2u);
    float half = gpu_max (0.0001f, b.z);
    float2 section = mix (
      swizzle (c, 0, 1), swizzle (c, 2, 3), hit.z / gpu_max (0.0001f, b.x));
    float radius = hit.x + half;
    float side = hit.w < 0.0f ? -radius : radius;
    float slip = gpu_clamp (
      (section.y / gpu_max (0.000001f, section.x) - 0.4f) / 0.3f, 0.0f, 1.0f);
    height = rut_height (hit.z + b.y, side, false, half, slip, section, 0.0f);
  }
  return height;
}

float2 turn_uv (const float2& p, float a, float b) {
  return { a * p.x - b * p.y, b * p.x + a * p.y };
}

float sample_bed (const Texture2D<19>& detail,
                  const Sampler<49>& repeat,
                  const float2& uv,
                  const float2& tile,
                  float lod) {
  float2 at = gpu_fract (uv) * float2 { 0.2222222222f, 0.4444444444f } +
              float2 { 0.0138888889f, 0.0277777778f } +
              float2 { 0.25f, 0.5f } * tile;
  return gpu_sample_level (detail, repeat, at, lod).x;
}

float2 sediment (const Texture2D<19>& detail,
                 const Sampler<49>& repeat,
                 const float2& phase,
                 float grit_lod,
                 float sand_lod) {
  float grit = sample_bed (detail,
                           repeat,
                           turn_uv (phase, 0.875f, 0.5f),
                           float2 { 2.0f, 0.0f },
                           grit_lod);
  float sand = sample_bed (detail,
                           repeat,
                           turn_uv (phase, 3.375f, -2.125f),
                           float2 { 2.0f, 1.0f },
                           sand_lod);
  return { (grit * 255.0f - 128.0f) * (0.024f / 127.0f),
           (sand * 255.0f - 128.0f) * (0.006f / 127.0f) };
}

float stripe_cover (float d, float edge) {
  return gpu_clamp ((gpu_min (d + 0.007f, edge) - gpu_max (d - 0.007f, -edge)) /
                      0.014f,
                    0.0f,
                    1.0f);
}

float road_marking (float along,
                    float across,
                    float half,
                    float run,
                    float paint,
                    float retained) {
  float d = gpu_abs (across);
  float painted = run > 0.0f
                    ? gpu_smoothstep (7.0f, 9.0f, gpu_min (along, run - along))
                    : 1.0f;
  float edge = gpu_max (painted, 1.0f - retained);
  float dash = gpu_abs (9.0f * gpu_fract (paint / 9.0f) - 1.75f);
  float centre =
    run < 0.0f ? 0.0f : stripe_cover (dash, 1.50f) * stripe_cover (d, 0.075f);
  float stripe = stripe_cover (gpu_abs (d - (half - 0.32f)), 0.060f);
  return gpu_smoothstep (3.5f, 3.9f, half) *
         gpu_max (painted * centre, 0.98f * edge * stripe);
}

float wearing_relief (const Texture2D<19>& detail,
                      const Sampler<49>& repeat,
                      const float2& phase,
                      const float4& lane,
                      const float4& run,
                      float r2,
                      const float2& parent) {
  float d = gpu_abs (lane.y) - lane.z;
  float shift = 0.0f;
  if (gpu_abs (d) < 0.060f) {
    float2 p = swizzle (lane, 0, 1);
    float a = value_noise (p * float2 { 0.81f, 0.71f });
    float b = value_noise (p * float2 { 4.93f, 0.38f });
    float c = value_noise (p * float2 { 16.8f, 0.52f });
    shift = 0.036f * (a - 0.5f) + 0.020f * (b - 0.5f) + 0.010f * (c - 0.5f);
  }
  float cover = 1.0f - gpu_smoothstep (-0.022f, 0.022f, d - shift);
  float bevel = gpu_clamp (0.5f - d / 0.11f, 0.0f, 1.0f);
  float lip =
    gpu_abs (d) < 0.056f
      ? 0.065f - shoulder_stone (lane.x, lane.y, gpu_max (0.055f, run.z)).x
      : 0.0f;
  float rut = d < -0.055f ? parent.y * paved_flow (lane.x, lane.y, lane.z) -
                              0.008f * parent.x
                          : 0.0f;
  float lift = lip * (cover - bevel) + rut;
  float lod = 1.7f + 0.23f * r2;
  float top = 0.0f;
  if (cover > 0.0f) {
    float2 uv = turn_uv (phase, 1.75f, 1.0f);
    float stone = sample_bed (detail, repeat, uv, float2 { 3.0f, 0.0f }, lod);
    float line = road_marking (lane.x, lane.y, lane.z, run.x, run.y, parent.y);
    float coat =
      line > 0.0f
        ? 0.002f * sample_bed (detail, repeat, uv, float2 { 3.0f, 1.0f }, lod)
        : 0.0f;
    top = (stone * 255.0f - 128.0f) * (0.012f / 127.0f) +
          line * coat *
            (1.0f - gpu_max (0.0f, run.w) *
                      (1.0f - gpu_smoothstep (-1.2f, -0.56f, d)));
  }
  float bed = 0.0f;
  if (cover < 1.0f) {
    float2 grains = sediment (detail, repeat, phase, lod - 0.9f, lod + 1.1f);
    float end = gpu_max (0.06f, run.z);
    bed = (1.0f - gpu_smoothstep (0.67f * end, end, d)) *
          (0.94f * grains.x + 0.86f * grains.y);
  }
  return lift * (1.0f - gpu_smoothstep (15.0f, 64.0f, r2)) +
         mix (bed, top, cover) * (1.0f - gpu_smoothstep (8.0f, 36.0f, r2));
}

float track_axis (float along, float half) {
  float drift = wheel_drift (along);
  return half > 2.01f ? 1.15f * drift + 0.21f * gpu_sin (along * 0.047f)
                      : 0.60f * drift + 0.045f * gpu_sin (along * 0.79f);
}

float2 cart_sod (float along, float side, float half, float style) {
  float2 strip = { 0.0f, 0.0f };
  if (style > 1.5f && half > 1.38f && half < 2.01f && gpu_abs (side) < 0.72f) {
    float off = side - track_axis (along, half);
    float pass = value_noise (float2 { 0.47f * along, 7.3f });
    float clumps = value_noise (float2 { 2.26f * along, 5.1f });
    float growth = gpu_smoothstep (2.45f, 5.85f, along) *
                   gpu_smoothstep (0.21f, 0.67f, 0.64f * pass + 0.46f * clumps);
    float width = 0.245f + 0.21f * pass + 0.12f * clumps;
    float u = off / width;
    float h = gpu_max (0.0f, 1.0f - u * u);
    float layer = growth * (0.011f + 0.013f * clumps);
    strip = float2 { h * h * growth, layer * h * h };
  }
  return strip;
}

float tile_tick (float tick, float cross_tick, float limit, float pair) {
  float back = gpu_floor (pair / 128.0f);
  float front = pair - back * 128.0f;
  float stride =
    cross_tick == 0.0f ? front : (cross_tick == limit ? back : 1.0f);
  return stride * gpu_floor (0.5f + tick / stride) / limit;
}

float3 tile_weights (float u, float v) {
  return u + v > 1.0f ? float3 { u + v - 1.0f, 1.0f - v, 1.0f - u }
                      : float3 { 1.0f - u - v, u, v };
}

float4 tile_value (Storage<float4, 8> nodes,
                   unsigned a,
                   unsigned b,
                   unsigned c,
                   const float3& weights,
                   unsigned channel) {
  return gpu_load (nodes, a + channel) * weights.x +
         gpu_load (nodes, b + channel) * weights.y +
         gpu_load (nodes, c + channel) * weights.z;
}

float field_agreement (const float4& measure, const float4& history) {
  float2 dir = swizzle (history, 0, 1);
  return gpu_smoothstep (0.78f, 0.99f, measure.x) *
         gpu_smoothstep (0.65f, 0.96f, dot (dir, dir));
}

float2 unpack_relief (float word) {
  float share = gpu_floor (0.5f * word);
  return { word - 2.0f * share - 0.5f, 0.125f * share };
}

struct RoadVertex {
  float4 position;
  float3 world, local_position;
  float2 field_uv;
  float4 here, then;
  float lift;
  float4 paving, run_info, way;
};

// Both surveys produce the same four words. Keep the camera-relative
// position through both projections, including the previous eye offset.
inline RoadVertex project_ribbon (const Uniform<Frame, 0>& frame,
                                  const Uniform<Terrain, 1>& terrain,
                                  const float4& site,
                                  const float4& lane,
                                  const float4& measure,
                                  const float4& history) {
  float3 relative = rgb (site);
  float3 eye = rgb (frame.value.camera_position);
  float3 previous = rgb (frame.value.previous_camera_position);
  float3 world = relative + eye;
  float4 here = frame.value.view_proj * rgba (relative, 1.0f);
  float4 then =
    frame.value.previous_view_proj * rgba (relative + (eye - previous), 1.0f);
  float2 period =
    swizzle (terrain.value.size, 0, 1) * swizzle (terrain.value.scale, 0, 2);
  return { forest_clip (here, frame.value.temporal),
           world,
           relative,
           swizzle (world, 0, 2) / period,
           here,
           then,
           site.w,
           lane,
           measure,
           history };
}
