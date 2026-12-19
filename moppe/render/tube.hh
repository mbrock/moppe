#pragma once

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

#include <cstddef>
#include <optional>

#include <nxt/function-ref.hpp>

namespace moppe::render {
  class DrawList;

  enum class Caps { none, start, end, both };
  struct Tube {
    meters_t start, end;
    int sides;
    Caps caps = Caps::both;
    std::optional<DisplayColor> end_grain;
  };

  // Bars, stems and ferrules. Emit into a triangle batch, using the
  // current colour and material. A separate cap colour is left current.
  void tube (DrawList&, position_t from, position_t to, Tube);
  void
  tube (DrawList&, position_t from, position_t to, meters_t radius, int sides);
  void tube (DrawList&,
             displacement_t from,
             displacement_t to,
             meters_t radius,
             int sides);

  struct Cord {
    meters_t radius;
    int sides;
    std::optional<DisplayColor> stripe;
  };

  // Outside a batch. Sample the centreline exactly once in order, and
  // carry the first rim normal along it so a stripe follows every bend.
  // The number of points is unbounded, the cross section has 3..32 sides.
  void cord (DrawList&,
             Cord,
             std::size_t count,
             nxt::function_ref<displacement_t (std::size_t)> point);
}
