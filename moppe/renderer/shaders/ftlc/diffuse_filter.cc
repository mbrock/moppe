#include "diffuse.hh"
#include "temporal.hh"

Screen diffuse_filter_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  float2 p = { corner.x, -corner.y };
  return { { p.x, p.y, 0.0f, 1.0f }, p * 0.5f + 0.5f };
}

float3 bounce_point (const float2& at,
                     float depth,
                     const float4& temporal,
                     const float3& forward,
                     const float3& right,
                     const float3& up) {
  float2 ndc = 2.0f * (at + 0.5f) / swizzle (temporal, 0, 1) - 1.0f;
  return (forward + right * (ndc.x - temporal.z) + up * (-ndc.y - temporal.w)) *
         depth;
}

float4 diffuse_filter_fragment (float2 uv,
                                FragCoord pixel,
                                Uniform<Frame, 0> frame,
                                Uniform<Bounce, 1> bounce,
                                Texture2D<16> incident,
                                Texture2D<17> geometry,
                                Texture2D<18> history,
                                Texture2D<19> previous_geometry,
                                Texture2D<20> motion) {
  float2 cell = gpu_floor (swizzle (pixel.value, 0, 1));
  float2 centre = 2.0f * cell;
  float4 surface = gpu_texel (geometry, cell);
  float3 normal = rgb (surface);
  float depth = surface.w;
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  float4 result = zero;
  if (depth < 80.0f && dot (normal, normal) > 0.5f) {
    float4 temporal = frame.value.temporal;
    float2 size = swizzle (temporal, 0, 1);
    float3 forward = rgb (frame.value.view_forward);
    float3 right = rgb (frame.value.view_right);
    float3 up = rgb (frame.value.view_up);
    float3 point = bounce_point (centre, depth, temporal, forward, right, up);

    // Fit the current 5x5 neighbourhood to the receiver's tangent plane.
    float2 end = swizzle (bounce.value.gather, 0, 1) - 1.0f;
    float span = 4.0f * depth / size.y;
    float tolerance = 0.007f + 0.5f * span;
    float4 signal = zero;
    float4 square = zero;
    float weight = 0.0f;
    float lamp = 0.0f;
    for (unsigned k = 0u; k < 25u; ++k) {
      float2 offset = { float (k % 5u) - 2.0f, float (k / 5u) - 2.0f };
      float2 at = gpu_clamp (cell + offset, float2 { 0.0f, 0.0f }, end);
      float4 tap = gpu_texel (geometry, at);
      float4 light = gpu_texel (incident, at);
      float face = dot (normal, rgb (tap));
      float3 p = bounce_point (2.0f * at, tap.w, temporal, forward, right, up);
      float distance = gpu_abs (dot (normal, p - point));
      float plane =
        1.0f - gpu_smoothstep (tolerance, 3.5f * tolerance, distance);
      float spatial = 1.0f / (1.0f + 0.40f * dot (offset, offset));
      float w = plane * spatial * gpu_smoothstep (0.52f, 0.97f, face);
      signal = signal + w * untag_light (light);
      square = square + w * light * light;
      weight = weight + w;
      lamp = gpu_max (lamp, w * light.w);
    }

    // Motion is unjittered UV. Reproject the winning full-resolution
    // texel into the old grid and keep only matching bilinear taps.
    float2 flow = swizzle (gpu_texel (motion, centre), 0, 1);
    float4 region = bounce.value.history_region;
    float2 extent = swizzle (region, 0, 1);
    float2 here = (centre + 0.5f) / size;
    float2 delta = float2 { 0.5f, -0.5f } *
                   (swizzle (region, 2, 3) - swizzle (temporal, 2, 3));
    float2 location = 0.5f * ((here + flow + delta) * extent - 0.5f);
    float2 edge = 0.5f * (extent - 1.0f);
    float2 low = gpu_floor (location);
    float3 previous = point + (rgb (frame.value.camera_position) -
                               rgb (frame.value.previous_camera_position));
    float4 clip = frame.value.previous_view_proj * rgba (previous, 1.0f);
    float threshold = 0.02f + 0.019f * depth;
    bool valid = extent.x > 0.0f && clip.w > 0.0f;
    float4 old = zero;
    float support = 0.0f;
    float old_lamp = 0.0f;
    for (unsigned k = 0u; k < 4u; ++k) {
      float2 q = low + float2 { float (k % 2u), float (k / 2u) };
      bool inside =
        valid && q.x >= 0.0f && q.y >= 0.0f && q.x <= edge.x && q.y <= edge.y;
      float2 at = inside ? q : float2 { 0.0f, 0.0f };
      float4 tap = gpu_texel (previous_geometry, at);
      float4 light = gpu_texel (history, at);
      float face = dot (normal, rgb (tap));
      float dz = gpu_abs (tap.w - clip.w);
      float z = 1.0f - gpu_smoothstep (threshold, 2.5f * threshold, dz);
      float2 tent = 1.0f - gpu_abs (location - q);
      float w = tent.x * tent.y * z * gpu_smoothstep (0.65f, 0.96f, face);
      old = old + (inside ? w * untag_light (light) : zero);
      support = support + (inside ? w : 0.0f);
      old_lamp = gpu_max (old_lamp, inside ? w * light.w : 0.0f);
    }

    // Even a flat neighbourhood can miss a sparse sunlit hit. Allow
    // some history beyond the variance bound, less on moving surfaces.
    float denom = gpu_max (0.001f, weight);
    float4 mean = signal / denom;
    float4 variance = gpu_max (zero, square / denom - mean * mean);
    float2 pixels = flow * size;
    float moving = gpu_smoothstep (0.25f, 36.0f, dot (pixels, pixels));
    bool rays =
      bounce.value.trace_info.x > 0.5f || bounce.value.region.z > 0.0f;
    float3 sky = rgb (frame.value.ambient) + rgb (frame.value.sun_diffuse);
    float energy = dot (sky, float3 { 0.27f, 0.64f, 0.09f });
    float tap = rays ? gpu_min (0.12f, 0.08f * energy) : 0.0f;
    float slack = 0.002f + tap * mix (1.0f, 0.55f, moving);
    float4 past = old / gpu_max (0.001f, support);

    // Lamp visibility needs a shorter memory and a tighter clamp.
    bool direct = lamp > 0.0f;
    bool ambient_ray = !direct && old_lamp <= 0.0f;
    float leeway = ambient_ray ? 0.115f : 0.002f;
    float4 limits = { 1.5f, 1.5f, 1.5f, ambient_ray ? 1.45f : 0.52f };
    float4 width =
      float4 { slack, slack, slack, leeway } + limits * gpu_sqrt (variance);
    float4 residual = gpu_clamp (past - mean, -width, width);
    float history_mix = rays ? mix (0.94f, 0.84f, moving) : 0.89f;
    float alpha_mix = ambient_ray ? history_mix : 0.56f;
    float trust = gpu_smoothstep (0.04f, 0.68f, support);
    float4 blend = { history_mix, history_mix, history_mix, alpha_mix };
    float4 filtered = mean + blend * trust * residual;
    result = rgba (rgb (filtered), direct ? filtered.w : -filtered.w);
  }
  return result;
}
