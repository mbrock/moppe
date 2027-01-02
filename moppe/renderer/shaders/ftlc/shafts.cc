#include "noise.hh"
#include "post_rays.hh"

Screen shafts_vertex (unsigned index) {
  return fullscreen (index);
}

float temporal_ign (const float2& px, const float4& temporal) {
  float spatial = gpu_fract (
    52.9829189f * gpu_fract (0.06711056f * px.x + 0.00583715f * px.y));
  float phase = gpu_fract (temporal.z * temporal.x * 0.5f + 0.5f);
  return gpu_fract (spatial + phase);
}

float beam_profile (const float3& delta, const float4& axis) {
  float3 forward = rgb (axis);
  float z = dot (forward, delta);
  float3 slope = (delta - forward * z) / gpu_max (0.35f, z);
  float wide = dot (slope, slope) + 2.0f * slope.y * slope.y;
  float low = (1.0f - gpu_smoothstep (0.02f, 0.38f, wide)) *
              (1.0f - gpu_smoothstep (-0.035f, 0.004f, slope.y));
  float high =
    axis.w >= 1.5f ? 1.0f - gpu_smoothstep (0.004f, 0.089f, wide) : 0.0f;
  return gpu_smoothstep (0.0f, 0.4f, z) * (low + 1.65f * high);
}

float2 beam_clip (const float2& span,
                  const float3& origin,
                  const float3& ray,
                  const float3& plane) {
  float rate = dot (ray, plane);
  float cut = -dot (origin, plane) / (rate >= 0.0f ? gpu_max (rate, 0.00001f)
                                                   : gpu_min (rate, -0.00001f));
  return rate >= 0.0f ? float2 { gpu_max (cut, span.x), span.y }
                      : float2 { span.x, gpu_min (cut, span.y) };
}

// Clip to the four sides of a headlight beam before sampling its profile.
float beam_air (const float3& origin,
                const float3& ray,
                float limit,
                const float4& axis,
                float reach,
                float noise) {
  float3 f = rgb (axis);
  float3 side = cross (f, float3 { 0.0f, 1.0f, 0.0f });
  float3 up = cross (side, f);
  float3 wide = f * 0.63f;
  float3 tall = f * 0.37f;
  float2 span = { 0.0f,
                  gpu_min (limit, reach + gpu_sqrt (dot (origin, origin))) };
  span = beam_clip (span, origin, ray, wide + side);
  span = beam_clip (span, origin, ray, wide - side);
  span = beam_clip (span, origin, ray, tall + up);
  span = beam_clip (span, origin, ray, tall - up);
  float stride = (span.y - span.x) / 8.0f;
  float light = 0.0f;
  if (stride > 0.0f) {
    float sum = 0.0f;
    for (unsigned j = 0u; j < 8u; ++j) {
      float t = span.x + stride * (float (j) + noise);
      float3 delta = origin + ray * t;
      float d2 = dot (delta, delta);
      float fade = gpu_max (0.0f, 1.0f - d2 / (reach * reach));
      sum += fade * fade * beam_profile (delta, axis) /
             (1.0f + 0.03f * d2 + 0.012f * t);
    }
    float toward = gpu_max (0.0f, -dot (f, ray));
    light = stride * (0.55f + 2.4f * gpu_pow (toward, 6.0f)) * sum;
  }
  return light;
}

float fire_air (const float3& origin,
                const float3& ray,
                float limit,
                float reach) {
  float t0 = -dot (origin, ray);
  float3 off = origin + ray * t0;
  float radius = gpu_min (0.78f, 0.15f * reach);
  float span = 1.8f * radius;
  return radius * gpu_exp (-1.4f * dot (off, off) / (radius * radius)) *
         (gpu_smoothstep (t0 - span, t0 + span, limit) -
          gpu_smoothstep (t0 - span, t0 + span, 0.0f));
}

