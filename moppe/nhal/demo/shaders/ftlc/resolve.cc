#include "scene.hh"

struct ResolveVertex {
  float4 position;
  float2 ndc;
};

ResolveVertex resolve_vertex (unsigned index, unsigned instance) {
  float2 corner = { index == 1u ? 3.0f : -1.0f, index == 2u ? 3.0f : -1.0f };
  return { { corner.x, -corner.y, 0.0f, 1.0f }, corner };
}

float3 rgb_to_ycocg (const float3& c) {
  return { c.r * 0.25f + c.g * 0.5f + c.b * 0.25f,
           0.5f * (c.r - c.b),
           c.r * -0.25f + c.g * 0.5f + c.b * -0.25f };
}

float3 ycocg_to_rgb (const float3& c) {
  return { c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z };
}

float3 min3 (const float3& a, const float3& b, const float3& c) {
  return gpu_min (gpu_min (a, b), c);
}

float3 max3 (const float3& a, const float3& b, const float3& c) {
  return gpu_max (gpu_max (a, b), c);
}

// Reversed Z: greatest depth wins. Keep the last texel on ties, in raster
// order, as in scene.lisp. Carry its coordinates so we fetch motion only once.
float3 nearer (const float3& a, const float3& b) {
  return mix (a, b, b.z < a.z ? 0.0f : 1.0f);
}

float3 nearest_in_row (const Depth2D<18>& depth,
                       const float2& left,
                       const float2& middle,
                       const float2& right) {
  float3 a = { left.x, left.y, gpu_texel (depth, left) };
  float3 b = { middle.x, middle.y, gpu_texel (depth, middle) };
  float3 c = { right.x, right.y, gpu_texel (depth, right) };
  return nearer (nearer (a, b), c);
}

float4 resolve_fragment (float2 ndc,
                         Uniform<FrameState, 0> frame,
                         Texture2D<16> scene,
                         Texture2D<17> scene_motion,
                         Depth2D<18> scene_depth,
                         Texture2D<19> history,
                         Sampler<48> linear_clamp) {
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float2 jitter = swizzle (frame.value.temporal, 2, 3);
  float2 here = ndc_uv (ndc + jitter);
  float3 fresh = rgb (gpu_sample (scene, linear_clamp, here));

  // Clamp each axis of the 3x3 neighbourhood before pairing rows and columns.
  float2 centre = gpu_floor (here * size);
  float2 first = { 0.0f, 0.0f };
  float2 last = size - 1.0f;
  float2 nw = gpu_clamp (centre - 1.0f, first, last);
  float2 mid = gpu_clamp (centre, first, last);
  float2 se = gpu_clamp (centre + 1.0f, first, last);
  float2 n = { mid.x, nw.y };
  float2 ne = { se.x, nw.y };
  float2 w = { nw.x, mid.y };
  float2 e = { se.x, mid.y };
  float2 sw = { nw.x, se.y };
  float2 s = { mid.x, se.y };

  // A YCoCg box clips the old frame more tightly than an RGB box.
  float3 c00 = rgb_to_ycocg (rgb (gpu_texel (scene, nw)));
  float3 c01 = rgb_to_ycocg (rgb (gpu_texel (scene, n)));
  float3 c02 = rgb_to_ycocg (rgb (gpu_texel (scene, ne)));
  float3 c10 = rgb_to_ycocg (rgb (gpu_texel (scene, w)));
  float3 c11 = rgb_to_ycocg (rgb (gpu_texel (scene, mid)));
  float3 c12 = rgb_to_ycocg (rgb (gpu_texel (scene, e)));
  float3 c20 = rgb_to_ycocg (rgb (gpu_texel (scene, sw)));
  float3 c21 = rgb_to_ycocg (rgb (gpu_texel (scene, s)));
  float3 c22 = rgb_to_ycocg (rgb (gpu_texel (scene, se)));
  float3 low =
    min3 (min3 (c00, c01, c02), min3 (c10, c11, c12), min3 (c20, c21, c22));
  float3 high =
    max3 (max3 (c00, c01, c02), max3 (c10, c11, c12), max3 (c20, c21, c22));

  float3 top = nearest_in_row (scene_depth, nw, n, ne);
  float3 middle = nearest_in_row (scene_depth, w, mid, e);
  float3 bottom = nearest_in_row (scene_depth, sw, s, se);
  float3 nearest = nearer (nearer (top, middle), bottom);
  float2 texel = swizzle (nearest, 0, 1);
  float2 motion = swizzle (gpu_texel (scene_motion, texel), 0, 1);
  float2 then = ndc_uv (ndc) + motion;

  // Catmull-Rom reconstruction with the two inner taps combined per axis.
  float2 output_size = swizzle (frame.value.temporal_blend, 2, 3);
  float2 position = then * output_size;
  float2 base = gpu_floor (position - 0.5f) + 0.5f;
  float2 f = position - base;
  float2 w0 = f * (-0.5f + f * (1.0f - f * 0.5f));
  float2 w1 = 1.0f + f * (f * (-2.5f + f * 1.5f));
  float2 w2 = f * (0.5f + f * (2.0f - f * 1.5f));
  float2 w3 = f * (f * (f * 0.5f - 0.5f));
  float2 w12 = w1 + w2;
  float2 at0 = (base - 1.0f) / output_size;
  float2 at3 = (base + 2.0f) / output_size;
  float2 at12 = (base + w2 / w12) / output_size;

  // Jimenez's five bilinear taps form a cross. Renormalize their weights.
  float2 north = { at12.x, at0.y };
  float2 west = { at0.x, at12.y };
  float2 east = { at3.x, at12.y };
  float2 south = { at12.x, at3.y };
  float wn = w12.x * w0.y;
  float ww = w0.x * w12.y;
  float wc = w12.x * w12.y;
  float we = w3.x * w12.y;
  float ws = w12.x * w3.y;
  float3 sum = rgb (gpu_sample (history, linear_clamp, north)) * wn +
               rgb (gpu_sample (history, linear_clamp, west)) * ww +
               rgb (gpu_sample (history, linear_clamp, at12)) * wc +
               rgb (gpu_sample (history, linear_clamp, east)) * we +
               rgb (gpu_sample (history, linear_clamp, south)) * ws;
  float3 old = rgb_to_ycocg (sum / (wn + ww + wc + we + ws));
  float3 remembered = ycocg_to_rgb (gpu_clamp (old, low, high));

  // Trust history less in motion and not at all outside the previous frame.
  float inside = (then.x < 0.0f ? 0.0f : 1.0f) * (then.x > 1.0f ? 0.0f : 1.0f) *
                 (then.y < 0.0f ? 0.0f : 1.0f) * (then.y > 1.0f ? 0.0f : 1.0f);
  float speed = gpu_clamp (gpu_sqrt (dot (motion, motion)) * 48.0f, 0.0f, 1.0f);
  float blend = frame.value.temporal_blend.x;
  float weight =
    gpu_max (1.0f - (1.0f - blend) * (1.0f - speed * 0.35f), 1.0f - inside);
  return rgba (mix (remembered, fresh, weight), 1.0f);
}
