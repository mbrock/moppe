#include "scene.hh"

float3 tree_normal (float index,
                    float height,
                    const float4& shape,
                    const float2& around) {
  float k = index - 18.0f;
  float tier = gpu_floor (k / 10.0f);
  float apex = k - tier * 10.0f > 8.5f ? 1.0f : 0.0f;
  float radius = shape.y * (1.0f - tier * 0.27f);
  float rise = (height - shape.z * height) * 0.48f;
  float3 side = { around.x * rise, radius, around.y * rise };
  float3 cone = mix (normalize (side), float3 { 0.0f, 1.0f, 0.0f }, apex);
  return mix (cone, float3 { around.x, 0.0f, around.y }, tree_trunk (index));
}

SurfaceVertex trees_vertex (unsigned index,
                            unsigned instance,
                            Uniform<FrameState, 0> frame,
                            Storage<float4, 1> instances,
                            Storage<unsigned, 2> visible) {
  unsigned first = gpu_load (visible, instance) * 3u;
  float4 root = gpu_load (instances, first);
  float4 shape = gpu_load (instances, first + 1u);
  float4 sway = gpu_load (instances, first + 2u);

  // The wind pass interleaves this frame's sway and last frame's by axis.
  float vertex = float (index);
  float2 around = tree_around (vertex, shape);
  float3 local = tree_local (vertex, root.w, shape, around);
  float3 world = tree_world (local, root, swizzle (sway, 0, 2));
  float3 previous = tree_world (local, root, swizzle (sway, 1, 3));
  float3 needles = mix (
    float3 { 0.035f, 0.07f, 0.04f }, float3 { 0.06f, 0.10f, 0.045f }, shape.w);
  float3 bark = { 0.13f, 0.09f, 0.06f };
  float3 here = view_place (world - rgb (frame.value.camera_position),
                            frame.value.camera_right,
                            frame.value.camera_up,
                            frame.value.camera_forward);
  float3 then = view_place (previous - rgb (frame.value.previous_position),
                            frame.value.previous_right,
                            frame.value.previous_up,
                            frame.value.previous_forward);
  float3 light = light_space (world,
                              frame.value.shadow_row_x,
                              frame.value.shadow_row_y,
                              frame.value.shadow_row_z);
  return { project (here, frame.value.camera_forward.w, frame.value.temporal),
           world,
           tree_normal (vertex, root.w, shape, around),
           mix (needles, bark, tree_trunk (vertex)),
           shadow_coordinate (light),
           here,
           then };
}

ScenePixel trees_fragment (float3 world,
                           float3 surface_normal,
                           float3 albedo,
                           float3 shadow_at,
                           float3 here,
                           float3 then,
                           Uniform<FrameState, 0> frame,
                           Depth2D<16> shadow_map,
                           Sampler<51> shadow_compare) {
  float light =
    sunlight (shadow_map, shadow_compare, shadow_at, frame.value.shadow);
  float3 color = shade (albedo,
                        normalize (surface_normal),
                        world,
                        light,
                        frame.value.camera_position,
                        frame.value.sun_direction,
                        frame.value.sun_color,
                        frame.value.sky_zenith,
                        frame.value.sky_horizon);
  return { rgba (color, 1.0f), place_uv (then) - place_uv (here) };
}
