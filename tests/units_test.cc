#include <moppe/gfx/math.hh>
#include <moppe/spatial/finite.hh>

#include <tests/test.hh>

#include <limits>

#include <mp-units/systems/si.h>

namespace {
  using namespace mp_units;
  using namespace mp_units::si::unit_symbols;

  template <class T>
  concept addable = requires (T a) { a + a; };

  MOPPE_TEST (mp_units_is_available_to_project_targets) {
    const auto distance = 125 * m;
    const auto duration = 5 * s;
    const auto speed = distance / duration;

    MOPPE_CHECK (speed == 25 * m / s);
  }

  MOPPE_TEST (spatial_finiteness_preserves_units_and_checks_every_axis) {
    using namespace moppe;
    constexpr auto inf = std::numeric_limits<float>::infinity ();
    constexpr auto nan = std::numeric_limits<float>::quiet_NaN ();
    constexpr auto big = std::numeric_limits<float>::max ();
    MOPPE_CHECK (spatial::finite (position (Vec3 (big, big, big))));
    MOPPE_CHECK (spatial::finite (plan_position (big, -big)));
    MOPPE_CHECK (!spatial::finite (plan_position (nan, 0)));
    MOPPE_CHECK (!spatial::finite (plan_displacement (Vec2 (1, -inf))));
    MOPPE_CHECK (!spatial::finite (position (Vec3 (inf, 1, 0))));
    MOPPE_CHECK (!spatial::finite (velocity (Vec3 (1, nan, 0))));
    MOPPE_CHECK (!spatial::finite (displacement (Vec3 (1, 0, -inf))));
  }

  // Vec3 is mp-units' built-in Cartesian representation: indexed
  // access gives it tensor order 1, norm() supplies the magnitude, and
  // scalar algebra makes it scalable, so vector-character quantities
  // can carry it (unit outside, numerical vector inside).
  static_assert (RepresentationOf<moppe::Vec3, quantity_tensor_order::vector>);

#ifdef __APPLE__
  static_assert (sizeof (moppe::Vec3) == sizeof (simd_float3));
  static_assert (alignof (moppe::Vec3) == alignof (simd_float3));
  static_assert (std::is_trivially_copyable_v<moppe::Vec3>);
#endif

  // A position is a point: two do not add, though a position vector moves
  // one, and their difference is a position vector.
  static_assert (QuantityPointOf<moppe::position_t, isq::position_vector>);
  static_assert (!addable<moppe::position_t>);
  static_assert (
    QuantityOf<decltype (moppe::position_t {} - moppe::position_t {}),
               isq::position_vector>);
  static_assert (QuantityOf<moppe::velocity_t, isq::velocity>);
  static_assert (QuantityOf<moppe::acceleration_t, isq::acceleration>);
  static_assert (QuantityOf<moppe::force_t, isq::force>);

  MOPPE_TEST (vector3d_is_a_vector_quantity_representation) {
    const quantity displacement = moppe::Vec3 (3, 4, 0) * isq::displacement[m];

    // The magnitude of a vector quantity is a scalar quantity.
    MOPPE_CHECK (displacement.magnitude () == 5 * m);

    // Unit conversions apply to every component.
    const quantity displacement_km =
      moppe::Vec3 (0.003f, 0.004f, 0) * isq::displacement[km];
    MOPPE_CHECK ((displacement_km.in (m) == displacement));

    // Deriving velocity from displacement keeps the vector character
    // and combines dimensions.
    const quantity velocity = displacement / (2 * isq::duration[s]);
    MOPPE_CHECK (velocity.magnitude () == 2.5f * m / s);

    // Products from moppe::dot and moppe::cross combine references.
    const quantity area = moppe::dot (displacement, displacement);
    MOPPE_CHECK (area == 25 * m * m);

    const quantity torque_arm =
      moppe::cross (moppe::Vec3 (1, 0, 0) * isq::displacement[m],
                    moppe::Vec3 (0, 1, 0) * isq::displacement[m]);
    MOPPE_CHECK (torque_arm.numerical_value_in (m * m) ==
                 moppe::Vec3 (0, 0, 1));
  }

#ifdef __APPLE__
  MOPPE_TEST (vector3d_uses_apple_simd_storage_and_remains_mutable) {
    moppe::Vec3 value (3, 0, 4);
    value[1] = 12;
    value[0] += 2;

    MOPPE_CHECK (value == moppe::Vec3 (5, 12, 4));
    MOPPE_CHECK (moppe::length2 (value) == 185);
    MOPPE_CHECK (moppe::dot (value, moppe::Vec3 (1, 0, 0)) == 5);
    MOPPE_CHECK (moppe::cross (moppe::Vec3 (1, 0, 0), moppe::Vec3 (0, 1, 0)) ==
                 moppe::Vec3 (0, 0, 1));
  }
#endif
}
