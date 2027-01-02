#pragma once

#include "grass_vertex.hh"
#include "plant_light.hh"

struct FlowerVertex {
  float4 position;
  float3 to_fragment, surface_normal, albedo;
  float4 part_ao, here, then;
  Flat<float> coverage;
};

// The seven visible crown slices have larger instance budgets. The last
// five shadow slices use the ordinary budget again (see shrub_shadow.cc).
unsigned botanical_base (unsigned slice) {
  unsigned crowns = slice < 32u ? 0u : (slice < 39u ? slice - 32u : 7u);
  return (slice - crowns) * 8192u + crowns * 32768u;
}

unsigned shrub_form (unsigned slice) {
  unsigned crown = slice >= 39u ? slice - 5u : slice;
  return slice >= 32u ? crown - 32u + 16u
                      : (slice >= 23u && slice < 30u ? slice - 7u : slice);
}

float3 shrub_stretch (bool juniper, bool thorn, float hue) {
  float3 spire =
    mix (float3 { 1.28f, 0.52f, 1.14f }, float3 { 0.68f, 1.61f, 0.63f }, hue);
  float3 cane = { 0.83f + 0.36f * hue,
                  1.0f,
                  0.79f + 0.42f * gpu_fract (5.7f * hue) };
  return juniper ? spire : (thorn ? cane : float3 { 1.0f, 1.0f, 1.0f });
}

float shoot_tilt (float packed) {
  return gpu_floor (packed / 32768.0f) / 255.0f - 1.0f;
}

float3 shoot_sway (const float3& root, float flex, float packed) {
  float wind = 512.0f * gpu_fract (packed / 32768.0f);
  float surge = gpu_floor (wind) * 0.002f;
  float eddy = (64.0f * gpu_fract (wind) - 31.0f) * 0.004f;
  return blade_sway_gust (root, 0.33f * flex, 0.11f * flex, surge, eddy);
}

float3 pad_bob (float seed, float time) {
  float motion = seed * 6.2831853f + time * 1.23f;
  return { 0.008f * gpu_sin (motion),
           0.0013f * gpu_cos (1.74f * motion),
           0.006f * gpu_cos (motion) };
}

float3 flower_pigment (const float3& color,
                       float part,
                       float hue,
                       bool leaf,
                       bool thorn,
                       bool juniper) {
  float3 tint =
    part > 3.5f ? mix (float3 { 0.86f, 0.94f, 0.94f },
                       float3 { 1.16f, 1.04f, 0.80f },
                       hue)
    : part > 1.5f
      ? float3 { 0.94f + 0.12f * hue,
                 0.95f + 0.10f * gpu_fract (hue * 3.7f),
                 0.93f + 0.14f * gpu_fract (hue * 5.3f) }
      : float3 { 0.92f + 0.16f * hue, 1.0f, 0.92f + 0.14f * (1.0f - hue) };
  bool rust = leaf && color.x > color.y;
  float turning = leaf && !juniper
                    ? gpu_smoothstep (0.48f, 0.88f, gpu_fract (hue * 4.31f))
                    : 0.0f;
  return thorn && leaf ? mix (float3 { 0.90f, 1.0f, 1.02f },
                              float3 { 1.22f, 1.01f, 0.56f },
                              gpu_smoothstep (0.65f, 0.93f, hue))
         : rust        ? mix (float3 { 0.72f, 1.63f, 1.12f },
                       float3 { 1.06f, 0.80f, 0.88f },
                       gpu_smoothstep (0.25f, 0.84f, hue))
                       : tint * mix (float3 { 1.0f, 1.0f, 1.0f },
                              float3 { 1.42f, 1.10f, 0.62f },
                              turning);
}

