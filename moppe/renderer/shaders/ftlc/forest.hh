#pragma once

#include "stream.hh"

struct Caster {
  float4x4 light_view;
  float4 focus; // Light origin in xyz, time in seconds in w.
};

// Both cascades keep the culling view bound, even though the vertices
// only need the light view and the culled instance records.
struct Forest {
  float4x4 view;
  float4 eye;
  float4 world;
  float4 cull;
  float4 edge_a;
  float4 edge_b;
  float4 face_a;
  float4 face_b;
  float4 face_c;
  float4 face_d;
  float4 tree_window;
  float4 wind_eye;
  float4 mode;
};

struct Draw {
  float4 class_;
};

// Cull and shade the transition at the same apparent crown width.
inline float stand_start (float focal) {
  return gpu_clamp ((4.2f / 10.2f) * focal, 338.0f, 660.0f);
}

inline float far_forest_handoff (float distance, float focal) {
  float end = gpu_clamp ((4.2f / 6.15f) * focal, 550.0f, 1020.0f);
  return gpu_smoothstep (stand_start (focal), end, distance);
}

// Each class starts at a candidate slot. Each visible tree takes six float4s.
inline unsigned
tree_start (Storage<unsigned, 4> candidates, float first, unsigned instance) {
  unsigned slot = gpu_load (candidates, unsigned (first)) + instance;
  return slot * 6u;
}
