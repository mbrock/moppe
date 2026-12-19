#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>

namespace moppe::render {
  // Label layout works on edges, including zero-width leaders.
  struct ScreenBounds {
    points_t left {}, top {}, right {}, bottom {};

    points_t width () const {
      return right - left;
    }
    points_t height () const {
      return bottom - top;
    }
    points_t x () const {
      return .5f * (left + right);
    }
    points_t y () const {
      return .5f * (top + bottom);
    }
    ScreenBounds translated (points_t dx, points_t dy) const {
      return { left + dx, top + dy, right + dx, bottom + dy };
    }
    ScreenBounds inset (points_t d) const {
      return { left + d, top + d, right - d, bottom - d };
    }
    bool contains (points_t x, points_t y) const {
      return right > left && bottom > top && x >= left && x <= right &&
             y >= top && y <= bottom;
    }
    bool contains (const ScreenBounds& box) const {
      return box.left >= left && box.top >= top && box.right <= right &&
             box.bottom <= bottom;
    }
    bool overlaps (const ScreenBounds& other, points_t gap = {}) const {
      return left < other.right + gap && other.left < right + gap &&
             top < other.bottom + gap && other.top < bottom + gap;
    }
    static ScreenBounds around (points_t x, points_t y, points_t half) {
      return { x - half, y - half, x + half, y + half };
    }
  };

  // Logical display points, independent of drawable scale. Standalone
  // controls include their border. In a grid the next cell owns it.
  struct ScreenRect {
    points_t x {}, y {}, w {}, h {};

    ScreenBounds bounds () const {
      return { x, y, x + w, y + h };
    }
    bool contains (points_t px, points_t py) const noexcept {
      return px >= x && px <= x + w && py >= y && py <= y + h;
    }

    bool contains_half_open (points_t px, points_t py) const noexcept {
      return px >= x && px < x + w && py >= y && py < y + h;
    }

    bool overlaps (const ScreenRect& other, points_t gap = {}) const {
      return bounds ().overlaps (other.bounds (), gap);
    }

    proportion_t horizontal_fraction (points_t px) const {
      if (w <= points_t {})
        return {};
      return std::clamp (scalar_value ((px - x) / w), 0.f, 1.f) *
             proportion[one];
    }
  };
}
