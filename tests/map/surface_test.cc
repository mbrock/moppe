#include <moppe/gfx/signal.hh>
#include <moppe/map/surface.hh>
#include <moppe/renderer/world/field_texture.hh>
#include <moppe/terrain/lithology.hh>

#include <moppe/game/river_stones.hh>
#include <moppe/game/surface_presentation.hh>
#include <moppe/render/texture_pixels.hh>
#include <moppe/spatial/bundle_operations.hh>

#include <tests/recording_renderer.hh>
#include <tests/surface_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <stdexcept>
#include <type_traits>

namespace {
  // The 0..1 readings derive from moppe::proportion, so each widens to a
  // proportion_t without a cast while remaining distinct from its siblings.
  // mp-units enforces no bound on a plain quantity: non_negative is consulted
  // only when building a quantity_point origin, so the range itself is still
  // the computing code's responsibility.
  static_assert (
    std::convertible_to<moppe::map::TreeHabitat, moppe::proportion_t>);
  static_assert (
    std::convertible_to<moppe::map::ForestCover, moppe::proportion_t>);
  static_assert (
    std::convertible_to<moppe::terrain::SurfaceMoisture, moppe::proportion_t>);
  static_assert (
    !std::convertible_to<moppe::map::TreeHabitat, moppe::map::ForestCover>);

  float elevation_value (const moppe::map::SurfaceElevation& elevation) {
    return elevation.delta_from_zero ().numerical_value_in (moppe::u::m);
  }

  moppe::Vec3 normal_value (const moppe::map::SurfaceNormal& normal) {
    return normal.numerical_value_in (mp_units::one);
  }

  void check_surface_vector (const moppe::Vec3& actual,
                             const moppe::Vec3& expected,
                             float tolerance = 1e-6f) {
    MOPPE_CHECK_NEAR (actual[0], expected[0], tolerance);
    MOPPE_CHECK_NEAR (actual[1], expected[1], tolerance);
    MOPPE_CHECK_NEAR (actual[2], expected[2], tolerance);
  }

}

MOPPE_TEST (surface_sections_materialize_typed_height_and_normal_columns) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (4, 4, spatial_extent_in_metres (Vec3 (40, 0, 40))));
  for (int row = 0; row < static_cast<int> (surface.domain ().height ()); ++row)
    for (int column = 0; column < static_cast<int> (surface.domain ().width ());
         ++column)
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (column), static_cast<std::size_t> (row) }]) =
        moppe::terrain::surface_elevation_point (
          (0.05f *
           static_cast<float> (
             row * static_cast<int> (surface.domain ().width ()) + column)) *
          20.0f * mp_units::si::metre);
  map::rebuild_geometry (surface);

  const auto& geometry = surface;
  static_assert (spatial::FiniteDomain<terrain::TerrainDomain>);
  static_assert (
    spatial::InterpolationDomain<terrain::TerrainDomain, position_t>);
  static_assert (mp_units::QuantityPointOf<
                 decltype (spatial::sample<terrain::surface_elevation> (
                   surface, position (Vec3 ()))),
                 map::surface_elevation>);
  static_assert (
    mp_units::QuantityOf<decltype (spatial::sample<terrain::terrain_normal> (
                           surface, position (Vec3 ()))),
                         terrain::terrain_normal>);
  static_assert (
    mp_units::QuantityOf<decltype (spatial::sample<map::snow_support> (
                           surface, position (Vec3 ()))),
                         map::snow_support>);

  const terrain::TerrainIndex index { 2, 1 };
  const auto elevation =
    spatial::get<terrain::surface_elevation> (geometry[index]);
  const auto normal = spatial::get<terrain::terrain_normal> (geometry[index]);
  const auto snow_support = spatial::get<map::snow_support> (geometry[index]);
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (elevation),
    terrain::surface_elevation_value (
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (2), static_cast<std::size_t> (1) }])),
    1e-6f);
  check_surface_vector (
    normal_value (normal),
    spatial::get<terrain::terrain_normal> (surface[{ 2, 1 }])
      .numerical_value_in (one));
  MOPPE_CHECK (snow_support >= 0.0f * map::snow_support[one]);
  MOPPE_CHECK (snow_support <= 1.0f * map::snow_support[one]);
}

MOPPE_TEST (snow_support_reads_a_broader_slope_than_the_lighting_normal) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (9, 9, spatial_extent_in_metres (Vec3 (90, 0, 90))));
  for (int row = 0; row < static_cast<int> (surface.domain ().height ()); ++row)
    for (int column = 0; column < static_cast<int> (surface.domain ().width ());
         ++column)
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (column), static_cast<std::size_t> (row) }]) =
        moppe::terrain::surface_elevation_point ((column < 4 ? 0.2f : 0.8f) *
                                                 80.0f * mp_units::si::metre);
  map::rebuild_geometry (surface);

  const float detailed_up =
    spatial::get<terrain::terrain_normal> (surface[{ 4, 4 }])
      .numerical_value_in (one)[1];
  const float supported_up =
    spatial::sample<map::snow_support> (surface, position (Vec3 (40, 0, 40)))
      .numerical_value_in (one);
  // Column 8 borders the low side across the wrap; probe the flat
  // interior instead.
  const float flat_up =
    spatial::sample<map::snow_support> (surface, position (Vec3 (60, 0, 40)))
      .numerical_value_in (one);
  MOPPE_CHECK (supported_up > detailed_up + 0.05f);
  MOPPE_CHECK (flat_up > 0.99f);
}

MOPPE_TEST (home_base_is_a_distinct_materialized_surface_site) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (3, 3, spatial_extent_in_metres (Vec3 (30, 0, 30))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.2f) * 10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  const std::array influence { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                               0.0f, 0.0f, 0.0f, 0.0f };
  const std::array trail {
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f
  };
  const map::SurfaceReadings use = test::complete_readings (
    surface,
    { .use = test::trail_use_map (surface.domain (), trail, influence) });
  MOPPE_CHECK (spatial::sample<map::home_base_influence> (
                 use, position (Vec3 (10, 0, 10))) ==
               1.0f * map::home_base_influence[one]);
  MOPPE_CHECK (spatial::get<map::home_base_influence> (use)[0] ==
               0.0f * map::home_base_influence[one]);
}

