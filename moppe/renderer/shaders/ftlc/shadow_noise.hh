#pragma once

#include "noise.hh"
#include "wind.hh"

inline float plant_hash (unsigned x, unsigned z, unsigned lane) {
  return hash_unit ((x * 0x9e3779b9u) ^ (z * 0x85ebca6bu) ^
                    (lane * 0xc2b2ae35u));
}
