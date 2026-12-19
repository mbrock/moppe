#include "outline.hh"

#include <moppe/spatial/footprint.hh>

#include <algorithm>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    using u::m;

    // Always leave the opening on one side when drawing a new plot.
    // Measured parcels can have openings that span several segments.
    plan_position_t on_side (Segment side, meters_t offset, meters_t gap) {
      auto delta = side.b - side.a;
      auto len = length (delta);
      if (len < .001f * m)
        return side.a;
      auto end = PlotOutline::end_clearance (len, gap);
      auto t = std::clamp (offset, end, len - end);
      return side.a + delta * scalar_value (t / len);
    }

    // Work in a frame across the entrance. The first intersection
    // inward bounds the accessible depth here, even for an L shape.
    plan_position_t start_inside (const Parcel& parcel, Segment side) {
      auto direction = direction_of (side.b - side.a);
      spatial::PlanFrame f { parcel.gate (), direction };
      if (!parcel.contains (f.world ({}, .001f * m)))
        f.across = -direction;
      auto span = 300.f * m;
      for (auto [a, b] : parcel.edges ()) {
        auto p = f.local (a), q = f.local (b);
        if ((x_of (p) > meters_t {}) == (x_of (q) > meters_t {}))
          continue;
        auto t = scalar_value (x_of (p) / (x_of (p) - x_of (q)));
        auto d = z_of (p) + (z_of (q) - z_of (p)) * t;
        if (d > .001f * m)
          span = std::min (d, span);
      }
      const auto step = std::clamp (span / 4, .55f * m, 3.f * m);
      for (auto distance : { step, span / 2, step / 2, .5f * m }) {
        if (distance >= span)
          continue;
        auto at = f.world ({}, distance);
        if (parcel.contains (at) &&
            std::ranges::none_of (parcel.edges (), [&] (Segment s) {
              return s.touches (at, .43f * m);
            }))
          return at;
      }
      throw std::invalid_argument (
        "Move the entrance where there is room to walk in.");
    }
  }

  PlotOutline PlotOutline::rectangle (meters_t w, meters_t d, size_t side) {
    return { w,
             d,
             { plan_position (0, 0),
               plan_position (w, {}),
               plan_position (w, d),
               plan_position ({}, d) },
             side };
  }

  PlotOutline PlotOutline::resized (meters_t w, meters_t d) const {
    auto copy = *this;
    copy.width = w;
    copy.depth = d;
    for (auto& v : copy.corners)
      v = plan_position (
        x_of (v) == width ? w : x_of (v) * scalar_value (w / width),
        z_of (v) == depth ? d : z_of (v) * scalar_value (d / depth));
    return copy;
  }

  Segment PlotOutline::edge (size_t i) const {
    return { corners.at (i), corners.at ((i + 1) % corners.size ()) };
  }

  meters_t PlotOutline::end_clearance (meters_t len, meters_t gap) {
    return std::min (len / 2, std::max (.25f * m, gap / 2));
  }

  plan_position_t PlotOutline::gate (meters_t opening) const {
    const auto side = edge (entrance);
    auto at = length (side.b - side.a) * fraction.numerical_value_in (one);
    return on_side (side, at, opening);
  }

  void PlotOutline::move_gate (plan_position_t p, meters_t opening) {
    auto best = 1000.f * m;
    for (size_t i = 0; i < corners.size (); ++i) {
      const auto side = edge (i);
      const auto len = length (side.b - side.a);
      if (len < std::max (opening, .05f * m))
        continue;
      auto at = on_side (side, length (side.closest (p) - side.a), opening);
      if (auto d = length (at - p); d < best) {
        best = d;
        entrance = i;
        fraction = scalar_value (length (at - side.a) / len) * proportion[one];
      }
    }
  }

  void PlotOutline::insert (size_t after, plan_position_t p, meters_t gap) {
    auto old = gate (gap);
    corners.insert (corners.begin () + after + 1, p);
    if (entrance == after)
      move_gate (old, gap);
    else if (entrance > after)
      ++entrance;
  }

  void PlotOutline::remove (size_t i, meters_t gap) {
    if (corners.size () <= 3)
      throw std::invalid_argument ("Keep at least three corners.");
    auto old = gate (gap);
    const bool removed = entrance == i || (entrance + 1) % corners.size () == i;
    corners.erase (corners.begin () + i);
    if (entrance > i || entrance == corners.size ())
      --entrance;
    if (removed)
      move_gate (old, gap);
  }

  Property PlotOutline::property (Perimeter fence) const {
    const auto side = edge (entrance);
    if (length (side.b - side.a) < fence.opening)
      throw std::invalid_argument ("Choose a longer side or a narrower gate.");
    Parcel parcel (corners, gate (fence.opening), fence);
    parcel.validate ();
    auto start = start_inside (parcel, side);
    return { std::move (parcel), start };
  }
}
