#pragma once

#include "grass_medium.hh"
#include "ground_detail.hh"
#include "ground_surface.hh"
#include "road_colour.hh"

struct DryGround {
  float3 path_ground;
  float base_rough;
  float2 dry_slope, powder;
  float3 normal;
  float compaction, puddle_pot, limestone, grain_strength, substrate;
  float closure, canopy_density, canopy_warmth;
};

// Derivative of the three falls making up paved_section. On either
// side of the shoulder the surface reverts to the lane or the soil.
inline float fall_grade (float low, float high, float edge, float thickness) {
  float span = high - low;
  float p = gpu_clamp ((edge - low) / span, 0.0f, 1.0f);
  return thickness * (-6.0f * p * (1.0f - p) / span);
}

inline float
paved_grade (float along, float across, float half, float shoulder) {
  float edge = gpu_abs (across) - half;
  float outer = gpu_max (0.055f, shoulder);
  float grade = 0.0f;
  if (edge <= -0.055f)
    grade = paved_lane (along, across, half).y;
  else if (edge < outer) {
    float3 stone = shoulder_stone (along, across, outer);
    grade = fall_grade (0.05f, outer, edge, 0.080f - stone.y) +
            fall_grade (0.05f, stone.z, edge, stone.x + stone.y) +
            fall_grade (-0.055f, 0.055f, edge, 0.065f - stone.x);
  }
  return grade;
}

