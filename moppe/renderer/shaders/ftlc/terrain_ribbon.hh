#pragma once

#include "dry_ground.hh"

// FTLC private records cannot nest. Keep the dry ground and asphalt fields
// flat here and reconstruct the shared types at the call sites below.
struct RibbonSurface {
  float3 path_ground;
  float base_rough;
  float2 dry_slope, powder;
  float3 dry_normal;
  float compaction, puddle_pot, limestone, grain_strength, substrate;
  float closure, canopy_density, canopy_warmth;
  float3 normal, field_albedo;
  float2 lip;
  float2 slope;
  float4 look, work;
  float rough, grit;
  float road_on, road_side, road_half;
  float2 stripe, pixel;
  float edge, apron, sealed, retained, share;
  float3 undercoat;
  float tint_weight;
};

inline DryGround ribbon_dry (const RibbonSurface& r) {
  return { r.path_ground,    r.base_rough, r.dry_slope,  r.powder,
           r.dry_normal,     r.compaction, r.puddle_pot, r.limestone,
           r.grain_strength, r.substrate,  r.closure,    r.canopy_density,
           r.canopy_warmth };
}

inline Asphalt ribbon_asphalt (const RibbonSurface& r) {
  return { r.slope, r.look, r.work, r.rough, r.grit };
}

inline float2 road_pixel (const float2& dx, const float2& dy) {
  return 0.47f * (gpu_abs (dx) + gpu_abs (dy));
}

// The asphalt blocks part of the sky seen from the shoulder. Widen the
// horizon for direct light by the pixel footprint.
inline float2 lip_light (float along,
                         float across,
                         float edge,
                         float apron,
                         const float2& axis,
                         const float3& sun,
                         float pixel) {
  float d = edge - wearing_edge (along, across);
  float span = gpu_max (d, 0.0f);
  float3 fill = shoulder_stone (along, across, gpu_max (0.055f, apron));
  float h = 0.065f - fill.x;
  float r = gpu_sqrt (span * span + h * h);
  float sky = 0.5f + 0.5f * (span / r);
  float2 left = { -axis.y, axis.x };
  float toward =
    (across > 0.0f ? -1.0f : 1.0f) * dot (left, swizzle (sun, 0, 2));
  float gap = span * sun.y - toward * h;
  float blur = gpu_max (0.004f, 0.75f * pixel);
  float beam = gpu_smoothstep (-blur, blur, gap);
  float weight = gpu_smoothstep (-0.022f, 0.006f, d) *
                 (1.0f - gpu_smoothstep (0.07f, 0.18f, d)) *
                 (1.0f - gpu_smoothstep (0.02f, 0.07f, pixel));
  return mix (float2 { 1.0f, 1.0f }, float2 { sky, beam }, weight);
}

inline float4 deck_land () {
  return { 0.22f, 0.50f, 1.0f, 0.0f };
}

// A bridge has no ground tile of its own. Use the ribbon's material
// and face normal instead of the riverbed's.
inline DryGround ribbon_base (const float4& paving,
                              const float4& run_info,
                              const float3& face,
                              const float2& field_uv,
                              float footprint,
                              const float4& micro,
                              float metres,
                              const Asphalt& tar,
                              const float2& pixel,
                              Texture2D<19> detail,
                              Sampler<49> repeat) {
  float paved = paving.w >= 0.0f ? 1.0f : 0.0f;
  float width = paving.z + 2.0f * (1.0f - paved);
  Roadbed planked = roadbed_where (paved < 0.5f,
                                   paving.x,
                                   paving.y,
                                   width,
                                   run_info.z,
                                   deck_land (),
                                   float2 { 0.0f, 0.0f });
  float4 meso = read_detail (
    detail, repeat, field_uv, float2 { 263.0f, 129.0f }, metres, footprint);
  float edge = gpu_max (pixel.y, 0.04f);
  float3 base =
    ballast_color (micro, meso.x, gpu_abs (paving.y) - paving.z, paved, edge);
  float3 lane = road_albedo (base,
                             paving.y,
                             paving.x,
                             width,
                             run_info.z,
                             paved,
                             planked,
                             tar.look,
                             tar.work,
                             micro,
                             meso,
                             edge,
                             run_info.x,
                             pixel,
                             1.0f);
  return { lane,
           mix (0.94f, tar.rough, paved),
           { 0.0f, 0.0f },
           { 0.0f, 0.0f },
           face,
           mix (0.63f, 0.98f, paved),
           0.96f * paved * gpu_smoothstep (0.3f, 0.7f, tar.look.w),
           0.0f,
           0.024f * tar.grit * paved,
           0.0f,
           0.0f,
           0.0f,
           0.0f };
}

