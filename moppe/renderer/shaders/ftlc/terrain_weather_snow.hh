#pragma once

#include "boulder_snow.hh"

// The vertex pass uses smooth thaw radii. Here the visible fringe also
// follows clumps of snow and the fine grain of the ground.
inline float snow_remaining (const float2& xz,
                             const float4& micro,
                             const Uniform<Terrain, 1>& t) {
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
  float remaining = 1.0f;
  if (r2 < 1.0f) {
    float r = gpu_sqrt (r2);
    float rag =
      0.22f * (value_noise (xz * 2.4f) - 0.5f) + 0.14f * (micro.x - 0.5f);
    remaining = gpu_smoothstep (0.72f,
                                1.0f,
                                r + rag * gpu_smoothstep (0.55f, 0.76f, r) *
                                      (1.0f - gpu_smoothstep (0.9f, 1.0f, r)));
  }
  return remaining;
}

inline float3 thawed_soil (const float2& xz, const float4& micro) {
  float peat = value_noise (xz * 1.7f);
  float grain = micro.x - 0.5f;
  float3 bed = mix (float3 { 0.22f, 0.16f, 0.12f },
                    float3 { 0.45f, 0.38f, 0.25f },
                    gpu_smoothstep (0.15f, 0.87f, peat + 0.55f * grain));
  return bed * (1.0f + 0.45f * grain);
}

// One secant step through a track; limit the parallax at grazing angles.
inline float3 powder_contact (const float2& xz,
                              const float3& normal,
                              const float3& eye_dir,
                              float footprint,
                              Texture2D<29> pack,
                              Sampler<49> repeat,
                              const float4& window) {
  float h = powder_height (pack, repeat, xz, window);
  float3 contact = { xz.x, xz.y, h };
  if (gpu_abs (h) > 0.0007f && footprint < 0.17f) {
    float ratio = normal.y / gpu_max (0.14f, dot (normal, eye_dir));
    float2 along = swizzle (eye_dir, 0, 2) * gpu_min (1.68f, ratio) *
                   (1.0f - gpu_smoothstep (0.062f, 0.17f, footprint));
    float trial = powder_height (pack, repeat, xz + along * h, window);
    float divisor = gpu_max (0.76f, 2.0f - trial / h);
    float2 hit = xz + along * (h / divisor);
    contact =
      float3 { hit.x, hit.y, powder_height (pack, repeat, hit, window) };
  }
  return contact;
}

inline float2 windward (const float2& xz) {
  return { dot (xz, float2 { 0.86f, 0.51f }),
           dot (xz, float2 { -0.51f, 0.86f }) };
}

inline float3 long_drift (const float2& q) {
  return 0.36f * float3 { 1.0f, 0.095f, 0.150f } *
         wind_wave (q * float2 { 0.095f, 0.150f }, 0xffffffffu);
}

inline float3 short_drift (const float2& q, float rise) {
  float2 shift = { 20.0f - 3.4f * rise, 3.7f };
  return 0.048f * float3 { 1.0f, 0.29f, 0.50f } *
         wind_wave (q * float2 { 0.29f, 0.50f } + shift, 0xffffffffu);
}

// Height above the mean and slopes in world metres. Small drifts slide
// over the large ones, with worn steps only on the rising side.
inline float3 wind_bed (const float2& xz, float footprint) {
  float2 q = windward (xz);
  float mid = 1.0f - gpu_smoothstep (0.35f, 1.20f, footprint);
  float fine = 1.0f - gpu_smoothstep (0.05f, 0.24f, footprint);
  float3 broad =
    (1.0f - gpu_smoothstep (1.6f, 4.4f, footprint)) * long_drift (q);
  float3 drift = broad;
  if (mid > 0.0f) {
    float3 wave = short_drift (q, broad.x);
    float slid = -11.7f * wave.y;
    drift =
      broad + mid * (wave + float3 { 0.0f, slid * broad.y, slid * broad.z });
  }
  float3 bed = drift;
  if (fine > 0.0f) {
    float2 scale = { 0.34f, 1.18f };
    float3 ruffle =
      wind_wave (q * scale + float2 { 3.1f * drift.x, 9.0f }, 0xffffffffu);
    float level = 7.0f * drift.x + 1.18f * ruffle.x;
    float2 rate =
      7.0f * swizzle (drift, 1, 2) + 1.18f * scale * swizzle (ruffle, 1, 2);
    float f = gpu_fract (level);
    float fall = gpu_clamp (f / 0.68f, 0.0f, 1.0f);
    float rise = gpu_clamp ((f - 0.62f) / 0.38f, 0.0f, 1.0f);
    float shape =
      rise * rise * (3.0f - 2.0f * rise) - fall * fall * (3.0f - 2.0f * fall);
    float pitch =
      6.0f * rise * (1.0f - rise) / 0.38f - 6.0f * fall * (1.0f - fall) / 0.68f;
    float worn =
      fine * 0.040f *
      gpu_smoothstep (0.15f, 0.75f, rate.x / (0.05f + length (rate))) *
      gpu_smoothstep (-0.16f, 0.34f, ruffle.x + 2.2f * broad.x);
    bed = drift + worn * float3 { shape, pitch * rate.x, pitch * rate.y };
  }
  float2 slope =
    float2 { 0.86f, 0.51f } * bed.y + float2 { -0.51f, 0.86f } * bed.z;
  return { bed.x, slope.x, slope.y };
}

