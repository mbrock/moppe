#include "gpu.hh"

struct Build {
  float4 dims;
};

void hzb_build_compute (Invocation<8, 8> lane,
                        Uniform<Build, 0> build,
                        Depth2D<16> scene_depth,
                        RWStorage<float, 1> hzb) {
  unsigned x = lane.x;
  unsigned y = lane.y;
  if (x < 512u && y < 256u) {
    unsigned sw = unsigned (build.value.dims.x);
    unsigned sh = unsigned (build.value.dims.y);
    // Round the half-open footprint outwards so adjacent cells share
    // any texel straddling a fractional edge.
    unsigned sx = x * sw / 512u;
    unsigned sy = y * sh / 256u;
    unsigned nx = ((x + 1u) * sw + 511u) / 512u - sx;
    unsigned ny = ((y + 1u) * sh + 255u) / 256u - sy;
    // In reversed Z the smallest depth is the farthest occluder.
    float farthest = 1.0f;
    for (unsigned oy = 0u; oy < ny; ++oy) {
      for (unsigned ox = 0u; ox < nx; ++ox) {
        float2 at = { float (sx + ox), float (sy + oy) };
        farthest = gpu_min (farthest, gpu_texel (scene_depth, at));
      }
    }
    gpu_store (hzb, y * 512u + x, farthest);
  }
}
