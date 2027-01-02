#pragma once

#include "haze.hh"
#include "noise.hh"
#include "scene.hh"
#include "temporal.hh"

// Tile relief in the plane of the lining, including mirrored UVs.
inline float3 relief_normal (const float3& n,
                             const float2& slopes,
                             const float3& px,
                             const float3& py,
                             const float2& tx,
                             const float2& ty) {
  float hand = tx.x * ty.y < tx.y * ty.x ? -1.0f : 1.0f;
  float3 tu = hand * (px * ty.y - py * tx.y);
  float3 tv = hand * (py * tx.x - px * ty.x);
  float3 du = tu / gpu_max (gpu_sqrt (dot (tu, tu)), 1e-8f);
  float3 dv = tv / gpu_max (gpu_sqrt (dot (tv, tv)), 1e-8f);
  return normalize (n - du * slopes.x - dv * slopes.y);
}

inline float ggx (float nh, float a2) {
  float d = nh * nh * (a2 - 1.0f) + 1.0f;
  return a2 / (3.14159265f * (d * d));
}

inline float smith (float nl, float nv, float a2) {
  return 0.5f / (nl * gpu_sqrt (nv * nv * (1.0f - a2) + a2) +
                 nv * gpu_sqrt (nl * nl * (1.0f - a2) + a2) + 0.00001f);
}

inline float3 fire_light (const float4& lamp,
                          const float4& color,
                          const float3& world,
                          const float3& n) {
  float3 to = rgb (lamp) - world;
  float d2 = dot (to, to);
  float reach = gpu_max (lamp.w, 0.001f);
  float within = gpu_clamp (1.0f - d2 / (reach * reach), 0.0f, 1.0f);
  float cosine = dot (n, to / gpu_sqrt (gpu_max (d2, 0.0001f)));
  float facing = gpu_clamp ((cosine + 0.3f) / 1.3f, 0.0f, 1.0f);
  return rgb (color) * (within * within * facing * (1.0f / (1.0f + 0.5f * d2)) *
                        (lamp.w >= 0.001f ? 1.0f : 0.0f));
}

