#include "gpu.hh"

struct Blit {
  float4 rect; // Slot origin, tile side and atlas side in texels.
};

float4 fine_tile_blit_vertex (unsigned index, Uniform<Blit, 0> blit) {
  float4 rect = blit.value.rect;
  bool right = index == 1u || index == 3u || index == 4u;
  bool bottom = index == 2u || index == 4u || index == 5u;
  float x = rect.x + (right ? rect.z : 0.0f);
  float y = rect.y + (bottom ? rect.z : 0.0f);
  float scale = 2.0f / rect.w;
  return { x * scale - 1.0f, y * scale - 1.0f, 0.0f, 1.0f };
}

float4 fine_tile_blit_fragment (FragCoord pixel,
                                Uniform<Blit, 0> blit,
                                Storage<float, 1> samples) {
  float4 rect = blit.value.rect;
  unsigned x = unsigned (pixel.value.x) - unsigned (rect.x);
  unsigned z = unsigned (pixel.value.y) - unsigned (rect.y);
  return { gpu_load (samples, z * unsigned (rect.z) + x), 0.0f, 0.0f, 1.0f };
}
