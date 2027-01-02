#include "survey.hh"

RoadVertex GROUND_VERTEX (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Terrain, 1> terrain,
                          Uniform<Ribbon, 2> ribbon,
                          Storage<float4, 3> road_segments,
                          Storage<unsigned, 4> road_index,
                          Storage<float4, 6> ribbon_instances,
                          Uniform<Weather, 7> weather,
                          Texture2D<16> heights,
                          Texture2D<18> fine_heights) {
  RibbonNode node = ribbon_control (index,
                                    instance,
                                    frame,
                                    terrain,
                                    ribbon.value.grid,
                                    road_segments,
                                    road_index,
                                    ribbon_instances,
                                    weather,
                                    heights,
                                    fine_heights);
  return project_ribbon (
    frame, terrain, node.location, node.lane, node.measure, node.history);
}
