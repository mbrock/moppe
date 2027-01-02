#pragma once

#include "noise.hh"
#include "scene.hh"
#include "temporal.hh"

struct Weather {
  float4 rain;
  float4 roof_a, span_a, roof_b, span_b, roof_c, span_c, roof_d, span_d;
  float4 roof_e, span_e, roof_f, span_f, roof_g, span_g, roof_h, span_h;
  float4 course_a, course_b, course_c, course_d;
  float4 course_e, course_f, course_g, course_h;
};

struct Drop {
  float4 position, shade, here, then;
  float2 flake_uv;
};

// Signed distance outside the covered space, including the roof's arch.
inline float
roof_gap (const float3& p, const float4& roof, const float4& span) {
  float2 d = swizzle (p, 0, 2) - swizzle (roof, 0, 1);
  float x = dot (d, swizzle (roof, 2, 3));
  float z = d.x * roof.w - d.y * roof.z;
  float taper = x / gpu_max (span.x, 0.01f);
  float cap = span.z - taper * taper * span.w;
  float edge = gpu_max (gpu_abs (x) - span.x, gpu_abs (z) - span.y);
  return span.x > 0.0f ? gpu_max (edge, p.y - cap) : 1.0f;
}

inline float roof_four (const float3& p,
                        const float4& a,
                        const float4& sa,
                        const float4& b,
                        const float4& sb,
                        const float4& c,
                        const float4& sc,
                        const float4& d,
                        const float4& sd) {
  return sa.x > 0.0f
           ? gpu_min (gpu_min (roof_gap (p, a, sa), roof_gap (p, b, sb)),
                      gpu_min (roof_gap (p, c, sc), roof_gap (p, d, sd)))
           : 1.0f;
}

inline float3 drop_position (const float3& anchor, const float3& eye, float t) {
  float2 xz = swizzle (anchor, 0, 2) * 44.0f;
  float2 wrapped = gpu_fract ((xz - swizzle (eye, 0, 2)) / 44.0f) - 0.5f;
  float fall = gpu_fract (t * 7.0f / 18.0f + anchor.y);
  float drift = fall * 18.0f * 0.17f;
  return { eye.x + wrapped.x * 44.0f + drift,
           eye.y + 0.45f * 18.0f - fall * 18.0f,
           eye.z + wrapped.y * 44.0f + drift * 0.4f };
}

inline float4 flurry (const float3& anchor,
                      const float3& eye,
                      float t,
                      const float3& speed,
                      float size,
                      float phase) {
  float tilt = phase + t * (1.47f + size * 1.88f);
  float wind = 0.73f * gpu_sin (t * 0.65f) + 0.24f * gpu_sin (tilt);
  float flutter = 0.18f * gpu_cos (tilt * 1.33f) + 0.43f * gpu_sin (t * 0.93f);
  float3 move = speed * t + float3 { wind, 0.093f * gpu_sin (tilt), flutter };
  float3 span = { 40.0f, 28.0f, 40.0f };
  float3 wrapped = gpu_fract (anchor + (move - eye) / span);
  return rgba (span * (wrapped - 0.5f), 0.65f + 0.35f * gpu_cos (tilt));
}

