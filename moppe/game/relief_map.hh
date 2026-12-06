#ifndef MOPPE_GAME_RELIEF_MAP_HH
#define MOPPE_GAME_RELIEF_MAP_HH

#include <moppe/map/surface.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/trail.hh>
#include <moppe/terrain/water_view.hh>
#include <moppe/terrain/watercourse.hh>

#include <cstdint>
#include <functional>
#include <vector>

namespace moppe::game {
  // The world as a walker's map: one whole period of it, north at the top,
  // drawn the way a mountain sheet is -- relief shaded from the north-west,
  // open ground pale and forest green, brown contours every ten metres
  // with every fifth one heavier, water blue with its shoreline, the
  // rivers by their catchments, a kilometre grid, the trail in red
  // dashes, and the planned roads (roads.hh): cased roads, dotted
  // footpaths, both broken and faint where no longer used, and the peak
  // sanctuaries with the sightlines between them.
  // Heights count from the sea.
  struct ReliefMap {
    // A top that stands over everything around it, to be marked with its
    // height.
    struct Summit {
      plan_position_t position = plan_position (0.0f, 0.0f);
      // How far the top stands over the sea.
      terrain::ElevationChange above_sea = 0.0f * u::m;
    };

    int size = 0;
    // Rows from the north edge southward, eight bits each of red, green,
    // blue, and an opaque alpha.
    spatial::LargeVector<std::uint8_t> rgba;
    std::vector<Summit> summits;
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
    terrain::ElevationChange contour_interval = 10.0f * u::m;
    // The highest ground over the sea.
    terrain::ElevationChange highest_above_sea = 0.0f * u::m;
  };

  // Optional built features (buildings, airstrip, launch pads, piers) drawn
  // directly onto the relief sheet at scale.
  struct MapStructures {
    struct Footprint {
      enum class Kind { Building, Runway, Pad, Pier };
      plan_position_t center = plan_position (0.0f, 0.0f);
      plan_direction_t forward = plan_unit_direction (Vec2 (0.0f, 1.0f));
      meters_t half_width = 0.0f * u::m;
      meters_t half_length = 0.0f * u::m;
      Kind kind = Kind::Building;
    };

    std::vector<Footprint> footprints;
  };

  // Paints the sheet `size` pixels square. The world is periodic, so the
  // picture tiles, and a view of it may be scrolled across its edge.
  [[nodiscard]] ReliefMap
  paint_relief_map (const map::SurfaceGeometry& surface,
                    const map::SurfaceReadings& readings,
                    const terrain::WaterSheets& water,
                    const terrain::RiverNetwork& rivers,
                    const terrain::TrailNetwork& trails,
                    const terrain::RoadNetwork& roads,
                    terrain::SurfaceElevation sea_level,
                    int size,
                    const MapStructures* structures = nullptr);

  // Paints a crisp local square sheet covering `[center - span/2, center +
  // span/2]` at `size` pixels square, sampling refined fine terrain when
  // available and smooth bicubic relief otherwise. Works both at startup and
  // during play via compact `WaterView` and `forest_sampler`.
  [[nodiscard]] ReliefMap paint_relief_region (
    const map::SurfaceGeometry& surface,
    const std::function<map::ForestCover (plan_position_t)>& forest_sampler,
    const terrain::WaterView& water,
    const terrain::RiverNetwork& rivers,
    const terrain::TrailNetwork& trails,
    const terrain::RoadNetwork& roads,
    terrain::SurfaceElevation sea_level,
    plan_position_t center,
    meters_t span,
    int size,
    terrain::ElevationChange highest_above_sea,
    const terrain::FineTerrainCache* fine_terrain = nullptr,
    const MapStructures* structures = nullptr);
}

#endif