FlowerVertex FLOWER_VERTEX (unsigned index,
                            unsigned instance,
                            Uniform<Frame, 0> frame,
                            Uniform<Grass, 1> grass,
                            Storage<float4, 2> instances,
                            Uniform<Draw, 3> draw,
                            Storage<float4, 5> meshes) {
  unsigned slice = unsigned (draw.value.class_.x + 0.5f);
  unsigned limit = slice >= 32u && slice < 39u ? 32768u : 8192u;
  unsigned safe = instance < limit ? instance : limit - 1u;
  unsigned first = (botanical_base (slice) + safe) * 2u;
  float4 pose = gpu_load (instances, first);
  float4 motion = gpu_load (instances, first + 1u);
  float3 root = rgb (pose);
  // A signed zero would lose which side of the coverage mask to keep.
  float packet = motion.w;
  float code = gpu_floor (gpu_abs (packet) / 8192.0f);
  float hue = code < 1.0f ? packet : gpu_abs (packet) / 8192.0f - code;
  float share = code < 1.0f ? 1.0f
                            : (packet < 0.0f ? -1.0f : 1.0f) *
                                gpu_max (0.000001f, (code - 1.0f) / 1023.0f);

  float4 vertex = gpu_load (meshes, index * 3u);
  float4 normal = gpu_load (meshes, index * 3u + 1u);
  float4 detail = gpu_load (meshes, index * 3u + 2u);
  bool fallen = slice == 30u || slice == 31u;
  unsigned form = shrub_form (slice);
  bool thorn = form == 19u;
  bool juniper = form == 20u;
  float3 stretch =
    fallen ? float3 { 0.78f + 0.58f * hue, 1.0f, hue < 0.5f ? -0.78f : 1.0f }
           : shrub_stretch (juniper, thorn, hue);
  float3 p = rgb (vertex) * pose.w * stretch;
  float3 n = rgb (normal) / stretch;
  float part = vertex.w;
  bool pad = part > 3.5f && part < 4.5f;
  bool floating = draw.value.class_.y > 0.5f;
  bool leaf = part > 6.5f && part < 7.5f;
  // Shrub leaves spend the low 14 bits of the flex word on local UVs.
  float lane = detail.w;
  float row = gpu_floor (lane / 128.0f);
  float high = gpu_floor (row / 128.0f);
  float flex = floating || fallen ? 0.0f : (leaf ? high / 1023.0f : lane);
  float2 local = leaf ? float2 { (lane - 128.0f * row - 63.0f) / 63.0f,
                                 (row - 128.0f * high) / 127.0f }
                      : float2 { pad ? lane : 0.0f, hue };

  float cy = gpu_cos (motion.x);
  float sy = gpu_sin (motion.x);
  float rx = p.x * cy - p.z * sy;
  float rz = p.x * sy + p.z * cy;
  float nx = n.x * cy - n.z * sy;
  float nz = n.x * sy + n.z * cy;
  float3 shear = { shoot_tilt (motion.y) * 0.28f + (hue - 0.5f) * 0.16f,
                   0.0f,
                   shoot_tilt (motion.z) * 0.28f +
                     (gpu_fract (hue * 7.13f) - 0.5f) * 0.16f };
  // Deadwood and litter use the wind lanes for the ground plane instead.
  float along = dot (float2 { rx, rz }, swizzle (motion, 1, 2));
  float3 offset = fallen ? float3 { rx, p.y + along, rz }
                         : float3 { rx, p.y, rz } + shear * p.y;
  float4 interaction = grass.value.interaction;
  float2 delta = swizzle (root, 0, 2) - swizzle (interaction, 0, 2);
  float dist = gpu_sqrt (dot (delta, delta));
  float radius = interaction.w;
  float push = mover_response (radius, dist) * flex;
  float2 away = delta / gpu_max (dist, 0.08f);
  float separation = floating && radius > 0.0f
                       ? 0.42f * (1.0f - gpu_smoothstep (0.0f, radius, dist))
                       : 0.0f;
  float3 parted = offset + float3 { away.x * (0.34f * push + separation),
                                    -0.45f * p.y * push,
                                    away.y * (0.34f * push + separation) };
  float3 now = parted + (floating ? pad_bob (hue, frame.value.camera_position.w)
                                  : shoot_sway (root, flex, motion.y));
  float3 before = parted + (floating ? pad_bob (hue, frame.value.relief.z)
                                     : shoot_sway (root, flex, motion.z));
  float3 current = (root - rgb (frame.value.camera_position)) + now;
  float3 previous =
    (root - rgb (frame.value.previous_camera_position)) + before;
  // Apply the inverse transpose of the shear after rotating the normal.
  float2 slope = fallen ? swizzle (motion, 1, 2) : float2 { 0.0f, 0.0f };
  float ny =
    fallen ? n.y : n.y - dot (float2 { nx, nz }, swizzle (shear, 0, 2));
  float3 world =
    normalize (float3 { nx, ny, nz } - n.y * float3 { slope.x, 0.0f, slope.y });
  float3 pigment =
    flower_pigment (rgb (detail), part, hue, leaf, thorn, juniper);
  bool spent = thorn && leaf && hue > 0.93f;
  bool male = thorn && part > 7.5f && gpu_fract (hue * 7.13f) < 0.16f;
  float tag = juniper && leaf ? 10.0f : (thorn && leaf ? 7.25f : part);
  float4 here = frame.value.view_proj * rgba (current, 1.0f);
  return { spent || male ? float4 { 0.0f, 0.0f, -1.0f, 1.0f }
                         : forest_clip (here, frame.value.temporal),
           current,
           world,
           gpu_pow (rgb (detail) * pigment, 2.2f),
           { tag, normal.w, local.x, local.y },
           here,
           frame.value.previous_view_proj * rgba (previous, 1.0f),
           { share } };
}

