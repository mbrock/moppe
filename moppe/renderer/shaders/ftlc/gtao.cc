#include "bilateral.hh"

Screen gtao_vertex (unsigned index) {
  return fullscreen (index);
}

// Work in camera space (right, down, forward). Adding the camera's world
// position before subtracting can cost a whole texel near the eye.
float3 ao_offset (const float3& ray,
                  const float2& pixel_step,
                  const float2& delta,
                  float z0,
                  float z1) {
  float2 offset = pixel_step * delta * z1;
  return ray * (z1 - z0) + float3 { offset.x, offset.y, 0.0f };
}

// Prefer the side belonging to the centre surface at a silhouette.
// Extend an isolated foreground pixel as a front-facing plane.
float3 depth_tangent (const Depth2D<16>& scene_depth,
                      const float4& occlusion,
                      const float2& centre,
                      const float2& last_pixel,
                      const float3& ray,
                      const float2& pixel_step,
                      float depth,
                      const float2& step) {
  float2 lo = centre - step;
  float2 hi = centre + step;
  float zm =
    view_depth (gpu_texel (scene_depth, gpu_max (lo, 0.0f)), occlusion);
  float zp =
    view_depth (gpu_texel (scene_depth, gpu_min (hi, last_pixel)), occlusion);
  float dm = gpu_min (lo.x, lo.y) < 0.0f ? 1.0e6f : gpu_abs (zm - depth);
  float2 over = last_pixel - hi;
  float dp = gpu_min (over.x, over.y) < 0.0f ? 1.0e6f : gpu_abs (zp - depth);
  bool ahead = dp <= dm;
  float value = gpu_min (dm, dp) > depth * 0.06f ? depth : (ahead ? zp : zm);
  float sign = ahead ? 1.0f : -1.0f;
  return sign * ao_offset (ray, pixel_step, step * sign, depth, value);
}

float ao_angle (float cosine) {
  float s = gpu_abs (cosine);
  float a =
    gpu_sqrt (gpu_max (1.0f - s, 0.0f)) *
    (1.5707963f + s * (-0.2145988f + s * (0.0889789f + s * -0.0501743f)));
  return cosine < 0.0f ? 3.14159265f - a : a;
}

// Integrate a half slice from the horizon to the tangent plane.
float ao_arc (float nv, float ns, float plane, float horizon) {
  float sine = gpu_sqrt (gpu_max (0.0f, 1.0f - horizon * horizon));
  return gpu_max (0.0f,
                  nv * horizon * horizon +
                    ns *
                      (ao_angle (plane) - ao_angle (horizon) + sine * horizon));
}

// Signed distance to the stone edge, fading inside the sill and up the wall.
float footing_shade (const float3& point,
                     const float4& centre,
                     const float4& shape) {
  float3 d = point - rgb (centre);
  float2 dir = swizzle (shape, 0, 1);
  float2 to_side = { dir.y, -dir.x };
  float2 plan = swizzle (d, 0, 2);
  float2 local = { dot (plan, to_side), dot (plan, dir) };
  float2 q = gpu_abs (local) - swizzle (shape, 2, 3);
  float2 outside = gpu_max (q, 0.0f);
  float edge =
    gpu_sqrt (dot (outside, outside)) + gpu_min (gpu_max (q.x, q.y), 0.0f);
  float section = gpu_smoothstep (-1.4f, -0.5f, d.y) *
                  (1.0f - gpu_smoothstep (0.08f, 1.1f, d.y));
  float seam = 1.0f - gpu_smoothstep (0.0f, 0.52f, gpu_abs (edge));
  float apron = 1.0f - gpu_smoothstep (0.0f, 2.45f, gpu_max (0.0f, edge));
  return centre.w * section * (0.29f * seam + 0.16f * apron);
}