float shadow_dither (const float3& world) {
  float3 p = gpu_floor (world * 3.0f);
  unsigned seed = (lattice_index (p.x) * 0x9e3779b9u) ^
                  (lattice_index (p.y) * 0x85ebca6bu) ^
                  (lattice_index (p.z) * 0xc2b2ae35u);
  return (float (hash_bits (seed)) + 0.5f) / 16777216.0f;
}

float cascade_edge (const float2& at) {
  return 2.0f * gpu_max (gpu_abs (at.x - 0.5f), gpu_abs (at.y - 0.5f));
}

float inside_sun_map (const float3& at) {
  return at.x >= 0.0f && at.x <= 1.0f && at.y >= 0.0f && at.y <= 1.0f &&
             at.z >= 0.0f && at.z <= 1.0f
           ? 1.0f
           : 0.0f;
}

// One comparison from the near, far or detailed tile, without clouds.
float sun_lit_once_at (const Depth2D<24>& map,
                       const Sampler<51>& compare,
                       const float3& near_at,
                       const float3& far_at,
                       const float3& world,
                       const float4& shadow,
                       const float4& window) {
  float2 near_uv = swizzle (near_at, 0, 1);
  float edge = cascade_edge (near_uv);
  float dither = shadow_dither ((edge < 0.8f ? 8.0f : 1.0f) * world);
  float near_weight =
    (1.0f - gpu_smoothstep (0.86f, 0.96f, edge)) * inside_sun_map (near_at);
  float near = near_weight > dither ? 1.0f : 0.0f;
  float2 inset =
    0.5f + (near_uv - swizzle (window, 0, 1)) * swizzle (window, 2, 3);
  float detail = 1.0f - gpu_smoothstep (0.82f, 0.96f, cascade_edge (inset));
  float fine = detail > dither ? near : 0.0f;
  float far_edge = cascade_edge (swizzle (far_at, 0, 1));
  float far_weight = (1.0f - gpu_smoothstep (0.75f, 0.97f, far_edge)) *
                     inside_sun_map (far_at) *
                     (shadow.w >= 1e-7f ? 1.0f : 0.0f);
  float3 at = mix (far_at, near_at, near);
  float2 uv = { 0.4f * (at.x + (1.0f - near)), at.y };
  float2 tight = { 0.8f + 0.2f * inset.x, inset.y };
  // At bias 1.86 the inset uses the full near bias (smoothstep ends at 1.5).
  float bias = mix ((1.86f * 1.5f + 0.5f) * shadow.w, 1.86f * shadow.z, near);
  float tap = gpu_compare (map, compare, mix (uv, tight, fine), at.z - bias);
  return mix (1.0f, tap, shadow.x * mix (far_weight, 1.0f, near));
}

float3 sun_map_coordinate (const float4& clip) {
  return { clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f, clip.z };
}

float3 sun_map_direction (const float4& clip) {
  return { clip.x * 0.5f, clip.y * -0.5f, clip.z };
}

// The shadowed mist is at the valley floor (crest = 0).
float3
mist_inscatter (const float3& fog, const float3& view, const float3& sun) {
  float daylight = gpu_smoothstep (-0.08f, 0.16f, sun.y);
  float golden = daylight * (1.0f - gpu_smoothstep (0.06f, 0.38f, sun.y));
  float toward = gpu_max (dot (view, sun), 0.0f);
  float away = gpu_max (-dot (view, sun), 0.0f);
  float3 cool = mix (float3 { 1.0f, 1.0f, 1.0f },
                     float3 { 0.86f, 0.94f, 1.10f },
                     away * daylight * 0.65f);
  float3 base = fog * cool * mix (0.88f, 0.90f, daylight);
  float3 cream = gpu_pow (float3 { 1.0f, 0.97f, 0.90f }, 2.2f);
  float3 mie_tint =
    mix (cream, gpu_pow (float3 { 1.0f, 0.60f, 0.28f }, 2.2f), golden);
  float3 pale =
    mix (cream, gpu_pow (float3 { 1.0f, 0.90f, 0.76f }, 2.2f), golden);
  float3 mie = pale * (gpu_pow (toward, 3.0f) * (0.16f + 0.40f * golden)) +
               mie_tint * (gpu_pow (toward, 16.0f) * (0.16f + 0.72f * golden));
  return base + mie * (daylight * 0.45f);
}

