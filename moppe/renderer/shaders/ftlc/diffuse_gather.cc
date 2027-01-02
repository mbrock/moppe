#include "diffuse_trace.hh"
#include "world_text.hh"

Screen diffuse_gather_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  float2 p = { corner.x, -corner.y };
  return { { p.x, p.y, 0.0f, 1.0f }, p * 0.5f + 0.5f };
}

// Integrate both sides of a rotating axis. Each tap contributes only the
// newly covered cosine-weighted arc above the receiver's tangent plane.
float3 screen_bounce (const Uniform<Frame, 0>& frame,
                      const Uniform<Bounce, 1>& bounce,
                      const Texture2D<16>& scene,
                      const Depth2D<17>& scene_depth,
                      const Texture2D<18>& normal_rough,
                      const float2& pixel,
                      const float2& centre,
                      float depth,
                      const float3& point,
                      const float3& normal) {
  float noise = gpu_fract (
    52.9829189f * gpu_fract (0.06711056f * pixel.x + 0.00583715f * pixel.y));
  float phase = gpu_fract (0.375f * bounce.value.gather.w);
  float angle = 3.14159265f * gpu_fract (noise + phase);
  float2 axis = { gpu_cos (angle), gpu_sin (angle) };
  float3 span = rgb (frame.value.view_up);
  float radius = bounce.value.planes.z;
  float radius2 = radius * radius;
  float metres = depth * gpu_sqrt (dot (span, span));
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float reach =
    gpu_clamp (radius * size.y * 0.5f / gpu_max (0.001f, metres), 6.0f, 154.0f);
  float2 last = size - 1.0f;
  float3 light = { 0.0f, 0.0f, 0.0f };
  for (unsigned i = 0u; i < 2u; ++i) {
    float2 side = axis * (1.0f - 2.0f * float (i));
    float seed = 0.14f + 0.76f * gpu_fract (0.618f * float (i) + noise * 5.71f);
    float3 slice = { 0.0f, 0.0f, 0.0f };
    float horizon = 0.0f;
    for (unsigned j = 0u; j < 4u; ++j) {
      float u = 0.25f * (float (j) + seed);
      float step = 1.75f + u * u * reach;
      float2 q = centre + gpu_floor (0.5f + side * step);
      float2 at = gpu_clamp (q, float2 { 0.0f, 0.0f }, last);
      float2 edge = gpu_min (q, last - q);
      float valid = gpu_smoothstep (-0.5f, 5.0f, gpu_min (edge.x, edge.y));
      float z = bounce_depth (scene_depth, at, bounce.value.planes);
      float3 v = bounce_point (frame, at, z) - point;
      float r2 = gpu_max (1e-6f, dot (v, v));
      float3 dir = v / gpu_sqrt (r2);
      float rise = gpu_max (0.0f, dot (normal, dir));
      float3 facing = rgb (gpu_texel (normal_rough, at));
      float emits = gpu_smoothstep (-0.08f, 0.38f, -dot (facing, dir));
      float cover =
        valid * rise * rise * (1.0f - gpu_smoothstep (1.0f, radius2, r2));
      float weight = emits * gpu_max (0.0f, cover - horizon);
      float3 hdr = rgb (gpu_texel (scene, at));
      float luma = dot (hdr, float3 { 0.23f, 0.68f, 0.09f });
      slice = slice + weight * (hdr / (1.0f + 0.36f * luma));
      horizon = gpu_max (cover, horizon);
    }
    light = light + slice;
  }
  return 0.5f * light;
}

// ground_rays.lisp: the vertical gap along a ray through a bilinear patch
// is a quadratic. The entering root has a negative derivative.
float3 ground_gap (const float4& h,
                   const float2& uv,
                   const float2& velocity,
                   float y,
                   float rise) {
  float2 slope = swizzle (h, 1, 2);
  float2 gradient = slope + h.w * swizzle (uv, 1, 0);
  return { -h.w * velocity.x * velocity.y,
           rise - dot (velocity, gradient),
           y - h.x - dot (uv, slope) - h.w * uv.x * uv.y };
}

