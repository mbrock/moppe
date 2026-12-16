#ifndef MOPPE_GAME_MAP_VECTORS_HH
#define MOPPE_GAME_MAP_VECTORS_HH

#include <moppe/color.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/curves.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/trail.hh>
#include <moppe/terrain/water_view.hh>

#include <array>
#include <memory>
#include <vector>

namespace moppe::game {
  // A small immutable terrain patch. The atlas and the navigator borrow
  // the same projection for their relief mesh, vector ink and picking.
  // A click sees exactly the patch that was on screen on the last draw.
  struct MapRelief {
    static constexpr int side = 65;
    plan_position_t center {};
    plan_extent_t period {};
    meters_t cell {};
    std::array<meters_t, side * side> heights {};
    meters_t level (plan_position_t at) const;
  };

  struct MapReliefCache {
    std::shared_ptr<const MapRelief> patch;
    void update (const map::SurfaceGeometry&,
                 const terrain::WaterView&,
                 meters_t sea,
                 plan_position_t target,
                 meters_t footprint,
                 plan_extent_t period);
  };

  struct MapPixel {
    points_t x, y;
    scale_factor_t magnification = 1.f * scale_factor[one];
  };

  // A sheet seen straight down or tilted toward the way ahead. In both
  // cases the basis is the horizontal survey plane in display points.
  struct MapViewTransform {
    plan_position_t center = plan_position (0.0f, 0.0f);
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
    meters_t span_x = 0.0f * u::m;
    meters_t span_z = 0.0f * u::m;
    points_t screen_cx = 0.0f * u::pt;
    points_t screen_cy = 0.0f * u::pt;
    // Basis in HUD points per metre of world (dx, dz).
    quantity<display_point / si::metre, float> right_x {};
    quantity<display_point / si::metre, float> right_z {};
    quantity<display_point / si::metre, float> down_x {};
    quantity<display_point / si::metre, float> down_z {};
    quantity<display_point / si::metre, float> scale {};
    render::CurveClip clip {};
    // True when showing the full [0, period) sheet with periodic wrap copies.
    bool whole_world = false;
    opacity_t alpha = 1.0f * opacity[one];

    bool navigator = false;
    meters_t focus {};
    magnitude_t rise {}, run = 1.f * one;
    std::shared_ptr<const MapRelief> relief {};
    meters_t origin_level {};

    void tilt (inclination_t from_vertical,
               std::shared_ptr<const MapRelief> patch = {});
    MapPixel project (meters_t dx, meters_t dz) const;
    MapPixel project (plan_position_t at) const;
    plan_displacement_t
    offset_at (points_t x, points_t y, meters_t height) const;
    plan_position_t pick (points_t x, points_t y) const;
    // Inverse of pick when the place is known and the centre moves.
    void center_on (plan_position_t at, points_t x, points_t y);
    meters_t clearance (meters_t dx, meters_t dz) const;
    meters_t reach () const;
    bool same_projection (const MapViewTransform& other) const;

    // The corner map's glass is a circle. Its transparent corners and
    // a chart fading away should leave the world underneath clickable.
    bool within_chart (points_t x, points_t y) const {
      return !whole_world && alpha > .15f * opacity[one] &&
             scale > decltype (scale) {} &&
             hypot (x - screen_cx, y - screen_cy) <= .5f * span_x * scale;
    }
  };

  // One candidate inline elevation figure along an index contour line.
  struct ContourLabel {
    plan_position_t position = plan_position (0.0f, 0.0f);
    int metres = 0;
    bool on_snow = false;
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
    std::vector<Reach> reaches;
    std::vector<Box> ways;
    void build (const terrain::RiverNetwork& rivers,
                const terrain::RoadNetwork& roads);
  };

  // Emits cartographic grid hairlines, smooth analytic Bézier rivers (tapered
  // with bank casings), roads (seamless two-pass casing + fill), footpaths,
  // abandoned ways, red dashed trails, and sanctuary sightlines.
  void emit_map_curves (render::CurveList& curves,
                        const MapViewTransform& view,
                        const terrain::RiverNetwork& rivers,
                        const terrain::TrailNetwork& trails,
                        const terrain::RoadNetwork& roads,
                        bool include_grid = true,
                        bool include_sightlines = true,
                        const MapCurveBounds* bounds = nullptr);

  struct PostedRoute;

  void emit_posted_route (render::CurveList& curves,
                          const MapViewTransform& view,
                          const PostedRoute& route);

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