MOPPE_TEST (trail_influence_is_a_materialized_surface_mask) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (3, 3, spatial_extent_in_metres (Vec3 (30, 0, 30))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.2f) * 10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  const std::array influence { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                               0.0f, 0.0f, 0.0f, 0.0f };
  const std::array home {
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f
  };
  const map::SurfaceReadings use = test::complete_readings (
    surface,
    { .use = test::trail_use_map (surface.domain (), influence, home) });
  MOPPE_CHECK (
    spatial::sample<map::trail_influence> (use, position (Vec3 (10, 0, 10))) ==
    1.0f * map::trail_influence[one]);
  MOPPE_CHECK_NEAR (
    spatial::sample<map::trail_influence> (use, position (Vec3 (5, 0, 10)))
      .numerical_value_in (one),
    0.5f,
    1e-6f);
}

MOPPE_TEST (tree_habitat_is_a_materialized_surface_reading) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (5, 5, spatial_extent_in_metres (Vec3 (50, 0, 50))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.40f) * 200.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  std::vector<float> moisture (25, 0.48f);
  const position_t center = position (Vec3 (20, 0, 20));
  const map::SurfaceReadings drained = test::complete_readings (
    surface, { .moisture = test::moisture_map (surface.domain (), moisture) });
  MOPPE_CHECK (spatial::sample<map::tree_habitat> (drained, center) >
               0.8f * map::tree_habitat[one]);

  std::fill (moisture.begin (), moisture.end (), 1.0f);
  const map::SurfaceReadings sodden = test::complete_readings (
    surface, { .moisture = test::moisture_map (surface.domain (), moisture) });
  MOPPE_CHECK (spatial::sample<map::tree_habitat> (sodden, center) <
               0.4f * map::tree_habitat[one]);
}

MOPPE_TEST (forest_cover_is_patchy_deterministic_and_respects_clearings) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.42f) * 180.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  const terrain::TerrainDomain& domain = surface.domain ();
  const map::TreeHabitatMap habitat =
    map::analyze_tree_habitat (surface,
                               test::uniform_moisture (domain, 0.48f),
                               50.0f * u::m,
                               160.0f * u::m);
  const terrain::TrailUseMap untravelled =
    test::uniform_use (domain, 0.0f, 0.0f);

  const map::ForestCoverMap covered = map::analyze_forest_cover (
    habitat, untravelled, test::closed_spruce (domain), 0x12345678U);
  const auto& first = spatial::get<map::forest_cover> (covered);
  std::vector<float> values;
  values.reserve (first.size ());
  for (const map::ForestCover value : first)
    values.push_back (value.numerical_value_in (one));
  MOPPE_CHECK (*std::ranges::max_element (values) > 0.65f);
  MOPPE_CHECK (*std::ranges::min_element (values) < 0.05f);

  const map::ForestCoverMap again = map::analyze_forest_cover (
    habitat, untravelled, test::closed_spruce (domain), 0x12345678U);
  const auto& repeated = spatial::get<map::forest_cover> (again);
  for (std::size_t offset = 0; offset < values.size (); ++offset)
    MOPPE_CHECK_NEAR (
      values[offset], repeated[offset].numerical_value_in (one), 1e-7f);

  const map::ForestCoverMap settled =
    map::analyze_forest_cover (habitat,
                               test::uniform_use (domain, 0.0f, 1.0f),
                               test::closed_spruce (domain),
                               0x12345678U);
  const auto& cleared = spatial::get<map::forest_cover> (settled);
  MOPPE_CHECK (std::ranges::all_of (cleared, [] (map::ForestCover value) {
    return value == 0.0f * map::forest_cover[one];
  }));
}

MOPPE_TEST (surface_reconstruction_matches_authoritative_geometry) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (5, 5, spatial_extent_in_metres (Vec3 (50, 0, 50))));
  for (int row = 0; row < static_cast<int> (surface.domain ().height ()); ++row)
    for (int column = 0; column < static_cast<int> (surface.domain ().width ());
         ++column)
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (column), static_cast<std::size_t> (row) }]) =
        moppe::terrain::surface_elevation_point (
          (0.03f * column * column + 0.02f * row) * 30.0f *
          mp_units::si::metre);
  map::rebuild_geometry (surface);

  // Reconstruction is the domain's own bilinear stencil. State the expected
  // rule here independently, over the authoritative lattice.
  const Vec3 spacing =
    Vec3 (surface.domain ().spacing_x ().numerical_value_in (u::m),
          1.0f,
          surface.domain ().spacing_z ().numerical_value_in (u::m));
  const auto expected_height = [&] (float x, float z) {
    const float gx = x / spacing[0];
    const float gz = z / spacing[2];
    const int x0 = static_cast<int> (std::floor (gx));
    const int z0 = static_cast<int> (std::floor (gz));
    const auto corner = [&] (int column, int row) {
      return elevation_value (spatial::get<terrain::surface_elevation> (
        surface[terrain::TerrainIndex {
          static_cast<std::size_t> (terrain::wrap_index (
            column, static_cast<int> (surface.domain ().width ()))),
          static_cast<std::size_t> (terrain::wrap_index (
            row, static_cast<int> (surface.domain ().height ()))) }]));
    };
    const float tx = gx - x0;
    const float tz = gz - z0;
    return std::lerp (
      std::lerp (corner (x0, z0), corner (x0 + 1, z0), tx),
      std::lerp (corner (x0, z0 + 1), corner (x0 + 1, z0 + 1), tx),
      tz);
  };

  const std::array points { Vec3 (0, 0, 0),
                            Vec3 (4.25f, 0, 7.75f),
                            Vec3 (16.4f, 0, 21.8f),
                            Vec3 (29.9f, 0, 29.9f) };
  for (const Vec3& point : points) {
    const position_t p = position (point);
    MOPPE_CHECK_NEAR (
      elevation_value (
        spatial::sample<terrain::surface_elevation> (surface, p)),
      expected_height (point[0], point[2]),
      1e-5f);
    // The plain-metre reconstructions are the same sample, unwrapped.
    MOPPE_CHECK_NEAR (
      elevation_value (
        spatial::sample<terrain::surface_elevation> (surface, p)),
      terrain::surface_elevation_value (
        spatial::sample<terrain::surface_elevation> (
          surface, moppe::position (Vec3 (point[0], 0.0f, point[2])))),
      1e-6f);
    check_surface_vector (
      normal_value (spatial::sample<terrain::terrain_normal> (surface, p)),
      spatial::sample<terrain::terrain_normal> (
        surface, moppe::position (Vec3 (point[0], 0.0f, point[2])))
        .numerical_value_in (mp_units::one),
      1e-6f);
  }
}