float ground_entry (const float3& gap, float begin, float end) {
  float a = gap.x;
  float b = gap.y;
  float c = gap.z;
  float disc = b * b - 4.0f * a * c;
  float root = gpu_sqrt (gpu_max (0.0f, disc));
  // Pick the form that avoids cancellation, including planar patches.
  float dt = b <= 0.0f ? 2.0f * c / gpu_max (1e-8f, root - b)
                       : (a < 0.0f ? (b + root) / (-2.0f * a) : -1.0f);
  float hit = begin + dt;
  return disc > 0.0f && hit > 0.00001f && dt >= -0.0000014f &&
             hit <= end + 0.0000014f
           ? hit
           : 0.0f;
}

float4 ground_cell (Storage<float4, 5> cells, const float2& index) {
  float2 coord = gpu_clamp (index, 0.0f, 254.0f);
  return gpu_load (cells, unsigned (coord.x) + 256u * unsigned (coord.y));
}

// A ray starting just inside the ground has no entering root. Test the
// local tangent for ambient visibility only, not for lamp occlusion.
float ground_interior (Storage<float4, 5> cells,
                       const float3& start,
                       const float3& ray,
                       const float2& offset,
                       float pitch) {
  float2 q = (offset + swizzle (start, 0, 2)) / pitch - 0.5f;
  float2 index = gpu_floor (q);
  float3 gap = ground_gap (ground_cell (cells, index),
                           q - index,
                           swizzle (ray, 0, 2) / pitch,
                           0.03f + start.y,
                           ray.y);
  float2 margin = gpu_min (q, 255.0f - q);
  return gpu_smoothstep (-0.5f, -0.15f, gap.z) *
         (1.0f - gpu_smoothstep (0.0f, 0.008f, gap.z)) *
         gpu_smoothstep (0.0f, 0.06f, -gap.y) *
         gpu_smoothstep (0.0f, 1.0f, gpu_min (margin.x, margin.y));
}

// Advance both axes at a corner. Recompute travel from the original ray
// even after a long walk or a zero-length interval at a grid line.
float3 ground_step (const float2& origin,
                    const float2& inverse,
                    const float2& sign,
                    const float2& face,
                    const float2& index,
                    float size,
                    float begin,
                    float limit) {
  float2 next = (size * (index + face) - origin) * inverse;
  float2 step = { next.x <= next.y ? 1.0f : 0.0f,
                  next.y <= next.x ? 1.0f : 0.0f };
  float2 cell = index + step * sign;
  return { cell.x, cell.y, gpu_clamp (gpu_min (next.x, next.y), begin, limit) };
}

