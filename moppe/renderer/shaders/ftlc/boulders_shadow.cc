#include "boulder_shape.hh"
#include "scree.hh"

float2 rock_shadow_levels (const float4& projected,
                           float radius,
                           const float4& cull,
                           const float4& window) {
  float2 centre = (swizzle (window, 0, 1) - 0.5f) * float2 { 2.0f, -2.0f };
  float2 extent = 1.0f / swizzle (window, 2, 3);
  float2 d = (gpu_abs (swizzle (projected, 0, 1) - centre) - extent) /
             swizzle (cull, 0, 1);
  float gap = gpu_max (d.x, d.y) - (2.1f * radius + 0.1f);
  float texels = 0.5f * radius * cull.z * cull.w;
  return { texels > 3.75f ? 1.0f : 1.0f - gpu_smoothstep (10.0f, 20.0f, gap),
           texels > 11.0f ? 1.0f : 1.0f - gpu_smoothstep (0.0f, 10.0f, gap) };
}

float4 boulders_shadow_vertex (unsigned index,
                               unsigned instance,
                               Uniform<Caster, 0> caster,
                               Uniform<Forest, 1> forest,
                               Uniform<Draw, 2> draw,
                               Storage<float4, 3> rocks,
                               Storage<unsigned, 4> candidates,
                               Storage<float4, 5> corners,
                               Uniform<Frame, 6> frame,
                               Texture2D<23> floor_sheet,
                               Sampler<49> linear_repeat) {
  float tier = draw.value.class_.y;
  unsigned item = instance;
  if (tier < 1.5f)
    item = gpu_load (candidates, unsigned (draw.value.class_.x) + instance);
  float4 rock = gpu_load (rocks, item * 3u);
  float4 ground = gpu_load (rocks, item * 3u + 1u);
  float4 identity = gpu_load (rocks, item * 3u + 2u);
  float radius = rock.w;
  float2 period = swizzle (forest.value.world, 0, 1);
  float3 focus = rgb (caster.value.focus);
  float3 centre = scree::tree_root (rock, period, focus);
  BoulderShape shape = shape_boulder (rock, ground, identity, tier > 1.5f);
  float snow = boulder_snow (rock,
                             ground,
                             period,
                             frame.value.relief,
                             frame.value.ambient.w,
                             floor_sheet,
                             linear_repeat);
  float2 levels = rock_shadow_levels (forest.value.view * rgba (centre, 1.0f),
                                      radius,
                                      forest.value.cull,
                                      forest.value.tree_window);
  RockCorner split =
    rock_morph (shape, index, corners, tier, levels, ground.w, snow, false);
  float3 delta = centre - rgb (frame.value.camera_position);
  float keep = rock_presence (delta, radius, forest.value.mode.w);
  float3 settled = settle_rock (split.raised, radius, keep);
  return clip (caster.value.light_view *
               rgba ((centre - focus) + settled, 1.0f));
}
