#include "forest.hh"

float4 forest_far_shadow_vertex (unsigned index,
                                 unsigned instance,
                                 Uniform<Caster, 0> caster,
                                 Uniform<Forest, 1> forest,
                                 Uniform<Draw, 2> draw,
                                 Storage<float4, 3> visible,
                                 Storage<unsigned, 4> candidates) {
  unsigned first = tree_start (candidates, draw.value.class_.x, instance);
  float4 root_height = gpu_load (visible, first);
  float4 right_radius = gpu_load (visible, first + 1u);
  float4 up_trunk = gpu_load (visible, first + 2u);
  float4 wind_kind = gpu_load (visible, first + 4u);
  float3 root = swizzle (root_height, 0, 1, 2);
  float3 right = swizzle (right_radius, 0, 1, 2);
  float3 up = swizzle (up_trunk, 0, 1, 2);
  float3 forward = cross (right, up);

  // Approximate each crown by two cones sharing a hexagonal waist.
  unsigned kind = unsigned (wind_kind.w + 0.5f);
  bool conifer = kind == 1u;
  bool pine = kind == 2u;
  bool fell = kind == 3u;
  bool snag = kind == 4u;
  float broadleaf = kind == 5u ? 0.26f : kind == 6u ? 0.31f : 0.44f;
  float base_fraction = snag      ? 0.04f
                        : conifer ? 0.12f
                        : pine    ? 0.56f
                        : fell    ? 0.14f
                                  : broadleaf;
  float top = root_height.w;
  float base = top * base_fraction;
  float waist = mix (base, top, snag ? 0.45f : conifer ? 0.15f : 0.5f);
  float radius = right_radius.w * (snag ? 0.12f : conifer ? 1.05f : 1.0f);

  // Vertices 0 and 1 are the tips. Vertices 2 through 7 form the waist.
  float along = index == 0u ? top : index == 1u ? base : waist;
  float turn = float (index - 2u) * 1.0471976f;
  float3 out = index < 2u
                 ? float3 { 0.0f, 0.0f, 0.0f }
                 : radius * (gpu_cos (turn) * right + gpu_sin (turn) * forward);
  float3 relative =
    (root - swizzle (caster.value.focus, 0, 1, 2)) + along * up + out;
  return clip (caster.value.light_view * rgba (relative, 1.0f));
}
