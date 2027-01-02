#pragma once

#include "forest_vertex.hh"
#include "ground_height.hh"
#include "scene.hh"
#include "shadow_roadbed.hh"
#include "wind.hh"

struct RootVertex {
  float4 position;
  float3 world_position;
  float2 local_uv;
  Flat<float3> tree_meta;
  float4 here, then;
};

inline RootVertex root_vertex (unsigned index,
                               unsigned instance,
                               const Uniform<Frame, 0>& frame,
                               const Uniform<Terrain, 1>& terrain,
                               const Uniform<Draw, 2>& draw,
                               Storage<float4, 3> visible,
                               Storage<unsigned, 4> candidates,
                               const Texture2D<16>& heights,
                               const Texture2D<18>& fine_heights) {
  unsigned first = tree_start (candidates, draw.value.class_.x, instance);
  float3 root = rgb (gpu_load (visible, first));
  float crown = gpu_load (visible, first + 1u).w;
  float4 up_trunk = gpu_load (visible, first + 2u);
  float4 shear_lift = gpu_load (visible, first + 3u);
  float kind = gpu_load (visible, first + 4u).w;
  float hue = gpu_load (visible, first + 5u).w;
  float2 uv = { float (index % 5u) * 0.5f - 1.0f,
                float (index / 5u) * 0.5f - 1.0f };
  float snag_scale = kind == 4.0f ? 0.58f : 1.0f;
  float radius =
    gpu_clamp (gpu_max (up_trunk.w * 6.4f, crown * 0.64f), 1.35f, 3.80f) *
    snag_scale;

  // Keep the centre on the trunk's triangle and drape the outer skirt
  // over the surrounding ground on a 5 by 5 grid.
  float2 offset = uv * radius;
  float2 xz = swizzle (root, 0, 2) + offset;
  float2 slope = swizzle (shear_lift, 0, 2) -
                 swizzle (up_trunk, 0, 2) / gpu_max (0.6f, up_trunk.y);
  float plane = root.y + dot (slope, offset);
  float3 eye = rgb (frame.value.camera_position);
  float2 to_root = swizzle (eye, 0, 2) - swizzle (root, 0, 2);

  // Only the primary instance casts contact shade during the LOD fade.
  // Skip terrain reads outside the 128 m fade plus the skirt.
  bool draw_root = shear_lift.w >= 0.0f && up_trunk.y > 0.6f &&
                   dot (to_root, to_root) < 134.0f * 134.0f;
  float ground = plane;
  if (draw_root) {
    float4 scale = terrain.value.scale;
    float2 grid = xz / swizzle (scale, 0, 2);
    float2 extent = swizzle (terrain.value.size, 0, 1);
    float h = ground_height_between (heights,
                                     fine_heights,
                                     grid,
                                     extent,
                                     terrain.value.fine_window,
                                     terrain.value.fine_mask);
    float edge = gpu_smoothstep (0.18f, 1.4f, uv.x * uv.x + uv.y * uv.y);
    ground = placement_mix (plane, h * scale.y, edge);
  }

  float3 to_eye = eye - float3 { xz.x, ground, xz.y };
  float lift = 0.014f + 0.0007f * gpu_sqrt (dot (to_eye, to_eye));
  float3 world = { xz.x, ground + lift, xz.y };
  float3 previous = world - rgb (frame.value.previous_camera_position);
  float4 here = frame.value.view_proj * rgba (world - eye, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (previous, 1.0f);
  float4 position = draw_root ? forest_clip (here, frame.value.temporal)
                              : float4 { 0.0f, 0.0f, 2.0f, 1.0f };
  float trunk = gpu_max (up_trunk.w, 0.08f) / gpu_max (radius, 0.5f);
  float3 meta = { trunk, hue, kind };
  return { position, world, uv, { meta }, here, then };
}

inline float root_noise (const float2& p) {
  float2 cell = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * (f * (3.0f - f * 2.0f));
  float a = wind_hash (cell);
  float b = wind_hash (cell + float2 { 1.0f, 0.0f });
  float c = wind_hash (cell + float2 { 0.0f, 1.0f });
  float d = wind_hash (cell + float2 { 1.0f, 1.0f });
  return placement_mix (
    placement_mix (a, b, u.x), placement_mix (c, d, u.x), u.y);
}

inline float4 root_color (const float3& world,
                          const float2& uv,
                          const float3& meta,
                          const Uniform<Frame, 0>& frame) {
  float r = gpu_sqrt (dot (uv, uv));
  float3 to_eye = rgb (frame.value.camera_position) - world;
  float distance = gpu_sqrt (dot (to_eye, to_eye));
  float fade = 1.0f - gpu_smoothstep (74.0f, 128.0f, distance);
  gpu_discard_if (r >= 0.995f || fade < 0.005f);

  // Rotate the harmonics of the buttresses by the tree's hue seed.
  float trunk = gpu_clamp (meta.x, 0.04f, 0.35f);
  float phase = meta.y * 19.3f;
  float snag = gpu_abs (meta.z - 4.0f) < 0.5f ? 1.0f : 0.0f;
  float2 dir = uv / gpu_max (r, 0.0001f);
  float cs = gpu_cos (phase);
  float sn = gpu_sin (phase);
  float x = cs * dir.x - sn * dir.y;
  float y = sn * dir.x + cs * dir.y;
  float xx = x * x;
  float yy = y * y;
  float cos3 = x * (4.0f * xx - 3.0f);
  float cos5 = x * (16.0f * xx * xx + -20.0f * xx + 5.0f);
  float sin3 = y * (3.0f - 4.0f * yy);
  float lobes = 0.56f * cos5 + 0.30f * cos3 + 0.14f * sin3;
  float2 xz = swizzle (world, 0, 2);
  float mid = root_noise (xz * 2.1f);
  float fine = root_noise (xz * 7.8f);
  float organic =
    0.78f + 0.24f * lobes + 0.22f * (mid - 0.5f) + 0.12f * (fine - 0.5f);

  // A tight, dark root collar sits inside the wider canopy shadow.
  float collar_r =
    gpu_max (r - trunk * 0.30f, 0.0f) / gpu_max (0.49f * organic, 0.18f);
  float collar = gpu_exp (-1.35f * collar_r * collar_r) *
                 (1.0f - gpu_smoothstep (0.56f, 0.96f, r));
  float canopy = (1.0f - gpu_smoothstep (0.10f, 0.98f, r)) *
                 (0.72f + 0.28f * mid) * (1.0f - 0.45f * snag);
  float extinction = gpu_pow (distance * frame.value.fog_color.w, 1.5f);
  float fog = gpu_clamp (1.0f - gpu_exp (-extinction), 0.0f, 1.0f);
  float strength = gpu_clamp (0.64f * collar + 0.32f * canopy, 0.0f, 0.78f) *
                   fade * (1.0f - fog);
  gpu_discard_if (strength < 0.008f);
  float t = gpu_clamp (collar * 1.3f, 0.0f, 1.0f);
  float3 humus = float3 { 0.016f, 0.018f, 0.010f } * t +
                 float3 { 0.036f, 0.044f, 0.018f } * (1.0f - t);
  return rgba (rgb (frame.value.ambient) * humus, strength);
}
