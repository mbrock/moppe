#pragma once

#include "dry_ground.hh"
#include "ground_cache.hh"
#include "terrain_ribbon.hh"

inline float ground_width (const float3& dx, const float3& dy) {
  float3 area = cross (dx, dy);
  float bound = 0.0625f * (dot (dx, dx) + dot (dy, dy));
  return gpu_sqrt (gpu_max (bound, gpu_sqrt (dot (area, area))));
}

inline float4
cache_tier (const Uniform<Cache, 5>& cache, float radius, bool coarse) {
  float4 global = { 0.0f, 0.0f, 0.0f, 4.0f };
  float4 level = global;
  if (radius * cache.value.level0.z < 244.0f)
    level = coarse ? cache.value.level1 : cache.value.level0;
  else if (radius * cache.value.level1.z < 244.0f)
    level = coarse ? cache.value.level2 : cache.value.level1;
  else if (radius * cache.value.level2.z < 244.0f)
    level = coarse ? cache.value.level3 : cache.value.level2;
  else if (radius * cache.value.level3.z < 244.0f)
    level = coarse ? cache.value.level4 : cache.value.level3;
  else if (radius * cache.value.level4.z < 244.0f)
    level = coarse ? cache.value.level5 : cache.value.level4;
  else if (radius * cache.value.level5.z < 244.0f)
    level = coarse ? cache.value.level6 : cache.value.level5;
  else if (radius * cache.value.level6.z < 244.0f)
    level = coarse ? cache.value.level7 : cache.value.level6;
  else if (radius * cache.value.level7.z < 244.0f)
    level = coarse ? global : cache.value.level7;
  return level;
}

// Read the neighbouring ring only inside the overlap. Keep the deferred
// soil colour premultiplied by its share of the two samples.
inline CachedGround read_ground_cache (const float3& local_position,
                                       const float2& xz,
                                       const float2& period,
                                       float footprint,
                                       const Uniform<Cache, 5>& cache,
                                       Texture2D<20> cache_albedo,
                                       Texture2D<21> cache_slope,
                                       Texture2D<22> cache_normal,
                                       Texture2D<25> cache_grain,
                                       Sampler<48> linear_clamp) {
  float2 local = swizzle (local_position, 0, 2);
  float radius = gpu_sqrt (dot (local, local));
  float4 level = cache_tier (cache, radius, false);
  CachedGround fine = read_cache_tile (cache_albedo,
                                       cache_slope,
                                       cache_normal,
                                       cache_grain,
                                       linear_clamp,
                                       level,
                                       local,
                                       xz,
                                       period,
                                       footprint);
  float blend = gpu_smoothstep (167.0f, 244.0f, radius * level.z);
  if (blend > 0.0f) {
    float4 next = cache_tier (cache, radius, true);
    CachedGround coarse = read_cache_tile (cache_albedo,
                                           cache_slope,
                                           cache_normal,
                                           cache_grain,
                                           linear_clamp,
                                           next,
                                           local,
                                           xz,
                                           period,
                                           footprint);
    fine = CachedGround { mix (fine.albedo, coarse.albedo, blend),
                          mix (fine.slope, coarse.slope, blend),
                          mix (fine.normal, coarse.normal, blend),
                          mix (fine.grain, coarse.grain, blend),
                          mix (fine.missing, coarse.missing, blend),
                          mix (fine.texel, coarse.texel, blend),
                          mix (fine.unpainted, coarse.unpainted, blend) };
  }
  return fine;
}

