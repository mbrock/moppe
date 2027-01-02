#pragma once

#include "dry_ground.hh"
#include "terrain_finish.hh"
#include "terrain_weather_rock.hh"
#include "terrain_weather_snow.hh"

struct GroundWeather {
  float storm, eave, shelter, rainfall, damp, puddle, wet;
  float steep, rock_env;
  // FTLC records cannot nest. These are the unscaled RockDetail fields.
  float3 rock_dn;
  float rock_tone, rock_ao_detail;
  float snow_share;
  float3 to_eye;
  float press, packed;
  float4 snow_data;
  float snow_added, rock_expose, rock_ao;
  float3 albedo_rock;
};

inline float roof_distance (const float3& p, const Uniform<Weather, 7>& w) {
  float a = roof_four (p,
                       w.value.roof_a,
                       w.value.span_a,
                       w.value.roof_b,
                       w.value.span_b,
                       w.value.roof_c,
                       w.value.span_c,
                       w.value.roof_d,
                       w.value.span_d);
  float b = roof_four (p,
                       w.value.roof_e,
                       w.value.span_e,
                       w.value.roof_f,
                       w.value.span_f,
                       w.value.roof_g,
                       w.value.span_g,
                       w.value.roof_h,
                       w.value.span_h);
  return gpu_min (a, b);
}

// Water spills over the lower ridge of the rut, or drains down the road.
inline float paved_basin (float along,
                          float across,
                          float half,
                          const float4& work,
                          float crown,
                          float grade,
                          float grain) {
  float2 wheel = swizzle (work, 2, 3);
  float3 flow = paved_flow (along, across, wheel);
  float out = half < 2.85f ? 1.0f : wheel.y;
  float spill = 0.58f * flow.z - crown * (0.138f - out * wheel.x);
  float head = spill - flow.x - 0.103f * gpu_abs (grade) - grain;
  return gpu_smoothstep (0.00006f, 0.0038f, head) * (1.0f - work.y) *
         (1.0f - gpu_smoothstep (0.085f, 0.137f, gpu_abs (wheel.x)));
}

// Interpolate the travel field in float to keep the front moving smoothly
// between coarse nodes. The wet side uses this same periodic lattice.
inline float4 shore_field (Texture2D<31> surf,
                           const float2& xz,
                           const float2& size,
                           const float2& period) {
  float2 grid = xz * (size / period);
  float2 lo = gpu_floor (grid);
  float2 f = gpu_fract (grid);
  float2 a = wrap_grid (lo, size);
  float2 b = wrap_grid (lo + 1.0f, size);
  return mix (
    mix (gpu_texel (surf, a), gpu_texel (surf, float2 { b.x, a.y }), f.x),
    mix (gpu_texel (surf, float2 { a.x, b.y }), gpu_texel (surf, b), f.x),
    f.y);
}

inline float2 shoal_cell (const float2& p, const float2& count) {
  return p - count * gpu_floor ((p + 0.5f) / count);
}

inline float shoal_delay (const float2& xz,
                          const float2& period,
                          float step,
                          unsigned lane) {
  float2 count = gpu_max (1.0f, gpu_floor (period / step + 0.5f));
  float2 p = xz * (count / period);
  float2 f = gpu_fract (p);
  float2 u = f * f * (3.0f - 2.0f * f);
  float2 i = shoal_cell (gpu_floor (p), count);
  float2 j = shoal_cell (i + 1.0f, count);
  unsigned x = lattice_index (i.x);
  unsigned y = lattice_index (i.y);
  unsigned z = lattice_index (j.x);
  unsigned w = lattice_index (j.y);
  return mix (mix (plant_hash (x, y, lane), plant_hash (z, y, lane), u.x),
              mix (plant_hash (x, w, lane), plant_hash (z, w, lane), u.x),
              u.y) -
         0.5f;
}

inline float shore_time (const float2& xz,
                         const float4& coast,
                         float mask,
                         const float2& period) {
  float arrival = coast.x;
  if (mask > 0.001f)
    arrival = coast.x + gpu_smoothstep (0.0f, 0.27f, mask) *
                          (1.37f * shoal_delay (xz, period, 18.0f, 109u) +
                           0.38f * shoal_delay (xz, period, 5.2f, 110u));
  return arrival;
}

inline float2 shore_cycle (float travel, float time) {
  float phase = 1.208305f * (time + travel);
  return { gpu_cos (phase),
           gpu_smoothstep (-0.65f, 0.35f, gpu_cos (phase - 0.65f)) };
}