MOPPE_TEST (surface_reconstruction_wraps_the_torus) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (5, 5, spatial_extent_in_metres (Vec3 (40, 0, 40))));
  for (int row = 0; row < static_cast<int> (surface.domain ().height ()); ++row)
    for (int column = 0; column < static_cast<int> (surface.domain ().width ());
         ++column)
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (column), static_cast<std::size_t> (row) }]) =
        moppe::terrain::surface_elevation_point (
          (0.04f * static_cast<float> (row + 2 * column)) * 20.0f *
          mp_units::si::metre);
  map::rebuild_geometry (surface);

  // Sampling one period apart reads the same surface.
  const Vec3 period =
    Vec3 ((surface.domain ().period_x ()).numerical_value_in (moppe::u::m),
          0.0f,
          (surface.domain ().period_z ()).numerical_value_in (moppe::u::m));
  for (const Vec3& point : { Vec3 (3.25f, 0, 7.5f), Vec3 (39.25f, 0, 37.5f) }) {
    const position_t p = position (point);
    const position_t wrapped =
      position (point + Vec3 (period[0], 0.0f, period[2]));
    MOPPE_CHECK_NEAR (
      elevation_value (
        spatial::sample<terrain::surface_elevation> (surface, p)),
      elevation_value (
        spatial::sample<terrain::surface_elevation> (surface, wrapped)),
      1e-5f);
    MOPPE_CHECK_NEAR (
      elevation_value (
        spatial::sample<terrain::surface_elevation> (surface, p)),
      terrain::surface_elevation_value (
        spatial::sample<terrain::surface_elevation> (
          surface, moppe::position (Vec3 (point[0], 0.0f, point[2])))),
      1e-5f);
  }
}

MOPPE_TEST (surface_geometry_is_authoritative_without_a_refresh_barrier) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (3, 3, spatial_extent_in_metres (Vec3 (30, 0, 30))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.2f) * 10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  const position_t p = position (Vec3 (5, 0, 5));
  const float before =
    elevation_value (spatial::sample<terrain::surface_elevation> (surface, p));

  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.7f) * 10.0f * mp_units::si::metre));
  MOPPE_CHECK (
    before !=
    elevation_value (spatial::sample<terrain::surface_elevation> (surface, p)));
  MOPPE_CHECK_NEAR (
    elevation_value (spatial::sample<terrain::surface_elevation> (surface, p)),
    7.0f,
    1e-6f);
}

MOPPE_TEST (surface_presentation_is_the_numeric_bridge_for_typed_sections) {
  using namespace moppe;
  static_assert (render::bytes_per_pixel (render::PixelFormat::rgba8unorm) ==
                 4);
  static_assert (render::bytes_per_pixel (render::PixelFormat::rg8snorm) == 2);
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (3, 3, spatial_extent_in_metres (Vec3 (30, 0, 30))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.2f) * 10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  std::vector<float> trail (9, 0.0f);
  std::vector<float> home (9, 0.0f);
  std::vector<float> moisture (9, 0.4f);
  std::vector<float> shore (9, render::terrain_shore_band_metres);
  trail[4] = 0.75f;
  home[4] = 0.25f;
  shore[4] = 2.5f;
  shore[0] = 3.0f;
  const map::SurfaceReadings readings = test::complete_readings (
    surface,
    { .moisture = test::moisture_map (surface.domain (), moisture),
      .waterline = test::waterline_map (surface.domain (), shore),
      .use = test::trail_use_map (surface.domain (), trail, home) });

  // One corner lies under water; its shore distance arrives negative.
  terrain::WaterSheets water = test::dry_water (surface);
  spatial::get<terrain::surface_elevation> (water)[0] =
    moppe::terrain::surface_elevation_point (3.0f * mp_units::si::metre);

  test::RecordingRenderer renderer;
  game::upload_surface_readings (renderer, surface, readings, water);
  MOPPE_CHECK (renderer.moisture.size () == surface.domain ().size ());
  MOPPE_CHECK (renderer.erosion.size () == surface.domain ().size ());
  MOPPE_CHECK (renderer.deposition.size () == surface.domain ().size ());
  MOPPE_CHECK (renderer.forest_cover.size () == surface.domain ().size ());
  MOPPE_CHECK (renderer.shore_distance.size () == surface.domain ().size ());
  MOPPE_CHECK (renderer.snow_support.size () == surface.domain ().size ());
  MOPPE_CHECK_NEAR (renderer.moisture[4], 0.4f, 1.0f / 255.0f);
  MOPPE_CHECK_NEAR (renderer.shore_distance[4],
                    2.5f,
                    2.0f * render::terrain_shore_band_metres / 255.0f);
  MOPPE_CHECK_NEAR (renderer.shore_distance[0],
                    -3.0f,
                    2.0f * render::terrain_shore_band_metres / 255.0f);
  MOPPE_CHECK_NEAR (renderer.trail_influence[4], 0.75f, 1.0f / 255.0f);
  MOPPE_CHECK_NEAR (renderer.home_base_influence[4], 0.25f, 1.0f / 255.0f);
}

