#pragma once

#include "bounce_lighting.hh"
#include "forest_vertex.hh"
#include "plant_light.hh"

#ifndef FOREST_REDUCED
struct ForestVertex {
  float4 position;
  float3 world_position;
  float3 surface_normal;
  float3 albedo;
  float2 bark;
  float crown_height;
  Flat<float3> kind;
  float4 here, then;
  float3 local_pos;
};

// Each frame uses its own eye distance so motion includes the camera
// crossing the band where the crown settles before the folded boughs.
float3 tree_sway (const float3& root,
                  const float3& point,
                  const float3& relative_root,
                  bool lying,
                  float bend,
                  float flutter,
                  float time) {
  float distance = gpu_sqrt (dot (relative_root, relative_root));
  float fade = lying ? 0.0f : 1.0f - gpu_smoothstep (60.0f, 82.0f, distance);
  return fade > 0.001f ? wind_offset (root, point, bend, flutter, time) * fade
                       : float3 { 0.0f, 0.0f, 0.0f };
}

ForestVertex FOREST_VERTEX (unsigned index,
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
  bool fruit = detail.w == 4.0f;
  bool card = detail.w == 3.0f;
  bool foliage = detail.w > 1.5f;
  bool branch = detail.w > 0.5f && !foliage;
  float fraction = tree_fraction (vertex.y, detail.w, shear_lift.w);
  float height = fraction * root_height.w;
  float rise = gpu_clamp (fraction, 0.0f, 1.0f);
  float3 shear = root_shear (shear_lift, vertex.w < 0.5f, height);
  float3 local = tree_local (right_radius, up_trunk, vertex, height, shear);
  float3 n = tree_normal (rgb (right_radius), rgb (up_trunk), normal, shear);
  float3 root = rgb (root_height);
  float3 point = root + local;

  float bend = 0.28f * (rise * rise);
  float flutter = detail.z * 0.28f;
  bool lying = up_trunk.y < 0.6f;
  float3 relative = root - rgb (frame.value.camera_position);
  float3 previous = root - rgb (frame.value.previous_camera_position);
  float3 sway = tree_sway (
    root, point, relative, lying, bend, flutter, frame.value.camera_position.w);
  float3 before = tree_sway (
    root, point, previous, lying, bend, flutter, frame.value.relief.z);
  float4 here = frame.value.view_proj * rgba (relative + local + sway, 1.0f);
  float4 then =
    frame.value.previous_view_proj * rgba (previous + local + before, 1.0f);

  float seed = card ? gpu_clamp (vertex.w - 1.0f, 0.0f, 1.0f) : detail.x;
  float crown = card ? gpu_smoothstep (0.25f, 0.96f, rise) : detail.y;
  float3 wood = tree_albedo (kind,
                             seed,
                             crown,
                             rise,
                             foliage,
                             branch,
                             season,
                             palette,
                             point.y,
                             frame.value.relief);
  // Birch branches start white at the stem and darken towards their tips.
  float reach =
    right_radius.w * gpu_sqrt (vertex.x * vertex.x + vertex.z * vertex.z);
  float3 color = fruit ? mix (float3 { 0.71f, 0.79f, 0.23f },
                              float3 { 0.97f, 0.10f, 0.055f },
                              gpu_smoothstep (0.0f, 0.39f, seed))
                 : branch && kind == 0u
                   ? mix (float3 { 0.78f, 0.75f, 0.69f },
                          float3 { 0.38f, 0.31f, 0.28f },
                          gpu_smoothstep (0.22f, 1.5f, reach))
                   : wood;
  float2 bark = card ? swizzle (detail, 0, 1) : float2 { palette.w, height };
  float material = card      ? (kind == 6u ? 4.0f : 2.0f)
                   : fruit   ? 3.0f
                   : foliage ? 1.0f
                             : 0.0f;
  float species = !foliage && (kind == 5u || kind == 6u) ? 3.0f
                  : kind == 1u || kind == 4u ? (lying ? 1.25f : 1.0f)
                  : kind == 2u               ? 2.0f
                                             : 0.0f;
  float3 tags = { material, species, lod_fade (shear_lift.w) };
  return { forest_clip (here, frame.value.temporal),
           point + sway,
           n,
           gpu_pow (color, 2.2f),
           bark,
           normal.w,
           { tags },
           here,
           then,
           local };
}
#endif

// Clear the sightline to the rider, measuring both axes in half-heights.
inline float branch_cutaway (const float4& here,
                             const Uniform<Frame, 0>& frame) {
  float depth = frame.value.view_forward.w;
  float cut = 0.0f;
  if (here.w < depth) {
    float4 temporal = frame.value.temporal;
    float aspect = temporal.x / gpu_max (1.0f, temporal.y);
    float2 xy = { here.x * aspect, here.y };
    float ramp = gpu_clamp (0.12f * depth, 0.65f, 1.65f);
    float r2 = dot (xy, xy) / gpu_max (here.w * here.w, 0.0001f);
    cut = gpu_smoothstep (0.0f, ramp, depth - here.w) *
          (1.0f -
           (1.0f - frame.value.view_up.w) * gpu_smoothstep (0.23f, 0.52f, r2));
  }
  return cut;
}

// One comparison past 65 m. Up close, separate contact shadow from
// distant trees in the inset with a temporally rotated pair of taps.
inline float forest_sun (const Uniform<Frame, 0>& frame,
                         const Depth2D<24>& map,
                         const Sampler<51>& compare,
                         Storage<float, 10> shade,
                         const float3& world,
                         float distance,
                         float bias) {
  float lit = 1.0f;
  if (distance < 65.0f) {
    float3 relative = world - rgb (frame.value.camera_position);
    lit = plant_shadow (frame, map, compare, shade, relative, world, bias).x;
  } else {
    lit = sun_lit_once (frame, map, compare, shade, world, bias);
  }
  return lit;
}

#ifdef FOREST_GUIDES
using ForestOut = GuidedOut;
#else
using ForestOut = SceneOut;
#endif

inline ForestOut forest_output (const Uniform<Frame, 0>& frame,
                                const float3& world,
                                const float4& here,
                                const float4& then,
                                const float3& shaded,
                                const float3& surface,
                                const float3& normal,
                                float roughness) {
  float3 fogged = hazed (shaded,
                         world,
                         rgb (frame.value.camera_position),
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         frame.value.relief);
  float2 motion = clip_uv (then) - clip_uv (here);
#ifdef FOREST_GUIDES
  return {
    rgba (fogged, 1.0f), motion, rgba (surface, 0.0f), rgba (normal, roughness)
  };
#else
  return { rgba (fogged, 1.0f), motion };
#endif
}
