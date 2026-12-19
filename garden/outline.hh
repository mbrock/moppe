#pragma once

#include "parcel.hh"

namespace moppe::garden {
  struct Property {
    Parcel parcel;
    plan_position_t start;
  };

  // Editable in a fixed frame. A gate follows its side as the corners
  // move. Only validated parcels leave the drawing board.
  struct PlotOutline {
    meters_t width, depth;
    std::vector<plan_position_t> corners;
    size_t entrance;
    proportion_t fraction = .5f * proportion[one];
    bool operator== (const PlotOutline&) const = default;

    static PlotOutline
    rectangle (meters_t width, meters_t depth, size_t entrance = 2);
    PlotOutline resized (meters_t w, meters_t d) const;
    Segment edge (size_t i) const;
    static meters_t end_clearance (meters_t length, meters_t opening);
    plan_position_t gate (meters_t opening) const;
    void move_gate (plan_position_t p, meters_t opening);
    void insert (size_t after, plan_position_t p, meters_t opening);
    void remove (size_t i, meters_t opening);
    Property property (Perimeter fence) const;
  };
}