MOPPE_TEST (surface_material_sections_keep_meaning_until_the_numeric_bridge) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (
    terrain::TerrainDomain (3, 3, spatial_extent_in_metres (Vec3 (30, 0, 30))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.2f) * 10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  std::vector<float> moisture (9, 0.4f);
  std::vector<float> distance (9, 8.0f);
  std::vector<float> eroded (9, 0.0f);
  std::vector<float> deposited (9, 0.0f);
  moisture[4] = 1.0f;
  distance[4] = 2.5f;
  eroded[4] = 2.0f;
  eroded[5] = 4.0f;
  deposited[4] = 3.0f;
  deposited[5] = 6.0f;

  for (std::size_t cell = 0; cell < eroded.size (); ++cell) {
    const terrain::TerrainIndex index { cell % 3, cell / 3 };
    spatial::get<map::eroded_surface_material> (surface[index]) =
      eroded[cell] * map::eroded_surface_material[u::m];
    spatial::get<map::deposited_surface_material> (surface[index]) =
      deposited[cell] * map::deposited_surface_material[u::m];
  }
  const map::SurfaceReadings values = test::complete_readings (
    surface,
    { .moisture = test::moisture_map (surface.domain (), moisture),
      .waterline = test::waterline_map (surface.domain (), distance) });

  static_assert (
    mp_units::QuantityOf<map::SurfaceMoisture, map::surface_moisture>);
  static_assert (
    mp_units::QuantityOf<map::WaterlineDistance, map::waterline_distance>);
  MOPPE_CHECK (spatial::get<map::surface_moisture> (values)[4] ==
               1.0f * map::surface_moisture[one]);
  MOPPE_CHECK (spatial::get<map::waterline_distance> (values)[4] ==
               2.5f * map::waterline_distance[u::m]);
  const position_t center = position (Vec3 (10, 0, 10));
  MOPPE_CHECK (spatial::sample<map::surface_moisture> (values, center) ==
               1.0f * map::surface_moisture[one]);
  MOPPE_CHECK (spatial::sample<map::waterline_distance> (values, center) ==
               2.5f * map::waterline_distance[u::m]);
  MOPPE_CHECK_NEAR (
    spatial::get<map::erosion_exposure> (values)[4].numerical_value_in (one),
    0.5f,
    1e-6f);
  MOPPE_CHECK_NEAR (
    spatial::get<map::deposition_cover> (values)[4].numerical_value_in (one),
    0.5f,
    1e-6f);

  const auto wetness_pixels =
    render::decode_channels (render::texture_pixels<map::surface_moisture> (
      values, render::PixelFormat::r32f));
  MOPPE_CHECK_NEAR (wetness_pixels[0][4], 1.0f, 1e-6f);

  // Shore distance is metres, and it reaches the GPU as half precision.
  const auto shore =
    render::decode_channels (render::texture_pixels<map::waterline_distance> (
      values, render::PixelFormat::r16f));
  MOPPE_CHECK_NEAR (shore[0][4], 2.5f, 1e-3f);

  // Geology is two readings sharing one two-channel texture.
  const auto geology = render::decode_channels (
    render::texture_pixels<map::erosion_exposure, map::deposition_cover> (
      values, render::PixelFormat::rg16f));
  MOPPE_CHECK_NEAR (geology[0][4], 0.5f, 1e-3f);
  MOPPE_CHECK_NEAR (geology[1][4], 0.5f, 1e-3f);
}

MOPPE_TEST (biomes_read_limestone_where_erosion_left_the_cover) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    64, 64, spatial_extent_in_metres (Vec3 (640, 0, 640))));
  const terrain::TerrainDomain& domain = surface.domain ();
  const terrain::Lithology lith =
    terrain::make_lithology (terrain::Seed { 0x5eedU },
                             domain.period_x (),
                             domain.period_z (),
                             terrain::surface_elevation_point (50.0f * u::m));
  // One band stands high on the intact limestone caprock above the shale; the
  // next band is cut down into the crystalline basement beneath the
  // unconformity.
  for (const terrain::TerrainIndex site : spatial::sites (surface)) {
    const terrain::SurfaceElevation unconf =
      lith.unconformity_at (domain.lap_position (site));
    const meters_t offset = site.column < 16   ? 55.0f * u::m
                            : site.column < 32 ? -30.0f * u::m
                                               : 5.0f * u::m;
    spatial::get<terrain::surface_elevation> (surface[site]) = unconf + offset;
  }
  map::rebuild_geometry (surface);
  const map::VegetationMap biomes = map::analyze_vegetation (
    surface,
    spatial::get<terrain::soil_wetness> (test::uniform_moisture (domain, 0.2f)),
    50.0f * u::m,
    250.0f * u::m,
    0x5eedU,
    map::undisturbed (domain));
  const auto limestone = [&] (std::size_t column) {
    return spatial::get<map::limestone_cover> (
             biomes[terrain::TerrainIndex { column, 32 }])
      .numerical_value_in (one);
  };
  MOPPE_CHECK (limestone (8) > 0.95f);
  MOPPE_CHECK (limestone (24) < 0.05f);
}

