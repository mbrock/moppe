#ifndef MOPPE_TERRAIN_ELEVATION_HASH_HH
#define MOPPE_TERRAIN_ELEVATION_HASH_HH

#include <moppe/terrain/domain.hh>

#include <bit>
#include <cstdint>
#include <span>

namespace moppe::terrain {
  // The benchmark's FNV-1a, always in little-endian sample order. Compare
  // runs of the same solver. Different solvers may produce different land.
  inline std::uint64_t
  elevation_hash (std::span<const SurfaceElevation> elevations) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto elevation : elevations) {
      auto bits =
        std::bit_cast<std::uint32_t> (surface_elevation_value (elevation));
      for (int byte = 0; byte < 4; ++byte) {
        hash ^= bits & 0xffu;
        hash *= 1099511628211ull;
        bits >>= 8;
      }
    }
    return hash;
  }
}

#endif
