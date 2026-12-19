#pragma once

#include "outline_editor.hh"
#include "paper.hh"

namespace moppe::garden::panel {
  struct WelcomePage {
    float scale, w, h, x, y;
    WelcomePage (int width, int height)
        : scale (std::min ({ 1.25f, width / 1110.f, height / 690.f })),
          w (width / scale), h (height / scale), x ((w - 1040) / 2),
          y ((h - 646) / 2) {}
  };

  struct DrawingBoard {
    WelcomePage page;
    float zoom;
    Vec2 origin;

    DrawingBoard (WelcomePage frame, const PlotOutline& p)
        : page (frame), zoom (std::min (602.f / meters_value (p.width),
                                        366.f / meters_value (p.depth))),
          origin (frame.x + 352 - zoom * meters_value (p.width) / 2,
                  frame.y + 335 - zoom * meters_value (p.depth) / 2) {}

    Vec2 screen (plan_position_t p) const {
      return origin + plan_value (p) * zoom;
    }
    plan_position_t plot (points_t x, points_t y) const {
      return plan_position (
        (Vec2 (points_value (x), points_value (y)) * (1.f / page.scale) -
         origin) *
        (1.f / zoom));
    }
    meters_t radius () const {
      return 13.f / zoom * u::m;
    }
  };

  void entry (Paper&,
              float x,
              float y,
              float width,
              std::string_view title,
              std::string_view value,
              bool active,
              bool replace,
              Action,
              int argument);
  void draw_outline (Paper&, WelcomePage, const OutlineEditor&);
}
