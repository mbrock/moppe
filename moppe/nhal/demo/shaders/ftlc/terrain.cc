#include "scene.hh"

SurfaceVertex terrain_vertex (unsigned index,
                              unsigned instance,
                              Uniform<FrameState, 0> frame,
                              Storage<float4, 1> samples) {
  float4 sample = gpu_load (samples, index);
  float3 world = terrain_world (float (index), sample, frame.value.terrain);
  float3 here = view_place (world - rgb (frame.value.camera_position),
                            frame.value.camera_right,
                            frame.value.camera_up,
                            frame.value.camera_forward);
  float3 then = view_place (world - rgb (frame.value.previous_position),
                            frame.value.previous_right,
                            frame.value.previous_up,
                            frame.value.previous_forward);
  float3 light = light_space (world,
                              frame.value.shadow_row_x,
                              frame.value.shadow_row_y,
                              frame.value.shadow_row_z);
  return { project (here, frame.value.camera_forward.w, frame.value.temporal),
           world,
           swizzle (sample, 1, 2, 3),
           { 0.0f, 0.0f, 0.0f },
           shadow_coordinate (light),
           here,
           then };
}

float lattice (const float2& point) {
  float phase = dot (gpu_floor (point), float2 { 127.1f, 311.7f });
  return gpu_fract (gpu_sin (phase) * 43758.5453f);
}

ScenePixel terrain_fragment (float3 world,
                             float3 surface_normal,
                             float3 albedo,
                             float3 shadow_at,
                             float3 here,
                             float3 then,
                             Uniform<FrameState, 0> frame,
                             Depth2D<16> shadow_map,
                             Sampler<51> shadow_compare) {
  float3 normal = normalize (surface_normal);
  float2 ground = swizzle (world, 0, 2);
  float patch = lattice (ground * (1.0f / 9.0f)) * 0.5f +
                lattice (ground * (1.0f / 2.3f)) * 0.5f;
  float3 grass =
    mix (float3 { 0.10f, 0.16f, 0.05f }, float3 { 0.20f, 0.22f, 0.09f }, patch);
  float3 rock = float3 { 0.27f, 0.25f, 0.23f } * (0.8f + 0.4f * patch);
  float steep = gpu_smoothstep (0.78f, 0.62f, normal.y);
  float light =
    sunlight (shadow_map, shadow_compare, shadow_at, frame.value.shadow);
  float3 color = shade (mix (grass, rock, steep),
                        normal,
                        world,
                        light,
                        frame.value.camera_position,
                        frame.value.sun_direction,
                        frame.value.sun_color,
                        frame.value.sky_zenith,
                        frame.value.sky_horizon);
  return { rgba (color, 1.0f), place_uv (then) - place_uv (here) };
}
