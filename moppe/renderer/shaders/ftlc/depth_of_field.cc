#include "temporal.hh"

struct Dof {
  float4 lens; // Focus distance, maximum radius in pixels, near and far planes.
  float4 curve; // Near and far strengths, inverse output size.
};

Screen depth_of_field_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  float2 p = { corner.x, -corner.y };
  return { { p.x, p.y, 0.0f, 1.0f }, p * 0.5f + 0.5f };
}

// The colour sampler clamps at the drawable edges. Clamp depth to the active
// scene instead, before gpu_texel truncates to unsigned texel coordinates.
float lens_depth (const Depth2D<17>& depth,
                  const float2& uv,
                  const float2& jitter,
                  const float2& size) {
  float2 at =
    gpu_clamp ((uv + jitter) * size, float2 { 0.0f, 0.0f }, size - 1.0f);
  return gpu_texel (depth, at);
}

float view_depth (float z, const float4& lens) {
  return z > 1e-6f ? lens.z * lens.w / (z * (lens.w - lens.z) + lens.z)
                   : lens.w;
}

float near_radius (float depth, const float4& lens, float strength) {
  float delta = (lens.x * 0.68f - depth) / gpu_max (depth, 0.45f);
  return lens.y * strength * gpu_clamp (delta, 0.0f, 1.0f);
}

float far_radius (float depth, const float4& lens, float strength) {
  float delta = (depth - lens.x * 1.85f) / (depth + lens.x * 2.6f);
  return lens.y * strength * gpu_clamp (delta, 0.0f, 1.0f);
}

float luminance (const float3& colour) {
  return dot (colour, float3 { 0.2126f, 0.7152f, 0.0722f });
}

float4 dof_tap (const Texture2D<16>& image,
                const Depth2D<17>& depth,
                const Sampler<48>& linear_clamp,
                const float4& lens,
                const float4& curve,
                const float2& jitter,
                const float2& size,
                const float2& uv,
                float centre_d,
                float centre_r,
                float centre_near_blur,
                float centre_far_blur,
                float margin,
                float probe_r,
                const float2& ray,
                float rad_n) {
  float radius = rad_n * probe_r;
  float2 at = uv + ray * (radius * swizzle (curve, 2, 3));
  float z = lens_depth (depth, at, jitter, size);
  float3 colour = rgb (gpu_sample_level (image, linear_clamp, at, 0.0f));
  float d = view_depth (z, lens);
  float near_r = near_radius (d, lens, curve.x);
  float far_r = far_radius (d, lens, curve.y);
  float far_blur = gpu_smoothstep (0.2f, 1.0f, far_r);

  // Let a defocused foreground feather out; keep sharp silhouettes separate.
  float near_hit = (radius <= near_r + 0.35f ? 1.0f : 0.0f) *
                   gpu_smoothstep (0.35f, 1.2f, near_r) *
                   (d <= centre_d - 0.12f ? 1.0f : 0.0f);
  float behind =
    gpu_smoothstep (centre_d - margin, centre_d + 0.25f * margin, d);
  float far_hit = (radius <= centre_r + 0.35f ? 1.0f : 0.0f) *
                  gpu_smoothstep (0.35f, 1.2f, centre_r) *
                  gpu_max (behind, gpu_min (centre_far_blur, far_blur)) *
                  gpu_max (far_blur, centre_near_blur);
  float base = gpu_max (near_hit * 0.85f, far_hit);
  float bokeh =
    1.0f + 0.42f * gpu_smoothstep (0.85f, 2.4f, luminance (colour)) * rad_n;
  float weight = (base > 0.001f ? base : 0.0f) * bokeh;
  return rgba (colour * weight, weight);
}

