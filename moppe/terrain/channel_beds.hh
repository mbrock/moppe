#pragma once

#include <moppe/terrain/tile_refinement.hh>
#include <moppe/terrain/watercourse.hh>

#include <cstdint>
#include <span>
#include <vector>

namespace moppe::terrain {
  // The dense water field goes away at the end of world construction.
  // The tile workers need just one bit per sounding afterwards.
  class ChannelBeds {
  public:
    ChannelBeds () = default;
    ChannelBeds (const RiverNetwork& rivers,
                 const WaterSheets& water,
                 std::span<const SurfaceElevation> coarse);

    void shape (const TerrainDomain& domain,
                std::span<const SurfaceElevation> coarse,
                const TileBounds& tile,
                std::size_t factor,
                std::span<SurfaceElevation> heights) const;

  private:
    std::vector<std::uint64_t> m_flowing;
  };
}
