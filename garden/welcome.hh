#pragma once

#include "outline_editor.hh"
#include "paper.hh"
#include "sketch.hh"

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
    Sketch drawing;

    DrawingBoard (WelcomePage frame, const PlotOutline& p)
        : page (frame),
          drawing ({ plan_position (0, 0), plan_position (p.width, p.depth) },
                   { (frame.x + 51) * u::pt,
                     (frame.y + 152) * u::pt,
                     602.f * u::pt,
                     366.f * u::pt }) {}

    Vec2 screen (plan_position_t p) const {
      return drawing.screen (p);
    }
    plan_position_t plot (points_t x, points_t y) const {
      return drawing.view.pick (x / page.scale, y / page.scale);
    }
    meters_t radius () const {
      return 13.f * u::pt / drawing.view.scale;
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
  void draw_outline (Paper&, WelcomePage, const Library&);
}
