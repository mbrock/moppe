#include "genesis.hh"

struct SkyVertex {
  float4 position;
  float2 ndc;
};

// At the reversed-Z far plane. Only the clip position flips Y for Vulkan.
SkyVertex genesis_sky_vertex (unsigned index) {
  float2 corner = { index == 1u ? 3.0f : -1.0f, index == 2u ? 3.0f : -1.0f };
  return { { corner.x, -corner.y, 0.0f, 1.0f }, corner };
}

float4 genesis_sky_fragment (float2 ndc, Uniform<GenesisFrame, 0> frame) {
  float tan_x = frame.value.right.w;
  float tan_y = frame.value.up.w;
  float3 ray = normalize (rgb (frame.value.forward) +
                          rgb (frame.value.right) * (ndc.x * (tan_x * tan_x)) +
                          rgb (frame.value.up) * (ndc.y * (tan_y * tan_y)));
  float3 sky = sky_color (ray,
                          rgb (frame.value.zenith),
                          rgb (frame.value.horizon),
                          rgb (frame.value.sun),
                          frame.value.eye.w);
  float3 color = genesis_mix (rgb (frame.value.paper), sky, frame.value.look.w);
  return genesis_color (color, frame.value.zenith.w);
}
