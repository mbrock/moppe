#pragma once

#include "draw.hh"
#include "screen.hh"
#include "text.hh"

namespace moppe::render::ui {
  // HUD ink inherits the layout transform, never the caller's brush.
  class Overlay {
  public:
    explicit Overlay (DrawList&);

  private:
    DrawList::Object m_object;
  };

  // The uncoloured primitives retain the current brush.
  void rectangle (DrawList&, ScreenBounds);
  void border (DrawList&, ScreenBounds, points_t width);
  void
  fade (DrawList&, ScreenBounds, DisplayColor, opacity_t top, opacity_t bottom);
  void rounded (DrawList&, ScreenBounds, points_t radius);
  void disc (DrawList&, points_t x, points_t y, points_t radius);
  void fill_rect (DrawList&, ScreenRect, DisplayColor, opacity_t);
  void fill_rounded_rect (
    DrawList&, ScreenRect, points_t radius, DisplayColor, opacity_t);
  void fill_circle (DrawList&,
                    points_t x,
                    points_t y,
                    points_t radius,
                    DisplayColor,
                    opacity_t);
  void stroke_circle (DrawList&,
                      points_t x,
                      points_t y,
                      points_t radius,
                      DisplayColor,
                      opacity_t,
                      points_t width = 1.f * u::pt);

  TextStyle make_style (points_t,
                        DisplayColor,
                        opacity_t = 1.f * opacity[one],
                        bool tabular = false);
}
