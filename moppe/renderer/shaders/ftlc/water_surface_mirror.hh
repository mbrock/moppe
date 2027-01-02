#pragma once

#include "world_gi.hh"

// Off-screen granite uses the actual 320 deformed triangles. All positions
// here are relative to the start of the mirrored ray.
inline bool
mirror_sphere (const float3& delta, const float3& ray, float r, float limit) {
  float3 d = delta - ray * gpu_clamp (dot (delta, ray), 0.0f, limit);
  return dot (d, d) <= r * r;
}

inline float4 mirror_triangle (const float3& a,
                               const float3& b,
                               const float3& c,
                               const float3& ray,
                               const float4& best) {
  float3 e = b - a;
  float3 f = c - a;
  float3 n = cross (e, f);
  float det = dot (n, ray);
  float3 q = cross (a, ray);
  float u = dot (f, q);
  float v = -dot (e, q);
  float flip = det > 0.0f ? 1.0f : -1.0f;
  float den = gpu_abs (det);
  float t = flip * dot (a, n) / gpu_max (den, 1e-10f);
  bool inside = flip * u >= 0.0f && flip * v >= 0.0f && flip * (u + v) <= den;
  return inside && den > 1e-10f && t > 0.001f && t < best.w
           ? rgba (-flip * n, t)
           : best;
}

inline float4 mirror_patch (Storage<float4, 12> contacts,
                            unsigned base,
                            const float3& shift,
                            const float3& ray,
                            const float3& indices,
                            const float4& last) {
  float3 mid = gpu_floor (indices * 0.00390625f);
  float3 v = indices - 256.0f * mid;
  float3 a = shift + rgb (gpu_load (contacts, base + unsigned (v.x)));
  float3 b = shift + rgb (gpu_load (contacts, base + unsigned (v.y)));
  float3 c = shift + rgb (gpu_load (contacts, base + unsigned (v.z)));
  float3 ab = shift + rgb (gpu_load (contacts, base + unsigned (mid.x)));
  float3 bc = shift + rgb (gpu_load (contacts, base + unsigned (mid.y)));
  float3 ca = shift + rgb (gpu_load (contacts, base + unsigned (mid.z)));
  float4 hit_a = mirror_triangle (a, ab, ca, ray, last);
  float4 hit_b = mirror_triangle (ab, b, bc, ray, hit_a);
  float4 hit_c = mirror_triangle (ca, bc, c, ray, hit_b);
  return mirror_triangle (ab, bc, ca, ray, hit_c);
}

inline float4 mirror_hull (Storage<float4, 12> contacts,
                           unsigned base,
                           unsigned topology,
                           const float3& shift,
                           const float3& ray,
                           float limit) {
  float4 best = { 0.0f, 0.0f, 0.0f, limit };
  for (unsigned i = 0u; i < 20u; ++i) {
    float4 parent = gpu_load (contacts, base + i);
    if (mirror_sphere (shift + rgb (parent), ray, parent.w, best.w)) {
      for (unsigned j = 0u; j < 4u; ++j) {
        unsigned k = i * 4u + j;
        float4 bound = gpu_load (contacts, base + 20u + k);
        if (mirror_sphere (shift + rgb (bound), ray, bound.w, best.w)) {
          float3 ids = rgb (gpu_load (contacts, topology + k));
          best = mirror_patch (contacts, base + 100u, shift, ray, ids, best);
        }
      }
    }
  }
  return best;
}

inline float3 mirror_granite (const float4& hit,
                              const float3& tint,
                              const float3& ray,
                              const float3& sun,
                              const float3& sky,
                              const float3& light,
                              float frozen) {
  float3 n = normalize (rgb (hit));
  float dry = gpu_smoothstep (0.02f, 0.18f, ray.y * hit.w);
  float snow = frozen * dry * gpu_smoothstep (0.02f, 0.61f, n.y);
  float3 base = mix (gpu_pow (tint, 2.2f) * mix (0.28f, 0.79f, dry),
                     float3 { 0.87f, 0.93f, 1.0f },
                     snow);
  float open = gpu_clamp (0.48f + 0.38f * n.y + 0.17f * dry, 0.12f, 1.0f);
  return base * (open * sky + sun * gpu_max (0.0f, dot (n, light)));
}

