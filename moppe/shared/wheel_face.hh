#pragma once

#include <moppe/color.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/action_wheel.hh>

namespace moppe::shared {
  using render::OutlineContour;
  using render::OutlinePoint;
  // Builds closed outlines from lines and circular arcs.  Every curve
  // starts exactly where the last ended, and the closing curve is
  // snapped onto the first point, so Slug's closed-contour invariant
  // holds without trusting trigonometry to round-trip.
  //
  // The outlines here and below are glyph outlines (render::
  // OutlinePoint, Slug's boundary of floats) in the shape's own unit,
  // which place_shape's scale maps to points; their angles are typed.
  class Pen {
  public:
    explicit Pen (OutlinePoint start) : m_start (start), m_at (start) {}

    void line (OutlinePoint to) {
      m_contour.push_back (render::outline_line (m_at, to));
      m_at = to;
    }

    // A circular arc about (cx, cy) from the current point, whose angle
    // is `from`, through `sweep`.  Quadratic segments of at most 30
    // degrees stay within 0.06% of the radius.
    void
    arc (float cx, float cy, float radius, radians_t from, radians_t sweep) {
      const int segments = std::max (
        1, (int)std::ceil (std::fabs (radians_value (sweep)) / (PI / 6.0f)));
      const radians_t step = sweep / segments;
      const float reach = radius / libm::cos (0.5f * step);
      for (int i = 0; i < segments; ++i) {
        const radians_t mid = from + (i + 0.5f) * step;
        const radians_t end = from + (i + 1) * step;
        const OutlinePoint control { cx + reach * libm::cos (mid),
                                     cy + reach * libm::sin (mid) };
        const OutlinePoint to { cx + radius * libm::cos (end),
                                cy + radius * libm::sin (end) };
        m_contour.push_back ({ m_at, control, to });
        m_at = to;
      }
    }

    void bend (OutlinePoint via, OutlinePoint to) {
      m_contour.push_back ({ m_at, via, to });
      m_at = to;
    }

    OutlineContour close () {
      const float gap = std::hypot (m_at.x - m_start.x, m_at.y - m_start.y);
      if (gap > 1e-4f || m_contour.empty ()) {
        line (m_start);
      } else {
        render::OutlineCurve& last = m_contour.back ();
        if (last.p2.x == last.p3.x && last.p2.y == last.p3.y)
          last.p2 = m_start;
        last.p3 = m_start;
      }
      return std::move (m_contour);
    }

  private:
    OutlinePoint m_start;
    OutlinePoint m_at;
    OutlineContour m_contour;
  };
  OutlineContour
  rounded_rect (float width, float height, float corner, bool clockwise);
  enum class Icon {
    steering,
    timepiece,
    map,
    phone,
    mail,
    basket,
    coin,
    camera,
    pause,
    chair,
    pack,
    inspect,
    approach,
    controls,
    back,
    ladder,
    door,
    log
  };
  std::vector<OutlineContour> outline (Icon);

  void place_shape (const render::GlyphSetPtr&,
                    render::TextList&,
                    const render::SlugGlyph&,
                    points_t x,
                    points_t y,
                    points_t scale,
                    radians_t tilt,
                    DisplayColor,
                    opacity_t,
                    points_t softness = {});
  void menu_label (const render::Font&,
                   render::TextList&,
                   points_t x,
                   points_t y,
                   std::string_view,
                   points_t size,
                   points_t limit,
                   DisplayColor,
                   magnitude_t tracking = {},
                   render::TextAlign align = render::TextAlign::Center);

  struct WheelFace {
    const ActionWheel& wheel;
    const ActionWheel::Layout& layout;
    const render::Font& font;
    const render::GlyphSetPtr& shapes;
    render::TextList& text;
    bool menu = false;
    void wedge (int index,
                const render::SlugGlyph&,
                std::string_view label,
                points_t size,
                radians_t tilt = {},
                std::optional<DisplayColor> colour = {}) const;
    void centre (std::string_view, points_t size, points_t width) const;
  };
}
