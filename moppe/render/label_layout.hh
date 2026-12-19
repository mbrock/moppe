#pragma once

#include <moppe/render/screen.hh>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace moppe::render {
  // Keep an unbroken rim of paper around every word. Occupancy uses
  // display points including the halo, independent of the scene scale.
  struct LabelLayout {
    using Box = ScreenBounds;
    Box bounds;
    std::vector<Box> occupied;

    void reset (Box area) {
      occupied.clear ();
      bounds = area;
    }

    bool contains (const Box& box) const {
      return bounds.contains (box);
    }

    bool clear (const Box& box, points_t gap = {}) const {
      return contains (box) &&
             std::ranges::none_of (
               occupied, [&] (const Box& b) { return box.overlaps (b, gap); });
    }

    // Try the same eight short offsets in a fixed order on every
    // sheet. A name without a clear seat stays available on hover.
    // Never send a word across a valley on a long leader line.
    std::optional<Box> beside (points_t x,
                               points_t y,
                               points_t radius,
                               points_t w,
                               points_t h,
                               bool left = false) const {
      for (const auto& [dx, dy] :
           std::array<std::pair<int, int>, 8> { { { 1, 0 },
                                                  { -1, 0 },
                                                  { 1, -1 },
                                                  { -1, -1 },
                                                  { 1, 1 },
                                                  { -1, 1 },
                                                  { 0, -1 },
                                                  { 0, 1 } } }) {
        const auto l = x - .5f * w + (left ? -dx : dx) * (radius + .5f * w);
        const auto t = y - .5f * h + dy * (radius + .5f * h);
        const Box candidate { l, t, l + w, t + h };
        if (clear (candidate))
          return candidate;
      }
      return {};
    }
  };

}
