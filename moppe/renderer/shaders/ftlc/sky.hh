#pragma once

#include "sky_clouds.hh"
#include "sky_night.hh"

// Above the deck the upper sky darkens, leaving a cyan limb. The stars
// rotate about the pole and become visible even during the day.
inline float3 sky_background (const Uniform<Frame, 0>& frame,
                              const SkyLight& sky,
                              const float3& ray,
                              float space) {
  float rise = ray.y;
  float limb = gpu_pow (gpu_max (1.0f - gpu_abs (rise), 0.0f), 14.0f);
  float3 vacuum = srgb (0.0015f, 0.0030f, 0.010f) +
                  srgb (0.16f, 0.56f, 1.02f) * limb * sky.daylight * 1.35f;
  float3 air = mix (sky_atmosphere (ray, sky.sun),
                    vacuum,
                    space * gpu_smoothstep (-0.03f, 0.22f, rise));
  float daylight =
    sky.daylight *
    (1.0f - space * 0.99f * gpu_smoothstep (-0.01f, 0.14f, rise));
  float boost = 1.0f + space * 0.95f * gpu_smoothstep (0.02f, 0.18f, rise);
  float angle = frame.value.sky_sun.w;
  float3 pole = normalize (rgb (frame.value.sky_pole));
  float3 stars_at = turned (ray, pole, angle);
  float3 aurora = { 0.0f, 0.0f, 0.0f };
  // The solar clock turns 15 degrees per hour from noon. Only 19:00–20:00.
  if (frame.value.ambient.w > 0.5f && angle >= 1.8325956f &&
      angle < 2.0943951f && sky.daylight < 0.30f && rise > 0.035f) {
    aurora = northern_lights (ray, sky.time) *
             (1.0f - gpu_smoothstep (0.0f, 0.30f, sky.daylight)) *
             (1.0f - space);
  }
  float3 night = night_sky (
    ray, stars_at, sky.sun, sky.moon, sky.moonlight, daylight, sky.time);
  float3 grey = sky.fog * (0.74f + 0.28f * gpu_clamp (rise, 0.0f, 1.0f));
  return mix (air + aurora + night * boost,
              grey,
              sky.overcast * 0.82f * (1.0f - space * 0.95f));
}

// Two drifting layers of ice crystals on the 8.5 km shell.
inline float3 cirrus_veil (const float3& background,
                           const SkyLight& sky,
                           const float3& eye_km,
                           const float3& ray,
                           float space,
                           float toward,
                           const Texture2D<17>& weather,
                           const Sampler<49>& repeat) {
  float t = shell_hit_km (eye_km.y, gpu_max (ray.y, 0.015f), 8.5f);
  float2 xz = swizzle (eye_km, 0, 2) + swizzle (ray, 0, 2) * gpu_min (t, 95.0f);
  float2 uv1 = xz * (1.0f / 34.0f) + sky.time * float2 { 0.001f, 0.0004f };
  float2 uv2 = xz * (1.0f / 16.0f) + sky.time * float2 { 0.0022f, 0.00065f };
  float a = gpu_sample_level (weather, repeat, uv1, 0.0f).z;
  float b = gpu_sample_level (weather, repeat, uv2, 0.0f).z;
  float density = gpu_smoothstep (0.395f, 0.764f, 0.68f * a + 0.32f * b) *
                  gpu_smoothstep (0.02f, 0.22f, ray.y) * (1.0f - space) *
                  (1.0f - 0.85f * sky.overcast) *
                  (0.25f + 0.22f * sky.cloudiness);
  float warmth =
    0.55f * sky.golden + 0.45f * gpu_pow (toward, 3.0f) * sky.golden;
  float3 day = mix (srgb (0.96f, 0.98f, 1.04f),
                    srgb (1.0f, 0.68f, 0.44f),
                    gpu_clamp (warmth, 0.0f, 1.0f));
  float3 color = day * (1.10f + 0.75f * gpu_pow (toward, 4.0f) * sky.daylight) *
                 (0.06f + 0.94f * sky.daylight);
  return mix (background, color, density * 0.68f);
}

