#pragma once

#include "bilateral.hh"
#include "frame.hh"
#include "haze.hh"

inline float3 view_ray (const float2& uv,
                        const float3& forward,
                        const float3& right,
                        const float3& up) {
  return normalize (forward + right * (2.0f * uv.x - 1.0f) +
                    up * (1.0f - 2.0f * uv.y));
}