inline float3 resolve_road (const float3& ground,
                            const float4& bare,
                            const float3& dx,
                            const float3& dy,
                            const float2& xz,
                            const float2& field_uv,
                            float span,
                            float foot,
                            const Uniform<Terrain, 1>& terrain,
                            Storage<float4, 3> road_segments,
                            Storage<unsigned, 4> road_index,
                            Texture2D<19> detail,
                            Sampler<49> linear_repeat) {
  float live = bare.w;
  bool want = live > 0.0f && foot < 10.0f;
  float4 found = paint_search (terrain, road_segments, road_index, xz, want);
  float3 result = ground;
  if (found.w >= 0.0f) {
    PaintRoad road = paint_road (terrain, road_segments, road_index, xz, found);
    // A long stride along the road need not blur both edges.
    float2 axis = road.dir;
    float2 left = { -axis.y, axis.x };
    float2 px = swizzle (dx, 0, 2);
    float2 py = swizzle (dy, 0, 2);
    float2 pixel = road_pixel (float2 { dot (px, axis), dot (px, left) },
                               float2 { dot (py, axis), dot (py, left) });
    float side = road.across;
    float station = road.along;
    float half = road.half_width;
    float shoulder = road.shoulder;
    float edge = gpu_max (0.04f, pixel.y);
    float weight = live * road.found *
                   (1.0f - gpu_smoothstep (2.5f, 4.5f, edge)) *
                   (1.0f - gpu_smoothstep (5.0f, 10.0f, foot));
    if (weight > 0.0f &&
        gpu_abs (side) < half + shoulder + 0.5f + 2.5f * edge) {
      float3 soil = rgb (bare) / live;
      float4 micro = read_detail (
        detail, linear_repeat, field_uv, float2 { 1851.0f, 0.0f }, span, foot);
      float4 meso = read_detail (
        detail, linear_repeat, field_uv, float2 { 263.0f, 129.0f }, span, foot);
      float3 lane = soil;
      if (road.footpath > 0.5f) {
        lane = footpath_albedo (soil,
                                xz,
                                side,
                                station,
                                half,
                                road.print_style,
                                road.passage,
                                micro,
                                meso,
                                edge);
      } else {
        unsigned data = road_data (terrain.value.roads, unsigned (found.w));
        float run = road_run (road_index, data);
        float4 look = {
          road_cover (gpu_abs (side), half, edge), 0.0f, 0.0f, 0.0f
        };
        Roadbed worn = roadbed_where (road.paved < 1.0f,
                                      station,
                                      side,
                                      half,
                                      shoulder,
                                      road.ground,
                                      road.cover);
        lane = road_albedo (soil,
                            side,
                            station,
                            half,
                            shoulder,
                            road.paved,
                            worn,
                            look,
                            float4 { 0.25f, 0.0f, 1.0f, 0.0f },
                            micro,
                            meso,
                            edge,
                            run,
                            pixel,
                            1.0f);
      }
      float3 turn = drive_sweep (swizzle (found, 1, 2));
      lane = turn_in_soil (lane, turn, road, micro, meso.x);
      result = ground + weight * (lane - soil);
    }
  }
  return result;
}

// The portal variants discard only inside the arch, within the guaranteed
// draw distance of the tunnel surface. Keep the mountain above the bore.
inline bool tunnel_portal_cut (const float3& local_position,
                               const float2& xz,
                               float y,
                               const Uniform<Terrain, 1>& terrain,
                               Storage<float4, 3> road_segments,
                               Storage<unsigned, 4> road_index) {
  bool cut = false;
  if (dot (local_position, local_position) < 1580.0f * 1580.0f) {
    float4 found = paint_nearest (terrain, road_segments, road_index, xz, true);
    if (found.w >= 0.0f) {
      PaintRoad road =
        paint_road (terrain, road_segments, road_index, xz, found);
      if (road.tunnel > 0.5f) {
        float half = gpu_max (road.half_width, 3.2f);
        float ac = gpu_abs (road.across);
        float u = gpu_clamp (ac / half, 0.0f, 1.0f);
        float vault = 2.7f + 2.7f * (1.0f - u * u) + road.shoulder;
        cut = ac < half + 0.18f && y > road.centre - 2.6f &&
              y < road.centre + vault + 0.12f;
      }
    }
  }
  return cut;
}

inline float decode_signed_byte (float m) {
  return (255.0f * m - 128.0f) / 127.0f;
}

