#include "gpu.hh"

float ground_level (const Texture2D<16>& radiance, unsigned x, unsigned z) {
  float2 at = { float (x), float (z) };
  return gpu_texel (radiance, gpu_min (at, 255.0f)).w;
}

// First 256 rows: bilinear patch coefficients. Last four: the tightest
// pair of planes with the mean edge slope enclosing each 8x8 block.
void ground_cells_compute (Invocation<8, 8> lane,
                           RWStorage<float4, 1> cells,
                           Texture2D<16> radiance) {
  unsigned key = lane.x + 256u * lane.y;
  if (lane.y < 260u) {
    bool block = lane.y >= 256u;
    unsigned index = key - 65536u;
    unsigned x = block ? (index % 32u) * 8u : lane.x;
    unsigned z = block ? (index / 32u) * 8u : lane.y;
    unsigned step = block ? 8u : 1u;
    float a = ground_level (radiance, x, z);
    float b = ground_level (radiance, x + step, z);
    float c = ground_level (radiance, x, z + step);
    float d = ground_level (radiance, x + step, z + step);
    if (block) {
      float2 slope = 0.0625f * float2 { b + d - a - c, c + d - a - b };
      float low = a;
      float high = a;
      for (unsigned i = 0u; i < 81u; ++i) {
        unsigned dx = i % 9u;
        unsigned dz = i / 9u;
        float h = ground_level (radiance, x + dx, z + dz);
        float y = h - dot (slope, float2 { float (dx), float (dz) });
        low = gpu_min (y, low);
        high = gpu_max (y, high);
      }
      gpu_store (cells, key, float4 { slope.x, slope.y, low, high });
    } else {
      gpu_store (cells, key, float4 { a, b - a, c - a, a + d - b - c });
    }
  }
}
