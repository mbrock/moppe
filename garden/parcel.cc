#include "parcel.hh"

#include <algorithm>
#include <stdexcept>

namespace moppe::garden {
  plan_position_t Segment::closest (plan_position_t p) const {
    const auto d = b - a, rel = p - a;
    const auto len = length (d);
    if (len < .0001f * u::m)
      return a;
    const auto t =
      (x_of (d) * x_of (rel) + z_of (d) * z_of (rel)) / (len * len);
    return a + d * std::clamp (scalar_value (t), 0.f, 1.f);
  }

  bool Segment::touches (plan_position_t p, meters_t radius) const {
    return length (p - closest (p)) < radius;
  }

  void ParcelBounds::include (plan_position_t p) {
    lo = plan_position (std::min (x_of (lo), x_of (p)),
                        std::min (z_of (lo), z_of (p)));
    hi = plan_position (std::max (x_of (hi), x_of (p)),
                        std::max (z_of (hi), z_of (p)));
  }

  Parcel::Parcel (std::vector<plan_position_t> corners,
                  plan_position_t gate,
                  Perimeter fence)
      : m_corners (std::move (corners)), m_gate (gate), m_fence (fence) {
    if (empty ())
      return;

    // Project the measured pivot onto the nearest side. Measure the gap
    // along the outline so it can span a corner or the closing edge.
    meters_t perimeter {}, centre {};
    auto best = 1.65f * u::m;
    auto prev = m_corners.back ();
    m_bounds = { prev, prev };
    for (auto v : m_corners) {
      m_bounds.include (v);
      const auto near = m_edges.emplace_back (prev, v).closest (gate);
      if (auto d = length (near - gate); d < best) {
        best = d;
        centre = perimeter + length (near - prev);
      }
      perimeter += length (v - prev);
      prev = v;
    }
    if (fence.height == meters_t {})
      return;
    if (fence.opening >= perimeter)
      throw std::invalid_argument ("Gate opening exceeds the perimeter");
    if (best >= 1.65f * u::m) {
      m_boundary = m_edges;
      return;
    }
    const auto half = fence.opening / 2;
    meters_t start {};
    for (auto [a, b] : m_edges) {
      const auto len = length (b - a);
      for (auto pivot : { centre - perimeter, centre }) {
        const auto first = std::max (pivot + half - start, meters_t {});
        const auto last = std::min (pivot + perimeter - half - start, len);
        if (last - first < .001f * u::m)
          continue;
        auto at = [&] (meters_t distance) {
          return a + (b - a) * scalar_value (distance / len);
        };
        m_boundary.emplace_back (at (first), at (last));
      }
      start += len;
    }
  }

  ParcelBounds Parcel::bounds () const {
    if (empty ())
      throw std::invalid_argument ("Missing parcel outline");
    return m_bounds;
  }

  square_meters_t Parcel::area () const {
    if (m_corners.size () < 3)
      return {};
    // Subtract a local origin first to keep small outlying plots accurate.
    const auto origin = m_corners.front ();
    auto a = m_corners.back () - origin;
    square_meters_t twice {};
    for (auto v : m_corners) {
      auto b = v - origin;
      twice += x_of (a) * z_of (b) - z_of (a) * x_of (b);
      a = b;
    }
    return abs (twice) / 2;
  }

  // An outline must be simple. In particular a bow tie does not
  // describe a consistent inside for area, paths and placement.
  void Parcel::validate (meters_t gate_tolerance) const {
    using u::m;
    auto& p = corners ();
    auto n = p.size ();
    if (n < 3 || n > 256)
      throw std::runtime_error ("Use 3 to 256 corners in the outline");
    auto box = bounds ();
    if (box.width () > 200 * m || box.depth () > 200 * m)
      throw std::runtime_error ("Plot exceeds 200 m in width or depth");
    auto cross = [] (auto a, auto b) {
      return x_of (a) * z_of (b) - z_of (a) * x_of (b);
    };
    for (size_t i = 0; i < n; ++i) {
      auto a = p[i], b = p[(i + 1) % n];
      if (length (b - a) < .05f * m)
        throw std::runtime_error ("Repeated or very close plot corners");
      for (size_t j = 0; j < n; ++j) {
        auto c = p[j], d = p[(j + 1) % n];
        if (j != i && j != (i + 1) % n &&
            Segment { a, b }.touches (c, .001f * m))
          throw std::runtime_error ("Overlapping plot edges");
        if (j <= i + 1 || (j + 1) % n == i)
          continue;
        auto opposite = [&] (auto x, auto y, auto u, auto v) {
          auto f = cross (y - x, u - x), g = cross (y - x, v - x);
          return (f > square_meters_t {} && g < square_meters_t {}) ||
                 (f < square_meters_t {} && g > square_meters_t {});
        };
        if (opposite (a, b, c, d) && opposite (c, d, a, b))
          throw std::runtime_error ("Crossed plot edges");
      }
    }
    if (area () < 4 * u::m2)
      throw std::runtime_error ("Plot must cover at least 4 square metres");
    for (auto edge : edges ())
      if (edge.touches (gate (), gate_tolerance))
        return;
    throw std::runtime_error ("Put the gate on the plot boundary");
  }

  bool Parcel::contains (plan_position_t at) const {
    if (empty () || x_of (at) < x_of (m_bounds.lo) ||
        x_of (at) > x_of (m_bounds.hi) || z_of (at) < z_of (m_bounds.lo) ||
        z_of (at) > z_of (m_bounds.hi))
      return false;
    bool inside = false;
    auto b = plan_value (m_corners.back ());
    auto p = plan_value (at);
    for (auto q : m_corners) {
      auto a = plan_value (q);
      if ((a.z () > p.z ()) != (b.z () > p.z ()) &&
          p.x () <
            a.x () + (p.z () - a.z ()) * (b.x () - a.x ()) / (b.z () - a.z ()))
        inside = !inside;
      b = a;
    }
    return inside;
  }
}
