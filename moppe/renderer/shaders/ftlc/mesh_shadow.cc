#include "stream.hh"

struct Caster {
  float4x4 light_view;
  float4 focus;
};
struct Draw {
  float4x4 model, previous_model;
  float4 normal_x, normal_y, normal_z, vertex_tint;
};

float4 mesh_shadow_vertex (unsigned index,
                           Uniform<Caster, 0> caster,
                           Storage<unsigned, 1> vertices,
                           Uniform<Draw, 2> draw) {
  unsigned stride =
    draw.value.normal_x.w > 0.5f ? streamed::history : streamed::stride;
  float4 p = draw.value.model * position (vertices, index * stride);
  return clip (caster.value.light_view * p);
}