inline DryGround eval_dry_ground (const float2& xz,
                                  float y,
                                  const float2& uv,
                                  float footprint,
                                  float reach,
                                  bool fine,
                                  const Uniform<Frame, 0>& frame,
                                  const Uniform<Terrain, 1>& terrain,
                                  Storage<float4, 3> segments,
                                  Storage<unsigned, 4> index,
                                  const Texture2D<16>& heights,
                                  const Texture2D<17>& normals,
                                  const Texture2D<18>& fine_heights,
                                  const Texture2D<19>& detail,
                                  const Texture2D<20>& more_plants,
                                  const Texture2D<21>& plants,
                                  const Texture2D<22>& landscape,
                                  const Texture2D<23>& ground,
                                  const Texture2D<25>& closure,
#ifndef GROUND_LIVE
                                  const Texture2D<26>& litter,
#endif
                                  const Texture2D<27>& scars,
                                  const Texture2D<28>& bedrock,
                                  const Texture2D<30>& water_levels,
                                  const Sampler<49>& repeat) {
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float4 scale = terrain.value.scale;
  float4 fields = terrain.value.fields;
  float4 found = paint_search (terrain, segments, index, xz, reach >= 0.0f);
  PaintRoad road = paint_road (terrain, segments, index, xz, found);
  float4 shape = terrain.value.road_shape;
  float half = road.half_width;
  float shoulder = road.shoulder;
  float4 section = { half, shoulder, shape.z, shape.w };
  float across = road.across;
  float along = road.along;
  float d = gpu_abs (across);
  float built = road.found * (1.0f - road.footpath);
  GradedApron apron =
    paint_apron (terrain, segments, index, xz, found, road, section);
  float4 junction = apron.section;
  float top = half + apron.flare;
  float retained = 1.0f - junction.w;
  Asphalt asphalt = asphalt_where (
    road.paved * built > 0.0f, along, across, top, along, footprint, retained);
  float tread = half + shoulder;
  float share = built * (1.0f - gpu_smoothstep (tread, tread + shape.w, d));
  float paved = road.paved * built * share;
  // A coarse road field can clear a whole valley. Keep the surveyed
  // width instead and take the road normal only on the graded part.
  float corridor = (terrain.value.roads.w >= 0.5f ? 1.0f : 0.0f) *
                   gpu_smoothstep (4.0f, 8.0f, scale.x);
  float owns = gpu_max (
    corridor,
    road.found * (1.0f - gpu_smoothstep (tread + 3.0f, tread + 6.0f, d)));
  float3 road_normal = normalize (float3 { -junction.y, 1.0f, -junction.z });
  float flat = reach * share;
#ifdef GROUND_LIVE
  // In the uncached pass the vertex already carries the road elevation.
  float level = y;
#else
  float centre = road.centre - shape.z * gpu_min (d, half);
  float level = mix (y, junction.x + centre, flat);
#endif
  float3 world = { xz.x, level, xz.y };
  float2 at = uv + 0.5f / extent;
  float2 grid = uv * extent;
  float3 coarse = normal_at (normals, repeat, at);
  float3 field_normal = normalize (coarse);
  if (fine)
    field_normal =
      ground_normal_at (heights, fine_heights, grid, terrain, coarse);
  float bench = road.bench * (1.0f - gpu_smoothstep (half, tread, d));
  float3 n = normalize (mix (field_normal, road_normal, gpu_max (flat, bench)));
  float4 land = mix (float4 { 0.5f, 0.0f, 0.0f, 0.0f },
                     gpu_sample (landscape, repeat, at),
                     fields.x);
  float4 sheet = mix (float4 { 1.0f, n.y, 0.0f, 0.0f },
                      gpu_sample (ground, repeat, at),
                      fields.x);
  float rim = local_shore (
    heights, water_levels, sheet.x, grid, level, field_normal, extent, scale);
  float4 floor = { rim, sheet.y, sheet.z * (1.0f - owns), sheet.w };
  float4 herbs = gpu_sample (plants, repeat, at) * fields.x;
  float4 more = gpu_sample (more_plants, repeat, at) * fields.x;
  float4 scar = gpu_sample (scars, repeat, at) * fields.x;
  float4 rock = gpu_sample (bedrock, repeat, at) * fields.x;
  float mown = 0.0f;
  if (built > 0.0f)
    mown = road_margins (road, xz).y;
  float4 verge = rgba (rgb (more) * (1.0f - mown), more.w);
  float4 cropped = {
    scar.x * (1.0f - mown), gpu_max (scar.y, 0.8f * mown), scar.z, scar.w
  };
  float above = level - frame.value.relief.x;
  float rise = above / gpu_max (frame.value.relief.y, 1.0f);
  float2 stand_uv = xz * swizzle (fields, 2, 3);
  float4 trees = gpu_sample_level (closure, repeat, stand_uv, 0.0f);
#ifdef GROUND_LIVE
  // Binding 26 holds the sky map. Litter shares the canopy texture.
  float2 stand =
    mix (float2 { land.w, 0.0f }, swizzle (trees, 0, 1) * fields.y, fields.y);
#else
  float leaves = gpu_sample_level (litter, repeat, stand_uv, 0.0f).x;
  float2 stand =
    mix (float2 { land.w, 0.0f }, float2 { trees.x, leaves }, fields.y);
#endif
  float metres = scale.x * extent.x;
  float2 meso_axis = { 263.0f, 129.0f };
  float4 micro = read_detail (
    detail, repeat, uv, float2 { 1851.0f, 0.0f }, metres, footprint);
  float4 meso = read_detail (detail, repeat, uv, meso_axis, metres, footprint);
  float4 macro = read_detail (
    detail, repeat, uv, float2 { 40.0f, 21.0f }, metres, footprint);
  float4 region =
    read_detail (detail, repeat, uv, float2 { 6.0f, 4.0f }, metres, footprint);
  GroundSurface surface = ground_surface (frame.value.ambient.w,
                                          world,
                                          n,
                                          land,
                                          floor,
                                          rise,
                                          above,
                                          stand,
                                          herbs * (1.0f - mown),
                                          verge,
                                          cropped,
                                          rock,
                                          micro,
                                          meso,
                                          macro,
                                          region);

  // Broad texels record the cut and fill but leave the lane for the
  // screen shader, so the road can still be thinner than a cache texel.
  float edge = gpu_max (0.75f * footprint, 0.04f);
  float3 bank = surface.albedo;
  if (built > 0.0f)
    bank = earthwork_albedo (
      bank,
      road_earthwork (terrain, segments, index, road, xz, level),
      micro,
      meso);
  bool near = built > 0.0f && road.paved < 1.0f && d < tread + 1.0f;
  Roadbed worn = roadbed_where (
    near, along, across, half, shoulder, road.ground, road.cover);
#ifdef GROUND_LIVE
  bool defer = false;
#else
  bool defer = footprint > 0.35f;
#endif
  if (built > 0.0f && !defer) {
    float run =
      road_run (index, road_data (terrain.value.roads, unsigned (found.w)));
    float corner = gravel_end_cover (
      along, across, half, run, road.paved, bed_narrow (half), micro.x, meso.x);
    float cover = 1.0f;
    if (corner < 1.0f && d < tread &&
        gravel_meets_track (terrain, segments, index, xz, road, run))
      cover = corner;
    float3 base = junction_mouth (
      terrain, segments, index, xz, road, junction.w, bank, micro, meso.x);
    float3 lane = road_albedo (base,
                               across,
                               along,
                               top,
                               shoulder,
                               road.paved,
                               worn,
                               asphalt.look,
                               asphalt.work,
                               micro,
                               meso,
                               edge,
                               run,
                               float2 { edge, edge },
                               retained);
    bank = mix (bank, lane, cover);
  }
  if (!defer && road.found > 0.0f && road.footpath > 0.0f)
    bank = footpath_albedo (bank,
                            xz,
                            across,
                            along,
                            half,
                            road.print_style,
                            road.passage,
                            micro,
                            meso,
                            edge);
  float3 turn = { 0.0f, 0.0f, 0.0f };
  if (!defer)
    turn = drive_sweep (swizzle (found, 1, 2));
  float3 path = turn_in_soil (bank, turn, road, micro, meso.x);
  float bedded = 1.0f - 0.92f * worn.slab;
  flat = flat * bedded;
  float walk = road.found * road.footpath * (1.0f - road.bench) *
               (1.0f - gpu_smoothstep (half, tread + 0.13f, d));
  float compact = 0.34f * walk + 0.52f * bench * (1.0f - built) +
                  built * (1.0f - gpu_smoothstep (half, tread + 0.02f, d)) *
                    mix (0.63f, 0.98f, road.paved);
  float horizontal = gpu_smoothstep (0.978f, 0.996f, n.y);
  float hollow =
    gpu_max (gpu_smoothstep (0.72f, 0.92f, floor.z),
             gpu_smoothstep (0.35f, 0.72f, land.x) *
               (1.0f - gpu_smoothstep (0.4f, 3.5f, shore_metres (rim)))) *
    horizontal *
    gpu_smoothstep (0.66f, 0.86f, 0.65f * meso.x + 0.35f * macro.x);
  float pool = 0.96f * horizontal *
               gpu_max (paved * gpu_smoothstep (0.3f, 0.7f, asphalt.look.w),
                        0.65f * hollow);
  float gravel = share * (1.0f - road.paved);
  float2 grade = { 0.0f, 0.0f };
  if (gravel > 0.0f) {
    grade = roadbed_grade (worn.height,
                           along,
                           across,
                           half,
                           shoulder,
                           road.ground,
                           road.cover,
                           0.5f * footprint);
    pool = gpu_max (pool,
                    gravel * gpu_smoothstep (0.985f, 0.997f, n.y) *
                      roadbed_basin (along, across, worn));
  }
  float sod = gravel * worn.sod;
  float loose = gravel * worn.loose * (1.0f - sod);
  float strength = mix (0.55f * surface.relief * (1.0f - 0.6f * flat),
                        0.024f * asphalt.grit,
                        paved);
  float2 left = { -road.dir.y, road.dir.x };
  float fall = retained * paved_grade (along, across, half, shoulder) *
               (across >= 0.0f ? 1.0f : -1.0f);
  float2 asphalt_slope =
    asphalt.slope.x * road.dir + (fall + asphalt.slope.y) * left;
  float cobbles = gpu_max (surface.cobble_mask * (1.0f - flat), 0.65f * loose) *
                  (1.0f - gpu_smoothstep (0.03f, 0.18f, footprint));
  float2 cobble_slope = { 0.0f, 0.0f };
  if (cobbles > 0.01f) {
    float ds = detail_world_scale (metres);
    float2 origin = turn_uv (uv, 1851.0f, 0.0f) * ds;
    float lod =
      1.442695f *
      gpu_log (gpu_max (1.0f, footprint * (1851.0f * 512.0f) * ds / metres));
    float du = 0.016f * (1851.0f * ds / gpu_max (metres, 1.0f));
    float h = stone_face (micro.w);
    float hx = stone_face (
      read_grain (detail, repeat, origin + float2 { du, 0.0f }, lod).w);
    float hz = stone_face (
      read_grain (detail, repeat, origin + float2 { 0.0f, du }, lod).w);
    cobble_slope = float2 { hx - h, hz - h } * 0.68f * cobbles;
  }
  float2 soil_slope = 0.95f * detail_slope (meso, meso_axis) * surface.relief *
                        (1.0f - 0.6f * flat) +
                      surface.extra_slope * (1.0f - flat) + cobble_slope;
  float2 gravel_slope = grade.x * road.dir + grade.y * left;
  float2 slope =
    mix (soil_slope + gravel * gravel_slope * retained, asphalt_slope, paved);
  float buff = apron.polish * asphalt.look.x * (0.48f + 0.69f * micro.x);
  float rough =
    mix (mix (0.94f,
              0.78f - 0.34f * gpu_smoothstep (0.35f, 0.90f, worn.damp),
              worn.rut),
         asphalt.rough - 0.17f * buff,
         road.paved);
  float base =
    mix (mix (surface.rough, 0.79f, bench * bedded), rough, share * bedded);
  return { path,
           base,
           slope,
           (1.0f - flat) * surface.powder,
           n,
           compact * (1.0f - sod) * bedded,
           pool,
           more.w * (1.0f - gpu_smoothstep (0.83f, 0.94f, n.y)),
           strength,
           surface.substrate * (1.0f - flat),
           stand.x,
           trees.z * fields.y,
           trees.w * fields.y };
}
