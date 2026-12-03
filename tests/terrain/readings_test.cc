#include <moppe/terrain/readings.hh>

#include <tests/test.hh>

#include <array>

using namespace moppe;
using namespace moppe::terrain;

MOPPE_TEST (height_range_is_a_materialized_terrain_reading) {
  const std::array heights { 0.5f, -2.0f, 7.0f, 1.5f };
  const ElevationMap terrain =
    make_elevation_map (TerrainDomain (2, 2), heights);
  const HeightRange range = measure_height_range (terrain);

  MOPPE_CHECK_NEAR (range.minimum, -2.0f, 0.0f);
  MOPPE_CHECK_NEAR (range.maximum, 7.0f, 0.0f);
  const SurfaceElevation elevation =
    spatial::get<surface_elevation> (terrain).front ();
  static_assert (mp_units::QuantityPoint<decltype (elevation)>);
  MOPPE_CHECK_NEAR (surface_elevation_value (elevation), 0.5f, 0.0f);
}

MOPPE_TEST (elevation_map_rejects_mismatched_samples) {
  const std::array heights { 0.0f, 1.0f, 2.0f };
  bool threw = false;
  try {
    (void)make_elevation_map (TerrainDomain (2, 2), heights);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  MOPPE_CHECK (threw);
}

MOPPE_TEST (climatic_relief_anchors_high_massifs_while_preserving_hills) {
  const SurfaceElevation sea = surface_elevation_point (50.0f * u::m);
  const TerrainDomain grid (100, 100, 100.0f * u::m, 100.0f * u::m);
  // Compact 10 km hill profile: p93 ~ 150 m, p99 ~ 190 m, max ~ 304 m above
  // sea.
  std::vector<SurfaceElevation> hills (grid.size (), sea + 110.0f * u::m);
  for (std::size_t i = 0; i < grid.size (); ++i) {
    if (i >= 9980)
      hills[i] = sea + 304.0f * u::m;
    else if (i >= 9880)
      hills[i] = sea + 190.0f * u::m;
    else if (i >= 9200)
      hills[i] = sea + 150.0f * u::m;
  }
  const meters_t hill_relief =
    terrain::detail::measure_climatic_relief (grid, hills, sea);
  MOPPE_CHECK_NEAR (meters_value (hill_relief), 150.0f / 0.68f, 0.5f);

  // Macro 40 km profile: broad lowland plain (p93 ~ 250 m above sea) with a
  // 1,600 m massif occupying the top few percent (p99 ~ 1,226 m above sea).
  std::vector<SurfaceElevation> massif (grid.size (), sea + 80.0f * u::m);
  for (std::size_t i = 0; i < grid.size (); ++i) {
    if (i >= 9980)
      massif[i] = sea + 1564.0f * u::m;
    else if (i >= 9850)
      massif[i] = sea + 1226.0f * u::m;
    else if (i >= 9200)
      massif[i] = sea + 250.0f * u::m;
  }
  const meters_t massif_relief =
    terrain::detail::measure_climatic_relief (grid, massif, sea);
  // Snowline (~0.70 * relief) lands around 815 m above sea rather than ~350 m.
  MOPPE_CHECK (massif_relief > 1100.0f * u::m);
  MOPPE_CHECK (massif_relief < 1300.0f * u::m);
}
