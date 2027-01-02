#pragma once

#include <moppe/map/surface.hh>
#include <moppe/terrain/tile_refinement.hh>
#include <moppe/terrain/watercourse.hh>

#include <cstdint>
#include <span>
#include <vector>

namespace moppe::terrain {
  // Shallow steps where the ice stripped low ridges to bedrock. Keep the
  // exposure mask independent of the build columns, which are released
  // while tile workers can already be running.
  class RockShelves {
  public:
    RockShelves () = default;
    RockShelves (const map::SurfaceReadings& readings,
                 const map::SurfaceGeometry& ground,
                 const WaterSheets& water,
                 std::uint32_t seed);

    void shape (const TerrainDomain& domain,
                std::span<const SurfaceElevation> coarse,
                const TileBounds& tile,
                std::size_t factor,
                std::span<SurfaceElevation> heights) const;

  private:
    std::uint32_t m_seed = 0;
    std::vector<std::uint8_t> m_exposure;
    std::vector<std::uint8_t> m_sand_and_ice;
  };
}
