#pragma once

#include <moppe/gfx/math.hh>

#include <array>
#include <cstddef>
#include <vector>

namespace moppe::nhal::world {
  struct BoulderHull;

  // Signed metres in a narrow band around the full stone. The surface is
  // almost star-shaped. Sample the full mesh along directions on six
  // cube faces, then advance two constant-distance surfaces along
  // their normals. The rendered contact interpolates between them.
  //
  // For material contacts only. This is neither a lower bound for sphere
  // tracing nor a replacement for the collision shape.
  struct BoulderField {
    using Lane = std::array<float, 4>;
    static int cells (meters_t radius);
    static std::size_t row_count (int side) {
      return 6 * (side + 1) * (side + 1);
    }

    BoulderField (const BoulderHull& hull, int side);
    int side;
    meters_t bound {};
    // A tangent plane at the skin and inverse projected depths at
    // 22 and 60 cm. Interpolate the first six cm on the plane itself.
    // Keep these four offsets in sync with stone-contact.
    static constexpr std::array<meters_t, 4> levels {
      0.f * u::m, .06f * u::m, .22f * u::m, .60f * u::m
    };
    std::vector<Lane> rows;

    // Water rays intersect triangles, not the interpolated distance.
    // The 20 first faces each have four children, each of those four
    // triangles. Store bounding spheres, vertices and display tint here.
    // Topology is shared by all stones in the grid.
    static constexpr int parents = 20, patches = 80, vertices = 162;
    using Patches = std::array<Lane, patches>;
    static const Patches& reflection_patches ();
    std::array<Lane, parents + patches + vertices + 1> mirror;
  };
}
