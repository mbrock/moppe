#pragma once

#include "cloud_density.hh"
#include "enclosed.hh"
#include "wind.hh"

Screen SKY_VERTEX (unsigned index) {
  return ndc_screen (index);
}

// Match the jitter of the geometry in front of the sky.
inline float3 sky_ray (const float2& ndc, const Uniform<Frame, 0>& frame) {
  float2 looking = ndc - swizzle (frame.value.temporal, 2, 3);
  return normalize (rgb (frame.value.view_forward) +
                    rgb (frame.value.view_right) * looking.x +
                    rgb (frame.value.view_up) * looking.y);
}

inline float sky_haze (float rise, float eye_km) {
  return gpu_pow (1.0f - gpu_clamp (rise, 0.0f, 1.0f), 6.5f) *
         (1.0f - gpu_smoothstep (1.14f, 1.62f, eye_km));
}

// Intersect a curved shell from above or below, avoiding cancellation
// when the camera is near the shell. All distances are in kilometres.
inline float shell_hit_km (float eye, float rise, float height) {
  float dh = height - eye;
  float b = (6371.0f + eye) * rise;
  float q = dh * (2.0f * 6371.0f + height + eye);
  float d2 = b * b + q;
  float disc = gpu_sqrt (gpu_max (d2, 0.0f));
  float hit = 0.0f;
  if (dh >= 0.0f) {
    hit = b >= 0.0f ? gpu_max (q, 0.0f) / gpu_max (disc + b, 0.0001f)
                    : gpu_max (disc - b, 0.0f);
  } else if (b < 0.0f && d2 > 0.0f) {
    hit = -q / gpu_max (disc - b, 0.0001f);
  }
  return hit;
}

struct SkyLight {
  float3 sun, moon, fog;
  float moonlight, daylight, golden, cloud_golden, cloudiness, overcast, time;
  float2 wind;
};

inline SkyLight sky_light (const Uniform<Frame, 0>& frame) {
  float3 sun = normalize (rgb (frame.value.sky_sun));
  float daylight = gpu_smoothstep (-0.08f, 0.18f, sun.y);
  // Cloud radiance already fades with daylight. Keep its dawn colour warm.
  float cloud_golden = 1.0f - gpu_smoothstep (0.06f, 0.36f, sun.y);
  float cloudiness = frame.value.sun_direction.w;
  float time = frame.value.camera_position.w;
  return { sun,
           normalize (rgb (frame.value.sky_moon)),
           rgb (frame.value.fog_color),
           frame.value.sky_moon.w,
           daylight,
           daylight * cloud_golden,
           cloud_golden,
           cloudiness,
           gpu_smoothstep (0.72f, 0.98f, cloudiness),
           time,
           cloud_wind (time) };
}

inline float cloud_hg (float mu, float g) {
  float g2 = g * g;
  float denom = gpu_max (1.0f + g2 - 2.0f * g * mu, 0.001f);
  return (1.0f - g2) / (12.5663706f * gpu_pow (denom, 1.5f));
}

inline float3 cloud_step_radiance (const SkyLight& sky,
                                   const float3& p,
                                   float height,
                                   const float4& weather,
                                   const float3& light,
                                   float phase,
                                   const Texture2D<16>& shape,
                                   const Texture2D<17>& banks,
                                   const Sampler<48>& linear,
                                   const Sampler<49>& repeat) {
  // Three exponentially spaced samples toward the sun or moon.
  float tau = 0.0f;
  for (unsigned i = 0u; i < 3u; ++i) {
    float step = i == 0u ? 0.083f : (i == 1u ? 0.345f : 0.935f);
    float3 q = p + light * step;
    float h = gpu_clamp (height + 0.5f * light.y * step, 0.0f, 1.0f);
    float2 uv = swizzle (q, 0, 2) * 0.0625f + sky.wind * 0.0625f;
    float4 w = gpu_sample_level (banks, repeat, uv, 0.0f);
    float d = cloud_density (swizzle (q, 0, 2) + sky.wind,
                             h,
                             w,
                             sky.cloudiness,
                             sky.time,
                             0.0f,
                             false,
                             shape,
                             linear);
    tau += d * (i == 0u ? 0.245f : (i == 1u ? 0.525f : 1.12f));
  }
  // Multiple scattering and Beer-Powder darkening of the cloud edges.
  float attenuation = -tau * mix (10.80f, 3.75f, sky.overcast);
  float direct = gpu_exp (attenuation) +
                 0.45f * gpu_exp (attenuation * 0.285f) +
                 0.166f * gpu_exp (attenuation * 0.068f);
  float powder = mix (1.0f, 1.0f - gpu_exp (-3.2f * tau), 0.18f);
  float scatter = direct * powder * (0.295f + gpu_min (1.06f, 1.51f * phase));
  float golden = sky.cloud_golden;
  float sunset = golden * golden;
  float3 sun_day =
    mix (srgb (1.0f, 0.965f, 0.895f) * 4.12f,
         srgb (1.0f, 0.52f, 0.24f) * 3.55f,
         gpu_clamp (0.55f * golden + 0.45f * sunset, 0.0f, 1.0f));
  float3 sun = mix (sun_day, sky.fog * 1.50f, 0.68f * sky.overcast);

  // Storm and sunset colours differ on crowns and bellies.
  float3 top =
    mix (srgb (0.42f, 0.64f, 0.95f), srgb (0.50f, 0.40f, 0.66f), golden);
  float3 fair =
    mix (srgb (0.24f, 0.355f, 0.565f), srgb (0.46f, 0.26f, 0.28f), golden);
  float3 storm =
    sky.fog * (0.30f + 0.48f * gpu_smoothstep (0.20f, 0.85f, weather.w));
  float3 ambient = mix (mix (fair, storm, sky.overcast),
                        mix (top, sky.fog * 1.05f, sky.overcast),
                        gpu_smoothstep (0.04f, 0.78f, height));
  float belly = mix (mix (0.64f, 1.0f, gpu_smoothstep (0.0f, 0.50f, height)),
                     mix (0.42f, 1.0f, gpu_smoothstep (0.0f, 0.64f, height)),
                     sky.overcast);
  float3 day = sun * scatter + ambient * belly;
  float3 night = srgb (0.022f, 0.032f, 0.058f) * (0.60f + 0.60f * height) +
                 srgb (0.52f, 0.64f, 0.88f) * (sky.moonlight * scatter * 0.28f);
  return mix (night, day, sky.daylight);
}

