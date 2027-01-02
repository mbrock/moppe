#include "water_geometry.hh"

WaterVertex shader_entry (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Terrain, 1> terrain,
                          Uniform<Chunk, 2> chunk,
                          Uniform<Sea, 3> sea,
                          Storage<float4, 4> patches,
                          Texture2D<16> heights,
                          Texture2D<18> fine_heights,
                          Texture2D<27> water_levels) {
  return water_vertex_at (index,
                          instance,
                          frame,
                          terrain,
                          chunk,
                          sea,
                          patches,
                          heights,
                          fine_heights,
                          water_levels);
}