// Two rows of teeth close up before they are finer than a pixel.
inline float leaf_margin (float v, float distance2) {
  float round_v = gpu_pow (gpu_clamp (v, 0.0f, 1.0f), 0.72f);
  float blade =
    0.97f * gpu_pow (gpu_max (0.0001f, gpu_sin (3.14159265f * round_v)), 0.62f);
  float coarse = 1.0f - gpu_fract (8.0f * v - 0.2f);
  float small = 1.0f - gpu_fract (24.0f * v);
  float near = 1.0f - gpu_smoothstep (6.0f, 42.0f, distance2);
  return blade - near * (0.10f * coarse + 0.05f * small) -
         (1.0f - near) * 0.07f;
}

#ifdef FLOWER_GUIDES
using FlowerOut = GuidedOut;
#else
using FlowerOut = SceneOut;
#endif

FlowerOut FLOWER_FRAGMENT (float3 to_fragment,
                           float3 surface_normal,
                           float3 albedo,
                           float4 part_ao,
                           float4 here,
                           float4 then,
                           Flat<float> coverage,
                           FragCoord pixel,
                           Uniform<Frame, 0> frame,
                           Uniform<Grass, 1> grass,
                           Storage<float, 10> cloud_shade,
                           Storage<float4, 11> light_data,
                           Depth2D<24> shadow_map,
                           Texture2D<25> closure,
                           Texture2D<29> sky_gi,
                           Texture2D<30> horizon_a,
                           Texture2D<31> horizon_b,
                           Sampler<49> linear_repeat,
                           Sampler<51> shadow_compare) {
  float rank =
    plant_ign (gpu_floor (swizzle (pixel.value, 0, 1)), frame.value.temporal);
  // Measure the needle spacing while the whole quad is still present.
  float axis = 26.0f * part_ao.w - 6.8f * gpu_abs (part_ao.z);
  float span = gpu_abs (gpu_ddx (axis)) + gpu_abs (gpu_ddy (axis));
  float part = part_ao.x;
  float distance2 = dot (to_fragment, to_fragment);
  gpu_discard_if ((coverage.value < 0.0f ? rank < gpu_abs (coverage.value)
                                         : rank >= coverage.value) ||
                  (part > 6.5f && part < 7.1f &&
                   gpu_abs (part_ao.z) > leaf_margin (part_ao.w, distance2)));

  float3 eye = rgb (frame.value.camera_position);
  float3 world = eye + to_fragment;
  float dist = gpu_max (gpu_sqrt (distance2), 0.001f);
  float3 view = to_fragment / dist;
  float3 to_eye = -view;
  float3 n0 = normalize (surface_normal);
  bool underside = dot (n0, view) > 0.0f;
  float3 n = underside ? -n0 : n0;
  float3 sun = rgb (frame.value.sun_direction);
  float ao = part_ao.y;
  bool petal = part > 1.5f && part < 2.5f;
  bool disc = part > 2.5f && part < 3.5f;
  bool pad = part > 3.5f && part < 4.5f;
  bool reed = part > 4.5f && part < 6.5f;
  bool leaf = part > 6.5f && part < 7.5f;
  bool fruit = part > 7.5f && part < 8.5f;
  bool needle = part > 9.5f;
  bool translucent = petal || reed || leaf || needle;

  float2 xz = swizzle (world, 0, 2);
  float disc_grain = 1.0f;
  if (disc) {
    float pixels = feature_pixels (0.00476f, grass.value.habitat.w, dist);
    disc_grain = mix (0.99f,
                      0.82f + 0.34f * value_noise (xz * 210.0f),
                      gpu_smoothstep (0.95f, 2.4f, pixels));
  }
  float3 pigment = albedo;
  if (pad) {
    // Raised veins and last summer's copper flecks on lily pads.
    float detail = 1.0f - gpu_smoothstep (1.5f, 6.0f, dist);
    float fleck = value_noise (xz * 112.0f);
    float bronze = gpu_smoothstep (0.60f, 0.91f, part_ao.w);
    float veins = 1.0f - gpu_smoothstep (0.0f, 0.12f, part_ao.z);
    float freckle = gpu_smoothstep (0.68f, 0.86f, fleck);
    float mottle = 0.92f + 0.16f * fleck + 0.22f * veins - 0.21f * freckle;
    float3 tint =
      mix (float3 { 1.0f, 1.0f, 1.0f }, float3 { 1.12f, 0.78f, 0.65f }, bronze);
    pigment = albedo * tint * mix (1.0f, mottle, detail);
  }
  if (leaf && dist < 7.0f) {
    // Side veins arch around the midrib in the leaf's own coordinates.
    float x = part_ao.z;
    float u = gpu_abs (x);
    float v = part_ao.w;
    float q = 6.8f * (v - u * (0.148f + u * 0.036f));
    float p = gpu_abs (gpu_fract (q + 0.5f) - 0.5f);
    float rib = 1.0f - gpu_smoothstep (0.016f, 0.091f, u);
    float lines = 1.0f - gpu_smoothstep (0.03f, 0.11f, p);
    float mottle = value_noise (float2 { x, v } * float2 { 6.0f, 24.0f });
    float vein = 0.51f * rib * (1.0f - v) + 0.24f * lines * (1.0f - u);
    float quilt =
      0.80f + 0.42f * gpu_smoothstep (0.02f, 0.44f, p) - 0.16f * u * u;
    float3 glow = { 0.93f + 0.23f * mottle,
                    0.82f + 0.27f * mottle,
                    0.75f + 0.36f * mottle };
    float detail = 1.0f - gpu_smoothstep (1.1f, 7.0f, dist);
    pigment =
      mix (albedo,
           albedo * glow * quilt + float3 { 0.47f, 0.44f, 0.156f } * vein,
           detail);
  }
  if (needle && span < 0.52f) {
    float stripe =
      1.0f - gpu_smoothstep (0.04f, 0.25f, gpu_abs (gpu_fract (axis) - 0.5f));
    float band =
      (stripe - 0.29f) * (1.0f - gpu_smoothstep (0.16f, 0.52f, span));
    pigment = pigment * (1.0f + float3 { 0.74f, 0.51f, 0.83f } * band);
  }
  bool silver = leaf && part > 7.125f && underside;
  float3 base =
    (silver ? mix (pigment, float3 { 0.61f, 0.67f, 0.60f }, 0.48f) : pigment) *
    disc_grain;

  PlantLight light = plant_light (
    frame, world, closure, sky_gi, horizon_a, horizon_b, linear_repeat);
  float2 shadow = plant_shadow (
    frame, shadow_map, shadow_compare, cloud_shade, to_fragment, world, 0.65f);
  float cast = shadow.x * light.horizon;
  float3 sky = plant_sky (frame, light, n, cast);
  float3 diffuse = rgb (frame.value.sun_diffuse);
  float3 specular = rgb (frame.value.sun_specular);
  float ndotl = translucent
                  ? gpu_clamp ((dot (n, sun) + 0.24f) / 1.24f, 0.0f, 1.0f)
                  : gpu_clamp (dot (n, sun), 0.0f, 1.0f);
  float3 scatter = { 0.0f, 0.0f, 0.0f };
  if (translucent) {
    float toward = gpu_clamp (dot (view, sun), 0.0f, 1.0f);
    float back = gpu_clamp ((dot (-n, sun) + 0.35f) / 1.35f, 0.0f, 1.0f);
    float thin = needle ? 0.19f : (leaf ? 0.45f : (reed ? 0.82f : 1.0f));
    scatter =
      gpu_sqrt (base) * diffuse *
      (cast * ao * thin * (0.58f * gpu_pow (toward, 2.4f) + 0.24f * back));
  }
  float3 half_v = normalize (sun + to_eye);
  float3 spec =
    petal
      ? specular * (cast * ao * 0.16f *
                    gpu_pow (gpu_clamp (dot (n, half_v), 0.0f, 1.0f), 28.0f))
      : float3 { 0.0f, 0.0f, 0.0f };
  float3 wax = { 0.0f, 0.0f, 0.0f };
  if (pad || leaf || fruit) {
    // Even in shade the wax reflects the local sky, not raw ambient light.
    float grazing = 1.0f - gpu_clamp (dot (n, to_eye), 0.0f, 1.0f);
    float flash = gpu_pow (gpu_max (0.0f, dot (n, half_v)), 86.0f);
    wax =
      sky * ao * (0.022f + 0.15f * grazing * grazing * grazing) +
      specular * cast * ao * (fruit ? 0.72f : (leaf ? 0.22f : 0.39f)) * flash;
  }
  float seed = reed ? (part > 5.5f ? 0.54f : 0.25f) : 0.0f;
  float3 lit = base * (sky * ao + diffuse * (ndotl * cast * ao) +
                       lamp_light (frame, light_data, world, n)) +
               seed * base * (sky + diffuse * cast) + scatter + spec + wax;
  float4 color = rgba (hazed (lit,
                              world,
                              eye,
                              frame.value.fog_color,
                              rgb (frame.value.sky_sun),
                              frame.value.relief),
                       1.0f);
  float2 motion = clip_uv (then) - clip_uv (here);
#ifdef FLOWER_GUIDES
  return { color, motion, rgba (base, 0.0f), rgba (n, 0.68f) };
#else
  return { color, motion };
#endif
}
