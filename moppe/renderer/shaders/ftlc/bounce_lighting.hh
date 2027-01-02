#pragma once

#include "lamps.hh"

// One shadow comparison from the dithered cascade, including the inset's
// reduced receiver bias and the cloud field in absolute world space.
template <unsigned Binding>
inline float sun_lit_once (const Uniform<Frame, 0>& frame,
                           const Depth2D<Binding>& map,
                           const Sampler<51>& compare,
                           Storage<float, 10> shade,
                           const float3& world,
                           float bias) {
  float3 receiver = world - rgb (frame.value.camera_position);
  SunPlace place = sun_place (frame, receiver, world, bias);
  float tap = gpu_compare (map, compare, swizzle (place.at, 0, 1), place.at.z);
  float cloud = cloud_lit (
    shade, frame.value.cloud_shadow, world, rgb (frame.value.sun_direction));
  return cloud * mix (1.0f, tap, place.trust);
}
