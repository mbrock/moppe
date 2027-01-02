#include "temporal.hh"

Screen neighbourhood_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { { corner.x, -corner.y, 0.0f, 1.0f }, corner };
}

float2
scene_texel (const float2& centre, const float2& size, float x, float y) {
  return gpu_clamp (
    centre + float2 { x, y }, float2 { 0.0f, 0.0f }, size - 1.0f);
}

float3 depth_tap (const Depth2D<18>& depth, const float2& at) {
  return { at.x, at.y, gpu_texel (depth, at) };
}

float3 nearer (const float3& a, const float3& b) {
  return a.z > b.z ? float3 { a.x, a.y, a.z } : float3 { b.x, b.y, b.z };
}

float3 colour_tap (const Texture2D<16>& scene, const float2& at) {
  return rgb_to_ycocg (rgb (gpu_texel (scene, at)));
}

struct Bounds {
  float4 low;
  float4 high;
};

Bounds neighbourhood_fragment (float2 ndc,
                               FragCoord pixel,
                               Uniform<Frame, 0> frame,
                               Texture2D<16> scene,
                               Texture2D<17> scene_motion,
                               Depth2D<18> scene_depth) {
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float2 centre = gpu_floor (swizzle (pixel.value, 0, 1));
  float2 p0 = scene_texel (centre, size, -1.0f, -1.0f);
  float2 p1 = scene_texel (centre, size, 0.0f, -1.0f);
  float2 p2 = scene_texel (centre, size, 1.0f, -1.0f);
  float2 p3 = scene_texel (centre, size, -1.0f, 0.0f);
  float2 p4 = scene_texel (centre, size, 0.0f, 0.0f);
  float2 p5 = scene_texel (centre, size, 1.0f, 0.0f);
  float2 p6 = scene_texel (centre, size, -1.0f, 1.0f);
  float2 p7 = scene_texel (centre, size, 0.0f, 1.0f);
  float2 p8 = scene_texel (centre, size, 1.0f, 1.0f);

  // Only the cross competes for motion. The largest reversed depth wins,
  // with ties going to the centre. Fetch just that surface's velocity.
  float3 across =
    nearer (depth_tap (scene_depth, p3), depth_tap (scene_depth, p5));
  float3 along =
    nearer (depth_tap (scene_depth, p1), depth_tap (scene_depth, p7));
  float3 front = nearer (nearer (across, along), depth_tap (scene_depth, p4));
  float4 motion = gpu_texel (scene_motion, swizzle (front, 0, 1));

  // All nine colours contribute to the YCoCg range and moments.
  float3 c0 = colour_tap (scene, p0);
  float3 c1 = colour_tap (scene, p1);
  float3 c2 = colour_tap (scene, p2);
  float3 c3 = colour_tap (scene, p3);
  float3 c4 = colour_tap (scene, p4);
  float3 c5 = colour_tap (scene, p5);
  float3 c6 = colour_tap (scene, p6);
  float3 c7 = colour_tap (scene, p7);
  float3 c8 = colour_tap (scene, p8);
  float3 cmin =
    gpu_min (gpu_min (gpu_min (c0, c1), gpu_min (c2, c3)),
             gpu_min (gpu_min (c4, c5), gpu_min (gpu_min (c6, c7), c8)));
  float3 cmax =
    gpu_max (gpu_max (gpu_max (c0, c1), gpu_max (c2, c3)),
             gpu_max (gpu_max (c4, c5), gpu_max (gpu_max (c6, c7), c8)));
  float3 m1 =
    (((c0 + c1) + (c2 + c3)) + ((c4 + c5) + ((c6 + c7) + c8))) * 0.11111111f;
  float3 m2 = (((c0 * c0 + c1 * c1) + (c2 * c2 + c3 * c3)) +
               ((c4 * c4 + c5 * c5) + ((c6 * c6 + c7 * c7) + c8 * c8))) *
              0.11111111f;
  float3 sigma = gpu_sqrt (gpu_max (m2 - m1 * m1, float3 { 0.0f, 0.0f, 0.0f }));
  float3 lo = gpu_max (cmin, m1 - sigma * 1.75f);
  float3 hi = gpu_min (cmax, m1 + sigma * 1.75f);
  return { rgba (lo, motion.x), rgba (hi, motion.y) };
}