inline float wet_surface_darkening (float rough, float compaction) {
  return mix (mix (0.25f, 0.55f, gpu_smoothstep (0.92f, 0.60f, rough)),
              0.4f,
              gpu_smoothstep (0.0f, 0.63f, compaction));
}

// field_at includes the half-texel offset. For terrain (no road ribbon),
// pass zero share; only a paved ribbon needs paving, way and tar.work.
inline GroundWeather ground_weather (const DryGround& dry,
                                     const float3& world,
                                     const float3& local_position,
                                     const float2& field_at,
                                     const float2& phase,
                                     const float4& micro,
                                     const float3& normal,
                                     const float3& raw_albedo,
                                     float footprint,
                                     float share,
                                     float lift,
                                     const float4& paving,
                                     const float4& way,
                                     const float4& work,
                                     const Uniform<Frame, 0>& frame,
                                     const Uniform<Terrain, 1>& terrain,
                                     const Uniform<Weather, 7>& weather,
                                     Texture2D<19> detail,
                                     Texture2D<29> snow_pack,
                                     Texture2D<30> water_levels,
                                     Texture2D<31> shore_surf,
                                     Sampler<49> linear_repeat) {
  float3 eye = rgb (frame.value.camera_position);
  float3 sun = rgb (frame.value.sun_direction);
  float distance = length (world - eye);
  float2 xz = swizzle (world, 0, 2);
  float above_sea = world.y - frame.value.relief.x;
  float rise_here = above_sea / gpu_max (frame.value.relief.y, 1.0f);

  // Break the rain shadow at the eaves and pool runoff just outside.
  float storm = weather.value.rain.x;
  float eave = 1.0f;
  if (distance < 22.0f && weather.value.span_a.x > 0.0f)
    eave = roof_distance (local_position, weather) + 0.086f * (micro.x - 0.5f);
  float shelter = 1.0f - gpu_smoothstep (16.0f, 22.0f, distance);
  float uncovered = mix (1.0f, gpu_smoothstep (-0.14f, 0.11f, eave), shelter);
  float rainfall = storm * uncovered;
  float damp = gpu_max (rainfall, weather.value.rain.z * uncovered);
  float runoff = storm * shelter * gpu_smoothstep (-0.06f, 0.05f, eave) *
                 (1.0f - gpu_smoothstep (0.05f, 0.33f, eave)) *
                 gpu_smoothstep (0.935f, 0.989f, normal.y);
  float brim = 0.965f - 0.465f * damp;
  float rain_pool =
    gpu_max (gpu_max (0.14f * dry.puddle_pot,
                      gpu_smoothstep (brim, brim + 0.055f, dry.puddle_pot)),
             runoff * (0.52f + 0.36f * micro.x));
  if (damp > 0.01f && share > 0.01f && lift < 0.5f &&
      gpu_abs (work.z) < 0.138f) {
    float grade = dot (swizzle (way, 0, 1), swizzle (normal, 0, 2));
    float lod = 1.442695f * gpu_log (gpu_max (1.0f, 1032.0f * footprint));
    float4 stone =
      rolled_at (turn_uv (phase, 1.75f, 1.0f), lod, detail, linear_repeat);
    float grain = stone.z + 0.0021f * (micro.x - 0.5f);
    float basin = paved_basin (paving.x,
                               paving.y,
                               paving.z,
                               work,
                               terrain.value.road_shape.z,
                               grade,
                               grain);
    rain_pool = gpu_max (
      rain_pool, damp * share * basin * way.w * resolved (4.0f, footprint));
  }

  // Match the incoming wave on the wet side, excluding freshwater sheets.
  float swash = 0.0f;
  if (above_sea > -0.12f && above_sea < 0.62f) {
    float4 size = terrain.value.size;
    float4 scale = terrain.value.scale;
    float2 period = swizzle (size, 0, 1) * swizzle (scale, 0, 2);
    float4 coast = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (size.z > 0.0f)
      coast = shore_field (shore_surf, xz, swizzle (size, 2, 3), period);
    float mask = length (swizzle (coast, 2, 3));
    float arrival = shore_time (xz, coast, mask, period);
    float wash = shore_cycle (arrival, frame.value.camera_position.w).y;
    float4 water =
      gpu_sample_level (water_levels, linear_repeat, field_at, 0.0f);
    bool freshwater = water.x * scale.y > world.y + 0.005f && water.y < 0.9f;
    float height = 0.12f + 0.42f * wash;
    swash =
      mask * (freshwater ? 0.0f : 1.0f) *
      (1.0f - gpu_smoothstep (4.0f, 10.0f, -coast.y)) *
      (1.0f - gpu_smoothstep (height - 0.12f, height + 0.08f, above_sea)) *
      gpu_smoothstep (-0.12f, 0.0f, above_sea);
  }
  float polish = 0.80f * swash *
                 (1.0f - gpu_smoothstep (0.01f, 0.22f, above_sea)) *
                 gpu_smoothstep (0.94f, 0.997f, normal.y) *
                 gpu_smoothstep (0.32f, 0.94f, swash);
  float3 to_eye = (eye - world) / gpu_max (distance, 0.0001f);
  float puddle =
    gpu_max (rain_pool * gpu_smoothstep (0.002f, 0.011f, to_eye.y), polish);

  // Both fire and cover thin the cached snow, but only fire adds water.
  float thaw = 0.0f;
  if (dry.powder.x > 0.0f)
    thaw = 1.0f - snow_remaining (xz, micro, terrain);
  float drift_in = shelter * (1.0f - gpu_smoothstep (-0.55f, 0.06f, eave)) *
                   (0.96f - 0.09f * micro.x);
  float clear = gpu_max (thaw, drift_in);
  float melt = clear * dry.powder.x;
  float2 powder = dry.powder * (1.0f - clear);
  float wet = gpu_max (
    gpu_max (rainfall, 0.85f * damp),
    gpu_max (0.9f * swash, thaw * dry.powder.x * (1.0f - 0.55f * thaw)));
  float3 earth = raw_albedo;
  if (melt > 0.0f)
    earth = thawed_soil (xz, micro);
  float3 raw = mix (raw_albedo, earth, melt);

  float steep = gpu_smoothstep (0.90f, 0.54f, normal.y);
  float alpine_rock = gpu_smoothstep (0.30f, 0.62f, rise_here) *
                      gpu_smoothstep (0.93f, 0.68f, normal.y);
  float rock_env = gpu_max (steep, 0.90f * alpine_rock);
  RockDetail rock_hit = { { 0.0f, 0.0f, 0.0f }, 0.5f, 1.0f, 0.5f };
  if (rock_env > 0.01f)
    rock_hit = triplanar_rock_detail (world, normal, footprint);
  float snow_share = ledge_snow (powder.x, rise_here, normal, rock_hit);
  float4 window = terrain.value.snow_window;
  float3 cut_hit = { xz.x, xz.y, 0.0f };
  if (snow_share > 0.01f)
    cut_hit = powder_contact (
      xz, normal, to_eye, footprint, snow_pack, linear_repeat, window);
  float press = cut_hit.z;
  float packed = snow_share * gpu_smoothstep (0.0f, 0.105f, -press);
  float4 snow_data = snow_relief (xz,
                                  phase,
                                  footprint,
                                  snow_share,
                                  powder,
                                  packed,
                                  cut_hit,
                                  sun,
                                  normal,
                                  snow_pack,
                                  linear_repeat,
                                  window);
  float snow_added = gpu_max (snow_share - powder.x, 0.0f);
  float3 ledge =
    ledge_albedo (raw, normal, rock_hit, powder.x, snow_share, snow_added);
  float3 white = { 1.0f, 1.0f, 1.0f };
  float dark = wet_surface_darkening (dry.base_rough, dry.compaction);
  float3 base = srgb (ledge.x, ledge.y, ledge.z) *
                mix (white, float3 { 0.63f, 0.79f, 0.91f }, packed) *
                (1.0f - wet * dark) * (1.0f - 0.45f * puddle);
  float rock_expose = rock_env * (1.0f - 0.92f * snow_share);
  float rock_ao = mix (1.0f, rock_hit.ao, rock_expose);
  float3 band = mix (float3 { 0.78f, 0.82f, 0.88f },
                     float3 { 1.24f, 1.18f, 1.08f },
                     rock_hit.tone);
  float3 albedo_rock =
    base *
    mix (white, band * mix (0.46f, 1.08f, rock_hit.ao), rock_expose * 0.92f);
  return { storm,         eave,        shelter,    rainfall,    damp,
           puddle,        wet,         steep,      rock_env,    rock_hit.dn,
           rock_hit.tone, rock_hit.ao, snow_share, to_eye,      press,
           packed,        snow_data,   snow_added, rock_expose, rock_ao,
           albedo_rock };
}
