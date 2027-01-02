#include "stream.hh"

struct Hud {
  float4x4 projection;
  float4 output;
};
struct HudVertex {
  float4 position;
  float2 uv;
  float4 tint;
};

float channel (unsigned word, unsigned shift) {
  return float ((word >> shift) & 255u) / 255.0f;
}

HudVertex hud_vertex (unsigned index,
                      Uniform<Hud, 0> hud,
                      Storage<unsigned, 1> vertices) {
  unsigned first = index * streamed::stride;
  unsigned packed = gpu_load (vertices, first + streamed::color);
  float4 p = hud.value.projection * position (vertices, first);
  return { clip (p),
           { gpu_as_float (gpu_load (vertices, first + streamed::u)),
             gpu_as_float (gpu_load (vertices, first + streamed::v)) },
           { channel (packed, 0u),
             channel (packed, 8u),
             channel (packed, 16u),
             channel (packed, 24u) } };
}

float4 hud_fragment (float2 uv,
                     float4 tint,
                     Uniform<Hud, 0> hud,
                     Texture2D<16> picture,
                     Sampler<48> linear) {
  float4 c = tint * gpu_sample (picture, linear, uv);
  return rgba (mix (rgb (c), gpu_pow (rgb (c), 2.2f), hud.value.output.x), c.w);
}