// Clip to texel centres and the nearest mesh. Walk 8x8 blocks first,
// visiting only cells between each block's two enclosing planes.
float ground_crossing (Storage<float4, 5> cells,
                       const float3& start,
                       const float3& ray,
                       float bound,
                       const float2& offset,
                       float pitch) {
  float2 origin = (offset + swizzle (start, 0, 2)) / pitch - 0.5f;
  float height = 0.03f + start.y;
  float rise = ray.y;
  float2 velocity = swizzle (ray, 0, 2) / pitch;
  float speed = gpu_abs (velocity.x) + gpu_abs (velocity.y);
  float2 sign = { velocity.x < 0.0f ? -1.0f : 1.0f,
                  velocity.y < 0.0f ? -1.0f : 1.0f };
  float2 face = 0.5f + 0.5f * sign;
  float2 inverse = sign / gpu_max (gpu_abs (velocity), 1e-7f);
  float2 a = (255.0f * (1.0f - face) - origin) * inverse;
  float2 b = (255.0f * face - origin) * inverse;
  float begin = gpu_max (0.0f, gpu_max (a.x, a.y));
  float end = gpu_min (bound, gpu_min (b.x, b.y));
  float2 tile =
    gpu_clamp (gpu_floor (0.125f * (origin + velocity * begin)), 0.0f, 31.0f);
  unsigned count =
    unsigned (3.0f + 0.125f * speed * gpu_max (0.0f, end - begin));
  float hit = 0.0f;
  for (unsigned i = 0u; i < count && hit <= 0.0f && begin < end; ++i) {
    float3 step =
      ground_step (origin, inverse, sign, face, tile, 8.0f, begin, end);
    float2 coord = gpu_clamp (tile, 0.0f, 31.0f);
    unsigned key = 65536u + unsigned (coord.x) + 32u * unsigned (coord.y);
    float4 bounds = gpu_load (cells, key);
    float2 slope = swizzle (bounds, 0, 1);
    float base = height - dot (slope, origin - tile * 8.0f);
    float rate = rise - dot (slope, velocity);
    float inv = (rate < 0.0f ? -1.0f : 1.0f) / gpu_max (1e-7f, gpu_abs (rate));
    float2 times =
      inv * (swizzle (bounds, 2, 3) + float2 { -0.0001f, 0.0001f } - base);
    float lo = gpu_max (begin, gpu_min (times.x, times.y));
    float hi = gpu_min (step.z, gpu_max (times.x, times.y));
    if (lo < hi) {
      float2 cell =
        gpu_floor (gpu_clamp (origin + velocity * lo, 0.0f, 254.99998f));
      unsigned steps = unsigned (3.0f + speed * gpu_max (0.0f, hi - lo));
      for (unsigned k = 0u; k < steps && hit <= 0.0f && lo < hi; ++k) {
        float3 next =
          ground_step (origin, inverse, sign, face, cell, 1.0f, lo, hi);
        float2 uv = origin + velocity * lo - cell;
        float3 gap = ground_gap (
          ground_cell (cells, cell), uv, velocity, height + rise * lo, rise);
        hit = ground_entry (gap, lo, next.z);
        cell = swizzle (next, 0, 1);
        lo = next.z;
      }
    }
    tile = swizzle (step, 0, 1);
    begin = step.z;
  }
  return hit;
}

float4 terrain_bounce (Storage<float4, 5> cells,
                       const Texture2D<19>& radiance,
                       const Sampler<48>& linear_clamp,
                       const float3& start,
                       const float3& dir,
                       float bound,
                       const float2& offset,
                       const float4& region) {
  float t = ground_crossing (cells, start, dir, bound, offset, region.w);
  float3 light = { 0.0f, 0.0f, 0.0f };
  if (t > 0.0f) {
    float2 address = (offset + swizzle (start + dir * t, 0, 2)) * region.z;
    float2 margin = gpu_min (address, 1.0f - address);
    float edge = gpu_smoothstep (0.0f, 0.045f, gpu_min (margin.x, margin.y));
    float4 field = gpu_sample_level (radiance, linear_clamp, address, 0.0f);
    float weight = edge * gpu_smoothstep (0.3f, 0.85f, t) *
                   (1.0f - gpu_smoothstep (10.0f, 19.0f, t));
    light = rgb (field) * weight;
  }
  return rgba (light, t);
}

// One shadow comparison from the dithered cascade, including the inset's
// reduced receiver bias and the cloud field in absolute world space.
float sun_lit_once (const Uniform<Frame, 0>& frame,
                    const Depth2D<20>& map,
                    const Sampler<51>& compare,
                    Storage<float, 10> shade,
                    const float3& world,
                    float bias) {
  float4 shadow = frame.value.shadow;
  float4 window = frame.value.sun_detail;
  float4 p = rgba (world - rgb (frame.value.camera_position), 1.0f);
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
  float3 at = mix (far_at, near_at, near);
  float2 uv = { 0.4f * (at.x + (1.0f - near)), at.y };
  float2 tight = { 0.8f + 0.2f * inset.x, inset.y };
  float scale = mix (
    1.0f / gpu_max (1.0f, window.w), 1.0f, gpu_smoothstep (0.4f, 1.5f, bias));
  float depth_bias = mix ((bias * 1.5f + 0.5f) * shadow.w,
                          bias * shadow.z * mix (1.0f, scale, fine),
                          near);
  float tap =
    gpu_compare (map, compare, mix (uv, tight, fine), at.z - depth_bias);
  float cloud = cloud_lit (
    shade, frame.value.cloud_shadow, world, rgb (frame.value.sun_direction));
  return cloud * mix (1.0f, tap, shadow.x * mix (far_weight, 1.0f, near));
}

