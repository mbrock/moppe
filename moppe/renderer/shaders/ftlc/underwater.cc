#include "water_flow.hh"
#include "water_geometry.hh"

struct Submersion {
  float4 surface; // Local level at the camera, near and far planes in metres.
};

Screen underwater_vertex (unsigned index) {
  return fullscreen (index);
}

// Invert the same six Gerstner trains that displaced the water vertices.
// A lake has a local level and no ocean swell.
float2 local_water (const float2& xz,
                    const Uniform<Terrain, 1>& terrain,
                    const Uniform<Sea, 3>& sea,
                    Texture2D<18> bottom,
                    Texture2D<19> fine,
                    Texture2D<27> levels) {
  float4 scale = terrain.value.scale;
  float2 grid = xz / swizzle (scale, 0, 2);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float2 sheet = sheet_between (levels, grid, extent);
  float level = sheet.x * scale.y;
  float bed = ground_height_between (bottom,
                                     fine,
                                     grid,
                                     extent,
                                     terrain.value.fine_window,
                                     terrain.value.fine_mask) *
              scale.y;
  float depth = level - bed;
  float share = sheet.y * sheet.y * gpu_smoothstep (0.0f, 4.0f, depth);
  float height = 0.0f;
  if (share > 0.0f) {
    float2 rest = xz;
    for (unsigned i = 0u; i < 6u; ++i) {
      float3 moved = sea_offset (sea, rest, 0.0f, 0.01f);
      rest = xz - swizzle (moved, 0, 2) * share;
    }
    height = sea_offset (sea, rest, 0.0f, 0.01f).y * share;
  }
  return { level + height, depth + height };
}

float4 underwater_fragment (float2 uv,
                            Uniform<Frame, 0> frame,
                            Uniform<Terrain, 1> terrain,
                            Uniform<Submersion, 2> submersion,
                            Uniform<Sea, 3> sea,
                            Texture2D<16> image,
                            Depth2D<17> scene_depth,
                            Texture2D<18> bottom,
                            Texture2D<19> fine,
                            Texture2D<27> levels,
                            Texture2D<28> flow,
                            Sampler<48> linear_clamp,
                            Sampler<49> linear_repeat,
                            Sampler<50> nearest_clamp) {
  float3 eye = rgb (frame.value.camera_position);
  float3 forward = rgb (frame.value.view_forward);
  float2 ndc = { 2.0f * uv.x - 1.0f, 1.0f - 2.0f * uv.y };
  float2 looking = ndc - swizzle (frame.value.temporal, 2, 3);
  float3 ray = normalize (forward + rgb (frame.value.view_right) * looking.x +
                          rgb (frame.value.view_up) * looking.y);
  float along = gpu_max (dot (ray, forward), 0.01f);
  float4 surface = submersion.value.surface;
  float near = surface.y;
  float far = surface.z;
  float depth = surface.x - eye.y;
  float3 lens = eye + ray * (near / along);
  float2 water = { surface.x, 1.0f };
  if (gpu_abs (depth) < 1.5f)
    water =
      local_water (swizzle (lens, 0, 2), terrain, sea, bottom, fine, levels);
  float wet = gpu_smoothstep (-0.025f, 0.025f, water.x - lens.y) *
              gpu_smoothstep (0.0f, 0.025f, water.y);
  float2 tex = uv * swizzle (frame.value.scene_extent, 0, 1);
  float z = gpu_sample_level (scene_depth, nearest_clamp, tex, 0.0f);
  float distance =
    gpu_min (80.0f, near * far / (z * (far - near) + near) / along);

  // The surface does not write depth. Stop at the upward exit even if the
  // sky behind it is kilometres away, and skip the dry part before entry.
  float exit = 80.0f;
  if (ray.y > 0.02f) {
    float first = gpu_clamp (depth / ray.y, 0.0f, 80.0f);
    float3 at = eye + ray * first;
    float2 local =
      local_water (swizzle (at, 0, 2), terrain, sea, bottom, fine, levels);
    exit = gpu_clamp ((local.x - eye.y) / ray.y, 0.0f, 80.0f);
  }
  float entry = gpu_max (0.0f, -depth / gpu_max (-ray.y, 0.001f));
  float path = gpu_max (0.0f, gpu_min (distance, exit) - entry);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float4 scale = terrain.value.scale;
  float2 grid = swizzle (lens, 0, 2) / swizzle (scale, 0, 2);
  float4 moving = water_current (
    flow, linear_repeat, (grid + 0.5f) / extent, extent, scale.w);
  float running =
    gpu_smoothstep (0.02f, 0.12f, length (swizzle (moving, 0, 1)));
  float rapids = gpu_smoothstep (0.06f, 0.5f, gpu_max (-moving.z, 0.0f));
  float3 extinction = float3 { 0.42f, 0.17f, 0.24f } *
                      (mix (1.0f, 1.7f, running) + 3.0f * rapids);
  float3 through = gpu_exp (extinction * -path);
  float3 light = rgb (frame.value.sun_direction);
  float down =
    gpu_exp (-0.12f * gpu_max (depth, 0.0f) / gpu_max (light.y, 0.3f));
  float angle = gpu_max (0.4225f, 1.1225f - 0.7f * dot (ray, light));
  float phase = 0.5f + 0.5f * (0.8775f / gpu_pow (angle, 1.5f));
  float3 scatter =
    mix (float3 { 0.015f, 0.055f, 0.035f },
         float3 { 0.025f, 0.06f, 0.026f },
         running) *
    (rgb (frame.value.ambient) * 1.4f +
     rgb (frame.value.sun_diffuse) * down * phase * gpu_max (light.y, 0.0f));
  float3 seen = rgb (gpu_sample_level (image, linear_clamp, tex, 0.0f));
  return rgba (mix (seen, seen * through + scatter * (1.0f - through), wet),
               1.0f);
}
