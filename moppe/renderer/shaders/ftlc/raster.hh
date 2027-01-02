#pragma once

#include "scene.hh"
#include "uber_vertex.hh"

// Categorical cells don't interpolate. Holes must preserve depth and motion.
inline float4 raster_color (const Texture2D<16>& picture,
                            const Sampler<50>& nearest_clamp,
                            const float2& uv,
                            const float4& tint,
                            float coverage) {
  float4 pixel = gpu_sample_level (picture, nearest_clamp, uv, 0.0f);
  gpu_discard_if (pixel.w * tint.w < 0.5f);
  return rgba (rgb (pixel) * rgb (tint), coverage);
}