inline RibbonSurface ribbon_surface (const DryGround& ground,
                                     const float2& xz,
                                     const float3& local_position,
                                     const float2& field_uv,
                                     float lift,
                                     const float4& paving,
                                     const float4& run_info,
                                     const float4& way,
                                     float footprint,
                                     float distance,
                                     float metres,
                                     const float4& micro,
                                     const float3& sun,
                                     float road_range,
                                     bool loose,
                                     Texture2D<19> detail,
                                     Sampler<49> repeat) {
  float2 stripe = { run_info.y, paving.y };
  float2 pixel = road_pixel (gpu_ddx (stripe), gpu_ddy (stripe));
  float3 face = cross (gpu_ddx (local_position), gpu_ddy (local_position));
  float3 up = normalize (face.y < 0.0f ? -face : face);
  float reach =
    1.0f - gpu_smoothstep (0.58f * road_range, 0.91f * road_range, distance);
  float edge = gpu_abs (paving.y) - paving.z;
  float apron = gpu_max (0.01f, run_info.z);
  bool graded_path = run_info.z >= 0.0f && run_info.w < 0.0f;
  float built = reach * gpu_abs (paving.w);
  float sealed = loose ? 0.0f : reach * gpu_max (0.0f, paving.w);
  float retained = lift > 0.5f ? 1.0f : way.w;
  Asphalt tar = asphalt_where (lift > 0.5f || (sealed > 0.01f && edge < 0.10f),
                               paving.x,
                               paving.y,
                               paving.z,
                               run_info.y,
                               footprint,
                               retained);
  float share = sealed * tar.look.x;
  DryGround dry = ground;
  if (lift > 0.5f)
    dry = ribbon_base (paving,
                       run_info,
                       up,
                       field_uv,
                       footprint,
                       micro,
                       metres,
                       tar,
                       pixel,
                       detail,
                       repeat);
  // Only the cut and fill turn from the surveyed grade to the actual face.
  float3 normal = dry.normal;
  if (graded_path)
    normal = normalize (
      mix (normal, up, 0.62f * gpu_smoothstep (-0.08f, 0.52f, edge)));
  float3 field_albedo = gpu_max (dry.path_ground, 0.0f);
  float3 undercoat = field_albedo;
  float paved = !loose && paving.w >= 0.0f ? 1.0f : 0.0f;
  float edge_w = built * paved * gpu_smoothstep (-0.10f, -0.047f, edge) *
                 (1.0f - gpu_smoothstep (apron * 0.75f, apron, edge)) *
                 (1.0f - gpu_smoothstep (0.095f, 0.22f, footprint));
  if (run_info.w >= 0.0f && edge_w > 0.01f) {
    float fleck =
      read_detail (
        detail, repeat, field_uv, float2 { 263.0f, 129.0f }, metres, footprint)
        .x;
    float3 grit =
      ballast_color (micro, fleck, edge, paved, gpu_max (0.01f, pixel.y));
    float corner = gravel_end_cover (paving.x,
                                     paving.y,
                                     paving.z,
                                     run_info.x,
                                     paved,
                                     bed_narrow (paving.z),
                                     micro.x,
                                     fleck);
    float cover = shoulder_cover (edge, apron, micro.x, fleck);
    undercoat = mix (field_albedo, grit, edge_w * cover * corner);
  }
  if (graded_path) {
    float4 meso = read_detail (
      detail, repeat, field_uv, float2 { 263.0f, 129.0f }, metres, footprint);
    float style = gpu_max (0.0f, gpu_floor (-0.5f - run_info.w));
    float3 soil = footpath_albedo (field_albedo,
                                   xz,
                                   paving.y,
                                   paving.x,
                                   paving.z,
                                   style,
                                   swizzle (way, 2, 3),
                                   micro,
                                   meso,
                                   pixel.y);
    undercoat = mix (field_albedo, soil, reach);
  }
  float2 lip = { 1.0f, 1.0f };
  if (sealed > 0.01f && lift < 0.5f && edge > -0.056f && edge < 0.214f &&
      footprint < 0.07f)
    lip = lip_light (
      paving.x, paving.y, edge, apron, swizzle (way, 0, 1), sun, footprint);
  return { dry.path_ground,
           dry.base_rough,
           dry.dry_slope,
           dry.powder,
           dry.normal,
           dry.compaction,
           dry.puddle_pot,
           dry.limestone,
           dry.grain_strength,
           dry.substrate,
           dry.closure,
           dry.canopy_density,
           dry.canopy_warmth,
           normal,
           field_albedo,
           lip,
           tar.slope,
           tar.look,
           tar.work,
           tar.rough,
           tar.grit,
           paving.x,
           paving.y,
           paving.z,
           stripe,
           pixel,
           edge,
           apron,
           sealed,
           retained,
           share,
           undercoat,
           graded_path ? 0.0f : share };
}

// Read pavement against field_albedo, then blend its tint onto the shoulder.
inline float3 ribbon_albedo (const RibbonSurface& ribbon, const float3& tint) {
  return mix (ribbon.undercoat, tint, ribbon.tint_weight);
}

