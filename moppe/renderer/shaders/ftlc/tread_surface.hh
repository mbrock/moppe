#pragma once

#include "road_vertex.hh"

// Displace the same surveyed triangle for both the camera and its shadow.
struct TreadSurface {
  float4 location, lane, measure, history;
};

inline TreadSurface tread_surface (unsigned index,
                                   unsigned instance,
                                   const Uniform<Frame, 0>& frame,
                                   const Uniform<Terrain, 1>& terrain,
                                   const Uniform<Ribbon, 2>& ribbon,
                                   Storage<float4, 3> road_segments,
                                   Storage<unsigned, 4> road_index,
                                   Storage<float4, 6> tiles,
                                   Storage<float4, 8> nodes,
                                   Storage<float4, 12> contacts,
                                   const Texture2D<19>& detail,
                                   const Sampler<49>& linear_repeat) {
  float4 tile = gpu_load (tiles, instance);
  unsigned n = unsigned (ribbon.value.grid.x);
  float column = float (index % n);
  float row = float (index / n);
  float limit = ribbon.value.grid.x - 1.0f;
  float u = tile_tick (column, row, limit, tile.z);
  float v = tile_tick (row, column, limit, tile.w);
  // The fractional bits mark open ends. Taper only those edges.
  float ends = 4.0f * gpu_fract (tile.y);
  float join =
    (gpu_fract (ends * 0.5f) > 0.25f ? gpu_smoothstep (0.0f, 0.6f, v) : 1.0f) *
    (ends > 1.5f ? 1.0f - gpu_smoothstep (0.4f, 1.0f, v) : 1.0f);
  unsigned a = unsigned (tile.x);
  unsigned c = a + unsigned (tile.y);
  unsigned first = 4u * (u + v > 1.0f ? c + 1u : a);
  unsigned second = 4u * (a + 1u);
  unsigned third = 4u * c;
  float3 weights = tile_weights (u, v);
  float4 site = tile_value (nodes, first, second, third, weights, 0u);
  float4 lane = tile_value (nodes, first, second, third, weights, 1u);
  float4 measure = tile_value (nodes, first, second, third, weights, 2u);
  float4 history = tile_value (nodes, first, second, third, weights, 3u);
  float3 relative = rgb (site);
  float r2 = dot (relative, relative);
  float2 local = swizzle (relative, 0, 2);
  float2 eye = swizzle (frame.value.camera_position, 0, 2);
  float2 here = eye + local;
  float2 phase = local + 8.0f * gpu_fract (eye * 0.125f);
  bool field = ribbon.value.grid.z > 0.5f;
  bool solid = site.w > 0.003f && site.w < 0.5f;

  // A private drive crossing the skirt keeps the graded height but reads
  // the tread from the corresponding triangle in the field survey.
  float4 reading = {
    lane.x, lane.y, measure.w < 0.0f ? lane.z : 0.0f, measure.y
  };
  float2 passage = swizzle (history, 2, 3);
  float code = measure.w;
  float support = measure.z < 0.0f ? field_agreement (measure, history) : 1.0f;
  float4 area = terrain.value.tread_window;
  float cells = gpu_floor (0.5f + 2.0f * area.z * terrain.value.road_batter.w);
  float2 p = (local - swizzle (area, 0, 1)) * area.z;
  float hi = gpu_max (p.x, p.y);
  float lo = gpu_min (p.x, p.y);
  float edge = gpu_abs (lane.y) - lane.z;
  if (cells > 0.0f && solid && r2 < 36.0f && code >= 0.0f && measure.z > 0.0f &&
      edge > 0.70f * measure.z && lo >= 0.0f && hi < cells) {
    float2 f = gpu_fract (p);
    unsigned span = unsigned (cells) + 1u;
    unsigned base = unsigned (area.w) + unsigned (p.x) + span * unsigned (p.y);
    unsigned i = 4u * (f.x + f.y > 1.0f ? base + span + 1u : base);
    unsigned j = 4u * (base + 1u);
    unsigned k = 4u * (base + span);
    float3 w = tile_weights (f.x, f.y);
    float4 where = tile_value (nodes, i, j, k, w, 1u);
    float4 sample = tile_value (nodes, i, j, k, w, 2u);
    float4 way = tile_value (nodes, i, j, k, w, 3u);
    float fade = gpu_smoothstep (
      0.0f, 0.50f, gpu_min (lo, cells - hi) / gpu_max (area.z, 0.01f));
    reading = rgba (rgb (where), sample.y);
    passage = swizzle (way, 2, 3);
    code = sample.w;
    support = fade * field_agreement (sample, way) *
              gpu_smoothstep (0.75f * measure.z, measure.z + 0.27f, edge);
  }

  bool trail = reading.z > 0.01f;
  float pavement = 0.0f;
  if (solid && !trail && lane.w > 0.0f && r2 < 64.0f)
    pavement = lane.w * wearing_relief (detail,
                                        linear_repeat,
                                        phase,
                                        lane,
                                        measure,
                                        r2,
                                        swizzle (history, 2, 3));

  // Replace only the share of the interpolated height owned by this bed.
  float shape = 0.0f;
  float grit = 0.55f * 0.45f;
  if (solid && !field && lane.w < 0.0f && measure.w >= 0.0f) {
    unsigned segment = unsigned (gpu_max (0.0f, gpu_floor (0.5f + measure.w)));
    float4 line = gpu_load (road_segments, segment * 3u);
    float from = gpu_load (road_segments, segment * 3u + 1u).z;
    float2 dir = swizzle (line, 2, 3) - swizzle (line, 0, 1);
    float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
    float share = gpu_clamp ((lane.x - from) / len, 0.0f, 1.0f);
    unsigned data = road_data (terrain.value.roads, segment);
    float4 land = bed_reading (road_index, data + 4u, share);
    float4 cover = bed_reading (road_index, data + 5u, share);
    float3 bed =
      roadbed (lane.x, lane.y, lane.z, gpu_max (0.01f, measure.z), land, cover);
    float2 known = weights.x * unpack_relief (gpu_load (nodes, first + 3u).z) +
                   weights.y * unpack_relief (gpu_load (nodes, second + 3u).z) +
                   weights.z * unpack_relief (gpu_load (nodes, third + 3u).z);
    shape =
      known.y * (bed.x - bed.y * gpu_smoothstep (5.0f, 14.0f, r2) - known.x);
    grit = bed.z;
  }

  float height = 0.0f;
  if (solid && (trail || field || lane.w < 0.0f) && r2 < 81.0f) {
    float trace = tyre_contact (contacts, terrain.value.road_batter.z, local);
    float along = trail ? reading.x : lane.x;
    float side = trail ? reading.y : lane.y;
    float half = trail ? reading.z : lane.z;
    float style = trail ? gpu_max (0.0f, gpu_floor (-0.5f - code)) : 0.0f;
    float rim = gpu_abs (side) - half - measure.z;
    float bank = 0.0f;
    float rut = 0.0f;
    if (trail) {
      float off = side - track_axis (along, half);
      float line = style > 1.5f ? gpu_abs (off) - 0.80f
                                : (half > 2.01f ? off - 1.10f : off);
      rut = old_rut (here, along, line, reading.w, style, passage.x);
      rim = path_margin (here, side, along, half, passage);
      bank = bank_height (here, half, passage.x, rim);
      float travel = 1.0f - gpu_smoothstep (0.09f, 0.51f, gpu_abs (line));
      float packed = travel * (0.62f + 0.38f * passage.x);
      grit = mix (0.66f - 0.46f * packed,
                  1.0f,
                  gpu_smoothstep (-0.38f, -0.055f, rim)) *
             (1.0f - gpu_smoothstep (0.018f, 0.18f, rim));
    }
    float grains = 0.0f;
    if (r2 < 36.0f && (trail || !field)) {
      float lod = 0.8f + 0.24f * r2;
      float2 samples = sediment (detail, linear_repeat, phase, lod, lod + 2.0f);
      float2 strip = cart_sod (along, side, half, style);
      float cover = 1.0f - gpu_smoothstep (0.018f, 0.18f, rim);
      float turf = gpu_smoothstep (-0.068f, 0.075f, rim) *
                   (1.0f - gpu_smoothstep (0.51f, 0.92f, rim));
      float sod = trail ? gpu_max (strip.x, turf) : 0.0f;
      float tuft = 0.0f;
      if (sod > 0.0f) {
        float mat = sample_bed (detail,
                                linear_repeat,
                                turn_uv (phase, 0.375f, 0.125f),
                                float2 { 1.0f, 0.0f },
                                gpu_max (0.0f, lod - 1.35f));
        tuft = (mat - 0.388f) * 0.019842f;
      }
      grains =
        strip.y +
        grit * (1.0f - 0.77f * strip.x) * samples.x * (trail ? 1.0f : cover) +
        sod * tuft + 0.86f * cover * samples.y;
    }
    height =
      field || (trail && measure.w >= 0.0f)
        ? (1.0f - gpu_smoothstep (6.25f, 20.25f, r2)) *
            (support * (bank + grains + rut) + trace)
        : (1.0f - gpu_smoothstep (25.0f, 81.0f, r2)) * bank +
            (1.0f - gpu_smoothstep (8.0f, 36.0f, r2)) * (grains + rut + trace);
  }
  float4 location =
    site + float4 { 0.0f, join * (pavement + shape + height), 0.0f, 0.0f };
  return { location, lane, measure, history };
}