float phase_lobe (float g, float mu) {
  return (1.0f - g * g) /
         (12.5663706f * gpu_pow (1.0f + g * g - 2.0f * g * mu, 1.5f));
}

float4 shafts_fragment (float2 uv,
                        FragCoord pixel,
                        Uniform<Frame, 0> frame,
                        Uniform<Post, 1> post,
                        Storage<float4, 11> light_data,
                        Depth2D<16> scene_depth,
                        Depth2D<24> shadow_map,
                        Sampler<50> nearest_clamp,
                        Sampler<51> shadow_compare) {
  float2 p = gpu_floor (swizzle (pixel.value, 0, 1));
  float2 blur = swizzle (post.value.blur, 0, 1);
  float2 sample_uv = (p * 2.0f + 0.5f) * blur;
  float3 forward = rgb (post.value.ray_forward);
  float3 ray = view_ray (
    sample_uv, forward, rgb (post.value.ray_right), rgb (post.value.ray_up));
  float3 camera = rgb (post.value.eye);
  float2 point =
    gpu_clamp (sample_uv, float2 { 0.0f, 0.0f }, 1.0f - blur * 0.5f);
  float surface =
    gpu_sample_level (scene_depth,
                      nearest_clamp,
                      point * swizzle (frame.value.scene_extent, 0, 1),
                      0.0f);
  float depth = view_depth (surface, post.value.occlusion);
  float jitter = temporal_ign (p, frame.value.temporal);
  float limit = depth / gpu_max (0.01f, dot (ray, forward));
  float4 grid = frame.value.light_grid;
  float3 cam_rel = camera - rgb (frame.value.camera_position);
  float3 beams = { 0.0f, 0.0f, 0.0f };
  for (unsigned k = 0u; k < unsigned (grid.z); ++k) {
    unsigned base = unsigned (grid.x * grid.x) + k * 3u;
    float4 source = gpu_load (light_data, base);
    float4 axis = gpu_load (light_data, base + 1u);
    float3 color = rgb (gpu_load (light_data, base + 2u));
    float3 origin = cam_rel - rgb (source);
    float light = 0.0f;
    if (axis.w < 0.0f)
      light = fire_air (origin, ray, limit, source.w);
    if (axis.w > 0.0f)
      light = beam_air (origin, ray, limit, axis, source.w, jitter);
    beams = beams + color * light;
  }

  // Spend every step before the surface. Project the rays once, then
  // travel along the lines they trace in the two orthographic sun maps.
  float4 shafts = post.value.shafts;
  float dt = gpu_min (shafts.x, gpu_max (limit, 0.05f)) / shafts.z;
  float sigma = shafts.y;
  float4 relief = frame.value.relief;
  float land_relief = gpu_max (relief.y, 1.0f);
  float mist = relief.w;
  float y0 = relief.x + 0.03f * land_relief;
  float scale_h = gpu_clamp (land_relief * 0.145f, 38.0f, 95.0f);
  float4 eye = rgba (cam_rel, 1.0f);
  float4 direction = rgba (ray, 0.0f);
  float4 clip_eye = frame.value.view_proj * eye;
  float4 clip_ray = frame.value.view_proj * direction;
  float3 near_eye = sun_map_coordinate (frame.value.sun_view * eye);
  float3 near_ray = sun_map_direction (frame.value.sun_view * direction);
  float3 far_eye = sun_map_coordinate (frame.value.sun_view_far * eye);
  float3 far_ray = sun_map_direction (frame.value.sun_view_far * direction);
  float3 toward = rgb (frame.value.sun_direction);
  float4 across =
    rgba (normalize (float3 { toward.z, 0.0001f, -toward.x }), 0.0f);
  float3 near_across = sun_map_direction (frame.value.sun_view * across);
  float3 far_across = sun_map_direction (frame.value.sun_view_far * across);

  float4 color = post.value.shaft_color;
  unsigned steps = color.w > 0.0f ? unsigned (shafts.z) : 0u;
  float gathered = 0.0f;
  float transmission = gpu_exp (-sigma * jitter * dt);
  float shadowed = 0.0f;
  bool beyond = false;
  for (unsigned i = 0u; i < steps && !beyond; ++i) {
    float distance = (float (i) + jitter) * dt;
    float4 c = clip_eye + clip_ray * distance;
    beyond = c.w <= 0.0f || c.z / c.w < surface;
    float3 pos = camera + ray * distance;
    float height = gpu_max ((pos.y - y0) / scale_h, 0.0f);
    float basin = gpu_exp (-gpu_min (height, 18.0f));
    float density = 1.0f + (0.42f + mist * 2.2f) * basin;
    float fading = gpu_exp (-(sigma * density) * dt);
    float aside =
      1.1f * (gpu_fract (7.0f * jitter + 0.618034f * float (i)) - 0.5f);
    float direct =
      sun_lit_once_at (shadow_map,
                       shadow_compare,
                       near_eye + near_ray * distance + near_across * aside,
                       far_eye + far_ray * distance + far_across * aside,
                       pos,
                       frame.value.shadow,
                       frame.value.sun_detail);
    float lit = mix (0.07f, 1.0f, direct);
    if (!beyond) {
      gathered += lit * density * transmission;
      transmission *= fading;
      shadowed += (1.0f - lit) * dt * basin;
    }
  }

  // Open sky retains its veil only near the horizon.
  float sky = surface > 0.0f
                ? 1.0f
                : 1.0f - gpu_smoothstep (0.02f, 0.20f, gpu_abs (ray.y));
  float veil = 0.72f * gpu_smoothstep (0.02f, 0.17f, toward.y) * sky *
               (1.0f - gpu_exp (-0.0056f * mist * shadowed));
  float scatter = gathered * sigma * dt;
  float3 sun = normalize (toward);
  float mu = dot (ray, sun);
  float phase = 0.70f * phase_lobe (0.64f, mu) + 0.30f * phase_lobe (0.22f, mu);
  float golden = 1.0f - gpu_smoothstep (0.08f, 0.42f, sun.y);
  float about_sun = mix (0.06f, 1.0f, gpu_smoothstep (0.80f, 0.985f, mu));
  float afternoon = gpu_smoothstep (0.73f, 0.99f, mu) *
                    (1.0f - gpu_smoothstep (0.32f, 0.72f, sun.y)) *
                    gpu_smoothstep (0.02f, 0.17f, sun.y);
  float3 tint = mix (float3 { 1.0f, 0.99f, 0.96f },
                     float3 { 1.24f, 0.88f, 0.58f },
                     gpu_max (golden * about_sun, 0.88f * afternoon)) *
                (1.0f + 0.48f * golden + 0.28f * afternoon);
  float luma = dot (rgb (color), float3 { 0.2126f, 0.7152f, 0.0722f });
  float3 light = mix (rgb (color),
                      float3 { 0.97f, 1.0f, 0.99f } * luma,
                      0.85f * mist * (1.0f - about_sun));
  float3 droplets = mix (
    float3 { 2.3f, 2.36f, 2.26f }, float3 { 3.0f, 2.48f, 1.75f }, about_sun);
  float3 glow = light * tint *
                mix (float3 { 1.0f, 1.0f, 1.0f }, droplets, mist) *
                (phase * scatter);
  float3 fog = rgb (frame.value.fog_color);
  float3 sky_sun = rgb (frame.value.sky_sun);
  float3 haze = mix (
    warmed_fog (fog, ray, sky_sun), mist_inscatter (fog, ray, sky_sun), mist);
  return rgba (glow - veil * haze * float3 { 0.94f, 0.895f, 0.925f } +
                 beams * (0.0025f + 0.024f * mist + 0.006f * grid.w),
               depth);
}
