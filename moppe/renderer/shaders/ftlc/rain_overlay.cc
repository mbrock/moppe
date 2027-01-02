#include "rain.hh"

Drop rain_overlay_vertex (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Weather, 1> weather) {
  return precipitation_vertex (index, instance, frame, weather);
}

GuidedOut
rain_overlay_fragment (float4 shade, float4 here, float4 then, float2 uv) {
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return {
    precipitation (shade, uv), clip_uv (then) - clip_uv (here), zero, zero
  };
}