// The contact index extends 60 cm beyond each cell. Looking up the
// midpoint of each 1.16 m segment therefore covers every possible hit.
inline float4 mirror_bank (Storage<float4, 12> contacts,
                           const float3& start,
                           const float3& ray,
                           const float3& sky,
                           const float3& sun,
                           const float3& light,
                           float frozen,
                           const float3& distant) {
  float4 header = gpu_load (contacts, 0u);
  float side = header.y;
  float4 nearest = rgba (distant, 2.32f);
  for (unsigned part = 0u; part < 2u && nearest.w > 1.16f; ++part) {
    float3 middle = start + ray * (0.58f + 1.16f * float (part));
    float2 cell = gpu_floor (swizzle (middle, 0, 2) * header.z + 0.5f * side);
    float4 span = gpu_load (contacts, unsigned (1.0f + cell.x + side * cell.y));
    unsigned first = unsigned (span.x + 2.0f * (span.y - span.w));
    for (unsigned k = 0u; k < unsigned (span.w); ++k) {
      unsigned addr = first + k * 2u;
      float4 shape = gpu_load (contacts, addr);
      float4 axes = gpu_load (contacts, addr + 1u);
      float3 shift = float3 { shape.x, axes.w, shape.y } - start;
      float limit = nearest.w;
      if (mirror_sphere (shift, ray, shape.z, limit)) {
        unsigned base = unsigned (axes.x) - 263u;
        float4 hit =
          mirror_hull (contacts, base, unsigned (span.z), shift, ray, limit);
        if (hit.w < limit) {
          float3 tint = rgb (gpu_load (contacts, base + 262u));
          float3 lit = mirror_granite (hit, tint, ray, sun, sky, light, frozen);
          nearest = rgba (mix (distant, lit, axes.z), hit.w);
        }
      }
    }
  }
  return nearest;
}

// The terrain horizon and two samples of the canopy supply the reflected
// landscape beyond the copied scene, including the stream's own banks.
inline float3 water_landscape (const Uniform<Frame, 0>& frame,
                               Texture2D<25> closure,
                               Sampler<49> repeat,
                               const float2& uv,
                               const float4& ha,
                               const float4& hb,
                               float density,
                               const float3& ray,
                               const float3& sky_light,
                               const float3& sun_light,
                               float running,
                               float frozen,
                               float calm,
                               float swell,
                               float footprint) {
  float3 light = rgb (frame.value.sun_direction);
  float3 diffuse = rgb (frame.value.sun_diffuse);
  float3 fog = rgb (frame.value.fog_color);
  float3 sky = water_sky (ray,
                          rgb (frame.value.sky_sun),
                          fog,
                          frame.value.sun_direction.w,
                          frame.value.relief.w);
  float4 gi = frame.value.world_gi;
  float horizon = horizon_at (ha, hb, ray) * gi.z;
  float2 xz = swizzle (ray, 0, 2);
  float2 dir = xz / gpu_max (length (xz), 0.0001f);
  float2 inv = swizzle (gi, 0, 1);
  float4 near =
    gpu_sample_level (closure, repeat, uv + dir * 28.0f * inv, 0.0f) * gi.w;
  float4 far =
    gpu_sample_level (closure, repeat, uv + dir * 85.0f * inv, 0.0f) * gi.w;
  float hn = near.y * 48.0f;
  float hf = far.y * 48.0f;
  float sn = hn / gpu_sqrt (hn * hn + 784.0f) * near.z;
  float sf = hf / gpu_sqrt (hf * hf + 7225.0f) * far.z;
  float tree_sin = gpu_max (sn, sf);
  float warmth = sn >= sf ? near.w : far.w;
  float tree_horizon = gpu_min (horizon + tree_sin, 0.98f);
  float hill_hit =
    (1.0f - gpu_smoothstep (horizon - 0.03f, horizon + 0.04f, ray.y)) *
    gpu_smoothstep (0.015f, 0.06f, horizon);
  float tree_hit =
    (1.0f -
     gpu_smoothstep (tree_horizon - 0.04f, tree_horizon + 0.05f, ray.y)) *
    gpu_smoothstep (0.04f, 0.18f, tree_sin);
  float hill_facing =
    gpu_clamp (0.35f - 0.65f * dot (dir, swizzle (light, 0, 2)), 0.0f, 1.0f);
  float3 hill_albedo = mix (srgb (0.14f, 0.19f, 0.11f),
                            srgb (0.26f, 0.29f, 0.22f),
                            gpu_smoothstep (0.08f, 0.35f, horizon));
  float3 tree_albedo =
    mix (srgb (0.10f, 0.19f, 0.09f), srgb (0.56f, 0.38f, 0.11f), warmth);
  float3 hill =
    mix (hill_albedo, srgb (0.68f, 0.76f, 0.85f), frozen) *
    (sky_light + diffuse * hill_facing * gpu_max (light.y, 0.0f) * 0.55f);
  float3 tree = tree_albedo *
                (sky_light + diffuse * hill_facing *
                               gpu_smoothstep (-0.02f, 0.25f, light.y) * 0.65f);
  float3 bank = srgb (0.13f, 0.17f, 0.09f) *
                (sky_light + sun_light * (0.6f * gpu_max (light.y, 0.0f)));
  float banked = gpu_max (
    (1.0f - gpu_smoothstep (0.0f, mix (0.06f, 0.25f, running), ray.y)) *
      mix (0.22f, 0.60f, running),
    0.70f * density * (1.0f - gpu_smoothstep (0.0f, 0.45f, ray.y)));
  float soft = (1.0f - frozen) *
               gpu_max (0.28f * calm,
                        0.39f * swell * gpu_smoothstep (0.1f, 2.0f, footprint));
  float3 soft_sky = mix (sky, fog * 1.08f, soft);
  return mix (mix (mix (soft_sky, hill, hill_hit), tree, tree_hit),
              bank,
              banked * (1.0f - frozen));
}

