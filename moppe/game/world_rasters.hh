#ifndef MOPPE_GAME_WORLD_RASTERS_HH
#define MOPPE_GAME_WORLD_RASTERS_HH

#include <moppe/game/generated_world.hh>
#include <moppe/game/raster_cache.hh>
#include <moppe/game/relief_map.hh>

#include <algorithm>
#include <optional>
#include <utility>

namespace moppe::game {
  // One chart for the interactive map and the offline baker. Keep the
  // world immutable until the last row. Roads and buildings overlay the
  // finished image, so no frame needs to rasterize them again here.
  class BaseRelief {
  public:
    BaseRelief (const GeneratedWorld& world, RasterFiles files);
    ~BaseRelief ();

    BaseRelief (const BaseRelief&) = delete;
    BaseRelief& operator= (const BaseRelief&) = delete;

    [[nodiscard]] std::optional<ReliefMap> paint_rows (int rows);

    int size () const {
      return m_size;
    }
    proportion_t progress () const {
      return static_cast<float> (m_next_row) / m_size * proportion[one];
    }

  private:
    const GeneratedWorld& m_world;
    RasterCache m_cache;
    ReliefMap m_sheet;
    int m_size;
    int m_next_row = 0;
  };

  inline ReliefMap base_relief (const GeneratedWorld& world,
                                RasterFiles files) {
    BaseRelief painter (world, std::move (files));
    return painter.paint_rows (painter.size ()).value ();
  }
}

#endif
