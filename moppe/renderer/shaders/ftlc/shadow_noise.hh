#pragma once

#include "noise.hh"
#include "wind.hh"

inline float plant_hash (unsigned x, unsigned z, unsigned lane) {
  return hash_unit ((x * 0x9e3779b9u) ^ (z * 0x85ebca6bu) ^
                    (lane * 0xc2b2ae35u));
}

// Lane zero uses the land's lattice. Independent lanes give the water
// several unrelated patterns with the same analytic slope calculation.
inline float3 wave_noise (const float2& p, unsigned lane) {
  float2 i = gpu_floor (p);
  float2 f = gpu_fract (p);
  float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  float2 du = f * f * (f * (f - 2.0f) + 1.0f) * 30.0f;
  unsigned x = lattice_index (i.x);
  unsigned y = lattice_index (i.y);
  float a = plant_hash (x, y, lane);
  float b = plant_hash (x + 1u, y, lane);
  float c = plant_hash (x, y + 1u, lane);
  float d = plant_hash (x + 1u, y + 1u, lane);
  float k1 = b - a;
  float k2 = c - a;
  float k3 = a - b - c + d;
  return { a + k1 * u.x + k2 * u.y + k3 * u.x * u.y,
           du.x * (k1 + k3 * u.y),
           du.y * (k2 + k3 * u.x) };
}

inline float3 value_noise_gradient (const float2& p) {
  return wave_noise (p, 0u);
}
