#include <moppe/nhal/shader_units.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/sea_waves.hh>

#include <tests/test.hh>

#if __has_include(<orogeny_incise.hh>)
#include <orogeny_incise.hh>
#include <orogeny_receivers.hh>
#define MOPPE_HAVE_OROGENY_REFLECTION 1
#endif

#include <array>
#include <cmath>
#include <type_traits>

namespace {
  using namespace moppe;
  using namespace moppe::nhal;
  using moppe::terrain::SurfaceElevation;
  using moppe::terrain::surface_elevation_point;

  using MetreExpr = UnitExpr<UnitFactor<"metre", 1>>;
  using KmExpr = UnitExpr<UnitFactor<"kilometre", 1>>;
  using PerMetreExpr = UnitExpr<UnitFactor<"metre", -1>>;
  using PerSecondExpr = UnitExpr<UnitFactor<"second", -1>>;
  using RadianExpr = UnitExpr<UnitFactor<"radian", 1>>;
  using YearExpr = UnitExpr<UnitFactor<"julian-year", 1>>;
  using RateExpr = UnitExpr<UnitFactor<"metre", 1>,
                            UnitFactor<"julian-year", -1>>;
  using AreaExpr = UnitExpr<UnitFactor<"metre", 2>>;
  using OneExpr = UnitExpr<>;

  // Scalars: differences/absolutes accept matching Quantity, reject raw float,
  // wrong dimensions, angles into plain one, and QuantityPoint.
  static_assert (
    ShaderScalarFor<meters_t, MetreExpr, QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<meters_t, KmExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<float, MetreExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<seconds_t, MetreExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<SurfaceElevation, MetreExpr,
                     QuantityCharacter::difference>);

  // Affine points require QuantityPoint and reject plain Quantity or float.
  static_assert (
    ShaderScalarFor<SurfaceElevation, MetreExpr, QuantityCharacter::point>);
  static_assert (
    !ShaderScalarFor<meters_t, MetreExpr, QuantityCharacter::point>);
  static_assert (!ShaderScalarFor<float, MetreExpr, QuantityCharacter::point>);

  // Dimensionless unitless lanes reject raw float and angles.
  static_assert (
    ShaderScalarFor<proportion_t, OneExpr, QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<grade_t, OneExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<float, OneExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<radians_t, OneExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<meters_t, OneExpr, QuantityCharacter::difference>);

  // Angles accept radians and degrees (auto-converted to radians).
  static_assert (
    ShaderScalarFor<radians_t, RadianExpr, QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<degrees_t, RadianExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<proportion_t, RadianExpr, QuantityCharacter::difference>);

  // Compound geological units.
  static_assert (
    ShaderScalarFor<julian_years_t, YearExpr, QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<meters_per_julian_year_t, RateExpr,
                    QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<square_meters_t, AreaExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<meters_t, AreaExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<meters_per_second_t, PerSecondExpr,
                     QuantityCharacter::difference>);

  // Vectors: std::array<Q, N>, Vec2/Vec3 Quantity, and Vec2/Vec3 QuantityPoint.
  static_assert (ShaderVectorFor<std::array<per_metre_t, 2>, PerMetreExpr,
                                 QuantityCharacter::difference, 2>);
  static_assert (!ShaderVectorFor<std::array<meters_t, 2>, PerMetreExpr,
                                  QuantityCharacter::difference, 2>);
  static_assert (ShaderVectorFor<displacement_t, MetreExpr,
                                 QuantityCharacter::difference, 3>);
  static_assert (!ShaderVectorFor<position_t, MetreExpr,
                                  QuantityCharacter::difference, 3>);
  static_assert (
    ShaderVectorFor<position_t, MetreExpr, QuantityCharacter::point, 3>);
  static_assert (
    !ShaderVectorFor<displacement_t, MetreExpr, QuantityCharacter::point, 3>);
  static_assert (ShaderVectorFor<plan_position_t, MetreExpr,
                                 QuantityCharacter::point, 2>);
  static_assert (ShaderVectorFor<plan_displacement_t, MetreExpr,
                                 QuantityCharacter::difference, 2>);

