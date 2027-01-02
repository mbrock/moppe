#include "post_rays.hh"

Screen puddle_mirror_vertex (unsigned index) {
  return fullscreen (index);
}

float2 scene_uv (const float4& clip, const float2& jitter) {
  float2 ndc = swizzle (clip, 0, 1) / clip.w + jitter;
  return { ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f };
}

float4 puddle_mirror_fragment (float2 uv,
                               FragCoord pixel,
                               Uniform<Frame, 0> frame,
                               Uniform<Post, 1> post,
                               Texture2D<16> scene,
                               Depth2D<17> scene_depth,
                               Sampler<48> linear_clamp,
                               Sampler<50> nearest_clamp) {
  float2 at = swizzle (pixel.value, 0, 1);
  float surface = gpu_texel (scene_depth, at);
  float share = gpu_clamp (gpu_texel (scene, at).w - 1.0f, 0.0f, 1.0f);
  float4 result = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (surface > 0.0f && share > 0.004f) {
    float2 blur = swizzle (post.value.blur, 0, 1);
    float3 forward = rgb (post.value.ray_forward);
    float3 ray = view_ray (
      at * blur, forward, rgb (post.value.ray_right), rgb (post.value.ray_up));
    float depth = view_depth (surface, post.value.occlusion);
    float away = depth / gpu_max (0.01f, dot (ray, forward));
    float2 place = swizzle (post.value.eye, 0, 2) + swizzle (ray, 0, 2) * away;

    // Rain keeps nearby water trembling.
    float drift = 3.0f * frame.value.camera_position.w;
    float tremble = 0.09f * post.value.shaft_color.w *
                    (1.0f - gpu_smoothstep (8.0f, 30.0f, away));
    float nx = mist_noise (11.0f * place + float2 { drift, 0.0f });
    float nz = mist_noise (11.0f * place + float2 { 31.0f, drift });
    float3 n =
      normalize (float3 { tremble * (nx - 0.5f), 1.0f, tremble * (nz - 0.5f) });
    float3 bounced = ray - 2.0f * dot (ray, n) * n;
    float3 dir =
      normalize (float3 { bounced.x, gpu_max (0.004f, bounced.y), bounced.z });
    float3 start =
      rgb (post.value.eye) - rgb (frame.value.camera_position) + ray * away;
    float4 clip_start = frame.value.view_proj * rgba (start, 1.0f);
    float4 clip_dir = frame.value.view_proj * rgba (dir, 0.0f);
    float2 jitter = swizzle (frame.value.temporal, 2, 3);
    float2 extent = swizzle (frame.value.scene_extent, 0, 1);
    float2 uv_max = 1.0f - blur * 0.5f;
    float2 zero = { 0.0f, 0.0f };

    // Fixed strides past the puddle's own texels, then bisect the first
    // crossing. Jittering the march would speckle the reflected foliage.
    float first = gpu_max (0.22f, 0.03f * away);
    float lo = 0.0f;
    float hi = 0.0f;
    bool met = false;
    bool done = false;
    for (unsigned i = 0u; i < 38u && !done; ++i) {
      float reach = first * gpu_pow (1.23f, float (i));
      float4 c = clip_start + clip_dir * reach;
      float w = gpu_max (c.w, 0.0001f);
      float2 seen = scene_uv (c, jitter);
      float2 edge = gpu_abs (seen - 0.5f);
      bool out = c.w <= 0.0f || gpu_max (edge.x, edge.y) > 0.5f;
      float ray_z = c.z / w;
      float2 point = gpu_clamp (seen, zero, uv_max) * extent;
      float scene_z =
        gpu_sample_level (scene_depth, nearest_clamp, point, 0.0f);
      float gap = w * (1.0f - ray_z / gpu_max (scene_z, 1e-7f));
      met = !out && scene_z > ray_z && gap < gpu_max (0.42f * reach, 0.35f);
      done = out || met;
      lo = done ? lo : reach;
      hi = reach;
    }
    unsigned refinements = met ? 5u : 0u;
    for (unsigned j = 0u; j < refinements; ++j) {
      float middle = 0.5f * (lo + hi);
      float4 c = clip_start + clip_dir * middle;
      float2 point = gpu_clamp (scene_uv (c, jitter), zero, uv_max) * extent;
      float scene_z =
        gpu_sample_level (scene_depth, nearest_clamp, point, 0.0f);
      if (scene_z > c.z / gpu_max (c.w, 0.0001f))
        hi = middle;
      else
        lo = middle;
    }
    float4 end = clip_start + clip_dir * hi;
    float2 end_uv = gpu_clamp (scene_uv (end, jitter), zero, uv_max);
    float grazed =
      met ? 1.0f - gpu_smoothstep (0.10f, 0.30f, dir.y * hi) : 1.0f;

    // A miss or grazing hit sees the far sky. Fold the picture back above
    // the horizon so tree crowns continue instead of smearing at the edge.
    float2 far_uv = scene_uv (clip_dir, jitter);
    float3 flat = normalize (float3 { dir.x, 0.0f, dir.z });
    float4 level = frame.value.view_proj * rgba (flat, 0.0f);
    float skyline = 0.0f;
    if (level.w <= 0.001f)
      skyline = 0.94f * scene_uv (level, jitter).y;
    float fold = gpu_clamp (skyline, 0.03f, 0.5f);
    float past = gpu_abs (far_uv.y) / fold;
    past = past - 2.0f * gpu_floor (0.5f * past);
    float sky_row = far_uv.y < 0.0f ? fold * (1.0f - gpu_abs (1.0f - past))
                                    : gpu_min (far_uv.y, 0.5f);
    float2 folded = { 1.0f - gpu_abs (1.0f - gpu_abs (far_uv.x)), sky_row };
    float2 sky_uv = gpu_clamp (folded, zero, uv_max);
    float open_sky = gpu_smoothstep (0.02f, 0.10f, skyline);
    float3 near_seen =
      rgb (gpu_sample_level (scene, linear_clamp, end_uv * extent, 0.0f));
    float3 far_seen =
      rgb (gpu_sample_level (scene, linear_clamp, sky_uv * extent, 0.0f));
    float3 haze =
      warmed_fog (rgb (frame.value.fog_color), dir, rgb (frame.value.sky_sun));
    float3 sky = mix (haze, far_seen, clip_dir.w >= 0.0f ? open_sky : 0.0f);
    float facing = gpu_clamp (-dot (ray, n), 0.0f, 1.0f);
    float weight = share * (0.02f + 0.98f * gpu_pow (1.0f - facing, 5.0f));
    result =
      rgba (weight * gpu_min (mix (near_seen, sky, grazed), 6.0f), weight);
  }
  return result;
}
