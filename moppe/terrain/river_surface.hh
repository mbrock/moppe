#pragma once

#include <moppe/terrain/watercourse.hh>

#include <span>

namespace moppe::terrain {
  class RoadSurface;
  // Depth where the aerated sheet meets the river at either end.
  meters_t waterfall_depth (const Waterfall& fall);

  // Resolve a running channel's crossings on the final terrain lattice.
  // This is also applied when a game opens existing baked land. Returns
  // true if a bank or channel bed changed and normals need refreshing.
  bool join_river_surface (WaterSheets& water,
                           std::span<SurfaceElevation> ground,
                           const RiverNetwork& rivers,
                           const RoadSurface* roads = nullptr);
}
