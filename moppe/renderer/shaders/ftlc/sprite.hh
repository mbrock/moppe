#pragma once

#include "haze.hh"
#include "scene.hh"
#include "uber_vertex.hh"

// Plume discs are already lit. Apply only the mask, haze and shell coverage.
inline float4 sprite_color (const float4& pixel,
                            const float3& relative,
                            float fog_weight,
                            float coverage,
                            const float3& camera,
                            const float4& fog_color,
                            const float3& sun,
                            const float4& relief) {
  float3 fogged =
    hazed (rgb (pixel), relative + camera, camera, fog_color, sun, relief);
  return rgba (mix (rgb (pixel), fogged, fog_weight), coverage * pixel.w);
}
