#include "gpu.hh"

struct BakeStrip {
  float4 position;
  Flat<float4> slot, window;
};

// Each instance updates one rectangle of the material cache atlas.
BakeStrip
shader_entry (unsigned index, unsigned instance, Storage<float4, 5> strips) {
  unsigned base = instance * 3u;
  float4 rect = gpu_load (strips, base);
  bool right = index == 1u || index == 3u || index == 4u;
  bool bottom = index == 2u || index == 4u || index == 5u;
  float2 pixel = { right ? rect.z : rect.x, bottom ? rect.w : rect.y };
  float2 ndc = pixel / float2 { 1024.0f, 3072.0f } * 2.0f - 1.0f;
  return { { ndc.x, ndc.y, 0.0f, 1.0f },
           { gpu_load (strips, base + 1u) },
           { gpu_load (strips, base + 2u) } };
}
