#include <moppe/game/ground_marks.hh>

#include <cmath>

namespace moppe::game::pointing_detail {
  std::optional<ProjectedRing> project_ring (const Lens& lens,
                                             position_t at,
                                             displacement_t a,
                                             displacement_t b) {
    const auto centre = lens.project (at);
    if (!centre)
      return {};
    const auto forward = direction_value (lens.ahead);
    const auto v = position_value (at) - position_value (lens.camera.position);
    const auto z = dot (v, forward);
    const auto u = displacement_value (a) / z;
    const auto w = displacement_value (b) / z;
    const auto kx = dot (u, forward), ky = dot (w, forward);
    const auto d = 1.f - kx * kx - ky * ky;
    // Near the eye the rim can cross the camera plane and stop being
    // an ellipse. Never emit a screen-sized flare there.
    if (!(d > .05f) || lens.focal <= points_t {})
      return {};

    // In focal lengths the projected offset is M q / (1 + k.q).
    // Complete the square to get centre -M k / d and the squared
    // axis lengths as eigenvalues of (M M' + (M k)(M k)' / d) / d.
    const auto [cx, cy] = *centre;
    const auto x = scalar_value ((cx - lens.cx) / lens.focal);
    const auto y = scalar_value ((cy - lens.cy) / lens.focal);
    const auto right = direction_value (lens.right);
    const auto up = direction_value (lens.up);
    const auto ax = dot (u, right) - x * kx;
    const auto ay = -dot (u, up) - y * kx;
    const auto bx = dot (w, right) - x * ky;
    const auto by = -dot (w, up) - y * ky;
    const auto tx = ax * kx + bx * ky;
    const auto ty = ay * kx + by * ky;
    const auto xx = ax * ax + bx * bx + tx * tx / d;
    const auto yy = ay * ay + by * by + ty * ty / d;
    const auto xy = ax * ay + bx * by + tx * ty / d;
    const auto diff = std::hypot (xx - yy, 2.f * xy);
    const auto major = std::sqrt ((xx + yy + diff) * .5f / d);
    if (!(major > 0.f && major < 1.f))
      return {};
    // The determinant preserves the short axis at grazing angles.
    const auto minor =
      std::abs (ax * by - ay * bx) / (d * std::sqrt (d) * major);
    if (!(minor > 0.f))
      return {};
    return ProjectedRing { cx - lens.focal * (tx / d),
                           cy - lens.focal * (ty / d),
                           lens.focal * major,
                           lens.focal * minor,
                           (.5f * std::atan2 (2.f * xy, xx - yy)) * u::rad };
  }
}
