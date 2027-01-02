#pragma once

#include "gpu.hh"

// The same 25 lanes as scene.lisp, including the wind and resolve inputs.
struct FrameState {
  float4 camera_position; // xyz: metres, w: seconds
  float4 camera_right;    // xyz: right / tan(horizontal FOV / 2), w: tan
  float4 camera_up;       // likewise for the vertical FOV
  float4 camera_forward;  // w: near plane
  float4 sun_direction;
  float4 sun_color;
  float4 sky_zenith;
  float4 sky_horizon; // w: fog density per metre
  float4 terrain;     // cell size, samples per side, x0, z0
  float4 forest;
  float4 shadow_row_x;
  float4 shadow_row_y;
  float4 shadow_row_z;
  float4 shadow; // texel size, receiver bias
  float4 frustum_left;
  float4 frustum_right;
  float4 frustum_top;
  float4 frustum_bottom;
  float4 frustum_near;
  float4 previous_position;
  float4 previous_right;
  float4 previous_up;
  float4 previous_forward;
  float4 temporal; // scene width, height, jitter x, jitter y
  float4 temporal_blend;
};

struct SurfaceVertex {
  float4 position;
  float3 world;
  float3 surface_normal;
  float3 albedo;
  float3 shadow_at;
  float3 here;
  float3 then;
};

struct ScenePixel {
  float4 color;
  float2 motion;
};

// Interpolate the unjittered view coordinates before dividing by depth.
inline float3 view_place (const float3& relative,
                          const float4& right,
                          const float4& up,
                          const float4& forward) {
  return { dot (relative, rgb (right)),
           dot (relative, rgb (up)),
           dot (relative, rgb (forward)) };
}

// Reversed Z. Camera axes and jitter are y-up; Vulkan clip space is y-down.
inline float4
project (const float3& place, float near_plane, const float4& temporal) {
  return { place.x + temporal.z * place.z,
           -place.y - temporal.w * place.z,
           near_plane,
           place.z };
}

inline float2 ndc_uv (const float2& ndc) {
  return { ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f };
}

inline float2 place_uv (const float3& place) {
  return ndc_uv (swizzle (place, 0, 1) / place.z);
}

inline float3 light_space (const float3& world,
                           const float4& row_x,
                           const float4& row_y,
                           const float4& row_z) {
  float4 point = rgba (world, 1.0f);
  return { dot (row_x, point), dot (row_y, point), dot (row_z, point) };
}

inline float4 light_clip (const float3& light) {
  return { light.x, -light.y, light.z, 1.0f };
}

inline float3 shadow_coordinate (const float3& light) {
  float2 uv = ndc_uv (swizzle (light, 0, 1));
  return { uv.x, uv.y, light.z };
}

// The same five comparison taps, one texel apart, for ground and trees.
inline float sunlight (const Depth2D<16>& map,
                       const Sampler<51>& compare,
                       const float3& at,
                       const float4& shadow) {
  float2 uv = swizzle (at, 0, 1);
  float2 dx = { shadow.x, 0.0f };
  float2 dy = { 0.0f, shadow.x };
  float ref = at.z - shadow.y;
  return 0.2f * (gpu_compare (map, compare, uv, ref) +
                 gpu_compare (map, compare, uv + dx, ref) +
                 gpu_compare (map, compare, uv - dx, ref) +
                 gpu_compare (map, compare, uv + dy, ref) +
                 gpu_compare (map, compare, uv - dy, ref));
}

inline float3 sky_color (const float3& ray,
                         const float4& horizon,
                         const float4& zenith,
                         const float4& sun_direction,
                         const float4& sun_color) {
  float up = gpu_clamp (ray.y, 0.0f, 1.0f);
  float3 base = mix (rgb (horizon), rgb (zenith), gpu_pow (up, 0.6f));
  float sun = gpu_max (dot (ray, rgb (sun_direction)), 0.0f);
  float glow = gpu_pow (sun, 900.0f) * 6.0f + gpu_pow (sun, 12.0f) * 0.08f;
  return base + rgb (sun_color) * glow;
}

inline float3 shade (const float3& albedo,
                     const float3& normal,
                     const float3& world,
                     float light,
                     const float4& camera,
                     const float4& sun_direction,
                     const float4& sun_color,
                     const float4& zenith,
                     const float4& horizon) {
  float diffuse = gpu_max (dot (normal, rgb (sun_direction)), 0.0f) * light;
  float3 ambient =
    mix (rgb (horizon) * 0.35f, rgb (zenith), normal.y * 0.5f + 0.5f) * 0.45f;
  float3 lit = albedo * (rgb (sun_color) * diffuse + ambient);
  float3 relative = world - rgb (camera);
  float distance = gpu_sqrt (dot (relative, relative));
  float fog = 1.0f - gpu_exp (-(distance * horizon.w));
  float3 ray = relative * (1.0f / distance);
  return mix (
    lit, sky_color (ray, horizon, zenith, sun_direction, sun_color), fog);
}

inline float3
terrain_world (float index, const float4& sample, const float4& terrain) {
  float row = gpu_floor (index / terrain.y);
  float column = index - row * terrain.y;
  return { terrain.z + column * terrain.x,
           sample.x,
           terrain.w + row * terrain.x };
}

// Two nine-vertex trunk rings, then three tiers of nine corners and an apex.
// Shape holds trunk radius, crown radius, crown base fraction and tint.
inline float tree_trunk (float index) {
  return index < 17.5f ? 1.0f : 0.0f;
}

inline float2 tree_around (float index, const float4& shape) {
  float ring = gpu_floor (index / 9.0f);
  float k = index - 18.0f;
  float tier = gpu_floor (k / 10.0f);
  float corner = k - tier * 10.0f;
  float angle = mix (corner * 0.7853982f + tier * 0.4f + shape.w * 6.28f,
                     (index - ring * 9.0f) * 0.7853982f,
                     tree_trunk (index));
  return { gpu_cos (angle), gpu_sin (angle) };
}

inline float3 tree_local (float index,
                          float height,
                          const float4& shape,
                          const float2& around) {
  float crown_base = shape.z * height;
  float crown = height - crown_base;
  float k = index - 18.0f;
  float tier = gpu_floor (k / 10.0f);
  float apex = k - tier * 10.0f > 8.5f ? 1.0f : 0.0f;
  float base_y = crown_base + crown * (tier * 0.27f);
  float radius = shape.y * (1.0f - tier * 0.27f);
  float3 cone = mix (float3 { around.x * radius, base_y, around.y * radius },
                     float3 { 0.0f, base_y + crown * 0.48f, 0.0f },
                     apex);
  float ring = gpu_floor (index / 9.0f);
  float trunk_radius = shape.x * (1.0f - ring * 0.4f);
  float3 trunk = { around.x * trunk_radius,
                   ring < 0.5f ? -0.5f : crown_base + 0.5f,
                   around.y * trunk_radius };
  return mix (cone, trunk, tree_trunk (index));
}

// Wind displaces the top by sway; the base stays rooted.
inline float3
tree_world (const float3& local, const float4& root, const float2& sway) {
  float rise = local.y / root.w;
  return rgb (root) + local + float3 { sway.x, 0.0f, sway.y } * (rise * rise);
}