MOPPE_TEST (springs_rise_at_the_foot_of_the_limestone_and_feed_a_fen) {
  using namespace moppe;
  // A hillside falling along x across the real stratigraphic limestone
  // contact: limestone caprock on the upper slope, shale and basement below.
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    128, 96, spatial_extent_in_metres (Vec3 (640, 0, 480))));
  const terrain::TerrainDomain& domain = surface.domain ();
  const terrain::Lithology lith =
    terrain::make_lithology (terrain::Seed { 0x5eedU },
                             domain.period_x (),
                             domain.period_z (),
                             terrain::surface_elevation_point (50.0f * u::m));
  const terrain::SurfaceElevation contact =
    lith.unconformity_at (domain.lap_position ({ 48, 16 })) + 26.0f * u::m;
  for (const terrain::TerrainIndex site : spatial::sites (surface)) {
    const float x = 5.0f * static_cast<float> (site.column);
    // Cross the limestone escarpment contact near column 48 (x = 240 m) with a
    // 0.30 escarpment slope falling along +x; keep elevation below land_top so
    // the hillside stays warm enough for spring fens.
    spatial::get<terrain::surface_elevation> (surface[site]) =
      contact + (0.30f * (240.0f - x)) * u::m;
    spatial::get<terrain::sediment_thickness> (surface[site]) =
      1.0f * terrain::sediment_thickness[u::m];
  }
  map::rebuild_geometry (surface);
  const map::VegetationMap vegetation = map::analyze_vegetation (
    surface,
    spatial::get<terrain::soil_wetness> (
      test::uniform_moisture (surface.domain (), 0.2f)),
    50.0f * u::m,
    250.0f * u::m,
    0x5eedU,
    map::undisturbed (surface.domain ()));
  const auto most_fen = [&] (std::size_t from, std::size_t to) {
    float most = 0.0f;
    for (std::size_t row = 0; row < 32; ++row)
      for (std::size_t column = from; column < to; ++column)
        most = std::max (most,
                         spatial::get<map::spring_fen_abundance> (
                           vegetation[terrain::TerrainIndex { column, row }])
                           .numerical_value_in (one));
    return most;
  };
  MOPPE_CHECK (most_fen (48, 66) > 0.2f);   // just below the escarpment contact
  MOPPE_CHECK (most_fen (10, 30) < 0.02f);  // high on the limestone cap
  MOPPE_CHECK (most_fen (95, 115) < 0.02f); // far down the basement
}

MOPPE_TEST (the_basement_shows_bare_where_a_knoll_kept_no_soil) {
  using namespace moppe;
  // A knoll of basement, cut far deeper than the limestone sheet the rest
  // of the world's erosion sets, with its soil thin or deep.
  const auto rock_on_knoll = [] (float soil) {
    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        64, 64, spatial_extent_in_metres (Vec3 (320, 0, 320))));
    for (const terrain::TerrainIndex site : spatial::sites (surface)) {
      const float dx = 5.0f * static_cast<float> (site.column) - 160.0f;
      const float dz = 5.0f * static_cast<float> (site.row) - 160.0f;
      const float r2 = dx * dx + dz * dz;
      spatial::get<terrain::surface_elevation> (surface[site]) =
        terrain::surface_elevation_point (
          (100.0f + 12.0f * std::exp (-r2 / (2.0f * 30.0f * 30.0f))) *
          mp_units::si::metre);
      spatial::get<terrain::sediment_thickness> (surface[site]) =
        soil * terrain::sediment_thickness[u::m];
      spatial::get<map::eroded_surface_material> (surface[site]) =
        (r2 < 60.0f * 60.0f ? 1000.0f : 10.0f) *
        map::eroded_surface_material[u::m];
    }
    map::rebuild_geometry (surface);
    const map::VegetationMap vegetation = map::analyze_vegetation (
      surface,
      spatial::get<terrain::soil_wetness> (
        test::uniform_moisture (surface.domain (), 0.15f)),
      50.0f * u::m,
      250.0f * u::m,
      0x5eedU,
      map::undisturbed (surface.domain ()));
    float most = 0.0f;
    for (std::size_t row = 28; row < 36; ++row)
      for (std::size_t column = 28; column < 36; ++column)
        most = std::max (most,
                         spatial::get<map::bedrock_exposure> (
                           vegetation[terrain::TerrainIndex { column, row }])
                           .numerical_value_in (one));
    return most;
  };
  MOPPE_CHECK (rock_on_knoll (0.05f) > 0.6f);
  MOPPE_CHECK (rock_on_knoll (1.0f) < 0.05f);
}

namespace {
  // The vegetation at the middle of a level square of deep, moist soil
  // METRES up, a hundred above the sea, under DISTURBANCE everywhere.
  moppe::map::VegetationMap vegetation_on_level_ground (float metres,
                                                        float grazing = 0.0f,
                                                        float recovery = 1.0f,
                                                        float burn = 0.0f) {
    using namespace moppe;
    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        32, 32, spatial_extent_in_metres (Vec3 (320, 0, 320))));
    std::ranges::fill (
      spatial::get<terrain::surface_elevation> (surface),
      moppe::terrain::surface_elevation_point (metres * mp_units::si::metre));
    std::ranges::fill (spatial::get<terrain::sediment_thickness> (surface),
                       1.5f * terrain::sediment_thickness[u::m]);
    map::rebuild_geometry (surface);
    map::DisturbanceMap disturbance (surface.domain ());
    std::ranges::fill (spatial::get<map::grazing_pressure> (disturbance),
                       grazing * map::grazing_pressure[mp_units::one]);
    std::ranges::fill (spatial::get<map::stand_recovery> (disturbance),
                       recovery * map::stand_recovery[mp_units::one]);
    std::ranges::fill (spatial::get<map::burn_recency> (disturbance),
                       burn * map::burn_recency[mp_units::one]);
    return map::analyze_vegetation (
      surface,
      spatial::get<terrain::soil_wetness> (
        test::uniform_moisture (surface.domain (), 0.2f)),
      50.0f * u::m,
      150.0f * u::m,
      0x5eedU,
      disturbance);
  }

  template <auto Quantity>
  float held_at_centre (const moppe::map::VegetationMap& vegetation) {
    return moppe::spatial::get<Quantity> (
             vegetation[moppe::terrain::TerrainIndex { 16, 16 }])
      .numerical_value_in (mp_units::one);
  }
}

