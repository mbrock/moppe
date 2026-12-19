#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::spatial {
  // A local X,Z plane measured in metres. Bearings are clockwise from
  // grid east towards grid south. Cache the axes once for a scan.
  struct PlanFrame {
    plan_position_t at;
    plan_direction_t across;
    bool operator== (const PlanFrame&) const = default;

    static PlanFrame rotated (plan_position_t centre, degrees_t bearing) {
      // Exact axes let two pieces share a grid edge at any quarter
      // turn. A tiny residual cosine otherwise causes a false overlap.
      using u::deg;
      if (abs (bearing) > 180.f * deg)
        bearing =
          std::remainder (bearing.numerical_value_in (deg), 360.f) * deg;
      if (bearing == degrees_t {})
        return { centre, plan_unit_direction ({ 1, 0 }) };
      if (bearing == 90.f * deg)
        return { centre, plan_unit_direction ({ 0, 1 }) };
      if (bearing == -90.f * deg)
        return { centre, plan_unit_direction ({ 0, -1 }) };
      if (abs (bearing) == 180.f * deg)
        return { centre, plan_unit_direction ({ -1, 0 }) };
      auto a = radians_in (radians_t (bearing));
      return { centre, plan_unit_direction ({ std::cos (a), std::sin (a) }) };
    }

    plan_direction_t forward () const {
      const auto& d = plan_value (across);
      return plan_unit_direction ({ -d.z (), d.x () });
    }

    plan_position_t world (meters_t x, meters_t z) const {
      return at + along (across, x) + along (forward (), z);
    }

    // A caller on a torus can supply the shortest displacement.
    plan_displacement_t local_offset (plan_displacement_t delta) const {
      const auto& d = plan_value (across);
      return plan_displacement (x_of (delta) * d.x () + z_of (delta) * d.z (),
                                z_of (delta) * d.x () - x_of (delta) * d.z ());
    }

    plan_displacement_t local (plan_position_t p) const {
      return local_offset (p - at);
    }
  };

  struct Footprint {
    PlanFrame frame;
    meters_t width, depth;
    bool operator== (const Footprint&) const = default;

    Footprint expanded (meters_t margin) const {
      return { frame, width + 2 * margin, depth + 2 * margin };
    }

    std::array<plan_position_t, 4> corners () const {
      auto x = width / 2, z = depth / 2;
      return { frame.world (-x, -z),
               frame.world (x, -z),
               frame.world (x, z),
               frame.world (-x, z) };
    }

    bool contains (plan_position_t p) const {
      auto d = frame.local (p);
      return abs (x_of (d)) <= width / 2 && abs (z_of (d)) <= depth / 2;
    }

    square_meters_t distance_squared (plan_position_t p) const {
      auto d = frame.local (p);
      auto x = std::max (meters_t {}, abs (x_of (d)) - width / 2);
      auto z = std::max (meters_t {}, abs (z_of (d)) - depth / 2);
      return x * x + z * z;
    }

    // Separating axes of the two rectangles. A shared edge is allowed.
    bool overlaps (const Footprint& other) const {
      return !separated (other) && !other.separated (*this);
    }

    bool crosses (plan_position_t a, plan_position_t b) const {
      auto p = frame.local (a), q = frame.local (b);
      auto x = x_of (p), z = z_of (p), u = x_of (q), v = z_of (q);
      auto rx = width / 2, rz = depth / 2;
      if (std::max (x, u) <= -rx || std::min (x, u) >= rx ||
          std::max (z, v) <= -rz || std::min (z, v) >= rz)
        return false;
      return abs (x * v - z * u) <= rx * abs (v - z) + rz * abs (u - x);
    }

  private:
    bool separated (const Footprint& other) const {
      auto d = frame.local (other.frame.at);
      const auto& way = plan_value (other.frame.across);
      const auto c = std::abs (dot (plan_value (frame.across), way));
      const auto s = std::abs (dot (plan_value (frame.forward ()), way));
      return 2 * abs (x_of (d)) >= width + other.width * c + other.depth * s ||
             2 * abs (z_of (d)) >= depth + other.width * s + other.depth * c;
    }
  };
}