inline Drop precipitation_vertex (unsigned index,
                                  unsigned instance,
                                  const Uniform<Frame, 0>& frame,
                                  const Uniform<Weather, 1>& w) {
  unsigned seed = instance * 2654435761u + 977u;
  float3 eye = rgb (frame.value.camera_position);
  float t = frame.value.camera_position.w;
  float4 relief = frame.value.relief;
  float rise = (eye.y - relief.x) / gpu_max (1.0f, relief.y);
  // Stagger the freeze line by seed so the whole cloud never flips at once.
  float limit = 0.534f + 0.076f * tree_hash (seed, 7u);
  float ice = gpu_max (frame.value.ambient.w,
                       gpu_smoothstep (limit, limit + 0.012f, rise));
  bool snow = ice > 0.5f;
  float3 anchor = { tree_hash (seed, 1u),
                    tree_hash (seed, 3u),
                    tree_hash (seed, 2u) };
  float size = tree_hash (seed, 4u);
  float gust = 1.54f + 0.43f * tree_hash (seed, 6u);
  float3 speed =
    snow ? float3 { gust + size * 0.30f, -0.78f - size * 0.78f, gust * 0.44f }
         : float3 { 1.19f, -7.0f, 0.48f };
  float4 flake =
    snow
      ? flurry (anchor, eye, t, speed, size, 6.2831853f * tree_hash (seed, 5u))
      : float4 { 0.0f, 0.0f, 0.0f, 0.0f };
  float3 local = snow ? rgb (flake) : drop_position (anchor, eye, t) - eye;
  float3 head = eye + local;
  unsigned corner = index % 6u;
  bool tail = corner == 1u || corner == 2u || corner == 4u;
  float side = corner >= 2u && corner <= 4u ? 1.0f : -1.0f;
  float vertical = tail ? 1.0f : -1.0f;
  float dist = length (local);
  float3 perp = cross (speed, -local);
  float3 across = perp / gpu_max (0.0001f, length (perp));
  float width = gpu_max (0.0011f, dist * 0.00046f);
  float3 streak =
    (tail ? head - speed * 0.055f : head) + across * (width * side);
  float radius = 0.007f + size * size * 0.021f + 0.0016f * dist;
  float3 sprite =
    local + radius * (side * normalize (rgb (frame.value.view_right)) +
                      vertical * (0.52f + 0.67f * flake.w) *
                        normalize (rgb (frame.value.view_up)));
  float3 point = snow ? sprite : streak - eye;
  float4 here = frame.value.view_proj * rgba (point, 1.0f);
  float3 prev_eye = rgb (frame.value.previous_camera_position);
  float3 travel = speed * (t - relief.z);
  float3 before =
    snow ? (eye - prev_eye) + (sprite - travel) : streak - travel - prev_eye;

  float toward =
    dot (local, rgb (frame.value.sun_direction)) / gpu_max (dist, 0.0001f);
  float onward =
    gpu_min (1.1f, 0.0506f / gpu_pow (1.5184f - 1.44f * toward, 1.5f));
  float turn = gpu_sin (6.28f * size + t * (1.5f + 4.0f * size));
  float flash = onward * gpu_pow (gpu_abs (turn), 24.0f);
  float3 light = rgb (frame.value.ambient) * (snow ? 2.2f : 1.4f) +
                 rgb (frame.value.sun_diffuse) *
                   (snow ? 0.40f + 1.5f * onward + 5.0f * flash : 0.25f);
  float fade = 1.0f - gpu_smoothstep (10.0f, 13.95f, gpu_abs (local.y));
  float flake_alpha = (0.43f + 0.54f * size) * fade *
                      (0.58f + 0.42f * flake.w) *
                      (1.0f - gpu_smoothstep (11.0f, 19.8f, dist));
  float drop_alpha = 0.22f * (1.0f - gpu_smoothstep (14.0f, 22.0f, dist)) *
                     (tail ? 0.15f : 1.0f);
  float a = roof_four (local,
                       w.value.roof_a,
                       w.value.span_a,
                       w.value.roof_b,
                       w.value.span_b,
                       w.value.roof_c,
                       w.value.span_c,
                       w.value.roof_d,
                       w.value.span_d);
  float b = roof_four (local,
                       w.value.roof_e,
                       w.value.span_e,
                       w.value.roof_f,
                       w.value.span_f,
                       w.value.roof_g,
                       w.value.span_g,
                       w.value.roof_h,
                       w.value.span_h);
  float open = gpu_smoothstep (-0.035f, 0.0f, gpu_min (a, b));
  float alpha = w.value.rain.x * gpu_smoothstep (0.6f, 3.0f, dist) * open *
                (snow ? flake_alpha : drop_alpha) * gpu_abs (2.0f * ice - 1.0f);
  float4 jitter = frame.value.temporal;
  return { { here.x + jitter.z * here.w,
             -(here.y + jitter.w * here.w),
             here.z,
             here.w },
           rgba (light, alpha),
           here,
           frame.value.previous_view_proj * rgba (before, 1.0f),
           snow ? float2 { side, vertical } : float2 { 0.0f, 0.0f } };
}

inline float4 precipitation (const float4& shade, const float2& uv) {
  float alpha = shade.w * (1.0f - gpu_smoothstep (0.024f, 1.0f, dot (uv, uv)));
  gpu_discard_if (alpha < 0.006f);
  return rgba (rgb (shade), alpha);
}
