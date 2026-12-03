#include <moppe/terrain/river.hh>
#include <moppe/terrain/sediment_transport.hh>

#include <tests/test.hh>

#include <cmath>

using namespace moppe;
using namespace moppe::terrain;

MOPPE_TEST (visible_river_threshold_is_a_physical_five_metre_channel) {
  const square_meters_t area = visible_river_minimum_area ();
  MOPPE_CHECK_NEAR (
    (area).numerical_value_in (u::m * u::m), 173611.109375f, 0.02f);
  MOPPE_CHECK_NEAR (
    (river_width (area)).numerical_value_in (u::m), 5.0f, 1e-5f);
}

MOPPE_TEST (a_river_carries_its_catchments_spate) {
  const square_meters_t square_kilometre = 1000000.0f * u::m * u::m;
  const auto discharge = [] (square_meters_t area) {
    return river_discharge (area).numerical_value_in (u::m * u::m * u::m /
                                                      u::s);
  };
  MOPPE_CHECK_NEAR (discharge (square_kilometre), 2.5f, 1e-5f);
  MOPPE_CHECK_NEAR (discharge (13.0f * square_kilometre), 32.5f, 1e-4f);
  // A river in regime is as wide as the root of its discharge.
  const float narrow = river_width (square_kilometre).numerical_value_in (u::m);
  const float wide =
    river_width (4.0f * square_kilometre).numerical_value_in (u::m);
  MOPPE_CHECK_NEAR (wide, 2.0f * narrow, 1e-4f);
  MOPPE_CHECK_NEAR (
    narrow / std::sqrt (discharge (square_kilometre)), 7.58947f, 1e-4f);
}

MOPPE_TEST (river_hydraulic_geometry_has_a_motorcycle_scale_hierarchy) {
  const square_meters_t stream = visible_river_minimum_area ();
  const square_meters_t tributary = 1000000.0f * u::m * u::m;
  const square_meters_t trunk = 13000000.0f * u::m * u::m;

  MOPPE_CHECK (river_width (stream) < river_width (tributary));
  MOPPE_CHECK (river_width (tributary) < river_width (trunk));
  MOPPE_CHECK (river_depth (stream) < river_depth (tributary));
  MOPPE_CHECK (river_depth (tributary) < river_depth (trunk));
  // The width keeps growing with the water: nothing holds a trunk to a
  // tributary's size.
  MOPPE_CHECK_NEAR (
    (river_width (trunk)).numerical_value_in (u::m), 43.2666f, 1e-3f);
  MOPPE_CHECK_NEAR (
    (river_depth (trunk)).numerical_value_in (u::m), 2.5f, 0.0f);
  MOPPE_CHECK_NEAR ((alluvial_valley_width (stream)).numerical_value_in (u::m),
                    22.6666679f,
                    1e-4f);
  MOPPE_CHECK_NEAR ((alluvial_valley_width (trunk)).numerical_value_in (u::m),
                    150.2220459f,
                    1e-4f);
}

MOPPE_TEST (large_basin_discharge_tapers_above_storm_cell_scale) {
  const square_meters_t km2 = 1.0e6f * u::m2;
  const cubic_meters_per_second_t at_storm = river_discharge (25.0f * km2);
  const cubic_meters_per_second_t at_50 = river_discharge (50.0f * km2);
  const cubic_meters_per_second_t at_1000 = river_discharge (1000.0f * km2);
  const cubic_meters_per_second_t at_1200 = river_discharge (1200.0f * km2);

  // Continuous at the 25 km^2 storm-cell transition and strictly increasing.
  MOPPE_CHECK_NEAR (
    at_storm.numerical_value_in (u::m * u::m * u::m / u::s), 62.5f, 1e-4f);
  MOPPE_CHECK (at_50 > at_storm);
  MOPPE_CHECK (at_1000 > at_50);
  MOPPE_CHECK (at_1200 > at_1000);
  // A 1,000 km^2 macro-world basin tapers to physical Nordic bankfull
  // discharge (~150-170 m^3/s) rather than 2,500 m^3/s flood discharge.
  MOPPE_CHECK (at_1000 > 120.0f * u::m * u::m * u::m / u::s);
  MOPPE_CHECK (at_1000 < 200.0f * u::m * u::m * u::m / u::s);
}
