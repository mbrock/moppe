#include "forest_vertex.hh"
#include "wind.hh"

float4 forest_shadow_vertex (unsigned index,
                             unsigned instance,
                             Uniform<Caster, 0> caster,
                             Uniform<Forest, 1> forest,
                             Uniform<Draw, 2> draw,
                             Storage<float4, 3> visible,
                             Storage<unsigned, 4> candidates,
                             Storage<float4, 5> archetypes) {
  unsigned first = tree_start (candidates, draw.value.class_.x, instance);
  float4 root_height = gpu_load (visible, first);
  float4 right_radius = gpu_load (visible, first + 1u);
  float4 up_trunk = gpu_load (visible, first + 2u);
  float4 shear_lift = gpu_load (visible, first + 3u);
  float4 wind_kind = gpu_load (visible, first + 4u);
  float3 root = rgb (root_height);
  unsigned base = index * 3u;
  float4 vertex = gpu_load (archetypes, base);
  float4 detail = gpu_load (archetypes, base + 2u);
  float fraction = tree_fraction (vertex.y, detail.w, shear_lift.w);
  float height = fraction * root_height.w;
  float3 shear = root_shear (shear_lift, vertex.w < 0.5f, height);
  float3 local = tree_local (right_radius, up_trunk, vertex, height, shear);
  float3 point = root + local;
  float rise = gpu_clamp (fraction, 0.0f, 1.0f);
  float bend = 0.28f * (rise * rise);
  float flutter = detail.z * 0.28f;
  float fade = wind_kind.x;
  float4 focus = caster.value.focus;
  float3 sway = fade > 0.001f
                  ? wind_offset (root, point, bend, flutter, focus.w) * fade
                  : float3 { 0.0f, 0.0f, 0.0f };
  float3 relative = (root - rgb (focus)) + local + sway;
  return clip (caster.value.light_view * rgba (relative, 1.0f));
}
