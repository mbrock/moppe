// The crowns around the eye as a foliage density field, two metres a cell.
//
// The world's own canopy raster has 1024 cells to a side. In an 80 km world
// that is 78 m, wider than any gap in a wood. This one is planted with the
// very trees that are drawn. The renderer sweeps it for the sky each patch
// of ground can see (NEAR-CANOPY-BAKE).
#ifndef MOPPE_RENDERER_WORLD_NEAR_CANOPY_HH
#define MOPPE_RENDERER_WORLD_NEAR_CANOPY_HH

#include <moppe/render/renderer.hh>

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::world {
  class NearCanopy {
  public:
    static constexpr int side = 256;
    static constexpr meters_t cell = 2.0f * u::m;
    static constexpr meters_t span = float (side) * cell;
    // Four storeys of foliage, one to a colour channel.
    static constexpr int storeys = 4;
    static constexpr meters_t storey = 7.0f * u::m;
    // The density a full byte stands for.
    static constexpr per_metre_t densest = 0.5f / u::m;

    // On for desktop hosts, and off in the browser until it is tried
    // there. MOPPE_NEAR_CANOPY=0 or 1 chooses.
    static bool wanted ();

    void clear ();
    void plant (std::uint64_t tile,
                std::span<const render::ForestInstance> trees);
    void uproot (std::uint64_t tile);
    void fell (std::uint32_t tree);

    // Follows the eye in whole steps, so a cell keeps its place in the
    // world. True when the field was drawn again.
    bool follow (const position_t& eye, plan_extent_t period);

    plan_position_t corner () const {
      return m_corner;
    }
    std::span<const std::array<std::uint8_t, storeys>> cells () const {
      return m_cells;
    }

  private:
    struct Crown {
      plan_position_t root;
      meters_t radius;
      meters_t base;
      meters_t top;
      per_metre_t density;
      std::uint32_t id;
      bool tapered;
    };

    void draw (const Crown& crown, plan_extent_t period);

    std::unordered_map<std::uint64_t, std::vector<Crown>> m_tiles;
    std::vector<std::array<std::uint8_t, storeys>> m_cells;
    plan_position_t m_corner {};
    bool m_placed = false;
    bool m_dirty = false;
  };
}

#endif
