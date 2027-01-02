#include "temporal.hh"

float4 shader_entry (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { corner.x, corner.y, 0.0f, 1.0f };
}
