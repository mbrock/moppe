#include "temporal.hh"

struct Smear {
  float4 streak; // Frame share, maximum length, tap limit, pixels per tap.
};

Screen motion_blur_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  float2 p = { corner.x, -corner.y };
  return { { p.x, p.y, 0.0f, 1.0f }, p * 0.5f + 0.5f };
}

float2
scene_texel (const float2& uv, const float2& jitter, const float2& size) {
  return gpu_clamp (
    gpu_floor ((uv + jitter) * size), float2 { 0.0f, 0.0f }, size - 1.0f);
}

float4 motion_blur_fragment (float2 uv,
                             FragCoord pixel,
                             Uniform<Frame, 0> frame,
                             Uniform<Smear, 1> smear,
                             Texture2D<16> image,
                             Texture2D<17> scene_motion,
                             Depth2D<18> scene_depth,
                             Sampler<48> linear_clamp) {
  float4 streak = smear.value.streak;
  float2 scene_size = swizzle (frame.value.temporal, 0, 1);
  float2 output_size = swizzle (frame.value.temporal_blend, 2, 3);
  float2 jitter = swizzle (frame.value.temporal, 2, 3) * float2 { 0.5f, -0.5f };
  float2 centre = scene_texel (uv, jitter, scene_size);
  float depth = gpu_max (gpu_texel (scene_depth, centre), 1e-7f);
  float2 scale = output_size * streak.x;
  float2 motion = swizzle (gpu_texel (scene_motion, centre), 0, 1) * scale;
  float extent = gpu_sqrt (dot (motion, motion));
  float reach = gpu_min (extent, streak.y);
  float2 span = motion * (reach / gpu_max (extent, 0.0001f));
  unsigned taps =
    unsigned (gpu_clamp (gpu_floor (reach / streak.w), 0.0f, streak.z));
  float offset =
    gpu_fract (52.9829189f * gpu_fract (0.06711056f * pixel.value.x +
                                        0.00583715f * pixel.value.y));
  float3 here = rgb (gpu_sample_level (image, linear_clamp, uv, 0.0f));
  float4 sum = rgba (here, 1.0f);
  for (unsigned i = 0u; i < taps; ++i) {
    float along = (float (i) + offset) / float (taps) - 0.5f;
    float2 at = uv + (span * along) / output_size;
    float2 texel = scene_texel (at, jitter, scene_size);
    float2 tap_motion = swizzle (gpu_texel (scene_motion, texel), 0, 1) * scale;
    float tap_reach =
      gpu_min (gpu_sqrt (dot (tap_motion, tap_motion)), streak.y);

    // A nearer surface only contributes where its streak reaches back here.
    float nearer =
      gpu_smoothstep (1.02f, 1.1f, gpu_texel (scene_depth, texel) / depth);
    float covers =
      gpu_clamp (0.5f * tap_reach - gpu_abs (along) * reach + 1.0f, 0.0f, 1.0f);
    float weight = mix (1.0f, covers, nearer);
    float3 colour = rgb (gpu_sample_level (image, linear_clamp, at, 0.0f));
    sum = sum + rgba (colour * weight, weight);
  }
  return rgba (rgb (sum) / sum.w, 1.0f);
}
