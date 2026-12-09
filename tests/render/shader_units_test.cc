#include <moppe/nhal/shader_units.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/sea_waves.hh>

#include <tests/test.hh>

#if __has_include(<orogeny_incise.hh>)
#include <orogeny_ice_step.hh>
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
  using moppe::terrain::surface_elevation_point;
  using moppe::terrain::SurfaceElevation;

  using MetreExpr = UnitExpr<UnitFactor<"metre", 1>>;
  using KmExpr = UnitExpr<UnitFactor<"kilometre", 1>>;
  using PerMetreExpr = UnitExpr<UnitFactor<"metre", -1>>;
  using PerSecondExpr = UnitExpr<UnitFactor<"second", -1>>;
  using RadianExpr = UnitExpr<UnitFactor<"radian", 1>>;
  using YearExpr = UnitExpr<UnitFactor<"julian-year", 1>>;
  using PerYearExpr = UnitExpr<UnitFactor<"julian-year", -1>>;
  using RateExpr =
    UnitExpr<UnitFactor<"metre", 1>, UnitFactor<"julian-year", -1>>;
  using DiffusivityExpr =
    UnitExpr<UnitFactor<"julian-year", -1>, UnitFactor<"metre", 2>>;
  using SpeedExpr = UnitExpr<UnitFactor<"metre", 1>, UnitFactor<"second", -1>>;
  using AreaExpr = UnitExpr<UnitFactor<"metre", 2>>;
  using PixelExpr = UnitExpr<UnitFactor<"pixel", 1>>;
  using DisplayPointExpr = UnitExpr<UnitFactor<"display-point", 1>>;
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
  static_assert (!ShaderScalarFor<SurfaceElevation,
                                  MetreExpr,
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

  // Compound geological and kinematic units.
  static_assert (
    ShaderScalarFor<julian_years_t, YearExpr, QuantityCharacter::difference>);
  static_assert (ShaderScalarFor<meters_per_julian_year_t,
                                 RateExpr,
                                 QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<square_meters_t, AreaExpr, QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<speed_t, SpeedExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<meters_t, AreaExpr, QuantityCharacter::difference>);
  static_assert (!ShaderScalarFor<meters_per_second_t,
                                  PerSecondExpr,
                                  QuantityCharacter::difference>);

  // Raster pixels, display points, and world metres never cross.
  static_assert (
    ShaderScalarFor<pixels_t, PixelExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<pixels_t, MetreExpr, QuantityCharacter::difference>);
  static_assert (!ShaderScalarFor<pixels_t,
                                  DisplayPointExpr,
                                  QuantityCharacter::difference>);
  static_assert (
    ShaderScalarFor<points_t, DisplayPointExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<points_t, PixelExpr, QuantityCharacter::difference>);
  static_assert (
    !ShaderScalarFor<meters_t, PixelExpr, QuantityCharacter::difference>);

  // Vectors: std::array<Q, N>, Vec2/Vec3 Quantity, and Vec2/Vec3 QuantityPoint.
  static_assert (ShaderVectorFor<std::array<per_metre_t, 2>,
                                 PerMetreExpr,
                                 QuantityCharacter::difference,
                                 2>);
  static_assert (!ShaderVectorFor<std::array<meters_t, 2>,
                                  PerMetreExpr,
                                  QuantityCharacter::difference,
                                  2>);
  static_assert (ShaderVectorFor<displacement_t,
                                 MetreExpr,
                                 QuantityCharacter::difference,
                                 3>);
  static_assert (
    !ShaderVectorFor<position_t, MetreExpr, QuantityCharacter::difference, 3>);
  static_assert (
    ShaderVectorFor<position_t, MetreExpr, QuantityCharacter::point, 3>);
  static_assert (
    !ShaderVectorFor<displacement_t, MetreExpr, QuantityCharacter::point, 3>);
  static_assert (
    ShaderVectorFor<plan_position_t, MetreExpr, QuantityCharacter::point, 2>);
  static_assert (ShaderVectorFor<plan_displacement_t,
                                 MetreExpr,
                                 QuantityCharacter::difference,
                                 2>);
  static_assert (ShaderVectorFor<plan_extent_t,
                                 MetreExpr,
                                 QuantityCharacter::difference,
                                 2>);
  static_assert (
    ShaderVectorFor<velocity_t, SpeedExpr, QuantityCharacter::difference, 3>);
  static_assert (!ShaderVectorFor<displacement_t,
                                  SpeedExpr,
                                  QuantityCharacter::difference,
                                  3>);

  MOPPE_TEST (shader_quantity_codec_converts_units_and_points) {
    // Metres -> kilometres converts by 1/1000 automatically.
    const meters_t two_and_half_km = 2500.0f * u::m;
    const auto km =
      encode_shader_scalar<KmExpr, QuantityCharacter::difference> (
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

    // Raster pixels, display points, plan extents, and 3D velocities.
    const auto px =
      encode_shader_scalar<PixelExpr, QuantityCharacter::difference> (18.0f *
                                                                      u::px);
    const auto pt =
      encode_shader_scalar<DisplayPointExpr, QuantityCharacter::difference> (
        12.5f * u::pt);
    const auto extent =
      encode_shader_vector<MetreExpr, QuantityCharacter::difference, 2> (
        plan_extent (10000.0f * u::m, 8000.0f * u::m));
    const auto vel =
      encode_shader_vector<SpeedExpr, QuantityCharacter::difference, 3> (
        velocity (Vec3 (1.5f, -9.0f, 2.25f)));
    MOPPE_CHECK (px == 18.0f && pt == 12.5f);
    MOPPE_CHECK (extent[0] == 10000.0f && extent[1] == 8000.0f);
    MOPPE_CHECK (vel[0] == 1.5f && vel[1] == -9.0f && vel[2] == 2.25f);
  }

#ifdef MOPPE_HAVE_OROGENY_REFLECTION
  using OrogenyParams = shaders::orogeny_incise::Params;
  using OrogenyLith = shaders::orogeny_incise::Lith;
  using OrogenyIce = shaders::orogeny_ice_step::Ice;
  using OrogenyBudget = shaders::orogeny_receivers::OrogenyBudget;

  static_assert (std::is_trivially_copyable_v<OrogenyParams>);
  static_assert (std::is_trivially_copyable_v<OrogenyLith>);
  static_assert (std::is_trivially_copyable_v<OrogenyIce>);
  static_assert (std::is_trivially_copyable_v<OrogenyBudget>);

  template <typename A, typename B, typename C, typename D>
  concept CanPackModelA =
    requires (A a, B b, C c, D d) { OrogenyParams::pack_model_a (a, b, c, d); };
  template <typename A, typename B, typename C, typename D>
  concept CanPackIceClim =
    requires (A a, B b, C c, D d) { OrogenyIce::pack_ice_clim (a, b, c, d); };
  template <typename A, typename B>
  concept CanPackIceFlow =
    requires (A a, B b) { OrogenyIce::pack_ice_flow (a, b); };
  template <typename A, typename B>
  concept CanPackFold0 =
    requires (A a, B b) { OrogenyLith::pack_fold_0 (0.0f, 0.0f, a, b); };
  template <typename E>
  concept CanMakeOrogenyBudget =
    requires (E e) { OrogenyBudget::make (e, 1u); };

  static_assert (CanPackModelA<julian_years_t,
                               SurfaceElevation,
                               meters_per_julian_year_t,
                               square_meters_t>);
  // Swapping SurfaceElevation for plain meters_t fails at compile time.
  static_assert (!CanPackModelA<julian_years_t,
                                meters_t,
                                meters_per_julian_year_t,
                                square_meters_t>);
  // Raw float fails at compile time.
  static_assert (!CanPackModelA<float,
                                SurfaceElevation,
                                meters_per_julian_year_t,
                                square_meters_t>);
  // Swapping incision rate and area fails at compile time.
  static_assert (!CanPackModelA<julian_years_t,
                                SurfaceElevation,
                                square_meters_t,
                                meters_per_julian_year_t>);

  // Lithology and 2D SIA glaciation packers enforce exact units & character.
  using PerYearQuantity = decltype (1.0f / astronomy::Julian_year);
  using IceDiffusivityQuantity =
    decltype (1.0f * u::m * u::m / astronomy::Julian_year);
  static_assert (CanPackIceClim<SurfaceElevation,
                                SurfaceElevation,
                                meters_t,
                                PerYearQuantity>);
  static_assert (
    !CanPackIceClim<meters_t, SurfaceElevation, meters_t, PerYearQuantity>);
  static_assert (!CanPackIceClim<SurfaceElevation,
                                 SurfaceElevation,
                                 meters_t,
                                 julian_years_t>);
  static_assert (CanPackIceFlow<julian_years_t, IceDiffusivityQuantity>);
  static_assert (!CanPackIceFlow<julian_years_t, square_meters_t>);
  static_assert (CanPackFold0<meters_t, radians_t>);
  static_assert (CanPackFold0<meters_t, degrees_t>);
  static_assert (!CanPackFold0<radians_t, meters_t>);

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
    p.set_creep_p (
      25.0f * u::m * u::m, 0.7f * grade[one], 3.0f * scale_factor[one]);

    MOPPE_CHECK (p.spacing[0] == 10.0f && p.spacing[1] == 12.5f &&
                 p.spacing[2] == 500.0f && p.spacing[3] == 250.0f);
    MOPPE_CHECK (p.model_a[0] == 1000.0f && p.model_a[1] == -3.0f &&
                 p.model_a[2] == 0.002f && p.model_a[3] == 400.0f);
    MOPPE_CHECK (p.model_b[0] == 0.5f && p.model_b[1] == 200.0f &&
                 p.model_b[2] == 0.01f && p.model_b[3] == 4.0f);
    MOPPE_CHECK (p.creep_p[0] == 25.0f && p.creep_p[1] == 0.7f &&
                 p.creep_p[2] == 3.0f && p.creep_p[3] == 0.0f);

    OrogenyLith lith {};
    lith.set_lith_a (1.0f,
                     surface_elevation_point (100.0f * u::m),
                     50.0f * u::m,
                     80.0f * u::m);
    lith.set_lith_b (40.0f * u::m,
                     0.1f * proportion[one],
                     0.2f * proportion[one],
                     0.3f * proportion[one]);
    lith.set_lith_c (0.4f * proportion[one],
                     0.5f * proportion[one],
                     12.0f * u::m,
                     18.0f * u::m);
    lith.fold_0 =
      OrogenyLith::pack_fold_0 (0.01f, -0.02f, 5.0f * u::m, 180.0f * u::deg);
    MOPPE_CHECK (lith.lith_a[1] == 100.0f && lith.lith_a[2] == 50.0f &&
                 lith.lith_a[3] == 80.0f && lith.lith_b[0] == 40.0f &&
                 lith.lith_c[2] == 12.0f && lith.lith_c[3] == 18.0f);
    MOPPE_CHECK (lith.fold_0[2] == 5.0f &&
                 std::abs (lith.fold_0[3] - PI) < 1e-5f);

    OrogenyIce ice {};
    ice.set_ice_grid (
      20.0f * u::m, 20.0f * u::m, 1000.0f * u::m, 1000.0f * u::m);
    ice.set_ice_clim (surface_elevation_point (0.0f * u::m),
                      surface_elevation_point (650.0f * u::m),
                      300.0f * u::m,
                      0.004f / year);
    ice.set_ice_flow (0.5f * year, 5.0e4f * u::m * u::m / year, 1.0f, 2.0f);
    ice.set_ice_erode (0.001f * u::m / year,
                       250.0f * year,
                       0.35f * proportion[one],
                       120.0f * year);
    ice.set_ice_misc (25.0f * u::m, 1.5f * u::m / year, 0.2f * u::m / year);
    MOPPE_CHECK (ice.ice_clim[1] == 650.0f && ice.ice_clim[3] == 0.004f);
    MOPPE_CHECK (ice.ice_flow[0] == 0.5f && ice.ice_flow[1] == 5.0e4f);
    MOPPE_CHECK (ice.ice_erode[2] == 0.35f && ice.ice_misc[0] == 25.0f);

    const auto b = OrogenyBudget::make (1.25f * u::m, 7u);
    MOPPE_CHECK (b.exported == 1.25f && b.drained == 7u);
  }
#endif
}