MOPPE_TEST (disturbance_hands_a_fresh_scar_to_fireweed_and_then_birch) {
  using namespace moppe;
  // The spruce's own ground, burnt last year, some fifteen years ago, and
  // left alone for centuries; and grazed while its place is lived in.
  const auto burnt = vegetation_on_level_ground (60.0f, 0.0f, 0.0f, 0.9f);
  const auto regrown = vegetation_on_level_ground (60.0f, 0.0f, 0.15f, 0.3f);
  const auto old = vegetation_on_level_ground (60.0f);
  const auto grazed = vegetation_on_level_ground (60.0f, 0.85f, 0.36f);
  const auto trees = [] (const map::VegetationMap& v) {
    return held_at_centre<map::spruce_abundance> (v) +
           held_at_centre<map::pine_abundance> (v) +
           held_at_centre<map::birch_abundance> (v) +
           held_at_centre<map::mountain_birch_abundance> (v);
  };
  MOPPE_CHECK (trees (burnt) < 0.05f);
  MOPPE_CHECK (held_at_centre<map::fireweed_abundance> (burnt) > 0.3f);
  MOPPE_CHECK (held_at_centre<map::birch_abundance> (regrown) >
               2.0f * held_at_centre<map::spruce_abundance> (regrown));
  MOPPE_CHECK (held_at_centre<map::fireweed_abundance> (old) < 0.01f);
  MOPPE_CHECK (held_at_centre<map::spruce_abundance> (old) >
               held_at_centre<map::birch_abundance> (old));
  MOPPE_CHECK (trees (grazed) < 0.1f);
  MOPPE_CHECK (held_at_centre<map::fireweed_abundance> (grazed) < 0.05f);
}

MOPPE_TEST (
  vegetation_gives_the_warm_deep_soil_to_spruce_and_the_cold_to_fell_birch) {
  using namespace moppe;
  const auto canopy_at = [] (float metres) {
    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        32, 32, spatial_extent_in_metres (Vec3 (320, 0, 320))));
    std::ranges::fill (
      spatial::get<terrain::surface_elevation> (surface),
      moppe::terrain::surface_elevation_point (metres * mp_units::si::metre));
    std::ranges::fill (spatial::get<terrain::sediment_thickness> (surface),
                       1.5f * terrain::sediment_thickness[u::m]);
    map::rebuild_geometry (surface);
    const map::VegetationMap vegetation = map::analyze_vegetation (
      surface,
      spatial::get<terrain::soil_wetness> (
        test::uniform_moisture (surface.domain (), 0.2f)),
      50.0f * u::m,
      150.0f * u::m,
      0x5eedU,
      map::undisturbed (surface.domain ()));
    const auto plants = vegetation[terrain::TerrainIndex { 16, 16 }];
    return std::pair (
      spatial::get<map::spruce_abundance> (plants).numerical_value_in (one),
      spatial::get<map::mountain_birch_abundance> (plants).numerical_value_in (
        one));
  };
  const auto [low_spruce, low_fell] = canopy_at (60.0f);
  const auto [high_spruce, high_fell] = canopy_at (120.0f);
  MOPPE_CHECK (low_spruce > 0.5f);
  MOPPE_CHECK (low_fell < 0.05f);
  MOPPE_CHECK (high_fell > 0.4f);
  MOPPE_CHECK (high_spruce < 0.05f);
}

MOPPE_TEST (coarse_field_texels_cover_the_full_odd_sized_source) {
  using namespace moppe;
  using render::PixelFormat;
  for (const auto format : { PixelFormat::rgba8unorm, PixelFormat::rgba16f }) {
    // The 5x3 sheet wraps back to its left and top edges. Reduction to
    // 2x2 divides the middle source row and column exactly in half.
    const render::TexturePixels pixels (
      5, 3, format, nullptr, [] (const void*, PixelFormat fmt, std::byte* dst) {
        const auto lane = render::channel_bytes (fmt);
        for (size_t z = 0; z < 3; ++z)
          for (size_t x = 0; x < 5; ++x) {
            auto* at = dst + (z * 5 + x) * 4 * lane;
            render::detail::write_channel (at, fmt, x == 2 ? 1.f : 0.f);
            render::detail::write_channel (at + lane, fmt, z == 0 ? 1.f : 0.f);
            render::detail::write_channel (
              at + 2 * lane, fmt, x == 4 ? 1.f : 0.f);
            render::detail::write_channel (at + 3 * lane, fmt, 1.f);
          }
      });
    const auto result = nhal::detail::field_pixels (pixels, 2, 2);
    for (size_t z = 0; z < 2; ++z)
      for (size_t x = 0; x < 2; ++x) {
        const std::array expected {
          .2f, z == 0 ? 2.f / 3.f : 0.f, x == 1 ? .4f : 0.f, 1.f
        };
        for (size_t c = 0; c < 4; ++c) {
          size_t index = (z * 2 + x) * 4 + c;
          if (format == PixelFormat::rgba8unorm)
            MOPPE_CHECK (std::to_integer<unsigned> (result[index]) ==
                         std::lround (255.f * expected[c]));
          else {
            uint16_t bits;
            std::memcpy (&bits, result.data () + 2 * index, sizeof bits);
            MOPPE_CHECK_NEAR (render::half_to_float (bits), expected[c], .001f);
          }
        }
      }
  }
}