inline float2 scene_uv (const float4& clip, const float2& jitter) {
  float2 ndc = swizzle (clip, 0, 1) / clip.w + jitter;
  return { ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f };
}

struct WaterMirror {
  float3 seen;
  float trust, reach;
};

// March in doubling strides, bisect the crossing, then fade at the border.
// Near ice needs short strides under the skater; sheltered water needs
// half octaves so adjacent probes both see the same narrow trunk.
inline WaterMirror screen_mirror (const Uniform<Frame, 0>& frame,
                                  Texture2D<29> beneath,
                                  Texture2D<30> depth,
                                  Sampler<48> linear,
                                  Sampler<50> nearest,
                                  const float3& start,
                                  const float3& ray,
                                  const float2& px,
                                  const float2& uv_max,
                                  const float4& foot,
                                  float worth,
                                  float frozen,
                                  float distance,
                                  float inland) {
  bool close_ice = frozen > 0.5f && distance < 9.0f;
  unsigned local_steps = 0u;
  if (foot.x < 0.52f && foot.w > 0.0f)
    local_steps =
      foot.x < 0.12f ? (foot.x < 0.055f ? 4u : 3u) : (foot.x < 0.26f ? 2u : 1u);
  float mirror =
    inland * (1.0f - frozen) * (1.0f - gpu_smoothstep (35.0f, 85.0f, distance));
  unsigned extra = unsigned (0.999f + 8.0f * mirror);
  float noise = gpu_fract (52.9829189f *
                           gpu_fract (0.06711056f * px.x + 0.00583715f * px.y));
  float dither = mix (noise, 0.5f, 0.88f * mirror);
  float2 scale = swizzle (frame.value.scene_extent, 0, 1);
  float2 jitter = swizzle (frame.value.temporal, 2, 3);
  float2 zero = { 0.0f, 0.0f };
  unsigned count =
    worth > 0.0f ? (close_ice ? 20u : 14u + local_steps + extra) : 0u;
  bool done = false;
  bool found = false;
  float lo = 0.0f;
  float hi = 0.0f;
  for (unsigned i = 0u; i < count && !done; ++i) {
    float step = float (i) + dither;
    float octave = step - float (local_steps);
    float refine = mirror * gpu_clamp (0.5f * octave, 0.0f, 8.0f);
    float reach =
      close_ice
        ? (step < 10.0f ? (0.075f + 0.023f * step) * (step + 0.65f)
                        : 3.25f * gpu_pow (2.0f, step - 10.0f))
        : gpu_max (0.4f, 0.012f * distance) * gpu_pow (2.0f, octave - refine);
    float4 c = frame.value.view_proj * rgba (start + ray * reach, 1.0f);
    float w = gpu_max (c.w, 0.0001f);
    float2 at = scene_uv (c, jitter);
    float2 edge = gpu_abs (at - 0.5f);
    bool off = c.w <= 0.0f || gpu_max (edge.x, edge.y) > 0.5f;
    float ray_z = c.z / w;
    float scene_z =
      gpu_sample_level (
        depth, nearest, gpu_clamp (at, zero, uv_max) * scale, 0.0f)
        .x;
    float gap = w * (1.0f - ray_z / gpu_max (scene_z, 1e-7f));
    found = !off && scene_z > ray_z && gap < gpu_max (0.6f * reach, 0.3f);
    done = off || found;
    lo = done ? lo : reach;
    hi = reach;
  }
  unsigned refinements = found ? 5u : 0u;
  for (unsigned j = 0u; j < refinements; ++j) {
    float middle = 0.5f * (lo + hi);
    float4 c = frame.value.view_proj * rgba (start + ray * middle, 1.0f);
    float2 uv = gpu_clamp (scene_uv (c, jitter), zero, uv_max) * scale;
    float scene_z = gpu_sample_level (depth, nearest, uv, 0.0f).x;
    if (scene_z > c.z / gpu_max (c.w, 0.0001f))
      hi = middle;
    else
      lo = middle;
  }
  float4 end = frame.value.view_proj * rgba (start + ray * hi, 1.0f);
  float2 met = scene_uv (end, jitter);
  float2 uv = gpu_clamp (met, zero, uv_max) * scale;
  float confidence = 1.0f;
  if (close_ice && found) {
    float d = gpu_sample_level (depth, nearest, uv, 0.0f).x;
    float gap = end.w - end.z / gpu_max (1e-7f, d);
    float size = gpu_max (0.15f, 0.28f * hi);
    confidence = 1.0f - gpu_smoothstep (size, 2.0f * size, gap);
  }
  float2 edge = gpu_min (met, 1.0f - met);
  float trust = (found ? 1.0f : 0.0f) * worth * confidence *
                gpu_smoothstep (0.0f, 0.07f, gpu_min (edge.x, edge.y));
  return { rgb (gpu_sample_level (beneath, linear, uv, 0.0f)), trust, hi };
}

