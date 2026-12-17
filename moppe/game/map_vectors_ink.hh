#ifndef MOPPE_GAME_MAP_VECTORS_INK_HH
#define MOPPE_GAME_MAP_VECTORS_INK_HH

#include <moppe/gfx/math.hh>
#include <moppe/render/curves.hh>

#include <span>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  struct MapViewTransform;
  struct MapStructures;
}

// The sheet and the rising relief use different projections. After
// projection their roads are the same stroke in logical display points.
namespace moppe::game::map_vec {
  // Under the analytic roads, whose casings extend beyond the kerb.
  void draw_paving (render::DrawList& dl,
                    const MapViewTransform& view,
                    const MapStructures& sites);

  // Scale features shared by both charts. Names and survey symbols
  // are laid out separately for each.
  void draw_sites (render::DrawList& dl,
                   const MapViewTransform& view,
                   const MapStructures& sites);

  struct ScreenPt {
    points_t x {};
    points_t y {};
    points_t hw {};
  };

  // Compacts the line in place. Only the returned prefix remains live.
  [[nodiscard]] std::span<ScreenPt>
  decimate_screen_polyline (std::span<ScreenPt>, bool, points_t);
  void smooth_screen_polyline (std::span<ScreenPt>, bool, int);
  void emit_spline_curves (render::CurveList& out,
                           std::span<const ScreenPt> pts,
                           bool closed,
                           DisplayColor fill,
                           opacity_t fill_alpha,
                           const render::CurveClip& clip,
                           points_t width_add = 0.0f * u::pt,
                           points_t dash_period = 0.0f * u::pt,
                           points_t dash_on = 0.0f * u::pt,
                           points_t dash_phase0 = 0.0f * u::pt,
                           DisplayColor casing = {},
                           opacity_t casing_alpha = 0.0f * opacity[one],
                           points_t casing_extra = 0.0f * u::pt);
}

#endif