inline float2 decode_slope (const float2& m) {
  float2 e = { decode_signed_byte (m.x), decode_signed_byte (m.y) };
  e = gpu_clamp (e, -0.9999f, 0.9999f);
  return 0.25f * (e / (1.0f - gpu_abs (e)));
}

// Take both local-position derivatives before any divergent road lookup.
// The caller also passes cached.missing on to the dynamic shading stage.
inline DryGround cached_ground (const CachedGround& cached,
                                const float3& world,
                                const float2& field_uv,
                                const float3& across,
                                const float3& along,
                                float footprint,
                                const float2& period,
                                bool painted,
                                const Uniform<Terrain, 1>& terrain,
                                Storage<float4, 3> road_segments,
                                Storage<unsigned, 4> road_index,
                                Texture2D<19> detail,
                                Sampler<49> linear_repeat) {
  float4 m0 = cached.albedo;
  float4 m1 = cached.slope;
  float4 m2 = cached.normal;
  float4 m3 = cached.grain;
  float pool = decode_signed_byte (m2.w);
  float2 nxz = { decode_signed_byte (m2.x), decode_signed_byte (m2.y) };
  float span = period.x;
  float2 macro = { 40.0f, 21.0f };
  float2 meso = { 263.0f, 129.0f };
  float snow = m1.z;
  float flutes = 0.0f;
  if (snow > 0.0f && footprint < 1.0f) {
    float4 patch =
      read_detail (detail, linear_repeat, field_uv, macro, span, footprint);
    float4 fleck =
      read_detail (detail, linear_repeat, field_uv, meso, span, footprint);
    flutes = snow_tone (world, patch.x, fleck.x).y;
  }

  // Restore only the detail lost between screen and cache resolution.
  float band_w = cached.missing *
                 (1.0f - gpu_smoothstep (0.21f, 0.65f, footprint)) *
                 (1.0f - gpu_smoothstep (0.15f, 0.85f, snow)) *
                 (1.0f - gpu_smoothstep (0.67f, 0.97f, m2.z));
  float4 band_delta = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (band_w > 0.01f) {
    float res = gpu_max (footprint, cached.texel);
    float4 here =
      read_detail (detail, linear_repeat, field_uv, meso, span, footprint);
    float4 baked =
      read_detail (detail, linear_repeat, field_uv, meso, span, res);
    band_delta = band_w * (here - baked);
  }
  float substrate = decode_signed_byte (m1.w);
  float burn_w = band_w * gpu_max (0.0f, -substrate) *
                 (1.0f - gpu_smoothstep (0.0f, 0.5f, m2.z));
  float3 road_colour = rgb (m0);
  if (!painted)
    road_colour = resolve_road (road_colour,
                                cached.unpainted,
                                across,
                                along,
                                swizzle (world, 0, 2),
                                field_uv,
                                span,
                                footprint,
                                terrain,
                                road_segments,
                                road_index,
                                detail,
                                linear_repeat);
  float3 restored = road_colour * (1.0f + 0.58f * band_delta.x);
  if (burn_w > 0.01f) {
    float2 micro = { 1851.0f, 0.0f };
    float4 grain =
      read_detail (detail, linear_repeat, field_uv, micro, span, footprint);
    float4 patch =
      read_detail (detail, linear_repeat, field_uv, macro, span, footprint);
    float4 fleck =
      read_detail (detail, linear_repeat, field_uv, meso, span, footprint);
    restored = mix (restored, burn_colour (patch.x, fleck.x, grain.x), burn_w);
  }
  float2 bank_slope = detail_slope (band_delta + 0.5f, meso);
  float ny = gpu_sqrt (gpu_max (0.0f, 1.0f - dot (nxz, nxz)));
  return { restored,
           m0.w,
           decode_slope (swizzle (m1, 0, 1)) + 0.69f * m3.x * bank_slope,
           { snow, snow * flutes },
           normalize (float3 { nxz.x, ny, nxz.y }),
           m2.z,
           gpu_max (0.0f, pool),
           gpu_max (0.0f, -pool),
           0.40f * m3.x,
           substrate,
           m3.y,
           m3.z,
           m3.w };
}
