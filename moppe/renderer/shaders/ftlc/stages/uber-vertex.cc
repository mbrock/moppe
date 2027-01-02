#include "uber_vertex.hh"

MeshVertex shader_entry (unsigned index,
                         Uniform<Frame, 0> frame,
                         Storage<unsigned, 1> vertices,
                         Uniform<Draw, 2> draw,
                         Storage<unsigned, 3> history) {
  return mesh_vertex (index, frame, vertices, draw, history);
}
