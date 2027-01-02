#include "survey.hh"

void tread_survey_compute (Invocation<64> lane,
                           Uniform<Frame, 0> frame,
                           Uniform<Terrain, 1> terrain,
                           Storage<float4, 3> road_segments,
                           Storage<unsigned, 4> road_index,
                           Storage<float4, 6> ribbon_instances,
                           Uniform<Weather, 7> weather,
                           RWStorage<float4, 8> nodes,
                           Texture2D<16> heights,
                           Texture2D<17> normals,
                           Texture2D<18> fine_heights,
                           Texture2D<23> ground,
                           Texture2D<29> snow_pack,
                           Sampler<49> linear_repeat) {
  unsigned instance = lane.y * 2u;
  float4 grid = gpu_load (ribbon_instances, instance + 1u);
  if (lane.x < unsigned (grid.x * grid.y)) {
    RibbonNode node = ribbon_control (lane.x,
                                      instance,
                                      frame,
                                      terrain,
                                      grid,
                                      road_segments,
                                      road_index,
                                      ribbon_instances,
                                      weather,
                                      heights,
                                      fine_heights);
    unsigned out = 4u * (lane.x + unsigned (grid.z));
    gpu_store (nodes, out, node.location);
    gpu_store (nodes, out + 1u, node.lane);
    gpu_store (nodes, out + 2u, node.measure);
    gpu_store (nodes, out + 3u, node.history);
  }
}