float4 depth_of_field_fragment (float2 uv,
                                FragCoord pixel,
                                Uniform<Frame, 0> frame,
                                Uniform<Dof, 1> dof,
                                Texture2D<16> image,
                                Depth2D<17> scene_depth,
                                Sampler<48> linear_clamp) {
  float4 lens = dof.value.lens;
  float4 curve = dof.value.curve;
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float2 jitter = swizzle (frame.value.temporal, 2, 3) * float2 { 0.5f, -0.5f };
  float centre_z = lens_depth (scene_depth, uv, jitter, size);
  bool sky = centre_z <= 1e-6f;
  float centre_d = view_depth (centre_z, lens);
  float near_r = near_radius (centre_d, lens, curve.x);
  float far_r = far_radius (centre_d, lens, curve.y);
  float centre_r = gpu_max (near_r, far_r);
  float3 here = rgb (gpu_sample_level (image, linear_clamp, uv, 0.0f));

  // A gap in leaves has sky depth but the resolved quad is not smooth.
  float luma = luminance (here);
  float variation =
    gpu_max (gpu_abs (gpu_ddx (luma)), gpu_abs (gpu_ddy (luma)));
  bool open_sky = sky && variation < 0.012f * gpu_max (luma, 0.015f);
  float self_r = open_sky ? 0.0f : centre_r;
  float probe_r = gpu_max (centre_r, gpu_min (lens.y * curve.x * 0.55f, 6.0f));
  float edge_r = self_r;
  if (lens.y > 0.35f && self_r <= 0.35f && probe_r > 0.35f) {
    float2 step = gpu_min (probe_r, 6.0f) * swizzle (curve, 2, 3);
    float2 dx = { step.x, 0.0f };
    float2 dy = { 0.0f, step.y };
    float z0 = lens_depth (scene_depth, uv + dx, jitter, size);
    float z1 = lens_depth (scene_depth, uv - dx, jitter, size);
    float z2 = lens_depth (scene_depth, uv + dy, jitter, size);
    float z3 = lens_depth (scene_depth, uv - dy, jitter, size);
    float max_z = gpu_max (gpu_max (z0, z1), gpu_max (z2, z3));
    float bleed = near_radius (view_depth (max_z, lens), lens, curve.x);
    edge_r = sky && max_z > 1e-6f ? gpu_max (bleed, centre_r) : bleed;
  }

  float3 focused = here;
  if (lens.y > 0.35f && gpu_max (self_r, edge_r) > 0.35f) {
    float noise =
      gpu_fract (52.9829189f * gpu_fract (0.06711056f * pixel.value.x +
                                          0.00583715f * pixel.value.y));
    float rot = 6.2831853f * noise;
    float2 spin = { gpu_cos (rot), gpu_sin (rot) };
    float2 across = { -spin.y, spin.x };
    float margin = gpu_max (0.45f, centre_d * 0.08f);
    float near_blur = gpu_smoothstep (0.2f, 1.0f, near_r);
    float far_blur = gpu_smoothstep (0.2f, 1.0f, far_r);
    bool small = probe_r < 1.85f;

    // Match post.lisp's precomputed Vogel spiral: cos/sin(2.3999632 * i)
    // and sqrt((i + 0.5) / samples), with four strata for a small disc.
#define TAP(c, s, r)                                                           \
  dof_tap (image,                                                              \
           scene_depth,                                                        \
           linear_clamp,                                                       \
           lens,                                                               \
           curve,                                                              \
           jitter,                                                             \
           size,                                                               \
           uv,                                                                 \
           centre_d,                                                           \
           centre_r,                                                           \
           near_blur,                                                          \
           far_blur,                                                           \
           margin,                                                             \
           probe_r,                                                            \
           spin*(c) + across * (s),                                            \
           r)
    float4 sum =
      rgba (here, 1.0f) + TAP (1.0f, 0.0f, small ? 0.353553385f : 0.25f) +
      TAP (-0.737368822f, 0.675490379f, small ? 0.612372458f : 0.433012694f) +
      TAP (0.0874255449f, -0.996171057f, small ? 0.790569425f : 0.559017003f) +
      TAP (0.608439267f, 0.79360044f, small ? 0.935414374f : 0.661437809f);
    if (!small) {
      sum = sum + TAP (-0.984713554f, -0.174181595f, 0.75f) +
            TAP (0.843755186f, -0.536728203f, 0.82915622f) +
            TAP (-0.259603322f, 0.965715349f, 0.901387811f) +
            TAP (-0.460907787f, -0.887448013f, 0.968245864f);
    }
#undef TAP
    focused = rgb (sum) / sum.w;
  }
  return rgba (focused, 1.0f);
}
