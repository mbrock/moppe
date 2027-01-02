#pragma once

#include "frame.hh"

struct Screen {
  float4 position;
  float2 ndc;
};

// Only clip position flips Y for Vulkan. The varying stays Y-up.
inline float2 fullscreen_corner (unsigned index) {
  return { index == 1u ? 3.0f : -1.0f, index == 2u ? 3.0f : -1.0f };
}

inline Screen ndc_screen (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { { corner.x, -corner.y, 0.0f, 1.0f }, corner };
}

inline float3 rgb_to_ycocg (const float3& c) {
  return { c.r * 0.25f + c.g * 0.5f + c.b * 0.25f,
           0.5f * (c.r - c.b),
           c.r * -0.25f + c.g * 0.5f + c.b * -0.25f };
}