MOPPE_TEST (periodic_noise_row4_is_bit_identical_to_scalar_periodic_noise) {
  using namespace moppe;
  constexpr auto part = proportion[one];
  const auto bits_of = [] (noise_signal_t value) {
    return std::bit_cast<std::uint32_t> (value.numerical_value_in (one));
  };
  const auto check_row = [&] (std::array<proportion_t, 4> xs,
                              proportion_t z,
                              std::uint32_t patches,
                              std::uint32_t seed) {
    const auto simd = periodic_noise_row4 (xs, z, patches, seed);
    for (std::size_t lane = 0; lane < 4; ++lane) {
      const noise_signal_t scalar = periodic_noise (xs[lane], z, patches, seed);
      MOPPE_CHECK (bits_of (simd[lane]) == bits_of (scalar));
    }
  };

  // Edge cases: 0.0, 1.0, negative and multi-lap wrapping coordinates,
  // near-zero negatives where floor(-eps) == -1 and x - floor(x) == 1,
  // and period 1 plus odd/power-of-two periods.
  const std::array edge_xs {
    std::array<proportion_t, 4> {
      0.0f * part, 1.0f * part, -0.0f * part, -1.0f * part },
    std::array<proportion_t, 4> {
      -1e-10f * part, 0.99999994f * part, 2.5f * part, -3.25f * part },
    std::array<proportion_t, 4> {
      0.0f * part, 0.25f * part, 0.5f * part, 0.75f * part },
    std::array<proportion_t, 4> { 0.1234567f * part,
                                  0.9999999f * part,
                                  1.0000001f * part,
                                  -0.0000001f * part },
  };
  const std::array edge_zs { 0.0f * part,    1.0f * part,       -0.0f * part,
                             -1e-10f * part, 0.5f * part,       -2.375f * part,
                             3.75f * part,   0.99999994f * part };
  for (const std::uint32_t patches : { 1U, 2U, 7U, 23U, 64U, 257U, 1024U })
    for (const proportion_t z : edge_zs)
      for (const auto& xs : edge_xs)
        check_row (xs, z, patches, 0x12345678U ^ patches);

  // Verify seeds where lattice_hash produces exact 0 (triggering std::lerp's
  // zero branch a == 0 or b == 0) and exact t == 1 cases.
  const std::array zero_seeds {
    0U, 0x3b10e5a1U, 0x5ee95U, 0x9a817eU, 0xffffffffU
  };
  for (const std::uint32_t seed : zero_seeds) {
    check_row ({ 0.0f * part, 0.0f * part, 0.5f * part, 1.0f * part },
               0.0f * part,
               16U,
               seed);
    // Explicitly hit a == 0 && b > 0 and b == 0 && a > 0 with fractional tx/tz
    // (lattice_hash(0, 0, 0) == 0 -> unit_hash == 0.0f).
    check_row ({ 0.02f * part,
                 (15.37f / 16.0f) * part,
                 (15.9999f / 16.0f) * part,
                 (0.0001f / 16.0f) * part },
               0.0f * part,
               16U,
               seed);
    check_row ({ -1e-10f * part, 0.99999994f * part, 0.0f * part, 1.0f * part },
               -1e-10f * part,
               16U,
               seed);
  }

  // 10,000 pseudorandom 4-wide rows spanning multiple periods, seeds, and
  // positive/negative/wrapping coordinates, plus prepare/sample reuse.
  std::uint32_t state = 0x9e3779b9U;
  const auto next_u32 = [&] () {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  };
  const auto next_coord = [&] () -> proportion_t {
    const std::uint32_t bits = next_u32 ();
    if ((bits & 31U) == 0U)
      return (static_cast<float> (static_cast<std::int32_t> (bits) % 7) *
              0.5f) *
             part;
    return (static_cast<float> (bits & 0x00ffffffU) /
              static_cast<float> (0x01000000U) * 3.0f -
            1.0f) *
           part;
  };
  for (std::uint32_t trial = 0; trial < 10000U; ++trial) {
    const std::uint32_t patches = 1U + (next_u32 () % 512U);
    const proportion_t z = next_coord ();
    const std::array<proportion_t, 4> xs {
      next_coord (), next_coord (), next_coord (), next_coord ()
    };
    const std::uint32_t seed_a = next_u32 ();
    const std::uint32_t seed_b = next_u32 ();
    const PeriodicRow4 row = prepare_periodic_row4 (xs, z, patches);
    const auto simd_a = sample_periodic_row4 (row, seed_a);
    const auto simd_b = sample_periodic_row4 (row, seed_b);
    for (std::size_t lane = 0; lane < 4; ++lane) {
      MOPPE_CHECK (bits_of (simd_a[lane]) ==
                   bits_of (periodic_noise (xs[lane], z, patches, seed_a)));
      MOPPE_CHECK (bits_of (simd_b[lane]) ==
                   bits_of (periodic_noise (xs[lane], z, patches, seed_b)));
    }
  }
}

