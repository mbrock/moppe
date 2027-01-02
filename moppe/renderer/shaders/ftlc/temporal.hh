#pragma once

#include "gpu.hh"

// Match the whole 688-byte Frame block shared by Moppe's world passes.
struct Frame {
  float4x4 view_proj;
  float4x4 previous_view_proj;
  float4 camera_position;
  float4 previous_camera_position;
  float4 sun_direction;
  float4 sun_diffuse;
  float4 sun_specular;
  float4 ambient;
  float4 fog_color;
  float4 relief;
  float4 view_right;
  float4 view_up;
  float4 view_forward;
  float4 temporal;       // Scene size in pixels, jitter in NDC.
  float4 temporal_blend; // Reset, hardware scaler, output size in pixels.
  float4 scene_extent;   // The last two lanes are inverse allocation size.
  float4x4 sun_view;
  float4 shadow;
  float4x4 sun_view_far;
  float4 sun_detail;
  float4 sky_sun;
  float4 sky_moon;
  float4 sky_pole;
  float4 lamp;
  float4 lamp_color;
  float4 light_grid;
  float4 world_gi;
  float4 near_canopy;
  float4 cloud_shadow;
  float4 room_centre;
  float4 room_plan;
};

struct Screen {
  float4 position;
  float2 ndc;
};

// Only clip position flips Y for Vulkan. The varying stays Y-up.
inline float2 fullscreen_corner (unsigned index) {
  return { index == 1u ? 3.0f : -1.0f, index == 2u ? 3.0f : -1.0f };
}

inline float3 rgb_to_ycocg (const float3& c) {
  return { c.r * 0.25f + c.g * 0.5f + c.b * 0.25f,
           0.5f * (c.r - c.b),
           c.r * -0.25f + c.g * 0.5f + c.b * -0.25f };
}
