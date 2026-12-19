#pragma once

#include <moppe/gfx/math.hh>

#include <cmath>
#include <concepts>

namespace moppe::spatial {
  // Check each component in the value's own unit. Taking a norm to
  // check finiteness would overflow on large, valid coordinates.
  template <Quantity Q>
    requires (std::same_as<typename Q::rep, Vec3> ||
              std::same_as<typename Q::rep, Vec2>)
  constexpr bool finite (const Q& value) noexcept {
    const auto& v = value.numerical_value_ref_in (Q::unit);
    if constexpr (std::same_as<typename Q::rep, Vec2>)
      return std::isfinite (v.x ()) && std::isfinite (v.z ());
    else
      return std::isfinite (v[0]) && std::isfinite (v[1]) &&
             std::isfinite (v[2]);
  }

  template <QuantityPoint P>
    requires (std::same_as<typename P::rep, Vec3> ||
              std::same_as<typename P::rep, Vec2>)
  constexpr bool finite (const P& point) noexcept {
    return finite (point.quantity_ref_from (P::point_origin));
  }
}
