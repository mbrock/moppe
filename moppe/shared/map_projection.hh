#pragma once

#include <moppe/render/curves.hh>
#include <moppe/render/screen.hh>

#include <array>
#include <memory>

namespace moppe::game {
  using points_per_metre_t = quantity<display_point / si::metre, float>;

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
    points_per_metre_t right_x {};
    points_per_metre_t right_z {};
    points_per_metre_t down_x {};
    points_per_metre_t down_z {};
    points_per_metre_t scale {};
    render::CurveClip clip {};
    // True when showing the full [0, period) sheet with periodic wrap copies.
    bool whole_world = false;
    opacity_t alpha = 1.0f * opacity[one];

    bool navigator = false;
    meters_t focus {};
    magnitude_t rise {}, run = 1.f * one;
    std::shared_ptr<const MapRelief> relief {};
    meters_t origin_level {};

    // A flat sheet, aligned along its local grid. Fit the full extent
    // inside the display area unless the caller already knows the scale.
    static MapViewTransform north_up (plan_position_t middle,
                                      plan_extent_t span,
                                      render::ScreenRect area,
                                      points_per_metre_t scale = {});

    void tilt (inclination_t from_vertical,
               std::shared_ptr<const MapRelief> patch = {});
    MapPixel project (meters_t dx, meters_t dz) const {
      const auto x = dx * right_x + dz * right_z;
      const auto y = dx * down_x + dz * down_z;
      if (focus <= meters_t {})
        return { screen_cx + x, screen_cy + y };
      return raised (x, y, clearance (dx, dz) * scale);
    }
    MapPixel project (plan_position_t at) const;
    plan_displacement_t
    offset_at (points_t x, points_t y, meters_t height) const;
    plan_position_t pick (points_t x, points_t y) const;
    // Inverse of pick when the place is known and the centre moves.
    void center_on (plan_position_t at, points_t x, points_t y);
    meters_t clearance (meters_t dx, meters_t dz) const;
    meters_t reach () const;
    bool same_projection (const MapViewTransform& other) const;

    bool inside_clip (points_t x, points_t y, points_t inset = {}) const {
      const auto& c = clip.v;
      if (c[3] < 0.f) {
        const points_t dx = x - c[0] * u::pt;
        const points_t dy = y - c[1] * u::pt;
        const points_t radius = c[2] * u::pt;
        return hypot (dx, dy) <= radius - inset;
      }
      const render::ScreenBounds box {
        c[0] * u::pt, c[1] * u::pt, c[2] * u::pt, c[3] * u::pt
      };
      return box.inset (inset).contains (x, y);
    }

    // The corner map's glass is a circle. Its transparent corners and
    // a chart fading away should leave the world underneath clickable.
    bool within_chart (points_t x, points_t y) const {
      return !whole_world && alpha > .15f * opacity[one] &&
             scale > decltype (scale) {} &&
             hypot (x - screen_cx, y - screen_cy) <= .5f * span_x * scale;
    }

  private:
    MapPixel raised (points_t x, points_t y, points_t up) const;
  };
}
