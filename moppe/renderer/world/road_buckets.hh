// A coarse road bucket can hold a village on the 80 km map. Narrow the
// GPU search without changing segment ids, tie order or junction links.
#pragma once

#include <moppe/render/renderer.hh>
#include <moppe/terrain/roads.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace moppe::nhal::world {
  inline std::vector<std::uint32_t>
  refine_road_buckets (const render::TerrainParams& land,
                       const render::Renderer::RoadSetup& roads) {
    // Shared with road-search in terrain.lisp. Offsets into the original
    // table are absolute, so only change the two words of each parent
    // and append to the end of the buffer. No new shader resource.
    constexpr unsigned side = 4;
    constexpr auto marker = 0x80000000u;
    constexpr auto stride = render::Renderer::RoadSetup::rows_per_segment;
    // Leave room for float rounding of periodic coordinates and cell edges.
    constexpr meters_t pad = terrain::RoadSurface::reach + .25f * u::m;
    const auto index = roads.index;
    std::vector<std::uint32_t> result;
    // Keep the new index within a 128 MiB storage buffer. Any parent
    // that doesn't fit can always use its original list.
    constexpr auto limit = (128u << 20) / sizeof (std::uint32_t);
    if (roads.buckets_x <= 0 || roads.buckets_z <= 0 ||
        index.size () < 2ull * roads.buckets_x * roads.buckets_z ||
        index.size () >= limit)
      return result;
    const meters_t width = land.width * land.scale[0] * u::m;
    const meters_t height = land.height * land.scale[2] * u::m;
    const auto dx = width / float (roads.buckets_x * side);
    const auto dz = height / float (roads.buckets_z * side);
    if (dx <= 4.f * u::m || dz <= 4.f * u::m)
      return result;

    // Each child is a conservative box around a piece of the parent's
    // search. Shift the segment as a whole across the periodic seam.
    const auto intersects = [pad] (meters_t a,
                                   meters_t b,
                                   meters_t centre,
                                   meters_t extent,
                                   meters_t period) {
      const auto mid = .5f * (a + b) - centre;
      const auto nearest =
        mid - period * std::round ((mid / period).numerical_value_in (one));
      return abs (nearest) <= .5f * (extent + abs (a - b)) + pad;
    };
    for (int z = 0; z < roads.buckets_z; ++z) {
      for (int x = 0; x < roads.buckets_x; ++x) {
        const auto slot = 2 * (z * roads.buckets_x + x);
        const auto count = index[slot + 1];
        if (count < 8)
          continue;
        if (std::max (result.size (), index.size ()) +
              side * side * (2ull + count) >
            limit)
          return result;
        if (result.empty ()) {
          result.reserve (std::min (limit, index.size () + index.size () / 4));
          result.assign (index.begin (), index.end ());
        }
        const auto first = result.size ();
        result[slot] = first;
        result[slot + 1] = marker;
        result.resize (first + 2 * side * side);
        for (unsigned j = 0; j < side * side; ++j) {
          const auto cx = (x * side + j % side + .5f) * dx;
          const auto cz = (z * side + j / side + .5f) * dz;
          const auto start = result.size ();
          for (auto s : index.subspan (index[slot], count)) {
            const auto& [ax, az, bx, bz] = roads.segment_rows[stride * s];
            if (intersects (ax * u::m, bx * u::m, cx, dx, width) &&
                intersects (az * u::m, bz * u::m, cz, dz, height))
              result.push_back (s);
          }
          result[first + 2 * j] = start;
          result[first + 2 * j + 1] = result.size () - start;
        }
      }
    }
    return result;
  }
}
