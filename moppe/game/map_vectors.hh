#ifndef MOPPE_GAME_MAP_VECTORS_HH
#define MOPPE_GAME_MAP_VECTORS_HH

#include <moppe/color.hh>
#include <moppe/game/map_vectors_ink.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/curves.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/map_projection.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/trail.hh>
#include <moppe/terrain/water_view.hh>

#include <array>
#include <memory>
#include <span>
#include <vector>

namespace moppe::game {
  struct MapReliefCache {
    std::shared_ptr<const MapRelief> patch;
    void update (const map::SurfaceGeometry&,
                 const terrain::WaterView&,
                 meters_t sea,
                 plan_position_t target,
                 meters_t footprint,
                 plan_extent_t period);
  };

  // One candidate inline elevation figure along an index contour line.
  struct ContourLabel {
    plan_position_t position = plan_position (0.0f, 0.0f);
    int metres = 0;
    bool on_snow = false;
  };

  // A line on the torus can cross a seam. The overview unwraps it
  // once and projects each visible copy into the same screen buffer.
  class MapPath {
  public:
    // The pen prepares these for the longest surveyed line. Contours
    // and ad hoc routes can be longer. Keep their high-water mark too.
    std::span<map_vec::ScreenPt> screen (std::size_t count) & {
      if (m_run.size () < count)
        m_run.resize (count);
      return std::span (m_run).first (count);
    }
    std::span<plan_position_t> unwrapped (std::size_t count) & {
      if (m_line.size () < count)
        m_line.resize (count);
      return std::span (m_line).first (count);
    }

  private:
    std::vector<map_vec::ScreenPt> m_run;
    std::vector<plan_position_t> m_line;
  };

  // Cached smooth marching-squares contour polylines for the currently viewed
  // region so steady frames project straight to analytic Béziers at near-zero
  // CPU cost.
  class MapContourCache {
  public:
    static constexpr meters_t max_span = 6500.f * u::m;
    struct Polyline {
      std::vector<plan_position_t> points;
      int metres = 0;
      bool index = false;
      bool on_snow = false;
      bool closed = false;
    };

    void clear () noexcept;

    // Chooses the cartographic contour interval for the current viewport span.
    static terrain::ElevationChange
    interval_for_span (meters_t span,
                       terrain::ElevationChange highest_above_sea);

    // Ensures contours are extracted for `view` (up to max_span) and
    // emits them as smooth analytic quadratic Bézier strokes into `curves`.
    void emit (render::CurveList& curves,
               std::vector<ContourLabel>& labels,
               const MapViewTransform& view,
               const map::SurfaceGeometry& surface,
               const terrain::WaterView& water,
               terrain::SurfaceElevation sea_level,
               terrain::ElevationChange highest_above_sea,
               const terrain::FineTerrainCache* fine_terrain = nullptr);

  private:
    plan_position_t m_center = plan_position (0.0f, 0.0f);
    meters_t m_span = 0.0f * u::m;
    terrain::ElevationChange m_interval = 0.0f * u::m;
    bool m_had_fine = false;
    std::uint64_t m_fine_revision = 0;
    MapPath m_path;
    std::vector<Polyline> m_lines;
    std::vector<ContourLabel> m_labels;
  };

  // Built once with the relief map for the world's immutable networks.
  struct MapCurveBounds {
    struct Box {
      plan_position_t center {};
      plan_displacement_t half {};
      bool outside (const MapViewTransform& view) const;
      bool outside (const MapViewTransform& view, meters_t pad) const;
    };
    struct Reach : Box {
      square_meters_t peak_area {};
    };
    // A block covers complete river reaches or consecutive trail
    // segments (including the endpoint shared with the next block).
    std::size_t longest_line = 0;
    static constexpr std::size_t block_size = 128;
    std::vector<Reach> river_blocks;
    std::vector<Box> trail_blocks;
    std::vector<Reach> reaches;
    std::vector<Box> ways;
    void build (const terrain::RiverNetwork& rivers,
                const terrain::RoadNetwork& roads,
                const terrain::TrailNetwork& trails);
  };

  struct PostedRoute;

  // One pen per HUD. Each visible run borrows the path until its
  // strokes are written. Crossings need all casings below all fills,
  // so retain those layers between projections. Their size depends
  // on the lens. The first layer always goes straight to the sheet.
  class MapPen {
  public:
    void reserve (const MapCurveBounds& bounds);
    void networks (render::CurveList& curves,
                   const MapViewTransform& view,
                   const terrain::RiverNetwork& rivers,
                   const terrain::TrailNetwork& trails,
                   const terrain::RoadNetwork& roads,
                   bool include_grid = true,
                   bool include_sightlines = true,
                   const MapCurveBounds& bounds = {});
    void footway (render::CurveList& curves,
                  const MapViewTransform& view,
                  std::span<const plan_position_t> line,
                  DisplayColor ink = { .77f, .165f, .064f },
                  meters_t limit = 6500.f * u::m);
    void waterway (render::CurveList& curves,
                   const MapViewTransform& view,
                   std::span<const plan_position_t> line);
    void route (render::CurveList& curves,
                const MapViewTransform& view,
                const PostedRoute& route);

  private:
    MapPath m_path;
    render::CurveList m_cores;
    render::CurveList m_footpaths, m_trails;
    render::CurveList m_track_casings, m_track_fills;
    render::CurveList m_road_casings, m_road_fills;
    render::CurveList m_highway_casings, m_highway_fills;
  };

  void draw_place_symbol (render::DrawList&,
                          terrain::PlaceKind,
                          points_t x,
                          points_t y,
                          opacity_t,
                          const plan_direction_t* facing = nullptr);

  // Draws scale-true built footprints (farmhouses, barns, mills, runway with
  // centerline, helipad/launch pads, piers), surveyor sanctuary triangles,
  // and convivial RouteGraph place symbols cleanly at native HUD point
  // resolution.
  void draw_map_structures (render::DrawList& dl,
                            const MapViewTransform& view,
                            const MapStructures* structures,
                            const terrain::RoadNetwork& roads,
                            const terrain::RouteGraph* route_graph = nullptr);
}

#endif
