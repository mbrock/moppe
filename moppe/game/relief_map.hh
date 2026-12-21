#ifndef MOPPE_GAME_RELIEF_MAP_HH
#define MOPPE_GAME_RELIEF_MAP_HH

#include <moppe/color.hh>
#include <moppe/game/raster_files.hh>
#include <moppe/map/surface.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/trail.hh>
#include <moppe/terrain/water_view.hh>
#include <moppe/terrain/watercourse.hh>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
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
      enum class Kind {
        Building,
        Runway,
        Pad,
        Pier,
        Platform,
        Helipad,
        Town,
        Paving
      };
      plan_position_t center = plan_position (0.0f, 0.0f);
      plan_direction_t forward = plan_unit_direction (Vec2 (0.0f, 1.0f));
      meters_t half_width = 0.0f * u::m;
      meters_t half_length = 0.0f * u::m;
      Kind kind = Kind::Building;
      DisplayColor material {}; // Roofs and paving of the station towns.
    };

    std::vector<Footprint> footprints;
    // Uniform arc length spacing, except for a shorter final segment.
    static constexpr meters_t rail_step = 12.f * u::m;
    std::vector<plan_position_t> railway;
    // Non-zero when the corresponding railway sample lies inside a rock tunnel.
    std::vector<std::uint8_t> railway_tunnel;
  };

  // What layers are baked into the relief raster. Offline exports and tests
  // keep every layer baked; the interactive GPU map renders vectors, grid, and
  // zoomed contours analytically as quadratic Béziers at native resolution.
  struct ReliefMapOptions {
    bool include_vectors = true;
    bool include_contours = true;
    bool include_grid = true;
  };

  // Compact ecological sample for regional high-resolution sheets painted from
  // resident play fields after generation buffers are released.
  struct MapEcologySample {
    map::ForestCover forest = 0.0f * map::forest_cover[one];
    proportion_t spruce = 0.0f * proportion[one];
    proportion_t pine = 0.0f * proportion[one];
    proportion_t birch = 0.0f * proportion[one];
    proportion_t fell_birch = 0.0f * proportion[one];
    proportion_t dwarf_birch = 0.0f * proportion[one];
    proportion_t sphagnum = 0.0f * proportion[one];
    proportion_t lichen = 0.0f * proportion[one];
    proportion_t grazing = 0.0f * proportion[one];
    proportion_t erosion = 0.0f * proportion[one];
    proportion_t wetness = 0.0f * proportion[one];
    proportion_t snow_support = 0.0f * proportion[one];
    proportion_t burn = 0.0f * proportion[one];
  };

  using MapEcologySampler = std::function<MapEcologySample (plan_position_t)>;

  // Paints the sheet `size` pixels square. The world is periodic, so the
  // picture tiles, and a view of it may be scrolled across its edge.
  // An optional disk slot can reuse the interactive map's base pixels.
  // Sheets with baked vectors and all regional sheets bypass it.
  [[nodiscard]] ReliefMap
  paint_relief_map (const map::SurfaceGeometry& surface,
                    const map::SurfaceReadings& readings,
                    const terrain::WaterSheets& water,
                    const terrain::RiverNetwork& rivers,
                    const terrain::TrailNetwork& trails,
                    const terrain::RoadNetwork& roads,
                    terrain::SurfaceElevation sea_level,
                    int size,
                    const MapStructures* structures = nullptr,
                    ReliefMapOptions options = {},
                    const RasterFiles& files = {});

  // Paint a regional sheet over several turns, retaining only its pixels
  // and a single fine-terrain snapshot. World views and samplers are
  // borrowed for one call. A new camera or world can drop unfinished work.
  class RegionalRelief {
  public:
    RegionalRelief (plan_position_t center,
                    meters_t span,
                    int size,
                    terrain::ElevationChange highest,
                    const terrain::FineTerrainCache* fine);

    plan_position_t center () const {
      return m_center;
    }
    meters_t span () const {
      return m_span;
    }

    [[nodiscard]] std::optional<ReliefMap>
    paint_rows (int rows,
                const map::SurfaceGeometry& surface,
                const std::function<map::ForestCover (plan_position_t)>& forest,
                const terrain::WaterView& water,
                const terrain::RiverNetwork& rivers,
                const terrain::TrailNetwork& trails,
                const terrain::RoadNetwork& roads,
                terrain::SurfaceElevation sea,
                const MapStructures* structures,
                ReliefMapOptions options,
                const MapEcologySampler* ecology);

  private:
    plan_position_t m_center;
    meters_t m_span;
    int m_size;
    terrain::ElevationChange m_highest;
    std::shared_ptr<const terrain::FineTerrainSnapshot> m_fine;
    int m_next_row = 0;
    ReliefMap m_sheet;
  };

  // Paints a crisp local square sheet covering `[center - span/2, center +
  // span/2]` at `size` pixels square, sampling refined fine terrain when
  // available and smooth bicubic relief otherwise. Works both at startup and
  // during play via compact `WaterView` and `forest_sampler` or live ecology.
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
    const MapStructures* structures = nullptr,
    ReliefMapOptions options = {},
    const MapEcologySampler* ecology_sampler = nullptr);
}

#endif
