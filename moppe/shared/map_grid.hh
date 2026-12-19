#ifndef MOPPE_GAME_MAP_GRID_HH
#define MOPPE_GAME_MAP_GRID_HH

#include <moppe/shared/map_projection.hh>

#include <cmath>

namespace moppe::game::map_grid {
  // Grid lines and their graduations use the same north-up survey plane.
  // Project them through the atlas lens, leaving the relief to the ink
  // on the ground. On an inclined sheet meridians converge at the top.
  inline meters_t interval (meters_t span) {
    return (span <= 280.f * u::m     ? 50.f
            : span <= 600.f * u::m   ? 100.f
            : span <= 1200.f * u::m  ? 250.f
            : span <= 2600.f * u::m  ? 500.f
            : span <= 14000.f * u::m ? 1000.f
            : span <= 32000.f * u::m ? 2000.f
            : span <= 60000.f * u::m ? 5000.f
                                     : 10000.f) *
           u::m;
  }

  struct Line {
    MapPixel a, b;
  };

  // Include one outlying line on either side to finish the alternating
  // border bars. Clipping of the lines themselves belongs to CurveList.
  template <typename Visit>
  void each_line (MapViewTransform view, meters_t step, Visit visit) {
    if (view.scale <= points_per_metre_t {} || step <= meters_t {})
      return;
    view.relief.reset ();
    const auto hw = .5f * view.span_x * view.scale;
    const auto hh = .5f * view.span_z * view.scale;
    const auto nw =
      view.offset_at (view.screen_cx - hw, view.screen_cy - hh, {});
    const auto se =
      view.offset_at (view.screen_cx + hw, view.screen_cy + hh, {});
    for (const bool easting : { true, false }) {
      // The top edge covers the widest stretch of country.
      const auto lo = easting ? x_of (nw) : z_of (nw);
      const auto hi = easting ? -x_of (nw) : z_of (se);
      const auto origin = easting ? x_of (view.center) : z_of (view.center);
      const auto index = [&] (meters_t d) {
        return int (
          std::floor (((origin + d) / step).numerical_value_in (one)));
      };
      const auto at = [&] (int i) {
        const auto d = i * step - origin;
        if (easting)
          return Line { view.project (d, z_of (nw)),
                        view.project (d, z_of (se)) };
        return Line { view.project (x_of (nw), d),
                      view.project (-x_of (nw), d) };
      };
      const int first = index (lo), last = index (hi);
      auto line = at (first);
      for (int i = first; i <= last; ++i) {
        const auto next = at (i + 1);
        visit (easting, i, step, line, next);
        line = next;
      }
    }
  }

  template <typename Visit>
  void each_line (const MapViewTransform& view, Visit visit) {
    each_line (view, interval (view.span_x), visit);
  }
}

#endif