// A thin on-screen silhouette can slip between probes. Borrow the actual
// colour of the rock only where its face agrees with the opaque depth.
inline float3 mirror_face (const Uniform<Frame, 0>& frame,
                           Texture2D<29> beneath,
                           Texture2D<30> depth,
                           Sampler<48> linear,
                           Sampler<50> nearest,
                           const float2& uv_max,
                           const float3& hit,
                           const float3& rock) {
  float4 c = frame.value.view_proj * rgba (hit, 1.0f);
  float2 at = scene_uv (c, swizzle (frame.value.temporal, 2, 3));
  float2 uv = gpu_clamp (at, float2 { 0.0f, 0.0f }, uv_max) *
              swizzle (frame.value.scene_extent, 0, 1);
  float2 extent = gpu_abs (at - 0.5f);
  float edge = gpu_max (extent.x, extent.y);
  float z = gpu_sample_level (depth, nearest, uv, 0.0f).x;
  float gap = gpu_abs (c.w - c.z / gpu_max (z, 1e-7f));
  float weight = (c.w >= 0.0f ? 1.0f : 0.0f) *
                 (1.0f - gpu_smoothstep (0.025f, 0.11f, gap)) *
                 (1.0f - gpu_smoothstep (0.464f, 0.496f, edge));
  return mix (rock, rgb (gpu_sample_level (beneath, linear, uv, 0.0f)), weight);
}
