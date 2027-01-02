#include "forest.hh"
#include "hzb_cull.hh"

float rock_presence (const float3& offset, float radius, float reach) {
  float end =
    reach * cull_mix (0.69f, 1.0f, gpu_smoothstep (0.6f, 3.8f, radius));
  return reach > 0.0f ? 1.0f - gpu_smoothstep (0.55f * end * end,
                                               end * end,
                                               dot (offset, offset))
                      : 1.0f;
}

// Finish each split before the stone reaches the finer shadow map so
// both projections use the same hull throughout the overlap.
float2 rock_shadow_levels (const float4& clip,
                           float radius,
                           const float4& cull,
                           const float4& window) {
  float2 centre = (swizzle (window, 0, 1) - 0.5f) * float2 { 2.0f, -2.0f };
  float2 extent = 1.0f / swizzle (window, 2, 3);
  float2 d =
    (gpu_abs (swizzle (clip, 0, 1) - centre) - extent) / swizzle (cull, 0, 1);
  float gap = gpu_max (d.x, d.y) - (2.1f * radius + 0.1f);
  float texels = 0.5f * radius * cull.z * cull.w;
  return { texels > 3.75f ? 1.0f : 1.0f - gpu_smoothstep (10.0f, 20.0f, gap),
           texels > 11.0f ? 1.0f : 1.0f - gpu_smoothstep (0.0f, 10.0f, gap) };
}

void boulder_cull_compute (Invocation<64> lane,
                           Uniform<Forest, 1> forest,
                           Storage<float4, 2> rocks,
                           RWStorage<unsigned, 3> candidates,
                           RWStorage<unsigned, 4> arguments,
                           Uniform<HzbInfo, 5> hzb_info,
                           Storage<float, 6> hzb,
                           Storage<unsigned, 7> blocks) {
  float4 world = forest.value.world;
  float4 mode = forest.value.mode;
  unsigned index = lane.x;
  bool active = lane.x < unsigned (world.z);
  if (mode.y > 0.5f) {
    // The streamed pool pads every tile to whole groups of 64 stones.
    unsigned block = (lane.x / 64u) * 2u;
    unsigned item = lane.x % 64u;
    active = item < gpu_load (blocks, block + 1u);
    index = gpu_load (blocks, block) + item;
  }
  unsigned stone = active ? index + 1u : 0u;
  if (stone > 0u) {
    float4 rock = gpu_load (rocks, index * 3u);
    float3 eye = rgb (forest.value.eye);
    float2 period = swizzle (world, 0, 1);
    float2 delta = swizzle (eye, 0, 2) - swizzle (rock, 0, 2);
    float2 shift = period * gpu_floor (delta / gpu_max (period, 0.001f) + 0.5f);
    float3 centre = rgb (rock) + float3 { shift.x, 0.0f, shift.y };
    float radius = rock.w;
    float bound = 2.1f * radius + 0.1f;
    float4 clip = forest.value.view * rgba (centre, 1.0f);
    float4 cull = forest.value.cull;
    float3 offset = centre - eye;
    float pixels = radius * 0.5f * cull.z * cull.w /
                   gpu_max (gpu_sqrt (dot (offset, offset)), 0.6f);
    bool shadow = mode.x > 0.5f;
    if (in_frustum (clip, bound, cull) &&
        (shadow ||
         (pixels > 0.65f && rock_presence (offset, radius, mode.w) > 0.0f &&
          !hzb_occluded (centre,
                         1.15f * bound,
                         hzb_info.value.hzb_view,
                         hzb_info.value.hzb_eye,
                         hzb_info.value.hzb_cull,
                         hzb)))) {
      float2 levels =
        shadow
          ? rock_shadow_levels (clip, radius, cull, forest.value.tree_window)
          : float2 { gpu_smoothstep (3.75f, 7.5f, pixels),
                     gpu_smoothstep (11.0f, 21.0f, pixels) };
      unsigned lod = levels.y > 0.0f ? 2u : (levels.x > 0.0f ? 1u : 0u);
      unsigned slot = gpu_atomic_add (arguments, lod * 5u + 1u, 1u);
      gpu_store (candidates, lod * unsigned (world.w) + slot, index);
    }
  }
}
