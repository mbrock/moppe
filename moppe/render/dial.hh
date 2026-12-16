#ifndef MOPPE_RENDER_DIAL_HH
#define MOPPE_RENDER_DIAL_HH

#include <moppe/gfx/math.hh>

#include <cmath>
#include <utility>

namespace moppe::render {
  // Perspective projection of a tilted circle into interface points.
  // The text inlays and the shader use this same surface. Local angles
  // are counterclockwise, screen y runs downwards.
  struct Dial {
    points_t x, y, radius;
    proportion_t ratio, taper, boss;
    radians_t selected;
    int divisions;
    proportion_t lift;

    std::pair<points_t, points_t> project (radians_t angle,
                                           points_t distance) const {
      const auto dx = distance * std::cos (radians_value (angle));
      const auto dy = distance * std::sin (radians_value (angle));
      const auto depth =
        1.f + taper.numerical_value_in (one) * scalar_value (dy / radius);
      return { x + dx / depth,
               y - dy * ratio.numerical_value_in (one) / depth };
    }

    std::pair<points_t, points_t> unproject (points_t px, points_t py) const {
      const auto k = ratio.numerical_value_in (one);
      const auto depth = std::max (.3f,
                                   k + taper.numerical_value_in (one) *
                                         scalar_value ((py - y) / radius));
      return { (px - x) * k / depth, (y - py) / depth };
    }
  };
}

#endif
