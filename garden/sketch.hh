#pragma once

#include "levels.hh"
#include "plan.hh"

#include <moppe/shared/map_projection.hh>

namespace moppe::garden::panel {
  struct Paper;

  // The library, layout cards and boundary editor all use the same
  // north-up map lens. The editor picks through the lens used to draw.
  struct Sketch {
    game::MapViewTransform view;
    Sketch (ParcelBounds bounds, render::ScreenRect area)
        : view (game::MapViewTransform::north_up (
            bounds.centre (),
            plan_extent (bounds.width (), bounds.depth ()),
            area)) {}

    Vec2 screen (plan_position_t p) const;
    int grid (Paper&) const;
    enum class Style { thumbnail, annotated, guide, group };
    void features (Paper&, const Survey&, const Plan&, Style) const;
  };

  void sketch (Paper&,
               const Survey&,
               const Plan&,
               render::ScreenRect,
               Sketch::Style = Sketch::Style::thumbnail,
               std::span<const Contour> relief = {});
}
