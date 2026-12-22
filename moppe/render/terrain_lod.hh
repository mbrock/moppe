#pragma once

#include <array>

namespace moppe::render {
  // Distances in source cells. At end the fine vertices have reached
  // their parent's plane. The meadow follows the first transition as
  // the subdivided level relinquishes the road cuts.
  struct TerrainBand {
    int start, end;
  };
  inline constexpr std::array terrain_bands { TerrainBand { 48, 72 },
                                              TerrainBand { 224, 304 },
                                              TerrainBand { 480, 640 },
                                              TerrainBand { 1024, 1408 } };
}
