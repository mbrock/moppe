#pragma once

#include "forest_vertex.hh"

struct Grass {
  float4 window, lattice, habitat, hearth, interaction, stand_field;
  float4 floor_a, size_a, floor_b, size_b, floor_c, size_c;
};

// Blades read gusts from a tile, flowers from the two packed slope words.
inline float3 blade_sway_gust (
  const float3& root, float bend, float flutter, float surge, float eddy) {
  float phase = dot (swizzle (root, 0, 2), float2 { 8.21f, 13.41f });
  float lean = 0.24f * bend * (0.91f + 0.13f * gpu_sin (phase));
  float turn = eddy * (lean + 0.22f * flutter);
  return { 0.83f * surge * lean - 0.56f * turn,
           -0.26f * surge * surge * lean,
           0.56f * surge * lean + 0.83f * turn };
}

inline float mover_response (float radius, float distance) {
  return radius > 0.0f
           ? 1.0f - gpu_smoothstep (0.18f * radius, radius, distance)
           : 0.0f;
}