float3 mesh_outgoing (const Uniform<Frame, 0>& frame,
                      Storage<float4, 4> surfaces,
                      Storage<float, 10> cloud_shade,
                      Storage<float4, 11> light_data,
                      const Depth2D<20>& shadow_map,
                      const Sampler<51>& shadow_compare,
                      const float4& hit,
                      const float3& start,
                      const float3& dir) {
  // Decode the packed albedo and signed octahedral normal. Visibility is
  // two-sided, so orient the hit towards the incoming ray.
  float4 record = gpu_load (surfaces, unsigned (hit.w));
  float g = gpu_floor (record.z / 256.0f);
  float r = record.z - g * 256.0f;
  float3 base = { r / 255.0f, g / 255.0f, record.w };
  float z = 1.0f - gpu_abs (record.x) - gpu_abs (record.y);
  float u = gpu_max (0.0f, -z);
  float3 n = normalize (float3 { record.x + (record.x < 0.0f ? u : -u),
                                 record.y + (record.y < 0.0f ? u : -u),
                                 z });
  float3 facing = dot (n, dir) > 0.0f ? -n : n;
  float3 world = start + dir * hit.x + rgb (frame.value.camera_position);
  float nl = gpu_max (0.0f, dot (facing, rgb (frame.value.sun_direction)));
  float lit = sun_lit_once (frame,
                            shadow_map,
                            shadow_compare,
                            cloud_shade,
                            world + facing * 0.06f,
                            1.4f);
  float3 light = 0.78f * rgb (frame.value.ambient) +
                 rgb (frame.value.sun_diffuse) * nl * lit +
                 lamp_light (frame, light_data, world, facing);
  return base * light * gpu_smoothstep (0.05f, 0.22f, hit.x) *
         (1.0f - gpu_smoothstep (12.0f, 19.0f, hit.x));
}

float blocked_sky (const Uniform<Frame, 0>& frame,
                   Storage<float, 10> cloud_shade,
                   const Depth2D<20>& shadow_map,
                   const Sampler<51>& shadow_compare,
                   const float3& point,
                   float nl,
                   float view,
                   float interior,
                   float distance,
                   const float3& dir) {
  float near = gpu_max (
    interior,
    distance > 0.0f ? 1.0f - gpu_smoothstep (0.5f, 4.0f, distance) : 0.0f);
  float above = gpu_smoothstep (-0.55f, 0.22f, dir.y);
  float cover = near * mix (0.42f, 1.0f, above);
  float loss = 0.0f;
  if (cover > 0.0f) {
    float sun = 0.0f;
    if (nl > 0.0f) {
      float3 world = point + rgb (frame.value.camera_position);
      sun = nl * bounce_energy (rgb (frame.value.sun_diffuse)) *
            sun_lit_once (
              frame, shadow_map, shadow_compare, cloud_shade, world, 0.48f);
    }
    float sky = bounce_energy (rgb (frame.value.ambient));
    float share = sky / (0.014f + sky + sun);
    loss = view > 5.5f ? near : (view > 4.5f ? 0.0f : 0.64f * share * cover);
  }
  return loss;
}

struct FragmentOut {
  float4 lighting;
  float4 geometry;
};