// Rotate each 2x2 quad and visit all eight temporal strata.
inline float cloud_jitter (const float2& pixel, const float4& temporal) {
  float2 quad = pixel * 0.5f;
  float r = wind_hash (gpu_floor (quad));
  float2 axis =
    gpu_fract (r * 7.0f) < 0.5f ? float2 { 1.0f, 0.5f } : float2 { 0.5f, 1.0f };
  float lane = dot (gpu_fract (quad), axis);
  return gpu_fract (r + lane + 0.5f * temporal.z * temporal.x);
}

// The sky and flight draws march the same curved deck; in flight the
// first opaque surface limits how far the eye ray travels.
inline float4 cloud_layer (const Uniform<Frame, 0>& frame,
                           const SkyLight& sky,
                           const float3& ray,
                           const float2& pixel,
                           float limit,
                           const Texture2D<16>& shape,
                           const Texture2D<17>& banks,
                           const Sampler<48>& linear,
                           const Sampler<49>& repeat) {
  float3 eye = rgb (frame.value.camera_position) * 0.001f;
  float rise = ray.y;
  bool below = eye.y < 1.35f;
  bool above = eye.y > 3.35f;
  float inside = gpu_smoothstep (1.26f, 1.65f, eye.y) *
                 (1.0f - gpu_smoothstep (2.75f, 3.35f, eye.y));
  float base = shell_hit_km (eye.y, rise, 1.35f);
  float top = shell_hit_km (eye.y, rise, 3.35f);
  float enter = below ? base : (above ? top : 0.0f);
  bool descending = !below && rise < 0.0f && base > 0.0f;
  float edge = descending ? base : top;
  float end = enter + mix (44.0f, 17.0f, inside);
  float exit =
    above && top <= 0.0f ? 0.0f : gpu_min (edge, gpu_min (limit, end));
  float span = gpu_max (exit - enter, 0.0f);
  unsigned steps = span < 0.002f || enter >= 68.0f || sky.cloudiness <= 0.0f
                     ? 0u
                     : (span > 5.0f ? 28u : 22u);
  float inv = 1.0f / gpu_max (float (steps), 1.0f);
  float dt = span * inv;
  float bend =
    mix (0.53f * (1.0f - sky.overcast) * gpu_smoothstep (0.01f, 0.18f, rise),
         0.95f,
         inside * gpu_smoothstep (3.0f, 16.0f, span));
  float jitter = cloud_jitter (pixel, frame.value.temporal);
  float3 light = sky.daylight > 0.02f ? sky.sun : sky.moon;
  float mu = dot (ray, light);
  float phase = 0.64f * cloud_hg (mu, 0.78f) + 0.36f * cloud_hg (mu, -0.30f);
  float3 radiance = { 0.0f, 0.0f, 0.0f };
  float through = 1.0f;
  for (unsigned i = 0u; i < steps && through >= 0.015f; ++i) {
    float t0 = inv * float (i);
    float cell = dt * (1.0f + bend * (t0 + t0 + inv - 1.0f));
    float t = enter + span * t0 * (1.0f - bend * (1.0f - t0)) + jitter * cell;
    float3 p = eye + ray * t;
    float alt = p.y + t * t * (1.0f - rise * rise) * 0.00007848f;
    float h = gpu_clamp ((alt - 1.35f) / 2.0f, 0.0f, 1.0f);
    float2 uv = swizzle (p, 0, 2) * 0.0625f + sky.wind * 0.0625f;
    float4 w = gpu_sample_level (banks, repeat, uv, 0.0f);
    float density = cloud_density (swizzle (p, 0, 2) + sky.wind,
                                   h,
                                   w,
                                   sky.cloudiness,
                                   sky.time,
                                   t,
                                   true,
                                   shape,
                                   linear);
    if (density > 0.004f) {
      float sigma = density * mix (12.60f, 3.45f, sky.overcast);
      float transmittance = gpu_exp (-sigma * cell);
      float3 step = cloud_step_radiance (
        sky, p, h, w, light, phase, shape, banks, linear, repeat);
      radiance = radiance + step * (1.0f - transmittance) * through;
      through = through * transmittance;
    }
  }
  // Fade distant grazing rays into the same air as the sky horizon.
  float coverage = 1.0f - through;
  float distance = gpu_min (enter + 0.35f * gpu_min (span, 18.0f), 60.0f);
  float aerial = gpu_exp (-gpu_pow (distance / 44.0f, 1.5f));
  float3 fog = warmed_fog (sky.fog, ray, sky.sun);
  float3 color = mix (fog * coverage, radiance, aerial);
  float fade = (1.0f - gpu_smoothstep (35.0f, 68.0f, enter)) *
               mix (gpu_smoothstep (-0.01f, 0.030f, rise),
                    1.0f,
                    gpu_smoothstep (1.24f, 1.55f, eye.y));
  return rgba (color, coverage) * fade;
}
