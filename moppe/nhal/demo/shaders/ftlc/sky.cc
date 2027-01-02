#include "scene.hh"

struct SkyVertex {
  float4 position;
  float2 ndc;
};

SkyVertex sky_vertex (unsigned index, unsigned instance) {
  // A single triangle at reversed-Z zero, with y-up camera coordinates.
  float2 corner = { index == 1u ? 3.0f : -1.0f, index == 2u ? 3.0f : -1.0f };
  return { { corner.x, -corner.y, 0.0f, 1.0f }, corner };
}

ScenePixel sky_fragment (float2 ndc, Uniform<FrameState, 0> frame) {
  float4 right = frame.value.camera_right;
  float4 up = frame.value.camera_up;
  float3 ray = normalize (rgb (frame.value.camera_forward) +
                          rgb (right) * (ndc.x * (right.w * right.w)) +
                          rgb (up) * (ndc.y * (up.w * up.w)));
  float3 color = sky_color (ray,
                            frame.value.sky_horizon,
                            frame.value.sky_zenith,
                            frame.value.sun_direction,
                            frame.value.sun_color);

  // The sky is a direction: only the camera's rotation moves it.
  float3 then = view_place (ray,
                            frame.value.previous_right,
                            frame.value.previous_up,
                            frame.value.previous_forward);
  return { rgba (color, 1.0f), place_uv (then) - ndc_uv (ndc) };
}
