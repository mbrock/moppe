#pragma once

#define FOREST_REDUCED
#include "foliage.hh"
#include "forest_surface.hh"

struct ForestOpaqueVertex {
  float4 position;
  float3 world_position;
  float3 surface_normal;
  float3 albedo;
  float crown_height;
  Flat<float> foliage_flag;
  float4 here, then;
  Flat<float> fade;
  float3 spray;
};

ForestOpaqueVertex FOREST_VERTEX (unsigned index,
                                  unsigned instance,
                                  Uniform<Frame, 0> frame,
                                  Uniform<Forest, 1> forest,
                                  Uniform<Draw, 2> draw,
                                  Storage<float4, 3> visible,
                                  Storage<unsigned, 4> candidates,
                                  Storage<float4, 5> archetypes) {
  unsigned first = tree_start (candidates, draw.value.class_.x, instance);
  float4 root_height = gpu_load (visible, first);
  float4 right_radius = gpu_load (visible, first + 1u);
  float4 up_trunk = gpu_load (visible, first + 2u);
  float4 shear_lift = gpu_load (visible, first + 3u);
  float4 season = gpu_load (visible, first + 4u);
  float4 palette = gpu_load (visible, first + 5u);
  unsigned kind = unsigned (season.w + 0.5f);
  unsigned base = index * 3u;
  float4 vertex = gpu_load (archetypes, base);
  float4 normal = gpu_load (archetypes, base + 1u);
  float4 detail = gpu_load (archetypes, base + 2u);
  bool foliage = detail.w > 1.5f;
  bool card = detail.w > 2.5f;
  bool branch = detail.w > 0.5f && !foliage;
  float fraction = tree_fraction (vertex.y, detail.w, shear_lift.w);
  float height = fraction * root_height.w;
  float rise = gpu_clamp (fraction, 0.0f, 1.0f);
  float3 shear = root_shear (shear_lift, vertex.w < 0.5f, height);
  float3 local = tree_local (right_radius, up_trunk, vertex, height, shear);
  float3 n = tree_normal (rgb (right_radius), rgb (up_trunk), normal, shear);
  float3 root = rgb (root_height);
  float3 point = root + local;
  float3 current = (root - rgb (frame.value.camera_position)) + local;
  float3 previous = (root - rgb (frame.value.previous_camera_position)) + local;
  float4 here = frame.value.view_proj * rgba (current, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (previous, 1.0f);
  float seed = card ? vertex.w - 1.0f : detail.x;
  float crown = card ? gpu_smoothstep (0.25f, 0.96f, rise) : detail.y;
  float3 color = tree_albedo (kind,
                              seed,
                              crown,
                              rise,
                              foliage,
                              branch,
                              season,
                              palette,
                              point.y,
                              frame.value.relief);

  // Sample the core of the spray tile (one row per living species).
  float2 uv = swizzle (detail, 0, 1);
  float2 centre = (gpu_floor (uv * 6.0f) + 0.5f) / 6.0f;
  float2 spray = mix (centre, uv, kind == 2u ? 0.56f : 0.70f);
  float depth = gpu_max (here.w, 1.0f);
  float px = right_radius.w * (frame.value.view_right.w / depth);
  float weight =
    card ? draw.value.class_.y * gpu_smoothstep (4.2f, 11.5f, px) : 0.0f;
  return { forest_clip (here, frame.value.temporal),
           point,
           n,
           gpu_pow (color, 2.2f),
           normal.w,
           { foliage ? 1.0f : 0.0f },
           here,
           then,
           { lod_fade (shear_lift.w) },
           { spray.x, spray.y, weight } };
}

ForestOut FOREST_FRAGMENT (float3 world,
                           float3 surface_normal,
                           float3 albedo,
                           float ao,
                           Flat<float> foliage_flag,
                           float4 here,
                           float4 then,
                           Flat<float> fade,
                           float3 spray,
                           FragCoord pixel,
                           Uniform<Frame, 0> frame,
                           Storage<float, 10> cloud_shade,
                           Storage<float4, 11> light_data,
#ifndef FOREST_HANDOFF
                           Texture2D<22> foliage_atlas,
#endif
                           Depth2D<24> shadow_map,
                           Texture2D<25> closure,
                           Texture2D<26> sky_gi,
                           Texture2D<27> horizon_a,
                           Texture2D<28> horizon_b,
                           Sampler<49> linear_repeat,
                           Sampler<51> shadow_compare) {
  float4 dx = gpu_ddx (here);
  float4 dy = gpu_ddy (here);
  float3 to_eye = rgb (frame.value.camera_position) - world;
  float distance = gpu_max (length (to_eye), 0.001f);
  float dither =
    plant_ign (gpu_floor (swizzle (pixel.value, 0, 1)), frame.value.temporal);
  bool retired = fade.value > 0.001f && dither >= fade.value;
#ifdef FOREST_HANDOFF
  // The first stand ring takes the complementary pixels of each crown.
  float handoff = far_forest_handoff (distance, frame.value.view_right.w) *
                  frame.value.world_gi.w;
  gpu_discard_if (retired || (handoff > 0.004f && dither >= 1.0f - handoff));
  float3 surface = albedo;
#else
  float2 uv = swizzle (spray, 0, 1);
  float mip = gpu_max (3.0f, spray_mip (gpu_ddx (uv), gpu_ddy (uv)));
  float4 blade = { 0.8f, 0.5f, 0.0f, 1.0f };
  if (spray.z > 0.01f)
    blade = gpu_sample_level (foliage_atlas, linear_repeat, uv, mip);
  gpu_discard_if (retired || dither < branch_cutaway (here, frame) ||
                  (fade.value < -0.001f && dither < -fade.value) ||
                  blade.w < 0.12f * spray.z);
  float detail = 0.49f + 0.35f * blade.x + 0.45f * blade.w;
  float3 surface = albedo * mix (1.0f, detail, spray.z);
#endif
  float foliage = foliage_flag.value;
  bool leaf = foliage > 0.5f;
  float3 n = normalize (surface_normal);
  float3 light = rgb (frame.value.sun_direction);
  float cascade = sun_lit_once (
    frame, shadow_map, shadow_compare, cloud_shade, world, leaf ? 1.5f : 0.35f);
  SurfaceLight gi = surface_light (frame,
                                   world,
                                   n,
                                   cascade,
                                   leaf ? 0.045f : 0.015f,
                                   foliage * ao * 0.85f,
                                   closure,
                                   sky_gi,
                                   horizon_a,
                                   horizon_b,
                                   linear_repeat);
  float visibility = mix (0.05f, 1.0f, gi.direct);
  float sun = leaf ? gpu_clamp ((dot (n, light) + 0.32f) / 1.32f, 0.0f, 1.0f) *
                       mix (0.56f, 1.0f, ao)
                   : gpu_clamp (dot (n, light), 0.0f, 1.0f);
  float occlusion = leaf ? mix (0.38f * frame.value.near_canopy.w, 1.0f, ao)
                         : mix (0.66f, 0.92f, ao);
  float3 sunlight = rgb (frame.value.sun_diffuse);
  float winter = frame.value.ambient.w;
  float frost = foliage * crown_frost (winter,
                                       frame.value.sun_diffuse.w,
                                       world,
                                       n,
                                       ao,
                                       frame.value.relief,
                                       bough_face (frame, dx, dy, to_eye));
  float3 base = winter_crown (surface, frost, winter);
  float3 shaded =
    base * (sunlight * (sun * visibility * (0.98f + 0.32f * frost)) +
            occlusion * snow_skylight (gi.indirect, frost));
  float3 accent = foliage_accent (base,
                                  sunlight,
                                  rgb (frame.value.ambient),
                                  light,
                                  to_eye / distance,
                                  n,
                                  visibility,
                                  ao,
                                  foliage,
                                  frost,
                                  0.0f);
  return forest_output (
    frame, world, here, then, shaded + accent, base, n, 0.8f);
}