inline float beam_profile (const float3& delta, const float4& axis) {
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

inline float beam_diffuse (const float4& axis, float cosine) {
  return axis.w > 0.5f ? gpu_sqrt (gpu_max (0.0f, 0.04f - cosine))
                       : gpu_max (0.0f, 0.25f - cosine);
}

inline float4
local_beam (const float3& delta, const float4& source, const float4& axis) {
  float d2 = dot (delta, delta);
  float fade = gpu_max (0.0f, 1.0f - d2 / (source.w * source.w));
  float3 outward = delta / gpu_sqrt (gpu_max (d2, 0.0001f));
  bool bore = axis.w < -2.5f;
  float alignment = bore ? -outward.y : dot (outward, rgb (axis));
  float inside = 1.0f;
  if (bore) {
    // Road fixtures hang over the centre. Rail lamps alternate walls.
    bool rail = axis.w < -3.5f;
    float across = dot (delta, rgb (axis)) + (rail ? 2.91f : 0.0f);
    float wall = rail ? 3.70f : 4.32f;
    float roof = rail ? 3.16f : 0.55f;
    inside = (1.0f - gpu_smoothstep (wall, wall + 0.19f, gpu_abs (across))) *
             (1.0f - gpu_smoothstep (roof, roof + 0.30f, delta.y));
  }
  float spill = gpu_smoothstep (-0.36f, 0.56f, alignment);
  float shade = mix (0.085f, 1.15f, gpu_smoothstep (-0.22f, 0.42f, alignment));
  float level = axis.w < -1.5f ? shade : (axis.w < 0.0f ? 1.0f : 3.0f * spill);
  float power = axis.w > 0.5f
                  ? 6.0f * beam_profile (delta, axis) / (1.0f + 0.006f * d2)
                  : level / (1.0f + 0.65f * d2);
  return rgba (outward, power * fade * fade * inside);
}

// Finite lenses broaden the highlight. The lamp colour, not the pavement
// pigment, tints that reflection.
inline float3 enclosed_beam (const float4& beam,
                             const float4& axis,
                             const float3& n,
                             const float3& eye,
                             float damp,
                             const float4& finish) {
  float3 to_light = -rgb (beam);
  float nl = gpu_max (0.0f, dot (n, to_light));
  bool fixture = axis.w < -2.5f;
  float3 light =
    rgb (finish) * beam.w * (0.88f * nl + (fixture ? 0.19f : 0.055f));
  if (nl > 0.0f && beam.w > 0.0001f) {
    float3 h = eye + to_light;
    float3 mid = h / gpu_sqrt (gpu_max (dot (h, h), 0.000001f));
    float nh = gpu_clamp (dot (n, mid), 0.0f, 1.0f);
    float vh = gpu_clamp (dot (eye, mid), 0.0f, 1.0f);
    float nv = gpu_max (0.001f, dot (n, eye));
    float r = finish.w;
    float a2 = r * r * r * r + (fixture ? 0.0025f : 0.004f);
    float f = mix (mix (0.04f, 0.024f, damp), 1.0f, gpu_pow (1.0f - vh, 5.0f));
    light =
      light + f * beam.w * nl * 3.14159265f * ggx (nh, a2) * smith (nl, nv, a2);
  }
  return light;
}

inline float3 enclosed_lamps (Storage<float4, 11> data,
                              const float4& grid,
                              const float3& relative,
                              const float3& n,
                              const float3& eye,
                              float damp,
                              const float4& finish) {
  float2 cell = gpu_floor (0.5f * grid.x - swizzle (-relative, 0, 2) * grid.y);
  float3 fill = { 0.0f, 0.0f, 0.0f };
  if (gpu_min (cell.x, cell.y) >= 0.0f && gpu_max (cell.x, cell.y) < grid.x) {
    float4 span = gpu_load (data, unsigned (cell.x + grid.x * cell.y));
    for (unsigned i = 0u; i < unsigned (span.y); ++i) {
      float4 entry = gpu_load (data, i + unsigned (span.x));
      unsigned base = unsigned (entry.x);
      float4 source = gpu_load (data, base);
      float4 axis = gpu_load (data, base + 1u);
      float3 color = rgb (gpu_load (data, base + 2u));
      float4 beam = local_beam (relative - rgb (source), source, axis);
      fill = fill + color * enclosed_beam (beam, axis, n, eye, damp, finish);
    }
  }
  return fill;
}

// The cloud buffer is a 256-square grid on the cloud base, not at ground
// level. Project along the key light and bilinearly interpolate there.
inline float cloud_lit (Storage<float, 10> shade,
                        const float4& shadow,
                        const float3& world,
                        const float3& sun) {
  float lit = 1.0f;
  if (shadow.w > 0.0f) {
    float rise = gpu_max (sun.y, 0.05f);
    float below = gpu_max (1350.0f - world.y, 0.0f);
    float2 entry = swizzle (world, 0, 2) + swizzle (sun, 0, 2) * (below / rise);
    float2 grid = (entry - swizzle (shadow, 0, 1)) * shadow.z - 0.5f;
    float2 cell = gpu_clamp (gpu_floor (grid), 0.0f, 254.0f);
    float2 f = gpu_clamp (grid - cell, 0.0f, 1.0f);
    unsigned i = unsigned (cell.y) * 256u + unsigned (cell.x);
    float a = mix (gpu_load (shade, i), gpu_load (shade, i + 1u), f.x);
    float b = mix (gpu_load (shade, i + 256u), gpu_load (shade, i + 257u), f.x);
    float2 offset = gpu_abs (grid - 128.0f);
    float edge = gpu_max (offset.x, offset.y) / 128.0f;
    float show = shadow.w * (1.0f - gpu_smoothstep (0.82f, 0.98f, edge));
    lit = mix (1.0f, mix (a, b, f.y), show);
  }
  return lit;
}

inline float shadow_dither (const float3& world) {
  float3 p = gpu_floor (world * 3.0f);
  unsigned seed = (lattice_index (p.x) * 0x9e3779b9u) ^
                  (lattice_index (p.y) * 0x85ebca6bu) ^
                  (lattice_index (p.z) * 0xc2b2ae35u);
  unsigned a = (seed ^ (seed >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  unsigned h = b ^ (b >> 16u);
  return (float (h & 0x00ffffffu) + 0.5f) / 16777216.0f;
}

inline float3 sun_map_coordinate (const float4& p) {
  return { p.x * 0.5f + 0.5f, 0.5f - p.y * 0.5f, p.z };
}

inline float cascade_edge (const float2& at) {
  return 2.0f * gpu_max (gpu_abs (at.x - 0.5f), gpu_abs (at.y - 0.5f));
}

inline float inside_sun_map (const float3& at) {
  return at.x >= 0.0f && at.x <= 1.0f && at.y >= 0.0f && at.y <= 1.0f &&
             at.z >= 0.0f && at.z <= 1.0f
           ? 1.0f
           : 0.0f;
}

inline float shadow_tap (const Depth2D<24>& map,
                         const Sampler<51>& compare,
                         const float3& at,
                         float texel,
                         float x,
                         float y) {
  float2 uv = { at.x + 0.4f * x * texel, at.y + y * texel };
  return gpu_compare (map, compare, uv, at.z);
}

inline float shadow_pair (const Depth2D<24>& map,
                          const Sampler<51>& compare,
                          const float3& at,
                          float texel,
                          const float2& d) {
  return 0.5f * (shadow_tap (map, compare, at, texel, d.x, d.y) +
                 shadow_tap (map, compare, at, texel, -d.x, -d.y));
}

inline float shadow_disk (const Depth2D<24>& map,
                          const Sampler<51>& compare,
                          const float3& at,
                          float texel,
                          const float2& axis) {
  float2 across = { -axis.y, axis.x };
  return 0.5f * (shadow_pair (map, compare, at, texel, axis) +
                 shadow_pair (map, compare, at, texel, across));
}

// A five-texel tent on each axis, grouped into bilinear comparisons.
inline float3 tent_weights (float s) {
  return { 3.0f - 2.0f * s, 5.0f, 1.0f + 2.0f * s };
}

inline float3 tent_offsets (float s, const float3& w) {
  return float3 { (2.0f - s) / w.x - 2.0f, 0.2f * (2.0f + s), 2.0f + s / w.z } -
         s;
}

inline float shadow_row (const Depth2D<24>& map,
                         const Sampler<51>& compare,
                         const float3& at,
                         float texel,
                         const float3& weight,
                         const float3& x,
                         float y) {
  float3 row = { shadow_tap (map, compare, at, texel, x.x, y),
                 shadow_tap (map, compare, at, texel, x.y, y),
                 shadow_tap (map, compare, at, texel, x.z, y) };
  return dot (weight, row);
}

inline float shadow_tent (const Depth2D<24>& map,
                          const Sampler<51>& compare,
                          const float3& at,
                          float texel,
                          const float3& wx,
                          const float3& wy,
                          const float3& x,
                          const float3& y) {
  float3 rows = { shadow_row (map, compare, at, texel, wx, x, y.x),
                  shadow_row (map, compare, at, texel, wx, x, y.y),
                  shadow_row (map, compare, at, texel, wx, x, y.z) };
  return (1.0f / 81.0f) * dot (wy, rows);
}

// Isolate contact shadow with the same footprint at both depths, then
// use a wider disk for trees beyond the split.
inline float inset_filter (const Depth2D<24>& map,
                           const Sampler<51>& compare,
                           const float3& at,
                           const float4& shadow,
                           float zoom) {
  float texel = shadow.y;
  float2 pixel = swizzle (at, 0, 1) * float2 { 2.5f, 1.0f } / texel;
  bool portrait = zoom > 8.0f;
  float depth = (portrait ? 1.6f : 4.0f) * shadow.z;
  float3 distant = { at.x, at.y, at.z - depth };
  float contact = 0.0f;
  float trees = 0.0f;
  if (portrait) {
    float2 phase = gpu_fract (pixel - 0.5f);
    float3 wx = tent_weights (phase.x);
    float3 wy = tent_weights (phase.y);
    float3 x = tent_offsets (phase.x, wx);
    float3 y = tent_offsets (phase.y, wy);
    contact = shadow_tent (map, compare, distant, texel, wx, wy, x, y) -
              shadow_tent (map, compare, at, texel, wx, wy, x, y);
    float spread = 0.135f * zoom;
    float2 a = spread * float2 { 0.46f, 0.21f };
    float2 b = spread * float2 { -0.27f, 0.89f };
    float2 c = spread * float2 { 0.62f, 1.12f };
    trees = 0.38f * shadow_disk (map, compare, distant, texel, a) +
            0.38f * shadow_disk (map, compare, distant, texel, b) +
            0.24f * shadow_disk (map, compare, distant, texel, c);
  } else {
    float2 s = gpu_fract (pixel) - 0.5f;
    float2 extent = 0.25f + s * s;
    float2 other = { -extent.x, extent.y };
    float far_sum = shadow_pair (map, compare, distant, texel, extent) +
                    shadow_pair (map, compare, distant, texel, other);
    float near_sum = shadow_pair (map, compare, at, texel, extent) +
                     shadow_pair (map, compare, at, texel, other);
    contact = 0.5f * (far_sum - near_sum);
    trees = shadow_disk (map, compare, distant, texel, float2 { 2.42f, 1.38f });
  }
  return (1.0f - contact) * trees;
}

struct SunPlace {
  float3 at;
  float trust, fine;
};

inline SunPlace sun_place (const Uniform<Frame, 0>& frame,
                           const float3& receiver,
                           const float3& world,
                           float bias) {
  // Keep the receiver relative through both projections, but lock the
  // dither and cloud field to absolute world coordinates.
  float4 shadow = frame.value.shadow;
  float4 window = frame.value.sun_detail;
  float4 p = rgba (receiver, 1.0f);
  float3 near_at = sun_map_coordinate (frame.value.sun_view * p);
  float3 far_at = sun_map_coordinate (frame.value.sun_view_far * p);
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
  float trust = shadow.x * mix (far_weight, 1.0f, near);
  float3 at = mix (far_at, near_at, near);
  float2 uv = { 0.4f * (at.x + (1.0f - near)), at.y };
  float2 tight = { 0.8f + 0.2f * inset.x, inset.y };
  float2 tile = mix (uv, tight, fine);
  float scale = mix (
    1.0f / gpu_max (1.0f, window.w), 1.0f, gpu_smoothstep (0.4f, 1.5f, bias));
  float depth_bias = mix ((bias * 1.5f + 0.5f) * shadow.w,
                          bias * shadow.z * mix (1.0f, scale, fine),
                          near);
  return { { tile.x, tile.y, at.z - depth_bias }, trust, fine };
}

inline float sun_lit_relative (const Uniform<Frame, 0>& frame,
                               const Depth2D<24>& map,
                               const Sampler<51>& compare,
                               Storage<float, 10> shade,
                               const float3& receiver,
                               const float3& world,
                               float bias) {
  SunPlace place = sun_place (frame, receiver, world, bias);
  float4 shadow = frame.value.shadow;
  float taps = 1.0f;
  if (place.trust > 0.0f) {
    taps =
      place.fine > 0.5f
        ? inset_filter (
            map, compare, place.at, shadow, frame.value.sun_detail.w)
        : shadow_disk (map, compare, place.at, shadow.y, float2 { 0.5f, 0.5f });
  }
  float cloud = cloud_lit (
    shade, frame.value.cloud_shadow, world, rgb (frame.value.sun_direction));
  return cloud * mix (1.0f, taps, place.trust);
}

inline float3 srgb (float r, float g, float b) {
  return gpu_pow (float3 { r, g, b }, 2.2f);
}

// The reflected sky uses the atmosphere on both sides of the horizon.
inline float3 sky_atmosphere (const float3& ray, const float3& sun) {
  float daylight = gpu_smoothstep (-0.08f, 0.18f, sun.y);
  float golden = daylight * (1.0f - gpu_smoothstep (0.06f, 0.36f, sun.y));
  float twilight = gpu_smoothstep (-0.12f, 0.04f, sun.y) *
                   (1.0f - gpu_smoothstep (0.02f, 0.22f, sun.y));
  float thickness = 1.0f - gpu_abs (ray.y);
  float3 zenith =
    mix (srgb (0.014f, 0.028f, 0.095f), srgb (0.022f, 0.13f, 0.52f), daylight);
  float3 middle =
    mix (srgb (0.022f, 0.042f, 0.12f), srgb (0.12f, 0.39f, 0.83f), daylight);
  float3 horizon =
    mix (srgb (0.032f, 0.046f, 0.10f), srgb (0.58f, 0.78f, 0.96f), daylight);
  float t = gpu_pow (thickness, 0.72f);
  float3 gradient = t < 0.62f ? mix (zenith, middle, t / 0.62f)
                              : mix (middle, horizon, (t - 0.62f) / 0.38f);
  float band = gpu_pow (thickness, 3.6f);
  float toward = gpu_max (dot (ray, sun), 0.0f);
  float away = gpu_max (-dot (ray, sun), 0.0f);
  float sun_band = golden * band * (0.24f + 0.44f * gpu_pow (toward, 2.0f));
  float3 warmed = mix (
    gradient, srgb (0.98f, 0.56f, 0.28f), gpu_clamp (sun_band, 0.0f, 0.72f));
  float edge = ray.y - 1.5f * gpu_max (0.0f, -sun.y);
  float belt = twilight * away * away;
  float3 shade =
    mix (warmed,
         srgb (0.19f, 0.26f, 0.52f),
         belt * 0.68f * (1.0f - gpu_smoothstep (0.01f, 0.11f, edge)));
  float3 venus = mix (shade,
                      srgb (0.90f, 0.48f, 0.58f),
                      0.53f * belt * gpu_smoothstep (0.015f, 0.12f, edge) *
                        (1.0f - gpu_smoothstep (0.12f, 0.32f, edge)));
  float afterglow =
    twilight * (1.0f - daylight) * band * thickness * toward * toward;
  float3 scatter =
    mix (srgb (1.0f, 0.98f, 0.90f), srgb (1.0f, 0.60f, 0.30f), golden);
  float glow =
    gpu_pow (toward, 4.0f) * (0.08f + 0.18f * golden) +
    gpu_pow (toward, 32.0f) * (0.16f + 0.34f * golden) * (0.4f + 0.6f * band);
  float3 above = venus + afterglow * srgb (0.80f, 0.34f, 0.29f) +
                 scatter * (daylight * glow);
  float3 below = mix (srgb (0.08f, 0.09f, 0.13f) * (0.2f + 0.8f * daylight),
                      horizon,
                      gpu_pow (thickness, 8.0f));
  return mix (below, above, gpu_smoothstep (-0.035f, 0.012f, ray.y));
}

inline float3 water_sky (const float3& ray,
                         const float3& sun,
                         const float3& fog,
                         float cloud,
                         float mist) {
  float rise = gpu_clamp (ray.y, 0.0f, 1.0f);
  float3 air = sky_atmosphere (ray, sun);
  float3 horizon = warmed_fog (fog, ray, sun);
  float3 fogged = mix (air, horizon, gpu_pow (1.0f - rise, 6.5f));
  float3 veiled = mix (fogged,
                       horizon * 1.12f,
                       0.38f * cloud * gpu_smoothstep (0.04f, 0.32f, ray.y));
  float overcast = gpu_smoothstep (0.72f, 0.98f, cloud);
  float3 grey = fog * (0.78f + 0.26f * rise);
  float3 closed = mix (veiled, grey, overcast * 0.76f);
  float3 misty = mix (closed,
                      horizon * 1.10f,
                      mist * (1.0f - gpu_smoothstep (-0.02f, 0.26f, ray.y)));
  return mix (air, misty, gpu_smoothstep (-0.24f, 0.0f, ray.y));
}

inline float3
hemisphere_lobes (const float3& ambient, const float3& normal, float overcast) {
  float3 ground =
    mix (srgb (0.92f, 0.74f, 0.58f), srgb (0.72f, 0.70f, 0.66f), overcast);
  float3 sky =
    mix (srgb (0.74f, 0.92f, 1.12f), srgb (0.90f, 0.92f, 0.94f), overcast);
  return ambient * mix (ground, sky, 0.5f + 0.5f * normalize (normal).y);
}

// The alpha channel reports the share reflected rather than transmitted.
inline float4 material_light (const Uniform<Frame, 0>& frame,
                              const float3& albedo,
                              const float4& finish,
                              const float3& n,
                              const float3& eye,
                              const float3& diffuse,
                              float direct,
                              float seen,
                              float opacity,
                              float coat_width) {
  float metallic = finish.x;
  float rough = gpu_max (finish.y, 0.03f);
  float coat = finish.z;
  float sheen = gpu_clamp ((finish.w - 0.502f) * 2.008f, 0.0f, 1.0f);
  float3 sun = rgb (frame.value.sun_direction);
  float nv = gpu_max (dot (n, eye), 0.001f);
  float nl = gpu_clamp (dot (n, sun), 0.0f, 1.0f);
  float3 halfway = normalize (sun + eye);
  float nh = gpu_max (dot (n, halfway), 0.0f);
  float vh = gpu_max (dot (eye, halfway), 0.0f);
  float3 f0 = mix (float3 { 0.04f, 0.04f, 0.04f }, albedo, metallic);
  float schlick = gpu_pow (gpu_max (1.0f - vh, 0.0f), 5.0f);
  float grazing = gpu_pow (gpu_max (1.0f - nv, 0.0f), 5.0f);
  float r = gpu_max (rough, 0.2f);
  float a2 = r * r * r * r;
  float3 f_sun = f0 + (1.0f - f0) * schlick;
  float3 glint = f_sun * (3.14159265f * ggx (nh, a2) * smith (nl, nv, a2) * nl);

  float3 reflected = normalize ((2.0f * nv) * n - eye);
  float cloud = frame.value.sun_direction.w;
  float3 hemi = hemisphere_lobes (
    rgb (frame.value.ambient), reflected, gpu_smoothstep (0.6f, 0.95f, cloud));
  float3 sky = hemi;
  if (rough < 0.5f || (coat > 0.001f && coat_width < 0.5f)) {
    sky = water_sky (reflected,
                     rgb (frame.value.sky_sun),
                     rgb (frame.value.fog_color),
                     cloud,
                     frame.value.relief.w);
    sky = mix (hemi, sky, gpu_smoothstep (-0.32f, 0.02f, reflected.y));
  }
  float3 blurred = mix (sky, hemi, gpu_smoothstep (0.02f, 0.5f, rough));
  float3 f_env = f0 + (gpu_max (1.0f - rough, f0) - f0) * grazing;
  float3 body = albedo * (1.0f - metallic) * diffuse * (1.0f - f_env);
  float fc = 0.0f;
  float coat_glint = 0.0f;
  float3 coat_sky = { 0.0f, 0.0f, 0.0f };
  if (coat > 0.001f) {
    fc = coat * (0.04f + gpu_max (0.0f, 0.96f - coat_width) * grazing);
    coat_sky = mix (sky, hemi, gpu_smoothstep (0.02f, 0.5f, coat_width));
    float rc = gpu_max (0.18f, coat_width);
    float a2c = rc * rc * rc * rc;
    coat_glint = coat * (0.04f + 0.96f * schlick) * 3.14159265f *
                 ggx (nh, a2c) * smith (nl, nv, a2c) * nl;
  }
  float3 cloth = { 0.0f, 0.0f, 0.0f };
  if (sheen > 0.001f) {
    cloth = sheen * (0.35f * gpu_pow (gpu_max (1.0f - nv, 0.0f), 3.0f)) *
            mix (albedo, float3 { 1.0f, 1.0f, 1.0f }, 0.4f) * diffuse;
  }
  float3 specular = rgb (frame.value.sun_specular) * direct;
  float3 base = opacity * body + glint * specular;
  float3 reflection = seen * (f_env * blurred * (1.0f - fc) + fc * coat_sky);
  return rgba (base * (1.0f - fc) + coat_glint * specular + cloth + reflection,
               gpu_clamp (f_env.y * (1.0f - fc) + fc, 0.0f, 1.0f));
}

inline GuidedOut enclosed_surface (const float3& relative,
                                   const float3& surface_normal,
                                   const float2& uv,
                                   const float4& tint,
                                   const float4& shading,
                                   const float4& here,
                                   const float4& then,
                                   const float4& made,
                                   float aperture,
                                   const Uniform<Frame, 0>& frame,
                                   Storage<float, 10> cloud_shade,
                                   Storage<float4, 11> light_data,
                                   const Texture2D<16>& picture,
                                   const Depth2D<24>& shadow_map,
                                   const Sampler<49>& linear_repeat,
                                   const Sampler<51>& shadow_compare) {
  float3 camera = rgb (frame.value.camera_position);
  float3 world = relative + camera;
  float3 eye = normalize (-relative);
  float3 face = normalize (surface_normal + float3 { 0.0f, 0.00001f, 0.0f });
  float3 px = gpu_ddx (relative);
  float3 py = gpu_ddy (relative);
  float2 tx = gpu_ddx (uv);
  float2 ty = gpu_ddy (uv);
  float4 texel = gpu_sample (picture, linear_repeat, uv);
  bool tile = shading.z < -0.998f;

  // The visibility byte is the aperture. Rain carried in by tyres darkens
  // the lining and damps surface relief near each opening.
  float water = aperture * frame.value.light_grid.w;
  float damp = gpu_clamp (made.z + water * 0.68f, 0.0f, 1.0f);
  float2 slopes =
    (1.0f - damp * 0.63f) * (3.0f * (swizzle (texel, 1, 2) - 0.5f));
  float3 n = tile ? relief_normal (face, slopes, px, py, tx, ty) : face;
  float3 dx = gpu_ddx (n);
  float3 dy = gpu_ddy (n);
  float variance = gpu_min (0.16f, 0.21f * (dot (dx, dx) + dot (dy, dy)));
  float micro = tile ? texel.x : 1.0f;
  float3 albedo = rgb (tint) * micro * (1.0f - water * 0.22f);
  float base = mix (made.y, 0.195f, damp);
  float rough = gpu_clamp (gpu_sqrt (base * base + variance), 0.18f, 1.0f);
  float3 lamps = enclosed_lamps (light_data,
                                 frame.value.light_grid,
                                 relative,
                                 n,
                                 eye,
                                 damp,
                                 rgba (albedo, rough));
  float3 sun = rgb (frame.value.sun_direction);
  float direct = 0.0f;
  if (aperture > 0.02f) {
    float incidence = gpu_clamp (dot (face, sun), 0.0f, 1.0f);
    float3 receiver = relative + face * 0.017f;
    float visibility = sun_lit_relative (frame,
                                         shadow_map,
                                         shadow_compare,
                                         cloud_shade,
                                         receiver,
                                         world,
                                         mix (0.18f, 0.045f, incidence));
    direct = gpu_smoothstep (0.02f, 0.48f, aperture) * visibility;
  }
  float3 daylight =
    rgb (frame.value.ambient) * aperture * (0.78f + 0.19f * n.y);
  float3 sunlight =
    rgb (frame.value.sun_diffuse) * (direct * gpu_max (dot (n, sun), 0.0f));
  float3 fire = fire_light (frame.value.lamp, frame.value.lamp_color, world, n);
  // The lining is opaque. Its coat channel already supplied the dampness.
  float3 lit = rgb (material_light (frame,
                                    albedo,
                                    float4 { made.x, rough, 0.0f, 0.0f },
                                    n,
                                    eye,
                                    daylight + sunlight + fire,
                                    direct,
                                    aperture * 0.75f,
                                    1.0f,
                                    0.0f));
  float3 light = mix (2.45f * albedo, lit + lamps, shading.x);
  float3 fogged = hazed (light,
                         world,
                         camera,
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         frame.value.relief);
  return { rgba (fogged, 1.0f),
           clip_uv (then) - clip_uv (here),
           rgba (albedo, made.x),
           rgba (n, rough) };
}
