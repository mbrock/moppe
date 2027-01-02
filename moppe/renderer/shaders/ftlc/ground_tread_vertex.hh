#include "tread_surface.hh"

RoadVertex GROUND_VERTEX (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Terrain, 1> terrain,
                          Uniform<Ribbon, 2> ribbon,
                          Storage<float4, 3> road_segments,
                          Storage<unsigned, 4> road_index,
                          Storage<float4, 6> tiles,
                          Storage<float4, 8> nodes,
                          Storage<float4, 12> contacts,
                          Texture2D<19> detail,
                          Sampler<49> linear_repeat) {
  TreadSurface s = tread_surface (index,
                                  instance,
                                  frame,
                                  terrain,
                                  ribbon,
                                  road_segments,
                                  road_index,
                                  tiles,
                                  nodes,
                                  contacts,
                                  detail,
                                  linear_repeat);
  return project_ribbon (
    frame, terrain, s.location, s.lane, s.measure, s.history);
}
