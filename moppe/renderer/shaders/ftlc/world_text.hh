#pragma once

#include "hud_quad.hh"
#include "lamps.hh"
#include "slug.hh"
#include "world_gi.hh"

struct WorldTextVertex {
  float4 position;
  float3 relative;
  float2 em;
  Flat<float4> bounds;
  Flat<float4> ink;
  Flat<float4> glyph;
  Flat<float4> facing;
  float4 here;
  float4 then;
};

inline float
screen_pixels (const float4& from, const float4& to, const float2& size) {
  float2 d =
    (swizzle (to, 0, 1) / to.w - swizzle (from, 0, 1) / from.w) * (0.5f * size);
  return gpu_sqrt (dot (d, d));
}

inline float4 clip_offset (const float4& p, const float2& ndc) {
  return { p.x + ndc.x * p.w, p.y + ndc.y * p.w, p.z, p.w };
}

inline WorldTextVertex world_glyph (unsigned index,
                                    unsigned instance,
                                    const Uniform<Frame, 0>& frame,
                                    Storage<float4, 1> quads) {
  unsigned row = instance * 6u;
  float4 origin = gpu_load (quads, row);
  float4 x = gpu_load (quads, row + 1u);
  float4 y = gpu_load (quads, row + 2u);
  float4 bounds = gpu_load (quads, row + 3u);
  float4 ink = gpu_load (quads, row + 4u);
  float4 words = gpu_load (quads, row + 5u);
  unsigned placement = gpu_as_uint (words.w);
  bool standing = placement == 1u;
  float emissive = placement >= 1u ? 1.0f : 0.0f;
  float filter_pixels = gpu_max (origin.w, 1.0f);
  float4 glyph = slug_glyph (words, filter_pixels);
  float2 low = swizzle (bounds, 0, 1);
  float2 span = gpu_max (swizzle (bounds, 2, 3) - low, 0.0001f);
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float3 eye = rgb (frame.value.camera_position);
  float3 axis_x = rgb (x);
  float3 axis_y = rgb (y);
  float3 remainder = { x.w, 0.0f, y.w };

  // Backlit signs follow the nearest copy of their structure. Keep that
  // same anchor for both clips so the map seam doesn't impart motion.
  float3 anchor = rgb (origin);
  if (placement > 1u) {
    float2 inv = swizzle (frame.value.world_gi, 0, 1);
    float2 laps = gpu_floor (swizzle (anchor - eye, 0, 2) * inv + 0.5f);
    float2 shift = laps / gpu_max (inv, 1e-8f);
    anchor = anchor - float3 { shift.x, 0.0f, shift.y };
  }
  float3 base = anchor - eye;
  float2 pixels = { 0.0f, 0.0f };
  if (standing) {
    // Standing labels measure the two axes in screen heights already.
    float2 sx = swizzle (x, 0, 1);
    float2 sy = swizzle (y, 0, 1);
    pixels =
      float2 { gpu_sqrt (dot (sx, sx)), gpu_sqrt (dot (sy, sy)) } * size.y;
  } else {
    // Subtract the camera before adding the horizontal rounding remainder.
    float3 corner = base + remainder + axis_x * low.x + axis_y * low.y;
    float4 start = frame.value.view_proj * rgba (corner, 1.0f);
    float4 end_x =
      frame.value.view_proj * rgba (corner + axis_x * span.x, 1.0f);
    float4 end_y =
      frame.value.view_proj * rgba (corner + axis_y * span.y, 1.0f);
    pixels = float2 { screen_pixels (start, end_x, size),
                      screen_pixels (start, end_y, size) } /
             span;
  }
  // Slug's 0.6-pixel dilation, capped at one em behind the eye.
  float2 dilation =
    gpu_min ((0.6f * filter_pixels) / gpu_max (pixels, 0.001f), 1.0f);
  float2 em = low - dilation + (span + 2.0f * dilation) * quad_corner (index);
  float3 offset = standing ? float3 { 0.0f, 0.0f, 0.0f }
                           : remainder + axis_x * em.x + axis_y * em.y;
  float3 relative = base + offset;
  float3 before = anchor - rgb (frame.value.previous_camera_position) + offset;
  float4 here = frame.value.view_proj * rgba (relative, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (before, 1.0f);
  if (standing) {
    float2 screen =
      float2 { x.w, y.w } + swizzle (x, 0, 1) * em.x + swizzle (y, 0, 1) * em.y;
    float2 ndc =
      screen * (2.0f * float2 { size.y / gpu_max (size.x, 1.0f), 1.0f });
    here = clip_offset (here, ndc);
    then = clip_offset (then, ndc);
  }
  float4 jittered = clip_offset (here, swizzle (frame.value.temporal, 2, 3));
  float4 facing = rgba (cross (axis_x, axis_y), emissive);
  return { clip (jittered), relative,   em,   { bounds }, { ink },
           { glyph },       { facing }, here, then };
}

inline float4 world_text_color (const float3& relative,
                                const float2& em,
                                const float4& bounds,
                                const float4& ink,
                                const float4& glyph,
                                const float4& facing,
                                const Uniform<Frame, 0>& frame,
                                Storage<float4, 2> curves,
                                Storage<unsigned, 3> bands,
                                Storage<float, 10> cloud_shade,
                                Storage<float4, 11> light_data,
                                const Depth2D<24>& shadow_map,
                                const Texture2D<25>& closure,
                                const Texture2D<26>& sky_gi,
                                const Texture2D<27>& horizon_a,
                                const Texture2D<28>& horizon_b,
                                const Sampler<49>& linear_repeat,
                                const Sampler<51>& shadow_compare) {
  float alpha = ink.w * slug_coverage (em, bounds, glyph, curves, bands);
  float3 camera = rgb (frame.value.camera_position);
  float3 world = relative + camera;
  float3 eye = normalize (-relative);
  float3 face = normalize (rgb (facing) + float3 { 0.0f, 0.00001f, 0.0f });
  float3 n = face * (dot (face, eye) >= 0.0f ? 1.0f : -1.0f);
  float3 sun = rgb (frame.value.sun_direction);
  float lit_sun = sun_lit_relative (
    frame, shadow_map, shadow_compare, cloud_shade, relative, world, 0.15f);
  SurfaceLight sky = surface_light (frame,
                                    world,
                                    n,
                                    lit_sun,
                                    0.015f,
                                    0.0f,
                                    closure,
                                    sky_gi,
                                    horizon_a,
                                    horizon_b,
                                    linear_repeat);
  float3 light = sky.indirect +
                 rgb (frame.value.sun_diffuse) * sky.direct *
                   gpu_clamp (dot (n, sun), 0.0f, 1.0f) +
                 lamp_light (frame, light_data, world, n);
  float3 paint = gpu_pow (rgb (ink), 2.2f);
  float3 lit = hazed (paint * light,
                      world,
                      camera,
                      frame.value.fog_color,
                      rgb (frame.value.sky_sun),
                      frame.value.relief);
  float3 shaded = mix (lit, paint * 1.8f, facing.w);
  // Uncovered pixels must leave the scene's motion untouched.
  gpu_discard_if (alpha < 0.002f);
  return rgba (shaded * alpha, alpha);
}