FragmentOut diffuse_gather_fragment (float2 uv,
                                     FragCoord pixel,
                                     Uniform<Frame, 0> frame,
                                     Uniform<Bounce, 1> bounce,
                                     Storage<float4, 2> queries,
                                     Storage<float4, 3> hits,
                                     Storage<float4, 4> surfaces,
                                     Storage<float4, 5> cells,
                                     Storage<float, 10> cloud_shade,
                                     Storage<float4, 11> light_data,
                                     Texture2D<16> scene,
                                     Depth2D<17> scene_depth,
                                     Texture2D<18> normal_rough,
                                     Texture2D<19> radiance,
                                     Depth2D<20> shadow_map,
                                     Sampler<48> linear_clamp,
                                     Sampler<51> shadow_compare) {
  float2 px = swizzle (pixel.value, 0, 1);
  float2 at = gpu_floor (px);
  float2 centre = at * 2.0f;
  float depth = bounce_depth (scene_depth, centre, bounce.value.planes);
  float3 normal = rgb (gpu_texel (normal_rough, centre));
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  float4 lighting = zero;
  if (depth < 80.0f) {
    float3 point = bounce_point (frame, centre, depth);
    float3 ss = screen_bounce (frame,
                               bounce,
                               scene,
                               scene_depth,
                               normal_rough,
                               px,
                               centre,
                               depth,
                               point,
                               normal);
    lighting = rgba (ss, 0.0f);
    float4 region = bounce.value.region;
    bool traced = bounce.value.trace_info.x > 0.5f;
    bool have_field = region.z > 0.0f;
    if ((have_field || traced) && dot (normal, normal) > 0.5f) {
      float4 gather = bounce.value.gather;
      float4 choice = zero;
      float4 hit = { -1.0f, 0.0f, 0.0f, -1.0f };
      if (traced) {
        unsigned width = unsigned (gather.x);
        unsigned key = unsigned (at.x) + width * unsigned (at.y);
        unsigned count = width * unsigned (gather.y);
        choice = gpu_load (queries, count + count + key);
        hit = gpu_load (hits, key);
      } else {
        choice =
          bounce_choice (frame, light_data, centre, gather.w, normal, point);
      }
      float3 start = rgb (bounce_origin (point, normal, choice));
      float4 path = bounce_reach (choice);
      float3 dir = rgb (path);
      bool blocked = hit.x > 0.0f && hit.w < bounce.value.trace_info.y;
      float2 offset =
        swizzle (frame.value.camera_position, 0, 2) - swizzle (region, 0, 1);
      float4 soil = zero;
      if (have_field) {
        float bound = blocked ? hit.x : path.w;
        soil = terrain_bounce (
          cells, radiance, linear_clamp, start, dir, bound, offset, region);
      }
      bool on_mesh = blocked && soil.w <= 0.0f;
      float blocker = on_mesh ? hit.x : soil.w;
      float cover = blocked || soil.w > 0.0f ? 1.0f : 0.0f;
      float nl = gpu_max (0.0f, dot (normal, rgb (frame.value.sun_direction)));
      float power = gpu_abs (choice.w);
      // Alpha tags a lamp loss positive and a sky loss negative.
      if (power > 0.0f) {
        float3 day =
          rgb (frame.value.ambient) + rgb (frame.value.sun_diffuse) * nl;
        float share = power / (0.085f + power + bounce_energy (day));
        // Measure lens coverage from the real lamp, not the 48 m ray cap.
        float limit = lamp_limit (dot (rgb (choice), dir));
        float lens = choice.w < 0.0f
                       ? gpu_smoothstep (0.0f, 0.64f, limit - blocker)
                       : 1.0f;
        float loss =
          cover * share * 0.89f * gpu_smoothstep (0.06f, 0.23f, blocker) * lens;
        lighting = rgba (ss, gather.z > 5.5f ? 0.0f : loss);
      } else {
        float3 indirect = rgb (soil);
        if (on_mesh)
          indirect = mesh_outgoing (frame,
                                    surfaces,
                                    cloud_shade,
                                    light_data,
                                    shadow_map,
                                    shadow_compare,
                                    hit,
                                    start,
                                    dir);
        float3 limited = indirect / (1.0f + 0.32f * bounce_energy (indirect));
        float interior = 0.0f;
        if (have_field)
          interior = ground_interior (cells, start, dir, offset, region.w);
        float loss = blocked_sky (frame,
                                  cloud_shade,
                                  shadow_map,
                                  shadow_compare,
                                  point,
                                  nl,
                                  gather.z,
                                  interior,
                                  blocker,
                                  dir);
        lighting = rgba (ss * (1.0f - 0.35f * cover) + 0.76f * limited, -loss);
      }
    }
  }
  return { lighting, rgba (normal, gpu_min (depth, 1000.0f)) };
}