inline Roadbed worn_roadbed (float lift,
                             const float4& paving,
                             const float4& run_info,
                             const float4& roads,
                             Storage<float4, 3> segments,
                             Storage<unsigned, 4> index) {
  bool planked = lift > 0.5f;
  float4 land = deck_land ();
  float2 cover = { 0.0f, 0.0f };
  if (!planked && paving.w < 0.0f) {
    unsigned s = unsigned (gpu_max (0.0f, gpu_floor (0.5f + run_info.w)));
    float4 ends = gpu_load (segments, 3u * s);
    float from = gpu_load (segments, 3u * s + 1u).z;
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float span = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
    float share = gpu_clamp ((paving.x - from) / span, 0.0f, 1.0f);
    unsigned data = road_data (roads, s);
    land = bed_reading (index, data + 4u, share);
    cover = swizzle (bed_reading (index, data + 5u, share), 0, 1);
  }
  return roadbed_where (planked || paving.w < 0.0f,
                        paving.x,
                        paving.y,
                        paving.z + (planked ? 2.0f : 0.0f),
                        gpu_max (0.01f, run_info.z),
                        land,
                        cover);
}

inline float wheel_offset (float along, float across, float half) {
  float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
  float drift = wheel_drift (along) * (1.0f + 0.35f * foot);
  float wheel = mix (0.95f, 0.78f, bed_narrow (half)) * (1.0f - foot);
  return gpu_abs (gpu_abs (across - drift) - wheel);
}

inline float leaf_drift (float across,
                         float half,
                         float canopy,
                         float patch,
                         float swept,
                         float caught) {
  float side = gpu_max (
    caught, gpu_smoothstep (half - 1.1f, half + 0.1f, gpu_abs (across)));
  return gpu_smoothstep (0.10f, 0.55f, canopy) *
         mix (0.09f + 0.62f * side, 0.035f, swept) * mix (0.45f, 1.45f, patch);
}

// Two layers of birch and aspen leaves fade into their mean coverage.
inline float4 fallen_leaves (const float2& at, float density, float footprint) {
  float far = gpu_smoothstep (0.022f, 0.070f, footprint);
  float4 cover = { 0.66f, 0.49f, 0.17f, 0.30f * density * far };
  for (unsigned layer = 0u; layer < 2u; ++layer) {
    float shift = float (layer) * 0.437f;
    float2 site = at / 0.105f + float2 { shift, 1.7f * shift };
    float2 cell = gpu_floor (site);
    unsigned x = lattice_index (cell.x) + layer * 7919u;
    unsigned z = lattice_index (cell.y);
    float lies = plant_hash (x, z, 3u);
    float turn = 6.2831853f * plant_hash (x, z, 4u);
    float size = 0.72f + 0.50f * plant_hash (x, z, 5u);
    float2 centre =
      0.5f +
      0.42f * (float2 { plant_hash (x, z, 6u), plant_hash (x, z, 7u) } - 0.5f);
    float2 p = site - cell - centre;
    float c = gpu_cos (turn);
    float sn = gpu_sin (turn);
    float2 q = float2 { c * p.x - sn * p.y, sn * p.x + c * p.y } / size;
    float wide = 0.175f * (1.0f - 1.35f * q.x);
    float r =
      gpu_sqrt (17.0f * q.x * q.x + q.y * q.y / gpu_max (0.004f, wide * wide));
    float soft = gpu_clamp (footprint / 0.021f, 0.06f, 0.8f);
    float leaf = (1.0f - far) * (density >= lies ? 1.0f : 0.0f) *
                 (1.0f - gpu_smoothstep (1.0f - soft, 1.0f + soft, r));
    float rib =
      1.0f - 0.22f * (1.0f - gpu_smoothstep (0.0f, 0.030f, gpu_abs (q.y)));
    float age = plant_hash (x, z, 8u);
    float3 tint = mix (mix (float3 { 0.86f, 0.68f, 0.18f },
                            float3 { 0.79f, 0.47f, 0.12f },
                            gpu_smoothstep (0.30f, 0.62f, age)),
                       float3 { 0.40f, 0.265f, 0.15f },
                       gpu_smoothstep (0.66f, 0.90f, age));
    float kept = gpu_max (cover.w, 0.0f);
    cover =
      rgba (mix (rgb (cover), tint * rib, leaf), kept + leaf * (1.0f - kept));
  }
  return cover;
}

inline float3 ribbon_leaves (const float3& albedo,
                             const RibbonSurface& ribbon,
                             const Roadbed& worn,
                             float lift,
                             float layer,
                             float snow_share,
                             float puddle,
                             float flag_w,
                             float footprint,
                             float wet) {
  float wheel =
    wheel_offset (ribbon.road_on, ribbon.road_side, ribbon.road_half);
  float caught =
    lift < 0.5f && layer < 0.0f ? 0.85f * gpu_max (worn.sod, worn.face) : 0.0f;
  float drift = leaf_drift (ribbon.road_side,
                            ribbon.road_half,
                            ribbon.canopy_density,
                            value_noise (ribbon.stripe * 0.9f),
                            1.0f - gpu_smoothstep (0.10f, 0.40f, wheel),
                            caught);
  float share = (1.0f - snow_share) * (1.0f - puddle) * (1.0f - flag_w) * drift;
  float3 result = albedo;
  if (share > 0.004f) {
    float4 leaves = fallen_leaves (ribbon.stripe, share, footprint);
    result = mix (
      albedo, gpu_pow (rgb (leaves), 2.2f) * (1.0f - 0.30f * wet), leaves.w);
  }
  return result;
}
