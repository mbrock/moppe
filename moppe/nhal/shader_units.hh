// Specializes moppe::nhal::ShaderQuantityCodec for mp-units quantities,
// quantity points, and Moppe's typed spatial vectors. Include this beside a
// generated shader reflection header to call its pack_* / set_* / make
// helpers directly with mp-units values.
#ifndef MOPPE_NHAL_SHADER_UNITS_HH
#define MOPPE_NHAL_SHADER_UNITS_HH

#include <moppe/gfx/math.hh>
#include <moppe/nhal/reflection.hh>
#include <moppe/quantities.hh>

#include <array>
#include <concepts>
#include <cstddef>
#include <string_view>

namespace moppe::nhal {
  namespace detail {
    template <FixedUnitName Name>
    consteval auto resolve_shader_unit () {
      constexpr std::string_view name = Name.view ();
      if constexpr (name == "one")
        return mp_units::one;
      else if constexpr (name == "metre")
        return mp_units::si::metre;
      else if constexpr (name == "kilometre")
        return mp_units::si::kilo<mp_units::si::metre>;
      else if constexpr (name == "centimetre")
        return mp_units::si::centi<mp_units::si::metre>;
      else if constexpr (name == "millimetre")
        return mp_units::si::milli<mp_units::si::metre>;
      else if constexpr (name == "second")
        return mp_units::si::second;
      else if constexpr (name == "millisecond")
        return mp_units::si::milli<mp_units::si::second>;
      else if constexpr (name == "minute")
        return mp_units::non_si::minute;
      else if constexpr (name == "hour")
        return mp_units::non_si::hour;
      else if constexpr (name == "day")
        return mp_units::non_si::day;
      else if constexpr (name == "julian-year")
        return astronomy::Julian_year;
      else if constexpr (name == "hertz")
        return mp_units::si::hertz;
      else if constexpr (name == "radian")
        return mp_units::si::radian;
      else if constexpr (name == "degree")
        return mp_units::si::degree;
      else if constexpr (name == "steradian")
        return mp_units::si::steradian;
      else if constexpr (name == "percent")
        return mp_units::percent;
      else if constexpr (name == "kilogram")
        return mp_units::si::kilogram;
      else if constexpr (name == "newton")
        return mp_units::si::newton;
      else if constexpr (name == "pascal")
        return mp_units::si::pascal;
      else if constexpr (name == "watt")
        return mp_units::si::watt;
      else if constexpr (name == "pixel")
        return moppe::pixel;
      else if constexpr (name == "display-point")
        return moppe::display_point;
      else
        static_assert (Name.view ().empty () && false,
                       "Unknown shader unit name in ShaderQuantityCodec");
    }

    template <int Exp, typename BaseUnit>
    consteval auto positive_unit_power (BaseUnit base) {
      if constexpr (Exp == 1)
        return base;
      else
        return base * positive_unit_power<Exp - 1> (base);
    }

    template <typename Factor>
    consteval auto resolve_unit_factor () {
      constexpr auto base = resolve_shader_unit<Factor::name> ();
      if constexpr (Factor::denominator == 1) {
        if constexpr (Factor::numerator == 1)
          return base;
        else if constexpr (Factor::numerator > 1)
          return positive_unit_power<Factor::numerator> (base);
        else if constexpr (Factor::numerator == -1)
          return mp_units::one / base;
        else
          return mp_units::one / positive_unit_power<-Factor::numerator> (base);
      } else if constexpr (Factor::numerator > 0) {
        return mp_units::pow<Factor::numerator, Factor::denominator> (base);
      } else {
        return mp_units::one /
               mp_units::pow<-Factor::numerator, Factor::denominator> (base);
      }
    }

    template <typename... Factors>
    consteval auto resolve_unit_expr (UnitExpr<Factors...>) {
      if constexpr (sizeof...(Factors) == 0)
        return mp_units::one;
      else
        return (resolve_unit_factor<Factors> () * ...);
    }

    // Angles carry angular_measure and must not silently decay to plain one.
    template <auto SourceUnit, auto TargetUnit>
    consteval bool shader_unit_compatible () {
      if constexpr (TargetUnit == mp_units::one) {
        return SourceUnit == mp_units::one || SourceUnit == mp_units::percent;
      } else {
        return true;
      }
    }
  }

