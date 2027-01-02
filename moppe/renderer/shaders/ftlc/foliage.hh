#pragma once

#include "enclosed.hh"

// Use the RMS footprint so rotating the spray does not change its mip.
// Each of the six living species has a row of 256-texel tiles.
inline float spray_mip (const float2& dx, const float2& dy) {
  float area = 0.5f * (dot (dx, dx) + dot (dy, dy));
  float side = 6.0f * 256.0f;
  float texels2 = gpu_max (1.0f, area * side * side);
  return gpu_clamp (0.7213475f * gpu_log (texels2) - 0.30f, 0.0f, 5.0f);
}

// Crown normals bulge. Use the actual face of the spray for snow cover,
// recovering its slopes from clip coordinates even far out on the map.
inline float bough_face (const Uniform<Frame, 0>& frame,
                         const float4& dx,
                         const float4& dy,
                         const float3& to_eye) {
  float3 right = rgb (frame.value.view_right);
  float3 up = rgb (frame.value.view_up);
  float3 forward = rgb (frame.value.view_forward);
  float3 face = cross (right * dx.x + up * dx.y + forward * dx.w,
                       right * dy.x + up * dy.y + forward * dy.w);
  float tilt = face.y / gpu_max (1.0e-12f, gpu_sqrt (dot (face, face)));
  return dot (face, to_eye) < 0.0f ? -tilt : tilt;
}

inline float foliage_ruska_shift (const float3& world, const float4& relief) {
  float rise = (world.y - relief.x) / gpu_max (relief.y, 1.0f);
  return 0.18f * gpu_smoothstep (0.44f, 0.68f, rise);
}

// Move the snow line through the clumps. Higher boughs keep their load
// between snowfalls, especially on the side facing the sky.
inline float crown_frost (float winter,
                          float fresh,
                          const float3& world,
                          const float3& normal,
                          float ao,
                          const float4& relief,
                          float face) {
  float rise = (world.y - relief.x) / gpu_max (relief.y, 1.0f);
  float rime = 0.45f * gpu_smoothstep (0.68f, 0.86f, rise) *
               gpu_smoothstep (0.34f, 0.82f, normal.y) *
               gpu_smoothstep (0.55f, 0.92f, ao);
  float held = gpu_max (fresh, gpu_smoothstep (0.20f, 0.57f, rise));
  float load = 0.0f;
  if (winter * held > 0.0f) {
    float2 at = swizzle (world, 0, 2) + world.y * float2 { 0.61f, 0.83f };
    float heap = gpu_sin (4.1f * at.x) * gpu_sin (3.7f * at.y);
    float twig = gpu_sin (dot (at, float2 { 13.7f, 17.9f }));
    float level = mix (-0.84f, 0.12f, held) + mix (normal.y, face, 0.44f) +
                  0.20f * heap + 0.09f * twig + 0.30f * (ao - 0.6f);
    load = 0.95f * held * gpu_smoothstep (-0.04f, 0.30f, level);
  }
  return mix (rime, load, winter);
}

inline float3 winter_crown (const float3& surface, float frost, float winter) {
  float3 tint =
    mix (float3 { 1.0f, 1.0f, 1.0f }, float3 { 0.84f, 0.65f, 0.89f }, winter);
  return mix (surface * tint, srgb (0.93f, 0.96f, 0.99f), frost);
}

// Remove the green cast from snow in the shade of the needles.
inline float3 snow_skylight (const float3& fill, float cover) {
  float3 light = fill;
  if (cover > 0.0f) {
    float level = dot (fill, float3 { 0.2126f, 0.7152f, 0.0722f });
    float green = gpu_min (fill.y, 0.5f * (fill.x + fill.z));
    float3 snow = mix (float3 { fill.x, green, fill.z },
                       level * float3 { 0.78f, 0.98f, 1.52f },
                       0.38f);
    light = mix (fill, snow, cover);
  }
  return light;
}

// Waxy sheen and transmitted light, with warm rims at low sun and a
// cool sky rim in silhouette. Only nearby leaves resolve individual tips.
inline float3 foliage_accent (const float3& surface,
                              const float3& sun_light,
                              const float3& ambient,
                              const float3& light,
                              const float3& to_eye,
                              const float3& n,
                              float visibility,
                              float ao,
                              float foliage,
                              float frost,
                              float near_fade) {
  float3 halfway = normalize (light + to_eye);
  float daylight = gpu_smoothstep (-0.04f, 0.16f, light.y);
  float golden = daylight * (1.0f - gpu_smoothstep (0.12f, 0.48f, light.y));
  float grazing =
    gpu_pow (gpu_clamp (1.0f - gpu_abs (dot (n, to_eye)), 0.0f, 1.0f), 2.6f);
  float up = gpu_smoothstep (-0.10f, 0.65f, n.y);
  float3 sheen =
    sun_light * (foliage * visibility * ao * (1.0f - 0.5f * frost) *
                 (0.04f + 0.05f * near_fade) *
                 gpu_pow (gpu_clamp (dot (n, halfway), 0.0f, 1.0f), 18.0f));
  float back = gpu_clamp (dot (-to_eye, light), 0.0f, 1.0f);
  float wrap = gpu_clamp ((dot (-n, light) + 0.35f) / 1.35f, 0.0f, 1.0f);
  float facing =
    mix (1.0f, 0.16f + 1.62f * gpu_abs (dot (n, light)), near_fade);
  float peak = gpu_max (0.02f, gpu_max (surface.x, surface.y));
  float3 deep = mix (float3 { 1.0f, 1.0f, 1.0f },
                     0.30f + 1.25f * (surface / peak),
                     0.62f * near_fade);
  float3 tint = mix (
    float3 { 1.18f, 1.08f, 0.68f }, float3 { 1.42f, 0.90f, 0.42f }, golden);
  float3 glow = surface * tint * deep * sun_light *
                (facing * foliage * visibility * ao * (1.0f - 0.65f * frost) *
                 ((0.58f + 0.44f * golden) * gpu_pow (back, 2.8f) +
                  (0.14f + 0.18f * golden) * wrap));
  float3 sun_rim = surface * float3 { 1.28f, 0.88f, 0.44f } * sun_light *
                   (foliage * visibility * ao * (0.22f + 0.38f * golden) *
                    grazing * gpu_smoothstep (0.02f, 0.65f, n.y));
  float tips = near_fade * gpu_smoothstep (0.69f, 1.0f, back) *
               gpu_smoothstep (0.30f, 0.87f, foliage) * (1.0f - frost);
  float3 warmed = mix (
    surface, gpu_sqrt (surface) * float3 { 1.0f, 0.67f, 0.33f }, 0.69f * tips);
  float3 scatter = warmed * sun_light * float3 { 1.14f, 0.96f, 0.69f } *
                   ((0.081f + near_fade * 0.12f + 0.77f * tips) * foliage *
                    daylight * (1.0f - visibility) * ao * (0.52f + up * 0.48f));
  float3 sky_rim =
    surface * ambient * float3 { 0.75f, 0.92f, 1.22f } *
    (foliage * ao *
     (grazing * 0.26f * up + near_fade * (1.0f - visibility) * 0.88f));
  return sheen + glow + sun_rim + scatter + sky_rim;
}
