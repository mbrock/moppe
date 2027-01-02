#include "temporal.hh"

Screen resolve_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { { corner.x, -corner.y, 0.0f, 1.0f }, corner };
}

float3 ycocg_to_rgb (const float3& c) {
  return { c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z };
}

float3 history_tap (const Texture2D<19>& history,
                    const Sampler<48>& linear,
                    float x,
                    float y) {
  return rgb (gpu_sample_level (history, linear, float2 { x, y }, 0.0f));
}

// Collapse the positive Catmull-Rom weights into one linear sample. Apply
// each axis's correction to that sample for a five-tap filter of unit sum.
// Keep its alpha uncorrected so the sample count cannot ring at silhouettes.
float4 reproject (const Texture2D<19>& history,
                  const Sampler<48>& linear,
                  const float2& position,
                  const float2& size) {
  float2 middle = gpu_floor (position - 0.5f) + 0.5f;
  float2 f = position - middle;
  float2 k = 0.5f * f * (1.0f - f);
  float2 w0 = k * (f - 1.0f);
  float2 w3 = k * f * -1.0f;
  float2 shift = (k / (1.0f + k)) * (f * 2.0f - 1.0f);
  float2 at0 = (middle - 1.0f) / size;
  float2 at12 = (position + shift) / size;
  float2 at3 = (middle + 2.0f) / size;
  float4 inner = gpu_sample_level (history, linear, at12, 0.0f);
  float3 colour = rgb (inner) * (1.0f + k.x + k.y) +
                  history_tap (history, linear, at0.x, at12.y) * w0.x +
                  history_tap (history, linear, at3.x, at12.y) * w3.x +
                  history_tap (history, linear, at12.x, at0.y) * w0.y +
                  history_tap (history, linear, at12.x, at3.y) * w3.y;
  return rgba (colour, inner.w);
}

float4 resolve_fragment (float2 ndc,
                         FragCoord pixel,
                         Uniform<Frame, 0> frame,
                         Texture2D<16> scene,
                         Texture2D<17> bounds_low,
                         Texture2D<18> bounds_high,
                         Texture2D<19> history,
                         Sampler<48> linear_clamp) {
  // Add jitter in Y-up NDC before converting to top-left scene coordinates.
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float2 jittered = ndc + swizzle (frame.value.temporal, 2, 3);
  float2 here =
    float2 { jittered.x * 0.5f + 0.5f, 0.5f - jittered.y * 0.5f } * size;
  float2 half_pixel = { 0.5f, 0.5f };
  float2 point = gpu_clamp (here, half_pixel, size - half_pixel);
  float2 centre = gpu_floor (point);
  float4 below = gpu_texel (bounds_low, centre);
  float4 above = gpu_texel (bounds_high, centre);
  float2 motion = { below.w, above.w };
  float4 blend = frame.value.temporal_blend;
  float2 output_size = swizzle (blend, 2, 3);
  float2 moved = motion * output_size;
  float2 previous = swizzle (pixel.value, 0, 1) + moved;
  bool valid = blend.x < 0.5f && previous.x >= 0.0f && previous.y >= 0.0f &&
               previous.x <= output_size.x && previous.y <= output_size.y;

  // The sum q of the two nearest tent weights on each axis both positions
  // one linear fetch and sets its contribution across the jitter cycle.
  // Narrow the cubic tent to a quartic at high reconstruction ratios.
  float2 offset = point - (centre + half_pixel);
  float2 t = gpu_abs (offset);
  float narrow = gpu_smoothstep (1.65f, 2.3f, output_size.y / size.y);
  float2 tent = t * (1.0f - t);
  float2 cube = 1.0f - 3.0f * tent;
  float2 quartic = 1.0f - 4.0f * tent + 2.0f * tent * tent;
  float2 q = mix (2.0f * cube, 2.5f * quartic, narrow);
  float phase = q.x * q.y;
  float2 weight =
    offset * offset * offset * mix (float2 { 2.0f, 2.0f }, 2.5f * t, narrow);

  // At cuts and newly exposed borders use the ordinary linear sample.
  // Convert to allocation UVs only after clamping to the active scene.
  float2 at = valid ? centre + half_pixel + weight / q : point;
  float2 uv = at * swizzle (frame.value.scene_extent, 2, 3);
  float3 fresh = rgb (gpu_sample_level (scene, linear_clamp, uv, 0.0f));
  float4 past = valid ? reproject (history, linear_clamp, previous, output_size)
                      : float4 { 0.0f, 0.0f, 0.0f, 0.0f };
  float3 clipped =
    gpu_clamp (rgb_to_ycocg (rgb (past)), rgb (below), rgb (above));
  float3 remembered = ycocg_to_rgb (clipped);

  // Motion limits the effective history count and flattens phase weighting.
  // A hardware scaler supplies colour but no sample count in alpha.
  float speed = gpu_clamp (gpu_sqrt (dot (motion, motion)) * 36.0f, 0.0f, 1.0f);
  float moving = gpu_clamp (20.0f * dot (moved, moved), 0.0f, 1.0f);
  float share = mix (mix (0.03f, 0.08f, moving), 1.0f, speed * 0.55f);
  float limit = 1.0f / share - 1.0f;
  float samples = blend.y > 0.5f ? 1.0f : past.w;
  float retained = valid ? gpu_clamp (samples, 0.0f, limit) : 0.0f;
  float incoming =
    valid ? mix (phase, 1.0f, gpu_min (1.0f, speed * 1.6f)) : 1.0f;

  // Cross-multiply the reciprocal luminance weights so a single bright
  // sample cannot dominate an HDR edge.
  float fresh_y = gpu_max (0.0f, dot (fresh, float3 { 0.25f, 0.5f, 0.25f }));
  float past_y = gpu_max (0.0f, clipped.x);
  float a = retained * (1.0f + 3.0f * fresh_y);
  float b = incoming * (1.0f + 3.0f * past_y);
  return rgba (mix (remembered, fresh, b / (a + b)), retained + incoming);
}
