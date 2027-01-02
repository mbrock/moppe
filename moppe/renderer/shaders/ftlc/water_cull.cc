#include "hzb_cull.hh"

float2 projected_reach (const float4& edge, const float2& centre) {
  return gpu_abs (swizzle (edge, 0, 1) - centre * edge.w);
}

unsigned water_visible (const float4& box,
                        const float2& reach,
                        const float4x4& view,
                        Storage<float, 1> hzb) {
  float4 p = view * float4 { box.x, 0.5f * (box.z + box.w), box.y, 1.0f };
  float4 a = view * float4 { reach.x, 0.0f, 0.0f, 0.0f };
  float4 b = view * float4 { 0.0f, 0.5f * (box.w - box.z), 0.0f, 0.0f };
  float4 c = view * float4 { 0.0f, 0.0f, reach.y, 0.0f };
  float4 extent = gpu_abs (a) + gpu_abs (b) + gpu_abs (c);
  float near_w = p.w - extent.w;
  unsigned keep = 1u;
  if (near_w > 0.5f) {
    float2 n = swizzle (p, 0, 1) / p.w;
    float2 span =
      projected_reach (a, n) + projected_reach (b, n) + projected_reach (c, n);
    float2 uv = 0.5f + n * float2 { 0.5f, -0.5f };
    float2 pad = span * (0.5f / near_w) + 0.001f;
    float2 lower = gpu_clamp (uv - pad, 0.0f, 1.0f);
    float2 upper = gpu_clamp (uv + pad, 0.0f, 1.0f);
    float closest = (p.z + extent.z) / near_w;
    // Probe two levels finer than tree crowns for thin horizon strips.
    float farthest = hzb_farthest (hzb, lower, upper, 3.0f);
    keep = closest < 0.992f * farthest ? 0u : 1u;
  }
  return keep;
}

void water_cull_compute (Invocation<64> lane,
                         Uniform<HzbInfo, 0> hzb_info,
                         Storage<float, 1> hzb,
                         Storage<float4, 2> batches,
                         Storage<float4, 3> bounds,
                         Storage<float4, 4> patches,
                         RWStorage<float4, 5> visible,
                         RWStorage<unsigned, 6> arguments,
                         Shared<unsigned, 64> seen) {
  unsigned group = lane.x / 64u;
  float4 batch = gpu_load (batches, group * 2u);
  float2 reach = swizzle (gpu_load (batches, group * 2u + 1u), 0, 1);
  unsigned start = unsigned (batch.x);
  unsigned count = unsigned (batch.y);
  unsigned local = lane.local;
  unsigned i = start + local;
  unsigned keep = 0u;
  if (local < count)
    keep =
      water_visible (gpu_load (bounds, i), reach, hzb_info.value.hzb_view, hzb);

  // Compact stably at overlapping translucent edges. Even the padded
  // lanes must reach the barrier before the last patch counts the batch.
  gpu_store (seen, local, keep);
  gpu_barrier ();
  if (keep > 0u || local == count - 1u) {
    unsigned slot = 0u;
    for (unsigned j = 0u; j < local; ++j)
      slot += gpu_load (seen, j);
    if (keep > 0u)
      gpu_store (visible, start + slot, gpu_load (patches, i));
    if (local == count - 1u) {
      unsigned arg = group * 5u;
      gpu_store (arguments, arg, unsigned (batch.z));
      gpu_store (arguments, arg + 1u, slot + keep);
      gpu_store (arguments, arg + 2u, 0u);
      gpu_store (arguments, arg + 3u, 0u);
      gpu_store (arguments, arg + 4u, 0u);
    }
  }
}