  // Scalar differences and absolutes: accept mp_units::Quantity (never raw
  // floats and never QuantityPoint).
  template <typename UnitExprT, QuantityCharacter Character>
    requires (Character == QuantityCharacter::difference ||
              Character == QuantityCharacter::absolute)
  struct ShaderQuantityCodec<UnitExprT, Character, 1> {
    static constexpr auto target_unit =
      detail::resolve_unit_expr (UnitExprT {});

    template <mp_units::Quantity Q>
      requires std::floating_point<typename Q::rep> &&
               (detail::shader_unit_compatible<Q::unit, target_unit> ()) &&
               requires (const Q& q) {
                 {
                   q.numerical_value_in (target_unit)
                 } -> std::convertible_to<float>;
               }
    static constexpr float encode (const Q& value) {
      return static_cast<float> (value.numerical_value_in (target_unit));
    }
  };

  // Scalar affine points (e.g. SurfaceElevation): accept QuantityPoint only.
  template <typename UnitExprT>
  struct ShaderQuantityCodec<UnitExprT, QuantityCharacter::point, 1> {
    static constexpr auto target_unit =
      detail::resolve_unit_expr (UnitExprT {});

    template <mp_units::QuantityPoint QP>
      requires std::floating_point<typename QP::rep> &&
               (detail::shader_unit_compatible<QP::unit, target_unit> ()) &&
               requires (const QP& p) {
                 {
                   p.delta_from (QP::point_origin)
                     .numerical_value_in (target_unit)
                 } -> std::convertible_to<float>;
               }
    static constexpr float encode (const QP& value) {
      return static_cast<float> (
        value.delta_from (QP::point_origin).numerical_value_in (target_unit));
    }
  };

  // Vector lanes: accept homogeneous std::array<Q, Lanes>, or Moppe's typed
  // Vec2 / Vec3 quantities (or quantity points for QuantityCharacter::point).
  template <typename UnitExprT, QuantityCharacter Character, std::size_t Lanes>
    requires (Lanes >= 2 && Lanes <= 4)
  struct ShaderQuantityCodec<UnitExprT, Character, Lanes> {
    static constexpr auto target_unit =
      detail::resolve_unit_expr (UnitExprT {});

    template <ShaderScalarFor<UnitExprT, Character> Element>
    static constexpr std::array<float, Lanes>
    encode (const std::array<Element, Lanes>& values) {
      std::array<float, Lanes> out {};
      for (std::size_t i = 0; i < Lanes; ++i)
        out[i] = encode_shader_scalar<UnitExprT, Character> (values[i]);
      return out;
    }

    template <mp_units::Quantity Q>
      requires (Character != QuantityCharacter::point) &&
               ((Lanes == 2 && std::same_as<typename Q::rep, Vec2>) ||
                (Lanes == 3 && std::same_as<typename Q::rep, Vec3>)) &&
               (detail::shader_unit_compatible<Q::unit, target_unit> ()) &&
               requires (const Q& q) { q.numerical_value_in (target_unit); }
    static constexpr std::array<float, Lanes> encode (const Q& value) {
      const auto raw = value.numerical_value_in (target_unit);
      if constexpr (Lanes == 2)
        return { raw[0], raw[1] };
      else
        return { raw[0], raw[1], raw[2] };
    }

    template <mp_units::QuantityPoint QP>
      requires (Character == QuantityCharacter::point) &&
               ((Lanes == 2 && std::same_as<typename QP::rep, Vec2>) ||
                (Lanes == 3 && std::same_as<typename QP::rep, Vec3>)) &&
               (detail::shader_unit_compatible<QP::unit, target_unit> ()) &&
               requires (const QP& p) {
                 p.delta_from (QP::point_origin)
                   .numerical_value_in (target_unit);
               }
    static constexpr std::array<float, Lanes> encode (const QP& value) {
      const auto raw =
        value.delta_from (QP::point_origin).numerical_value_in (target_unit);
      if constexpr (Lanes == 2)
        return { raw[0], raw[1] };
      else
        return { raw[0], raw[1], raw[2] };
    }
  };
}

#endif
