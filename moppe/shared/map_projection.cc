#include <moppe/shared/map_projection.hh>

#include <moppe/render/survey.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::game {
  MapViewTransform MapViewTransform::north_up (plan_position_t middle,
                                               plan_extent_t span,
                                               render::ScreenRect area,
                                               points_per_metre_t scale) {
    auto w = x_of (span), h = z_of (span);
    if (w <= meters_t {} || h <= meters_t {} || area.w <= points_t {} ||
        area.h <= points_t {})
      return {};
    if (scale <= points_per_metre_t {})
      scale = std::min (area.w / w, area.h / h);
    return {
      .center = middle,
      .span_x = w,
      .span_z = h,
      .screen_cx = area.x + area.w / 2,
      .screen_cy = area.y + area.h / 2,
      .right_x = scale,
      .down_z = scale,
      .scale = scale,
      .clip = render::CurveClip::rect (points_value (area.x),
                                       points_value (area.y),
                                       points_value (area.x + area.w),
                                       points_value (area.y + area.h)),
    };
  }

  meters_t MapRelief::level (plan_position_t at) const {
    constexpr int half = side / 2;
    const auto d = terrain::torus_offset (center, at, period);
    const auto coord = [&] (meters_t v) {
      return std::clamp (half + scalar_value (v / cell), 0.f, float (side - 1));
    };
    const auto x = coord (x_of (d)), z = coord (z_of (d));
    const auto c = std::min (int (x), side - 2);
    const auto r = std::min (int (z), side - 2);
    const auto row = [&] (int j) {
      const auto i = j * side + c;
      return heights[i] + (x - c) * (heights[i + 1] - heights[i]);
    };
    return row (r) * (1.f - (z - r)) + row (r + 1) * (z - r);
  }

  void MapViewTransform::tilt (inclination_t from_vertical,
                               std::shared_ptr<const MapRelief> patch) {
    const auto angle =
      std::clamp (from_vertical.numerical_value_in (si::radian), 0.f, .82f);
    if (angle < .001f) {
      rise = {};
      run = 1.f * one;
      focus = {};
      relief.reset ();
      return;
    }
    // Same camera convention as the emerging world in the loading
    // survey. Horizontal rotation is already in the chart basis.
    const auto axes = render::survey_axes (
      {},
      {},
      (std::numbers::pi_v<float> / 2.f - angle) * inclination[si::radian],
      1.f * u::m);
    rise = -direction_value (axes.forward)[2] * one;
    run = -direction_value (axes.forward)[1] * one;
    focus = span_x * (navigator ? 1.24f : 1.63f);
    relief = std::move (patch);
    origin_level = relief ? relief->level (center) : meters_t {};
  }

  namespace map_projection {
    // Limit vertical displacement to keep the horizon out of the frame.
    meters_t height_limit (const MapViewTransform& view) {
      return .12f * view.span_x;
    }

    // Picking holds the lens centre fixed. Zooming and dragging hold
    // the ground point fixed. Both solve for the same height difference
    // along the ray through the cursor. Most rays settle in two passes.
    template <class Height>
    plan_displacement_t
    cast (const MapViewTransform& view, points_t x, points_t y, Height height) {
      if (!view.relief || view.focus <= meters_t {})
        return view.offset_at (x, y, {});
      const auto limit = height_limit (view);
      auto lo = -limit, hi = limit;
      meters_t h {};
      for (int i = 0; i < 24; ++i) {
        const auto d = view.offset_at (x, y, h);
        const auto next = std::clamp (height (d), -limit, limit);
        if (abs (next - h) < .003f * u::m)
          return d;
        // Steep banks can bounce between two heights. Maintain a
        // bracket and bisect it when direct iteration overshoots.
        if (next > h)
          lo = h;
        else
          hi = h;
        h = i < 5 && next >= lo && next <= hi ? next : (lo + hi) / 2;
      }
      return view.offset_at (x, y, h);
    }
  }

  meters_t MapViewTransform::clearance (meters_t dx, meters_t dz) const {
    if (!relief)
      return {};
    const auto h = relief->level (center + plan_displacement (dx, dz));
    const auto limit = map_projection::height_limit (*this);
    return std::clamp (h - origin_level, -limit, limit);
  }

  MapPixel
  MapViewTransform::raised (points_t x, points_t y, points_t up) const {
    const auto depth = y * scalar_value (rise) + up * scalar_value (run);
    const auto gain =
      1.f / std::max (.25f, 1.f - scalar_value (depth / (scale * focus)));
    return { screen_cx + x * gain,
             screen_cy +
               (y * scalar_value (run) - up * scalar_value (rise)) * gain,
             gain * scale_factor[one] };
  }

  MapPixel MapViewTransform::project (plan_position_t at) const {
    const auto d = terrain::torus_offset (center, at, period);
    return project (x_of (d), z_of (d));
  }

  plan_displacement_t
  MapViewTransform::offset_at (points_t x, points_t y, meters_t height) const {
    if (scale <= decltype (scale) {})
      return {};
    meters_t across = (x - screen_cx) / scale;
    meters_t down = (y - screen_cy) / scale;
    if (focus > meters_t {}) {
      const auto t = scalar_value (down / focus);
      down = (down + height * (scalar_value (rise) - t * scalar_value (run))) /
             std::max (.2f, scalar_value (run) + t * scalar_value (rise));
      across *= 1.f - scalar_value ((down * scalar_value (rise) +
                                     height * scalar_value (run)) /
                                    focus);
    }
    return plan_displacement (across * scalar_value (right_x / scale) +
                                down * scalar_value (down_x / scale),
                              across * scalar_value (right_z / scale) +
                                down * scalar_value (down_z / scale));
  }

  plan_position_t MapViewTransform::pick (points_t x, points_t y) const {
    return center + map_projection::cast (*this, x, y, [&] (const auto& d) {
             return relief->level (center + d) - origin_level;
           });
  }

  void
  MapViewTransform::center_on (plan_position_t at, points_t x, points_t y) {
    const auto level = relief ? relief->level (at) : meters_t {};
    center = at - map_projection::cast (*this, x, y, [&] (const auto& d) {
               return level - relief->level (at - d);
             });
    origin_level = relief ? relief->level (center) : meters_t {};
  }

  meters_t MapViewTransform::reach () const {
    const auto half = .5f * std::max (span_x, span_z);
    if (!navigator && focus <= meters_t {})
      return half;
    if (clip.v[3] < 0.f)
      return half;
    auto edge = half;
    for (int i : { 0, 2 })
      for (int j : { 1, 3 }) {
        const auto d = offset_at (clip.v[i] * u::pt, clip.v[j] * u::pt, {});
        edge = std::max ({ edge, abs (x_of (d)), abs (z_of (d)) });
      }
    return edge + (focus > meters_t {} ? .14f * span_x : meters_t {});
  }

  bool MapViewTransform::same_projection (const MapViewTransform& v) const {
    return center == v.center && period == v.period && span_x == v.span_x &&
           span_z == v.span_z && screen_cx == v.screen_cx &&
           screen_cy == v.screen_cy && right_x == v.right_x &&
           right_z == v.right_z && down_x == v.down_x && down_z == v.down_z &&
           scale == v.scale && whole_world == v.whole_world &&
           alpha == v.alpha && navigator == v.navigator && focus == v.focus &&
           rise == v.rise && run == v.run && relief == v.relief &&
           origin_level == v.origin_level &&
           std::ranges::equal (clip.v, v.clip.v);
  }
}
