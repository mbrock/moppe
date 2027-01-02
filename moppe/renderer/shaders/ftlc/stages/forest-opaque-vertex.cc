#include "forest_vertex.hh"

struct ForestOpaqueVertex {
  float4 position;
  float3 world_position;
  float3 surface_normal;
  float3 albedo;
  float crown_height;
  Flat<float> foliage_flag;
  float4 here, then;
  Flat<float> fade;
  float3 spray;
};

ForestOpaqueVertex shader_entry (unsigned index,
                                 unsigned instance,
                                 Uniform<Frame, 0> frame,
                                 Uniform<Forest, 1> forest,
                                 Uniform<Draw, 2> draw,
                                 Storage<float4, 3> visible,
                                 Storage<unsigned, 4> candidates,
                                 Storage<float4, 5> archetypes) {
  unsigned first = tree_start (candidates, draw.value.class_.x, instance);
  float4 root_height = gpu_load (visible, first);
  float4 right_radius = gpu_load (visible, first + 1u);
  float4 up_trunk = gpu_load (visible, first + 2u);
  float4 shear_lift = gpu_load (visible, first + 3u);
  float4 season = gpu_load (visible, first + 4u);
  float4 palette = gpu_load (visible, first + 5u);
  unsigned kind = unsigned (season.w + 0.5f);
  unsigned base = index * 3u;
  float4 vertex = gpu_load (archetypes, base);
  float4 normal = gpu_load (archetypes, base + 1u);
  float4 detail = gpu_load (archetypes, base + 2u);
  bool foliage = detail.w > 1.5f;
  bool card = detail.w > 2.5f;
  bool branch = detail.w > 0.5f && !foliage;
  float fraction = tree_fraction (vertex.y, detail.w, shear_lift.w);
  float height = fraction * root_height.w;
  float rise = gpu_clamp (fraction, 0.0f, 1.0f);
  float3 shear = root_shear (shear_lift, vertex.w < 0.5f, height);
  float3 local = tree_local (right_radius, up_trunk, vertex, height, shear);
  float3 n = tree_normal (rgb (right_radius), rgb (up_trunk), normal, shear);
  float3 root = rgb (root_height);
  float3 point = root + local;
  float3 current = (root - rgb (frame.value.camera_position)) + local;
  float3 previous = (root - rgb (frame.value.previous_camera_position)) + local;
  float4 here = frame.value.view_proj * rgba (current, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (previous, 1.0f);
  float seed = card ? vertex.w - 1.0f : detail.x;
  float crown = card ? gpu_smoothstep (0.25f, 0.96f, rise) : detail.y;
  float3 color = tree_albedo (kind,
                              seed,
                              crown,
                              rise,
                              foliage,
                              branch,
                              season,
                              palette,
                              point.y,
                              frame.value.relief);

  // Sample the core of the spray tile (one row per living species).
  float2 uv = swizzle (detail, 0, 1);
  float2 centre = (gpu_floor (uv * 6.0f) + 0.5f) / 6.0f;
  float2 spray = mix (centre, uv, kind == 2u ? 0.56f : 0.70f);
  float depth = gpu_max (here.w, 1.0f);
  float px = right_radius.w * (frame.value.view_right.w / depth);
  float weight =
    card ? draw.value.class_.y * gpu_smoothstep (4.2f, 11.5f, px) : 0.0f;
  return { forest_clip (here, frame.value.temporal),
           point,
           n,
           gpu_pow (color, 2.2f),
           normal.w,
           { foliage ? 1.0f : 0.0f },
           here,
           then,
           { lod_fade (shear_lift.w) },
           { spray.x, spray.y, weight } };
}
