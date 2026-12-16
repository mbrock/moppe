// Shared limits and byte layout at the Metal and Vulkan ray query boundary.
#ifndef MOPPE_NHAL_RAY_QUERIES_HH
#define MOPPE_NHAL_RAY_QUERIES_HH

#include <moppe/nhal/table.hh>

#include <cstdint>

namespace moppe::nhal {
  inline constexpr std::uint32_t max_ray_triangles = 32768;
  inline constexpr std::uint32_t max_ray_count = 2048 * 1152;

  // Keep the build local and the per-slot scratch bounded. Even a half-size
  // pass on a 4K drawable fits the dispatch budget. Unsupported batches use
  // the same fallback as devices without ray queries.
  inline bool valid_ray_query (const RayQueryDesc& batch,
                               const Arena& arena,
                               std::uint64_t ray_bytes,
                               std::uint64_t hit_bytes) {
    if (!batch.triangle_count || batch.triangle_count > max_ray_triangles ||
        !batch.ray_count || batch.ray_count > max_ray_count)
      return false;
    const auto address = batch.positions.gpu_address;
    const auto offset = address - arena.gpu_address;
    const auto bytes = batch.triangle_count * 9 * sizeof (float);
    return ray_bytes >= batch.ray_count * 8 * sizeof (float) &&
           hit_bytes >= batch.ray_count * 4 * sizeof (float) &&
           !(address & 3) && offset <= arena.used &&
           bytes <= arena.used - offset && bytes <= batch.positions.size &&
           batch.positions.data == arena.data + offset;
  }
}

#endif
