#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>

namespace moppe::render {
  // Logical display points, independent of drawable scale. Standalone
  // controls include their border. In a grid the next cell owns it.
  struct ScreenRect {
    points_t x {}, y {}, w {}, h {};

    bool contains (points_t px, points_t py) const noexcept {
      return px >= x && px <= x + w && py >= y && py <= y + h;
    }

    bool contains_half_open (points_t px, points_t py) const noexcept {
      return px >= x && px < x + w && py >= y && py < y + h;
    }

    bool overlaps (const ScreenRect& other, points_t gap = {}) const {
      return x < other.x + other.w + gap && other.x < x + w + gap &&
             y < other.y + other.h + gap && other.y < y + h + gap;
    }

    proportion_t horizontal_fraction (points_t px) const {
      if (w <= points_t {})
        return {};
      return std::clamp (scalar_value ((px - x) / w), 0.f, 1.f) *
             proportion[one];
    }
  };
}