MOPPE_TEST (apply_disturbed_vegetation_is_bit_identical_to_full_recompute) {
  using namespace moppe;
  using spatial::get;
  // Odd width (35x29) exercises both the 4-wide SIMD path and scalar tail.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    35, 29, spatial_extent_in_metres (Vec3 (700, 0, 580))));
  const terrain::TerrainDomain& domain = surface.domain ();
  const std::size_t count = domain.size ();
  for (const terrain::TerrainIndex site : spatial::sites (surface)) {
    const std::size_t i = domain.offset (site);
    const meters_t elev =
      (52.0f + 1.8f * static_cast<float> (site.column) +
       2.4f * static_cast<float> (site.row) +
       18.0f * std::sin (0.25f * static_cast<float> (site.column))) *
      u::m;
    get<terrain::surface_elevation> (surface)[i] =
      terrain::surface_elevation_point (elev);
    get<terrain::sediment_thickness> (surface)[i] =
      (0.1f + 0.08f * static_cast<float> ((site.column * 3 + site.row) % 29)) *
      terrain::sediment_thickness[u::m];
  }
  map::rebuild_geometry (surface);

  terrain::MoistureMap moisture (domain);
  auto& wetness = get<terrain::soil_wetness> (moisture);
  for (std::size_t i = 0; i < count; ++i)
    wetness[i] =
      (0.05f + 0.85f * static_cast<float> ((i * 37) % 101) / 100.0f) *
      terrain::soil_wetness[one];

  terrain::TrailUseMap use (domain);
  for (std::size_t i = 0; i < count; ++i) {
    get<map::trail_influence> (use)[i] =
      (i % 13 == 0 ? 0.55f : 0.0f) * map::trail_influence[one];
    get<map::home_base_influence> (use)[i] =
      (i % 41 == 0 ? 1.0f : 0.0f) * map::home_base_influence[one];
  }

  constexpr meters_t water_level = 50.0f * u::m;
  constexpr meters_t land_top = 220.0f * u::m;
  constexpr std::uint32_t veg_seed = 0x51a7e123U;
  constexpr std::uint32_t cover_seed = 0x6f12ad37U;
  const map::TreeHabitatMap habitat =
    map::analyze_tree_habitat (surface, moisture, water_level, 160.0f * u::m);

  // Build undisturbed readings and retain VegetationContext (minus rock cols).
  map::VegetationContext context = map::prepare_vegetation_context (
    surface, wetness, water_level, land_top, veg_seed);
  map::DisturbanceMap base_disturbance = map::undisturbed (domain);
  map::VegetationMap base_veg =
    map::evaluate_vegetation (context, base_disturbance);
  context.release_rock_columns ();
  map::ForestCoverMap base_cover = map::analyze_forest_cover (
    habitat, use, base_veg, cover_seed, map::RouteClearing::none);
  map::SurfaceReadings incremental = spatial::join (
    moisture,
    test::waterline_map (domain, std::vector<float> (count, 5.f)),
    map::analyze_geology_materials (surface),
    habitat,
    base_cover,
    use,
    base_veg,
    base_disturbance);

  // Create a sparse disturbance map (~30% disturbed, mixing partial 4-groups).
  map::DisturbanceMap disturbed = map::undisturbed (domain);
  for (std::size_t i = 0; i < count; ++i) {
    if (i % 7 == 0) {
      get<map::stand_recovery> (disturbed)[i] =
        0.08f * map::stand_recovery[one];
      get<map::burn_recency> (disturbed)[i] = 0.75f * map::burn_recency[one];
    } else if (i % 11 == 0) {
      get<map::grazing_pressure> (disturbed)[i] =
        0.85f * map::grazing_pressure[one];
      get<map::stand_recovery> (disturbed)[i] =
        0.36f * map::stand_recovery[one];
    }
  }

  map::apply_disturbed_vegetation (context, disturbed, cover_seed, incremental);

  // Reference full recompute from scratch.
  const map::VegetationMap expected_veg = map::analyze_vegetation (
    surface, wetness, water_level, land_top, veg_seed, disturbed);
  const map::ForestCoverMap expected_cover = map::analyze_forest_cover (
    habitat, use, expected_veg, cover_seed, map::RouteClearing::none);

  const auto check_col = [&] (const auto& actual, const auto& expected) {
    for (std::size_t i = 0; i < count; ++i)
      MOPPE_CHECK (
        std::bit_cast<std::uint32_t> (actual[i].numerical_value_in (one)) ==
        std::bit_cast<std::uint32_t> (expected[i].numerical_value_in (one)));
  };
  check_col (get<map::limestone_cover> (incremental),
             get<map::limestone_cover> (expected_veg));
  check_col (get<map::bedrock_exposure> (incremental),
             get<map::bedrock_exposure> (expected_veg));
  check_col (get<map::spruce_abundance> (incremental),
             get<map::spruce_abundance> (expected_veg));
  check_col (get<map::pine_abundance> (incremental),
             get<map::pine_abundance> (expected_veg));
  check_col (get<map::birch_abundance> (incremental),
             get<map::birch_abundance> (expected_veg));
  check_col (get<map::mountain_birch_abundance> (incremental),
             get<map::mountain_birch_abundance> (expected_veg));
  check_col (get<map::lichen_abundance> (incremental),
             get<map::lichen_abundance> (expected_veg));
  check_col (get<map::heather_abundance> (incremental),
             get<map::heather_abundance> (expected_veg));
  check_col (get<map::bilberry_abundance> (incremental),
             get<map::bilberry_abundance> (expected_veg));
  check_col (get<map::sphagnum_abundance> (incremental),
             get<map::sphagnum_abundance> (expected_veg));
  check_col (get<map::dwarf_birch_abundance> (incremental),
             get<map::dwarf_birch_abundance> (expected_veg));
  check_col (get<map::sedge_abundance> (incremental),
             get<map::sedge_abundance> (expected_veg));
  check_col (get<map::alvar_abundance> (incremental),
             get<map::alvar_abundance> (expected_veg));
  check_col (get<map::fireweed_abundance> (incremental),
             get<map::fireweed_abundance> (expected_veg));
  check_col (get<map::spring_fen_abundance> (incremental),
             get<map::spring_fen_abundance> (expected_veg));
  check_col (get<map::forest_cover> (incremental),
             get<map::forest_cover> (expected_cover));
}

MOPPE_TEST (the_survey_can_pause_cancel_and_resume_between_material_sheets) {
  using namespace moppe;
  struct Recorder : test::RecordingRenderer {
    std::vector<std::pair<TerrainLayer, std::vector<std::byte>>> sheets;
    void set_terrain_layer (TerrainLayer layer,
                            const render::TexturePixels& pixels) override {
      auto& [key, bytes] = sheets.emplace_back (
        layer, std::vector<std::byte> (pixels.byte_size ()));
      pixels.write_into (bytes.data ());
    }
  };
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    16, 16, spatial_extent_in_metres (Vec3 (32, 0, 32))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (5.f * u::m));
  map::rebuild_geometry (surface);
  const auto water = test::dry_water (surface);
  const auto readings = test::complete_readings (surface, {});
  const auto bank = game::read_river_bed (surface, water);
  Recorder expected;
  game::upload_surface_readings (expected, surface, readings, water);
  MOPPE_CHECK (expected.sheets.size () == 6);
  Recorder partial;
  {
    auto task =
      game::begin_surface_upload (partial, surface, readings, water, bank);
    MOPPE_CHECK (partial.sheets.empty ());
    MOPPE_CHECK (!task.step ());
    MOPPE_CHECK (partial.sheets.size () == 1);
    MOPPE_CHECK (partial.sheets.front () == expected.sheets.front ());
  }
  MOPPE_CHECK (partial.sheets.size () == 1);
  Recorder resumed;
  auto task =
    game::begin_surface_upload (resumed, surface, readings, water, bank);
  for (int i = 0; i < 5; ++i)
    MOPPE_CHECK (!task.step ());
  MOPPE_CHECK (task.step ());
  task.finish ();
  MOPPE_CHECK (resumed.sheets == expected.sheets);
}