float4 gtao_fragment (float2 uv,
                      FragCoord pixel,
                      Uniform<Post, 0> post,
                      Storage<float4, 1> footings,
                      Depth2D<16> scene_depth) {
  float4 occlusion = post.value.occlusion;
  float2 px = swizzle (pixel.value, 0, 1);
  float2 centre = gpu_floor (px) * 2.0f;
  float depth = view_depth (gpu_texel (scene_depth, centre), occlusion);
  float ao = 1.0f;
  if (depth < 145.0f) {
    float3 right = rgb (post.value.ray_right);
    float3 up = rgb (post.value.ray_up);
    float2 span = { gpu_sqrt (dot (right, right)), gpu_sqrt (dot (up, up)) };
    float4 blur = post.value.blur;
    float2 size = swizzle (blur, 0, 1);
    float2 last_pixel = size - 1.0f;
    float2 pixel_step = 2.0f * span / size;
    float2 jitter = { blur.z, -blur.w };
    float2 xy = (centre + 0.5f) * pixel_step - (jitter + 1.0f) * span;
    float3 ray = { xy.x, xy.y, 1.0f };
    float3 view = -normalize (ray);
    float3 dx = depth_tangent (scene_depth,
                               occlusion,
                               centre,
                               last_pixel,
                               ray,
                               pixel_step,
                               depth,
                               float2 { 1.0f, 0.0f });
    float3 dy = depth_tangent (scene_depth,
                               occlusion,
                               centre,
                               last_pixel,
                               ray,
                               pixel_step,
                               depth,
                               float2 { 0.0f, 1.0f });
    float3 face = cross (dy, dx);
    float3 normal = face / gpu_sqrt (gpu_max (1.0e-24f, dot (face, face)));
    float nv = gpu_max (0.0f, dot (normal, view));
    float metres = pixel_step.y * depth;
    float radius = gpu_min (occlusion.x, 0.14f * size.y * metres);
    float inv_r2 = 1.0f / (radius * radius);
    float reach = radius / metres;

    // Rotate three diameters over the resolve cycle. Each half searches
    // outwards in quadratic steps and counts a surface crossing only once.
    float noise = gpu_fract (
      52.9829189f * gpu_fract (0.06711056f * px.x + 0.00583715f * px.y));
    float phase = gpu_fract (blur.z * blur.x * 0.5f + 0.5f);
    float rotation = gpu_fract (noise + phase);
    float sum = 0.0f;
    for (unsigned i = 0u; i < 6u; ++i) {
      float angle = 1.04719755f * (rotation + float (i));
      float2 dir = { gpu_cos (angle), gpu_sin (angle) };
      float shift = gpu_fract (float (i) * 0.618034f + rotation * 6.0f);
      float start = 0.15f + 0.8f * shift;
      float3 axis = { dir.x, dir.y, 0.0f };
      float3 side = normalize (axis - view * dot (view, axis));
      float ns = dot (normal, side);
      float plane = -ns / gpu_sqrt (gpu_max (1.0e-8f, nv * nv + ns * ns));
      float horizon = plane;
      for (unsigned j = 0u; j < 3u; ++j) {
        float u = 0.33333333f * (float (j) + start);
        float step = 1.4f + u * u * reach;
        float2 delta = gpu_floor (0.5f + dir * step);
        float2 at =
          gpu_clamp (centre + delta, float2 { 0.0f, 0.0f }, last_pixel);
        float z = view_depth (gpu_texel (scene_depth, at), occlusion);
        float3 p = ao_offset (ray, pixel_step, at - centre, depth, z);
        float r2 = gpu_max (dot (p, p), 1.0e-10f);
        float3 d = p / gpu_sqrt (r2);
        float weight = gpu_max (0.0f, 1.0f - r2 * inv_r2) *
                       gpu_smoothstep (0.02f, 0.14f, dot (normal, d));
        horizon = gpu_max (horizon, mix (plane, dot (view, d), weight));
      }
      sum = sum + ao_arc (nv, ns, plane, gpu_clamp (horizon, -1.0f, 1.0f));
    }

    // Walls can block sky outside the screen-space search. Intersecting
    // foundations share that missing sky, so keep only the strongest.
    float wall = 0.0f;
    if (depth < 74.0f && post.value.eye.w > 0.0f) {
      float3 point =
        depth * (rgb (post.value.ray_forward) + normalize (right) * ray.x +
                 normalize (up) * -ray.y);
      unsigned count = unsigned (post.value.eye.w);
      for (unsigned i = 0u; i < count; ++i) {
        float4 base = gpu_load (footings, i * 2u);
        float4 shape = gpu_load (footings, i * 2u + 1u);
        wall = gpu_max (wall, footing_shade (point, base, shape));
      }
    }

    // A crease shades no mist in front of it.
    float clear = gpu_exp (-post.value.shafts.y * depth);
    float seen = clear / (clear + 4.0f * (1.0f - clear));
    float strength =
      occlusion.y * seen * (1.0f - gpu_smoothstep (65.0f, 145.0f, depth));
    ao = (1.0f - wall * strength) *
         (1.0f - gpu_min (0.72f, strength * (sum / 6.0f)));
  }
  // Carry linear depth in green for the joint bilateral upsample.
  return { ao, depth, 0.0f, 1.0f };
}
