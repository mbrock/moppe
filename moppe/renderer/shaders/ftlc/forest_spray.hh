#pragma once

#include "foliage.hh"
#include "forest_surface.hh"

ForestOut FOREST_FRAGMENT (float3 world,
                           float3 surface_normal,
                           float3 albedo,
                           float2 bark,
                           float crown_height,
                           Flat<float3> kind,
                           float4 here,
                           float4 then,
                           float3 local_pos,
                           FragCoord pixel,
                           Uniform<Frame, 0> frame,
                           Storage<float, 10> cloud_shade,
                           Storage<float4, 11> light_data,
                           Texture2D<22> foliage_atlas,
                           Texture2D<23> foliage_normal,
                           Depth2D<24> shadow_map,
                           Texture2D<25> closure,
                           Texture2D<26> sky_gi,
                           Texture2D<27> horizon_a,
                           Texture2D<28> horizon_b,
                           Sampler<48> linear_clamp,
                           Sampler<49> linear_repeat,
                           Sampler<51> shadow_compare) {
  float species = kind.value.y;
  float spruce = species > 0.5f && species < 1.5f ? 1.0f : 0.0f;
  float3 to_eye = rgb (frame.value.camera_position) - world;
  float distance = gpu_max (gpu_sqrt (dot (to_eye, to_eye)), 0.001f);

  // Take both sets of derivatives before discarding. Nearby spruce
  // needles keep a finer mip; only surviving pixels read the normal map.
  float4 dx = gpu_ddx (here);
  float4 dy = gpu_ddy (here);
  float mip = spray_mip (gpu_ddx (bark), gpu_ddy (bark));
  float lod = gpu_max (0.0f,
                       mip - 0.55f * spruce *
                               (1.0f - gpu_smoothstep (9.0f, 26.0f, distance)));
  float fade = kind.value.z;
  float keep = gpu_smoothstep (0.55f, 2.1f, distance);
  float dither =
    plant_ign (gpu_floor (swizzle (pixel.value, 0, 1)), frame.value.temporal);
  float4 card = gpu_sample_level (foliage_atlas, linear_clamp, bark, lod);
  gpu_discard_if (keep < dither || dither < branch_cutaway (here, frame) ||
                  (fade > 0.001f && dither >= fade) || card.w < 0.42f);

  float4 normal = gpu_sample_level (foliage_normal, linear_clamp, bark, lod);
  float3 macro = normalize (surface_normal);
  float near_fade = 1.0f - gpu_smoothstep (32.0f, 145.0f, distance);
  float ao =
    crown_height * mix (1.0f, normal.z, (0.72f - spruce * 0.20f) * near_fade);
  float3 bump = { 0.0f, 0.0f, 0.0f };
  if (near_fade > 0.01f) {
    float3 axis = gpu_abs (macro.y) < 0.94f ? float3 { 0.0f, 1.0f, 0.0f }
                                            : float3 { 1.0f, 0.0f, 0.0f };
    float3 tangent = normalize (cross (axis, macro));
    float3 bitangent = cross (macro, tangent);
    float2 tilt = (swizzle (normal, 0, 1) - 0.5f) * 2.0f;
    bump = (tangent * tilt.x + bitangent * tilt.y) * (0.92f * near_fade);
  }
  float3 n = normalize (macro + bump);
  float twig_mask = card.z * (1.0f - gpu_smoothstep (14.0f, 88.0f, distance));
  float hue = card.y;
  float3 leaf_tint = species > 0.5f
                       ? (spruce > 0.5f ? mix (float3 { 1.10f, 0.88f, 1.02f },
                                               float3 { 1.98f, 1.42f, 0.84f },
                                               hue)
                                        : mix (float3 { 0.66f, 0.76f, 1.05f },
                                               float3 { 1.76f, 1.37f, 0.73f },
                                               hue))
                       : mix (float3 { 0.79f, 1.18f, 0.86f },
                              float3 { 1.30f, 0.71f, 0.44f },
                              hue);
  float blade_shade =
    mix (1.0f, 0.15f + 0.13f * spruce + 1.14f * card.x, near_fade);
  float3 twig = species > 1.5f  ? srgb (0.46f, 0.28f, 0.17f)
                : spruce > 0.5f ? srgb (0.21f, 0.19f, 0.14f)
                                : srgb (0.22f, 0.19f, 0.16f);
  float petal = kind.value.x > 3.5f ? gpu_smoothstep (0.53f, 0.74f, hue) : 0.0f;
  float3 blossom = mix (float3 { 1.0f, 0.54f, 0.64f },
                        float3 { 1.0f, 0.97f, 0.90f },
                        gpu_smoothstep (0.74f, 0.88f, hue));
  float3 blade = mix (albedo * leaf_tint * blade_shade,
                      mix (blossom,
                           float3 { 0.96f, 0.57f, 0.09f },
                           gpu_smoothstep (0.91f, 0.99f, hue)),
                      petal);
  float3 surface = mix (blade, twig * (0.62f + 0.48f * card.x), twig_mask);
  float leaf_trans = normal.w * (1.0f - twig_mask);

  float cascade = forest_sun (
    frame, shadow_map, shadow_compare, cloud_shade, world, distance, 1.5f);
  SurfaceLight gi = surface_light (frame,
                                   world,
                                   n,
                                   cascade,
                                   0.045f,
                                   ao * 0.85f,
                                   closure,
                                   sky_gi,
                                   horizon_a,
                                   horizon_b,
                                   linear_repeat);
  float3 light = rgb (frame.value.sun_direction);
  float sun = gpu_clamp ((dot (n, light) + 0.32f) / 1.32f, 0.0f, 1.0f) *
              mix (0.56f, 1.0f, ao);
  float occlusion = mix (0.38f * frame.value.near_canopy.w, 1.0f, ao);
  float3 sun_light = rgb (frame.value.sun_diffuse);
  float winter = frame.value.ambient.w;
  float frost = crown_frost (winter,
                             frame.value.sun_diffuse.w,
                             world,
                             n,
                             ao,
                             frame.value.relief,
                             bough_face (frame, dx, dy, to_eye));
  float3 base = winter_crown (surface, frost, winter);
  float visibility = mix (0.05f, 1.0f, gi.direct);
  float3 shaded =
    base * (sun_light * (sun * visibility * (0.98f + 0.32f * frost)) +
            occlusion * snow_skylight (gi.indirect, frost) +
            lamp_light (frame, light_data, world, n));
  float3 accent = foliage_accent (base,
                                  sun_light,
                                  rgb (frame.value.ambient),
                                  light,
                                  to_eye / distance,
                                  n,
                                  visibility,
                                  ao,
                                  leaf_trans,
                                  frost,
                                  near_fade);
  return forest_output (
    frame, world, here, then, shaded + accent, base, n, 0.79f);
}
