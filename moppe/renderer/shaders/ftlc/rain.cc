#include "rain.hh"

Drop rain_vertex (unsigned index,
                  unsigned instance,
                  Uniform<Frame, 0> frame,
                  Uniform<Weather, 1> weather) {
  return precipitation_vertex (index, instance, frame, weather);
}

SceneOut rain_fragment (float4 shade, float4 here, float4 then, float2 uv) {
  return { precipitation (shade, uv), clip_uv (then) - clip_uv (here) };
}