// Integrate the valley mist to infinity along the sky ray. Its colour
// and height falloff match the fog on the last visible terrain tiles.
inline float3 mist_sky_blend (const float3& color,
                              const float3& ray,
                              float eye_y,
                              const SkyLight& sky,
                              const float4& relief) {
  float land = gpu_max (relief.y, 1.0f);
  float y0 = relief.x + 0.03f * land;
  float scale = gpu_clamp (land * 0.145f, 38.0f, 95.0f);
  float hc = gpu_max ((eye_y - y0) / scale, 0.0f);
  float rise = gpu_max (ray.y, 0.0f);
  float path = scale / gpu_max (rise, 0.035f);
  float weather = relief.w * 0.0042f * path * gpu_exp (-gpu_min (hc, 24.0f)) *
                  (1.0f - gpu_smoothstep (0.04f, 0.34f, rise));
  float daylight = gpu_smoothstep (-0.04f, 0.16f, sky.sun.y);
  float dawn = 1.0f - 0.62f * gpu_smoothstep (0.14f, 0.45f, sky.sun.y);
  float vapor = 0.00024f * daylight * (0.42f + 0.95f * dawn) *
                (scale * 0.68f / gpu_max (rise, 0.035f)) *
                gpu_exp (-1.45f * gpu_min (hc, 16.0f)) *
                (1.0f - gpu_smoothstep (0.02f, 0.20f, rise));
  float mist_w = gpu_clamp (1.0f - gpu_exp (-weather), 0.0f, 0.94f);
  float vapor_w = gpu_clamp (1.0f - gpu_exp (-vapor), 0.0f, 0.36f);
  float total = gpu_clamp (gpu_max (mist_w, vapor_w), 0.0f, 0.94f);
  float3 mist = sky.fog;
  if (total > 0.004f) {
    float crest = gpu_smoothstep (0.0f, 0.14f, rise);
    mist = mist_inscatter (sky.fog, ray, sky.sun, crest);
  }
  return mix (color, mist, total);
}

#ifdef SKY_OVERLAY
using SkyOut = GuidedOut;
#else
using SkyOut = SceneOut;
#endif

SkyOut SKY_FRAGMENT (float2 ndc,
                     FragCoord pixel,
                     Uniform<Frame, 0> frame,
                     Texture2D<16> cloud_shape,
                     Texture2D<17> cloud_weather,
                     Sampler<48> linear_clamp,
                     Sampler<49> linear_repeat) {
  float3 ray = sky_ray (ndc, frame);
  float3 eye = rgb (frame.value.camera_position);
  float3 eye_km = eye * 0.001f;
  float space = gpu_smoothstep (1.25f, 3.55f, eye_km.y);
  SkyLight sky = sky_light (frame);
  float toward = gpu_max (dot (ray, sky.sun), 0.0f);
  float3 air = sky_background (frame, sky, ray, space);
  float3 veiled = cirrus_veil (
    air, sky, eye_km, ray, space, toward, cloud_weather, linear_repeat);

  // The disc and tight corona survive the loss of atmospheric glare in flight.
  float3 sun_color =
    mix (srgb (1.0f, 0.96f, 0.84f), srgb (1.0f, 0.56f, 0.26f), sky.golden);
  float glare = 1.0f - space * 0.88f;
  float solar = gpu_pow (toward, 2400.0f) * 8.5f +
                gpu_pow (toward, 140.0f) * (0.85f * (0.35f + 0.65f * glare)) +
                gpu_pow (toward, 14.0f) * (0.10f + 0.14f * sky.golden) *
                  sky.daylight * glare;
  float3 with_sun =
    veiled + sun_color * solar * (1.0f - 0.88f * sky.overcast * (1.0f - space));
  float3 horizon = warmed_fog (sky.fog, ray, sky.sun);
  float2 at = gpu_floor (swizzle (pixel.value, 0, 1));
  float4 cloud = cloud_layer (frame,
                              sky,
                              ray,
                              at,
                              68.0f,
                              cloud_shape,
                              cloud_weather,
                              linear_clamp,
                              linear_repeat);
  float through = 1.0f - cloud.w;
  float limb = ray.y + gpu_sqrt (0.000314f * gpu_max (0.0f, eye_km.y));
  float3 behind =
    mix (horizon, with_sun, gpu_smoothstep (-0.035f, 0.085f, limb));
  float3 clouded = behind * through + rgb (cloud);
  float halo = gpu_pow (toward, 12.0f) * 0.11f * sky.daylight * glare *
               (0.25f + 0.75f * through) * (1.0f - 0.75f * sky.overcast);
  float3 fogged =
    mix (clouded + sun_color * halo, horizon, sky_haze (ray.y, eye_km.y));
  float3 misted = mist_sky_blend (fogged, ray, eye.y, sky, frame.value.relief);

  // Reproject dense puffs with wind and camera travel. The distant stars
  // keep only the rotation of the view.
  float2 wind = cloud_wind (sky.time - frame.value.relief.z);
  float3 travel = eye - rgb (frame.value.previous_camera_position) +
                  1000.0f * float3 { wind.x, 0.0f, wind.y };
  float parallax = 0.001f * gpu_max (0.0f, ray.y) *
                   gpu_smoothstep (0.08f, 0.81f, cloud.w) *
                   (1.0f - gpu_smoothstep (0.65f, 1.45f, eye_km.y)) *
                   (1.0f / gpu_max (0.75f, 1.86f - eye_km.y));
  float3 previous = ray + travel * parallax;
  float2 motion =
    clip_uv (frame.value.previous_view_proj * rgba (previous, 0.0f)) -
    clip_uv (frame.value.view_proj * rgba (ray, 0.0f));
#ifdef SKY_OVERLAY
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { rgba (misted, 1.0f), motion, zero, zero };
#else
  return { rgba (misted, 1.0f), motion };
#endif
}
