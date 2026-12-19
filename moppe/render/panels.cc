#include "panels.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace moppe::render::ui {
  namespace {
    using u::pt;
    // A unit quadrant shared by buttons, indicators and large dials.
    // Reuse exact axes so adjacent pieces meet even at high magnification.
    constexpr int quarter = 24;
    struct Unit {
      float x, y;
    };

    Unit radial (int i) {
      static const auto circle = [] {
        std::array<Unit, 4 * quarter> table {};
        for (int j = 0; j < quarter; ++j) {
          const auto a = j * (std::numbers::pi_v<float> / (2 * quarter));
          const auto x = std::cos (a), y = std::sin (a);
          table[j] = { x, y };
          table[quarter + j] = { -y, x };
          table[2 * quarter + j] = { -x, -y };
          table[3 * quarter + j] = { y, -x };
        }
        return table;
      }();
      return circle[i % circle.size ()];
    }

    // Vary the number of segments with the radius in display points.
    int stride (points_t radius) {
      if (radius <= 4.f * pt)
        return 8;
      if (radius <= 9.f * pt)
        return 6;
      if (radius <= 20.f * pt)
        return 4;
      if (radius <= 40.f * pt)
        return 3;
      return radius <= 90.f * pt ? 2 : 1;
    }

    void point (DrawList& dl, points_t x, points_t y) {
      dl.vertex (points_value (x), points_value (y));
    }
  }

  void begin_overlay (DrawList& dl) {
    DrawState state;
    state.blend = true;
    state.depth_test = state.depth_write = state.cull = false;
    dl.state (state);
    dl.set_texture (nullptr);
    dl.lit (false);
    dl.fogged (false);
  }

  void end_overlay (DrawList& dl) {
    dl.state (DrawState {});
    dl.set_texture (nullptr);
    dl.lit (true);
    dl.fogged (true);
    dl.color (1.f, 1.f, 1.f, 1.f);
  }

  void rectangle (DrawList& dl, ScreenBounds b) {
    if (b.width () <= points_t {} || b.height () <= points_t {})
      return;
    dl.begin (Prim::Quads);
    point (dl, b.left, b.top);
    point (dl, b.right, b.top);
    point (dl, b.right, b.bottom);
    point (dl, b.left, b.bottom);
    dl.end ();
  }

  void border (DrawList& dl, ScreenBounds outer, points_t width) {
    if (width <= points_t {})
      return;
    if (std::min (outer.width (), outer.height ()) <= width * 2)
      return rectangle (dl, outer);
    // Keep the four strips disjoint for translucent outlines.
    const auto inner = outer.inset (width);
    rectangle (dl, { outer.left, outer.top, outer.right, inner.top });
    rectangle (dl, { outer.left, inner.bottom, outer.right, outer.bottom });
    rectangle (dl, { outer.left, inner.top, inner.left, inner.bottom });
    rectangle (dl, { inner.right, inner.top, outer.right, inner.bottom });
  }

  void fade (DrawList& dl,
             ScreenBounds b,
             DisplayColor c,
             opacity_t top,
             opacity_t bottom) {
    dl.begin (Prim::Quads);
    dl.color (c, top.numerical_value_in (one));
    point (dl, b.left, b.top);
    point (dl, b.right, b.top);
    dl.color (c, bottom.numerical_value_in (one));
    point (dl, b.right, b.bottom);
    point (dl, b.left, b.bottom);
    dl.end ();
  }

  void disc (DrawList& dl, points_t x, points_t y, points_t r) {
    if (r <= points_t {})
      return;
    const auto step = stride (r);
    dl.begin (Prim::TriangleFan);
    point (dl, x, y);
    for (int i = 0; i <= 4 * quarter; i += step) {
      const auto [a, b] = radial (i);
      point (dl, x + a * r, y + b * r);
    }
    dl.end ();
  }

  void rounded (DrawList& dl, ScreenBounds b, points_t radius) {
    const auto r = std::min ({ radius, .5f * b.width (), .5f * b.height () });
    if (r <= .5f * pt)
      return rectangle (dl, b);
    if (b.width () == 2 * r && b.height () == 2 * r)
      return disc (dl, b.x (), b.y (), r);
    const auto step = stride (r);
    dl.begin (Prim::TriangleFan);
    point (dl, b.x (), b.y ());
    for (int j = 0; j < 4; ++j) {
      const auto x = (j == 0 || j == 3) ? b.right - r : b.left + r;
      const auto y = j < 2 ? b.bottom - r : b.top + r;
      for (int k = 0; k <= quarter; k += step) {
        const auto [dx, dy] = radial (j * quarter + k);
        point (dl, x + dx * r, y + dy * r);
      }
    }
    point (dl, b.right, b.bottom - r);
    dl.end ();
  }

  void fill_rect (DrawList& dl, ScreenRect r, DisplayColor c, opacity_t a) {
    dl.color (c, a.numerical_value_in (one));
    rectangle (dl, r.bounds ());
  }

  void fill_rounded_rect (
    DrawList& dl, ScreenRect r, points_t radius, DisplayColor c, opacity_t a) {
    dl.color (c, a.numerical_value_in (one));
    rounded (dl, r.bounds (), radius);
  }

  void fill_circle (DrawList& dl,
                    points_t x,
                    points_t y,
                    points_t r,
                    DisplayColor c,
                    opacity_t a) {
    dl.color (c, a.numerical_value_in (one));
    disc (dl, x, y, r);
  }

  void stroke_circle (DrawList& dl,
                      points_t x,
                      points_t y,
                      points_t r,
                      DisplayColor c,
                      opacity_t a,
                      points_t width) {
    if (r <= points_t {} || width <= points_t {})
      return;
    auto inner = r - width * .5f, outer = r + width * .5f;
    if (inner <= points_t {})
      return fill_circle (dl, x, y, outer, c, a);
    dl.color (c, a.numerical_value_in (one));
    const auto step = stride (outer);
    dl.begin (Prim::TriangleStrip);
    for (int i = 0; i <= 4 * quarter; i += step) {
      const auto [dx, dy] = radial (i);
      point (dl, x + inner * dx, y + inner * dy);
      point (dl, x + outer * dx, y + outer * dy);
    }
    dl.end ();
  }

  TextStyle
  make_style (points_t size, DisplayColor c, opacity_t alpha, bool tabular) {
    TextStyle st;
    st.size = points_value (size);
    st.red = c.red;
    st.green = c.green;
    st.blue = c.blue;
    st.alpha = alpha.numerical_value_in (one);
    st.tabular_figures = tabular;
    return st;
  }
}
