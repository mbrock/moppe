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

#include <vector>

namespace moppe::game {
  // Affine mapping from wrapped world plan coordinates (metres) to HUD points
  // (y down), supporting both north-up unfolded survey sheets and heading-up
  // circular minimaps.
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

    // Ensures contours are extracted for `view` (when `span <= 6 km`) and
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
    };
    std::vector<Box> reaches;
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
