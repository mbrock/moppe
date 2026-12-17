#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::render {
  // Twice the area seen down each axis. A single frontal silhouette
  // disappears edge on. Match all three, including the view from above.
  using ProjectedArea = std::array<square_meters_t, 3>;

  inline ProjectedArea
  spray_area (const position_t& a, const position_t& b, const position_t& c) {
    const auto n =
      cross (displacement_value (b - a), displacement_value (c - a));
    constexpr auto unit = u::m * u::m;
    return { std::abs (n[0]) * unit,
             std::abs (n[1]) * unit,
             std::abs (n[2]) * unit };
  }

  // Reconnect tips of the original spray. Their positions, flex, colour
  // and normals stay attached to the same branches through the handoff.
  // Stop when squared error falls below this share of the initial error.
  template <std::size_t wings, class Point>
  void fold_spray (std::span<const std::uint32_t> tips,
                   Point point,
                   ProjectedArea target,
                   std::vector<std::uint32_t>& out,
                   proportion_t tolerance = 0.12f * proportion[one]) {
    const auto area = [&] (std::size_t i, std::size_t j, std::size_t k) {
      return spray_area (point (tips[i]), point (tips[j]), point (tips[k]));
    };
    const auto squared = [] (const ProjectedArea& a) {
      return a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
    };
    const auto remaining = [&] (const ProjectedArea& a) {
      return ProjectedArea { target[0] - a[0],
                             target[1] - a[1],
                             target[2] - a[2] };
    };
    const auto limit = squared (target) * tolerance.numerical_value_in (one);
    const auto end = tips.size ();
    using Wing = std::array<std::size_t, 3>;
    std::array<Wing, wings> used {};
    for (std::size_t pass = 0; pass < wings; ++pass) {
      auto error = squared (target);
      if (error <= limit)
        break;
      Wing best { end, end, end };
      for (std::size_t i = 0; i + 2 < end; ++i) {
        for (auto j = i + 1; j + 1 < end; ++j) {
          for (auto k = j + 1; k < end; ++k) {
            const auto score = squared (remaining (area (i, j, k)));
            if (score < error &&
                std::find (used.begin (),
                           used.begin () + pass,
                           Wing { i, j, k }) == used.begin () + pass) {
              error = score;
              best = { i, j, k };
            }
          }
        }
      }
      if (best[0] == end)
        break;
      used[pass] = best;
      const auto [i, j, k] = best;
      out.insert (out.end (), { tips[i], tips[j], tips[k] });
      target = remaining (area (i, j, k));
    }
  }
}