  MOPPE_TEST (shader_quantity_codec_converts_units_and_points) {
    // Metres -> kilometres converts by 1/1000 automatically.
    const meters_t two_and_half_km = 2500.0f * u::m;
    const auto km = encode_shader_scalar<KmExpr, QuantityCharacter::difference> (
      two_and_half_km);
    MOPPE_CHECK (std::abs (km - 2.5f) < 1e-6f);

    // Degrees -> radians converts automatically.
    const degrees_t half_turn = 180.0f * u::deg;
    const auto rad =
      encode_shader_scalar<RadianExpr, QuantityCharacter::difference> (
        half_turn);
    MOPPE_CHECK (std::abs (rad - PI) < 1e-5f);

    // Affine point encodes displacement from its origin.
    const SurfaceElevation ridge = surface_elevation_point (42.5f * u::m);
    const auto elev =
      encode_shader_scalar<MetreExpr, QuantityCharacter::point> (ridge);
    MOPPE_CHECK (elev == 42.5f);

    // Vector point and displacement.
    const position_t origin_point = position (Vec3 (1.0f, 2.0f, 3.0f));
    const auto p =
      encode_shader_vector<MetreExpr, QuantityCharacter::point, 3> (
        origin_point);
    MOPPE_CHECK (p[0] == 1.0f && p[1] == 2.0f && p[2] == 3.0f);

    const plan_displacement_t step = plan_displacement (Vec2 (-4.0f, 5.5f));
    const auto d =
      encode_shader_vector<MetreExpr, QuantityCharacter::difference, 2> (step);
    MOPPE_CHECK (d[0] == -4.0f && d[1] == 5.5f);
  }

#ifdef MOPPE_HAVE_OROGENY_REFLECTION
  using OrogenyParams = shaders::orogeny_incise::Params;
  using OrogenyBudget = shaders::orogeny_receivers::OrogenyBudget;

  static_assert (std::is_trivially_copyable_v<OrogenyParams>);
  static_assert (std::is_trivially_copyable_v<OrogenyBudget>);

  template <typename A, typename B, typename C, typename D>
  concept CanPackModelA = requires (A a, B b, C c, D d) {
    OrogenyParams::pack_model_a (a, b, c, d);
  };
  template <typename E>
  concept CanMakeOrogenyBudget = requires (E e) { OrogenyBudget::make (e, 1u); };

  static_assert (CanPackModelA<julian_years_t, SurfaceElevation,
                               meters_per_julian_year_t, square_meters_t>);
  // Swapping SurfaceElevation for plain meters_t fails at compile time.
  static_assert (!CanPackModelA<julian_years_t, meters_t,
                                meters_per_julian_year_t, square_meters_t>);
  // Raw float fails at compile time.
  static_assert (!CanPackModelA<float, SurfaceElevation,
                                meters_per_julian_year_t, square_meters_t>);
  // Swapping incision rate and area fails at compile time.
  static_assert (!CanPackModelA<julian_years_t, SurfaceElevation,
                                square_meters_t, meters_per_julian_year_t>);

  static_assert (CanMakeOrogenyBudget<meters_t>);
  static_assert (!CanMakeOrogenyBudget<SurfaceElevation>);
  static_assert (!CanMakeOrogenyBudget<float>);

  MOPPE_TEST (generated_orogeny_packers_match_expected_lanes) {
    constexpr auto year = astronomy::Julian_year;
    OrogenyParams p {};
    p.set_spacing (10.0f * u::m, 12.5f * u::m, 500.0f * year, 250.0f * year);
    p.set_model_a (1000.0f * year,
                   surface_elevation_point (-3.0f * u::m),
                   0.002f * u::m / year,
                   400.0f * u::m * u::m);
    p.set_model_b (0.5f * scaling_exponent[one],
                   200.0f * u::m * u::m,
                   0.01f * u::m / year,
                   4.0f * u::m);
    p.set_creep_p (25.0f * u::m * u::m, 0.7f * grade[one],
                   3.0f * scale_factor[one]);

    MOPPE_CHECK (p.spacing[0] == 10.0f && p.spacing[1] == 12.5f &&
                 p.spacing[2] == 500.0f && p.spacing[3] == 250.0f);
    MOPPE_CHECK (p.model_a[0] == 1000.0f && p.model_a[1] == -3.0f &&
                 p.model_a[2] == 0.002f && p.model_a[3] == 400.0f);
    MOPPE_CHECK (p.model_b[0] == 0.5f && p.model_b[1] == 200.0f &&
                 p.model_b[2] == 0.01f && p.model_b[3] == 4.0f);
    MOPPE_CHECK (p.creep_p[0] == 25.0f && p.creep_p[1] == 0.7f &&
                 p.creep_p[2] == 3.0f && p.creep_p[3] == 0.0f);

    const auto b = OrogenyBudget::make (1.25f * u::m, 7u);
    MOPPE_CHECK (b.exported == 1.25f && b.drained == 7u);
  }
#endif
}
