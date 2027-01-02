#pragma once
#include "gpu.hh"

struct Screen {
  float4 position;
  float2 uv;
};

inline Screen fullscreen (unsigned index) {
  float2 p = { index == 1u ? 3.0f : -1.0f, index == 2u ? -3.0f : 1.0f };
  return { { p.x, p.y, 0.0f, 1.0f }, p * 0.5f + 0.5f };
}
