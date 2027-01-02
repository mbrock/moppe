#include "presentation.hh"

struct Present {
  float4 grade, sun_glare, heat, cut_planes;
};

float4 present_fragment (float2 uv,
                         Uniform<Present, 0> present,
                         Storage<float, 1> exposure,
                         Uniform<Frame, 2> frame,
                         Texture2D<16> image,
                         Texture2D<17> bloom,
                         Depth2D<18> scene_depth,
                         Sampler<48> linear) {
  float4 grade = present.value.grade;
  float4 planes = present.value.cut_planes;
  float4 heat = present.value.heat;
  float adapted = gpu_load (exposure, 0u) * grade.x;
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float2 shift = swizzle (frame.value.temporal, 2, 3) * float2 { 0.5f, -0.5f };
  float2 at = gpu_clamp (
    gpu_floor ((uv + shift) * size), float2 { 0.0f, 0.0f }, size - 1.0f);
  float2 output_size = swizzle (frame.value.temporal_blend, 2, 3);

  // Refract only what lies behind the hot column, not the foreground.
  float2 bent = uv;
  if (heat.w > 0.0f) {
    float3 p = rgb (heat);
    float3 forward = rgb (frame.value.view_forward);
    float d = dot (p, forward);
    float3 ray = forward + rgb (frame.value.view_right) * (2.0f * uv.x - 1.0f) +
                 rgb (frame.value.view_up) * (1.0f - 2.0f * uv.y);
    float3 q = (d * ray - p) * float3 { 3.4f, 1.9f, 3.4f };
    float r2 = dot (q, q);
    if (r2 < 1.0f) {
      float depth = view_depth (gpu_texel (scene_depth, at), planes);
      float phase = dot (q, float3 { 5.0f, 8.0f, 4.0f }) - 13.0f * grade.z;
      float wave =
        gpu_sin (11.0f * q.y - 8.0f * grade.z + 2.0f * gpu_sin (phase));
      float amount = heat.w * (1.0f - r2) *
                     gpu_smoothstep (d, d + 0.3f, depth) *
                     (1.0f - gpu_smoothstep (2.0f, 9.0f, d));
      bent = uv + float2 { 0.0011f * wave * amount, 0.0f };
    }
  }

  // Bound detail recovery in scene light, after temporal accumulation.
  float3 sharp = rgb (gpu_sample (image, linear, bent));
  if (planes.w > 0.0f) {
    float2 pixel = 1.4f / output_size;
    float2 x = { pixel.x, 0.0f };
    float2 y = { 0.0f, pixel.y };
    float3 detail = sharp - neighbours (image, linear, bent, x, y);
    float3 limit = 0.30f * gpu_max (sharp, 0.0f);
    sharp = sharp + 1.20f * planes.w * gpu_clamp (detail, -limit, limit);
  }

  // Reconstruct the jittered depth texel in the room's rotating axes.
  // View depth runs along the optical axis, so leave the ray unnormalised.
  float outside = 0.0f;
  float amount = frame.value.view_up.w;
  if (amount > 0.0f) {
    float z = gpu_texel (scene_depth, at);
    outside = amount;
    if (z > 1e-6f && z <= 1.0f) {
      float2 st = (at + 0.5f) / size - shift;
      float2 ray =
        swizzle (frame.value.view_forward, 0, 2) +
        swizzle (frame.value.view_right, 0, 2) * (2.0f * st.x - 1.0f) +
        swizzle (frame.value.view_up, 0, 2) * (1.0f - 2.0f * st.y);
      float2 p =
        view_depth (z, planes) * ray - swizzle (frame.value.room_centre, 0, 2);
      float4 basis = frame.value.room_plan;
      float2 local = { dot (p, float2 { basis.y, -basis.x }),
                       dot (p, swizzle (basis, 0, 1)) };
      float2 edge = gpu_abs (local) - swizzle (basis, 2, 3);
      outside =
        amount * gpu_smoothstep (-0.04f, 0.55f, gpu_max (edge.x, edge.y));
    }
  }
  float3 lit = sharp;
  if (outside > 0.0f) {
    float radius = gpu_clamp (0.00155f * output_size.y, 1.0f, 3.5f);
    float2 a = radius / output_size;
    float2 b = a * float2 { 1.0f, -1.0f };
    lit = mix (sharp, neighbours (image, linear, uv, a, b), 0.72f * outside);
  }

  // The bright pass already applied exposure. Add bloom after the solar veil.
  float4 sun = present.value.sun_glare;
  float2 from_sun = (uv - swizzle (sun, 0, 1)) * float2 { sun.w, 1.0f };
  float disc = gpu_load (exposure, 1u);
  float halo = gpu_exp (-5.7f * gpu_sqrt (dot (from_sun, from_sun)));
  float3 veil = float3 { 1.0f, 0.872f, 0.65f } * (halo * 0.232f * sun.z * disc);
  float3 glowing = lit * adapted + veil * adapted;
  if (grade.w > 0.0f) {
    glowing =
      glowing + rgb (gpu_sample (bloom, linear, uv)) * (0.52f * grade.w);
  }

  float3 vibrant = tonemap (glowing);
  float luma = luminance (vibrant);

  float2 pixel = uv * float2 { 1920.0f, 1080.0f };
  float2 moving = pixel + float2 { grade.z * 173.0f, grade.z * 251.0f };
  float2 grain_at = moving - gpu_floor (moving / 1024.0f) * 1024.0f;
  float grain = gpu_fract (
    gpu_sin (dot (grain_at, float2 { 12.9898f, 78.233f })) * 43758.5453f);
  float speck = (grain - 0.5f) * (0.016f * (1.0f - 0.70f * luma));

  // Compress the exterior after AgX so bright reflections stay subdued.
  float3 printed = vibrant;
  if (outside > 0.0f) {
    float3 ink = float3 { 0.026f, 0.038f, 0.054f } +
                 float3 { 0.255f, 0.298f, 0.330f } * luma + vibrant * 0.084f;
    printed = mix (vibrant, ink, outside);
  }
  float2 centred = (uv - 0.5f) * float2 { 1.0f, 0.72f };
  float vignette =
    1.0f - 0.08f * gpu_smoothstep (0.24f, 0.74f, dot (centred, centred));
  float3 final = gpu_clamp ((printed + speck) * vignette, 0.0f, 1.0f);
  float3 mapped = mix (gpu_pow (final, 2.2f), final, grade.y);

  // Spend HDR headroom on the clean print, recovering some pre-AgX colour
  // at the same peak without lifting the grain or the exterior.
  float room = planes.z - 1.0f;
  float peak = peak_channel (glowing);
  if (room > 0.0f && peak > 1.0f) {
    float excess = peak - 1.0f;
    float lift = room * excess / (2.0f * room + excess);
    float3 clean = gpu_pow (gpu_clamp (printed * vignette, 0.0f, 1.0f), 2.2f);
    float3 tint = gpu_max (glowing, 0.0f) * (peak_channel (clean) / peak);
    mapped = mapped + mix (clean, tint, 0.40f) * (lift * (1.0f - outside));
  }
  return rgba (mapped, 1.0f);
}
