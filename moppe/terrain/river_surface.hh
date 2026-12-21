#pragma once

#include <moppe/terrain/watercourse.hh>

#include <span>

namespace moppe::terrain {
  // Depth where the aerated sheet meets the river at either end.
  meters_t waterfall_depth (const Waterfall& fall);

  // Resolve a running channel's crossings on the final terrain lattice.
  // This is also applied when a game opens existing baked land.
  void join_river_surface (WaterSheets& water,
                           std::span<const SurfaceElevation> ground,
                           const RiverNetwork& rivers);
}