// Unlike a boulder cap, the ground keeps the open fraction between grains.
inline float3 snow_grain (const float2& phase, float footprint) {
  float3 grain = { 0.0f, 0.0f, 1.0f };
  if (footprint < 0.12f) {
    float2 lattice = crystal_lattice (gpu_max (0.0045f, 2.3f * footprint));
    float2 tilt = mix (crystal_tilt (phase, lattice.x),
                       crystal_tilt (phase, gpu_max (1.0f, 0.5f * lattice.x)),
                       lattice.y);
    float keep = 1.0f - gpu_smoothstep (0.035f, 0.12f, footprint);
    float2 slope = 0.74f * keep * tilt;
    grain = float3 { slope.x, slope.y, 1.0f - 0.42f * keep * dot (tilt, tilt) };
  }
  return grain;
}

inline float2 snow_crust (const float2& phase, float footprint) {
  float2 slope = { 0.0f, 0.0f };
  if (footprint < 0.09f) {
    float3 clods = wind_wave (phase * 8.0f, 63u);
    slope = 0.058f * (1.0f - gpu_smoothstep (0.022f, 0.09f, footprint)) *
            (0.55f + 0.45f * gpu_smoothstep (-0.2f, 0.4f, clods.x)) *
            swizzle (clods, 1, 2);
  }
  return slope;
}

inline float4 snow_cut (const float3& at,
                        const float3& sun,
                        const float3& normal,
                        float footprint,
                        Texture2D<29> pack,
                        Sampler<49> repeat,
                        const float4& window) {
  float2 p = swizzle (at, 0, 1);
  float2 dx = { 0.056f, 0.0f };
  float2 dz = { 0.0f, 0.056f };
  float east = powder_height (pack, repeat, p + dx, window);
  float west = powder_height (pack, repeat, p - dx, window);
  float north = powder_height (pack, repeat, p + dz, window);
  float south = powder_height (pack, repeat, p - dz, window);
  float2 slope = 9.40f * float2 { east - west, north - south };
  float pocket = gpu_smoothstep (
    0.001f, 0.025f, 0.25f * (east + west + north + south) - at.z);
  float blocked = 0.0f;
  if (at.z < -0.001f && sun.y > 0.0f) {
    float2 up = p + swizzle (sun, 0, 2) * 0.133f;
    float edge = powder_height (pack, repeat, up, window);
    float rise =
      0.133f * (gpu_max (dot (sun, normal), 0.0f) / gpu_max (0.5f, normal.y));
    blocked = gpu_smoothstep (-0.017f, 0.035f, edge - at.z - rise);
  }
  return float4 { slope.x, slope.y, pocket, blocked } *
         (1.0f - gpu_smoothstep (0.09f, 0.34f, footprint));
}

inline float snow_self_shadow (const float2& xz,
                               const float3& bed,
                               float footprint,
                               const float3& normal,
                               const float3& sun,
                               float packed) {
  float slope = gpu_max (0.0f, dot (sun, normal)) / gpu_max (0.50f, normal.y);
  float shadow = 0.0f;
  if (footprint < 1.7f && sun.y > 0.015f && slope < 0.42f) {
    float2 way = windward (normalize (swizzle (sun, 0, 2)));
    float2 q = windward (xz);
    float3 here = long_drift (q);
    float climb = 0.5f * dot (way, swizzle (here, 1, 2));
    float near = here.x + climb +
                 short_drift (q + way * 0.5f, here.x + climb).x - bed.x -
                 slope * 0.5f;
    float far = long_drift (q + way * 1.7f).x - bed.x - slope * 1.7f;
    shadow = gpu_max (gpu_smoothstep (-0.004f, 0.030f, near),
                      gpu_smoothstep (-0.016f, 0.085f, far)) *
             (1.0f - 0.72f * packed) *
             (1.0f - gpu_smoothstep (0.55f, 1.7f, footprint)) *
             (1.0f - gpu_smoothstep (0.27f, 0.42f, slope));
  }
  return shadow;
}

