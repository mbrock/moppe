#include "gpu.hh"

struct Reduce {
  float4 params;
};

void hzb_reduce_compute (Invocation<8, 8> lane,
                         Uniform<Reduce, 0> reduce,
                         RWStorage<float, 1> hzb) {
  unsigned x = lane.x;
  unsigned y = lane.y;
  float4 params = reduce.value.params;
  unsigned dw = unsigned (params.x);
  unsigned dh = unsigned (params.y);
  if (x < dw && y < dh) {
    unsigned sw = dw * 2u;
    unsigned src = unsigned (params.z);
    unsigned dst = unsigned (params.w);
    unsigned top = src + (y * 2u) * sw + x * 2u;
    unsigned bottom = top + sw;
    float a = gpu_min (gpu_load (hzb, top), gpu_load (hzb, top + 1u));
    float b = gpu_min (gpu_load (hzb, bottom), gpu_load (hzb, bottom + 1u));
    gpu_store (hzb, dst + y * dw + x, gpu_min (a, b));
  }
}
