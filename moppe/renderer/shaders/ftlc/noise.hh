#pragma once

#include "gpu.hh"

// Preserve negative lattice coordinates without converting a negative
// float directly to unsigned. The caller already rounded to a whole cell.
inline unsigned lattice_index (float cell) {
  unsigned magnitude = unsigned (gpu_abs (cell));
  return cell < 0.0f ? 0u - magnitude : magnitude;
}

inline unsigned hash_bits (unsigned seed) {
  unsigned a = (seed ^ (seed >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  return (b ^ (b >> 16u)) & 0x00ffffffu;
}

inline float hash_unit (unsigned seed) {
  return float (hash_bits (seed)) / 16777216.0f;
}

inline float tree_hash (unsigned seed, unsigned lane) {
  return hash_unit (seed ^ (lane * 0x9e3779b9u));
}