// XY is shading slope, Z direct visibility, W open sky within a track.
inline float4 snow_relief (const float2& xz,
                           const float2& phase,
                           float footprint,
                           float share,
                           const float2& powder,
                           float packed,
                           const float3& hit,
                           const float3& sun,
                           const float3& normal,
                           Texture2D<29> pack,
                           Sampler<49> repeat,
                           const float4& window) {
  float4 relief = { 0.0f, 0.0f, 1.0f, 1.0f };
  if (share > 0.01f && footprint < 4.4f) {
    float3 bed = wind_bed (xz, footprint);
    float3 grain = snow_grain (phase, footprint);
    float2 drifts = swizzle (bed, 1, 2) + snow_crust (phase, footprint) +
                    swizzle (grain, 0, 1);
    float4 cut = snow_cut (hit, sun, normal, footprint, pack, repeat, window);
    float2 slope =
      drift_slope (xz) * (1.0f - gpu_smoothstep (1.6f, 4.4f, footprint)) +
      drifts * (1.0f - 0.78f * packed) +
      float2 { 1.0f, 0.36f } * powder.y *
        (1.0f - gpu_smoothstep (0.15f, 1.0f, footprint)) * (1.0f - packed) +
      swizzle (cut, 0, 1);
    float hollow = (1.0f - gpu_smoothstep (-0.150f, 0.045f, bed.x)) *
                   (1.0f - gpu_smoothstep (0.70f, 2.8f, footprint));
    float occluded = snow_self_shadow (xz, bed, footprint, normal, sun, packed);
    float shadow = gpu_max (0.84f * occluded, 0.79f * cut.w);
    float open = (1.0f - share * (0.38f * cut.z + 0.22f * hollow)) *
                 mix (1.0f, grain.z, share);
    relief =
      float4 { share * slope.x, share * slope.y, 1.0f - share * shadow, open };
  }
  return relief;
}

// The boulder version takes exposed cover; on the ground pressure also
// reduces the fraction of loose crystals that can mirror the sun.
inline float3 snow_flash (const float2& phase,
                          float footprint,
                          const float2& dx,
                          const float2& dy,
                          float snow_share,
                          float packed,
                          float direct,
                          float overcast,
                          const float3& normal,
                          const float3& sun,
                          const float3& to_eye) {
  return snow_flash (phase,
                     footprint,
                     dx,
                     dy,
                     snow_share * (1.0f - 0.8f * packed),
                     direct,
                     overcast,
                     normal,
                     sun,
                     to_eye);
}

inline SnowResponse ground_snow_light (float cover,
                                       float packed,
                                       float press,
                                       const float3& shaded,
                                       const float3& sun,
                                       const float3& to_eye,
                                       float lambert,
                                       float direct,
                                       float overcast,
                                       float open) {
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 bare = 0.95f * lambert * direct * white;
  SnowResponse response = { white, bare };
  if (cover > 0.0f) {
    float facing = dot (shaded, sun);
    float lands = gpu_max (0.0f, facing) * direct;
    float3 wrap = { 0.09f, 0.15f, 0.27f };
    float3 bent = gpu_clamp ((facing + wrap) / (1.0f + wrap), 0.0f, 1.0f);
    float past = gpu_sqrt (direct);
    float3 soaked =
      bent *
      float3 { direct, mix (direct, past, 0.22f), mix (direct, past, 0.48f) };
    float toward = gpu_max (0.0f, -dot (to_eye, sun));
    float onward = 0.90f + 1.55f * toward * toward * toward * toward *
                             (1.0f - 0.6f * packed);
    float lip = gpu_smoothstep (0.004f, 0.041f, press);
    float berm = lip * 0.16f * direct;
    float3 arrives = 1.16f * onward *
                       (lands * float3 { 0.50f, 0.44f, 0.36f } +
                        soaked * float3 { 0.50f, 0.56f, 0.64f }) +
                     berm;
    float3 bounced =
      white / (white - float3 { 0.68f, 0.80f, 0.91f } * (1.0f - open));
    float side = 1.0f + 0.40f * (1.0f - 0.8f * overcast) *
                          dot (swizzle (shaded, 0, 2), swizzle (sun, 0, 2));
    float3 cut_fill = white + lip * float3 { 0.18f, 0.20f, 0.22f } +
                      packed * float3 { -0.24f, -0.16f, -0.06f };
    response =
      SnowResponse { mix (white, 1.16f * side * bounced * cut_fill, cover),
                     mix (bare, arrives, cover) };
  }
  return response;
}

inline float spindrift (const float2& xz,
                        float footprint,
                        float time,
                        float gust,
                        const float3& to_eye) {
  float veil = gust * 0.38f *
               gpu_min (1.0f, 0.11f / (0.06f + gpu_max (0.0f, to_eye.y))) *
               (1.0f - gpu_smoothstep (0.25f, 0.95f, footprint));
  float blown = 0.0f;
  if (veil > 0.012f) {
    float2 q = windward (xz);
    float gone = 6.4f * time;
    float along = q.x - 0.8f * gone;
    float gusts = gpu_sin (0.041f * along + 0.9f * gpu_sin (0.033f * q.y)) *
                  gpu_sin (0.0173f * along + 0.029f * q.y);
    float bend = 0.75f * gpu_sin (0.31f * (q.x - gone) + 0.17f * q.y) +
                 0.30f * gpu_sin (0.83f * (q.x - gone) - 0.39f * q.y);
    float3 wave = wind_wave (
      float2 { 0.14f * (q.x - gone), 1.30f * (q.y + bend) }, 0xffffffffu);
    float lanes =
      wave.x + 0.24f * gpu_sin (9.0f * wave.x + 5.1f * (q.y + bend));
    blown = veil * gpu_smoothstep (-0.05f, 0.62f, lanes) *
            (0.25f + 0.75f * gpu_smoothstep (-0.28f, 0.36f, gusts));
  }
  return blown;
}
