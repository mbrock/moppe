#include <moppe/game/water_presentation.hh>
#include <moppe/map/surface.hh>
#include <moppe/terrain/water_view.hh>
#include <moppe/terrain/watercourse.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {
  // Water sheets normally come out of the watercourse painter. These tests
  // want a lattice with hand-chosen values, so they lay one out directly in
  // the renderer's interleaved order.
  moppe::terrain::WaterSheets
  water_sheets (moppe::terrain::TerrainDomain domain,
                std::span<const float> level_and_amplitude,
                std::span<const float> planar_flow) {
    using namespace moppe;
    terrain::WaterSheets sheets (std::move (domain));
    for (std::size_t offset = 0; offset < sheets.size (); ++offset) {
      auto site = sheets[sheets.index (offset)];
      spatial::get<terrain::surface_elevation> (site) =
        terrain::SurfaceElevation (level_and_amplitude[2 * offset] *
                                   terrain::surface_elevation[u::m]);
      spatial::get<terrain::wave_amplitude> (site) =
        level_and_amplitude[2 * offset + 1] * terrain::wave_amplitude[one];
      spatial::get<terrain::water_velocity> (site) =
        Vec3 (planar_flow[2 * offset], 0.0f, planar_flow[2 * offset + 1]) *
        terrain::water_velocity[u::m / u::s];
    }
    return sheets;
  }
}

MOPPE_TEST (water_surface_is_a_distinct_bundle_in_the_ground_elevation_frame) {
  using namespace moppe;
  map::SurfaceGeometry ground = map::SurfaceGeometry (
    terrain::TerrainDomain (2, 2, spatial_extent_in_metres (Vec3 (20, 0, 20))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (ground),
    map::SurfaceElevation (5.0f * terrain::surface_elevation[u::m]));
  map::rebuild_geometry (ground);

  const std::array level_and_amplitude {
    10.0f, 0.20f, 20.0f, 0.30f, 30.0f, 0.40f, 40.0f, 0.50f,
  };
  const std::array flow {
    1.0f, -2.0f, 2.0f, -3.0f, 3.0f, -4.0f, 4.0f, -5.0f,
  };
  const terrain::WaterSheets water =
    water_sheets (ground.domain (), level_and_amplitude, flow);

  const terrain::TerrainIndex first { 0, 0 };
  const auto water_elevation =
    spatial::get<terrain::surface_elevation> (water[first]);
  const auto ground_elevation = spatial::sample<terrain::surface_elevation> (
    ground, moppe::position (Vec3 (0, 0, 0)));
  const auto depth = water_elevation - ground_elevation;
  MOPPE_CHECK_NEAR (depth.numerical_value_in (u::m), 5.0f, 1e-6f);
  MOPPE_CHECK_NEAR (spatial::get<terrain::wave_amplitude> (water[first])
                      .numerical_value_in (one),
                    0.2f,
                    1e-6f);
  const Vec3 velocity = spatial::get<terrain::water_velocity> (water[first])
                          .numerical_value_in (u::m / u::s);
  MOPPE_CHECK_NEAR (velocity[0], 1.0f, 1e-6f);
  MOPPE_CHECK_NEAR (velocity[1], 0.0f, 1e-6f);
  MOPPE_CHECK_NEAR (velocity[2], -2.0f, 1e-6f);
}

MOPPE_TEST (water_presentation_writes_typed_sections_directly) {
  using namespace moppe;
  const terrain::TerrainDomain domain (2, 2, 10.0f * u::m, 10.0f * u::m);
  const std::array level_and_amplitude {
    10.0f, 0.20f, 20.0f, 0.30f, 30.0f, 0.40f, 40.0f, 0.50f,
  };
  const std::array flow {
    1.0f, -2.0f, 2.0f, -3.0f, 3.0f, -4.0f, 4.0f, -5.0f,
  };
  const terrain::WaterSheets water =
    water_sheets (domain, level_and_amplitude, flow);

  const std::array ground {
    terrain::SurfaceElevation (5.0f * terrain::surface_elevation[u::m]),
    terrain::SurfaceElevation (5.0f * terrain::surface_elevation[u::m]),
    terrain::SurfaceElevation (5.0f * terrain::surface_elevation[u::m]),
    terrain::SurfaceElevation (5.0f * terrain::surface_elevation[u::m]),
  };

  test::RecordingRenderer renderer;
  game::upload_water (renderer,
                      water,
                      ground,
                      10.0f * u::m,
                      spatial_extent_in_metres (Vec3 (200, 100, 300)));
  // A lattice smaller than a terrain patch says nothing about dry ground.
  MOPPE_CHECK (renderer.ocean.wet_patches.empty ());
  MOPPE_CHECK_NEAR (meters_value (renderer.ocean.level), 10.0f, 1e-6f);
  const Vec3& center = position_value (renderer.ocean.center);
  MOPPE_CHECK_NEAR (center[0], 100.0f, 1e-6f);
  MOPPE_CHECK_NEAR (center[2], 150.0f, 1e-6f);
  MOPPE_CHECK_NEAR (meters_value (renderer.ocean.half_extent), 5500.0f, 1e-6f);
  MOPPE_CHECK (renderer.ocean.cells == 300);
  MOPPE_CHECK (std::ranges::equal (renderer.water_levels, level_and_amplitude));
  MOPPE_CHECK (std::ranges::equal (renderer.water_flow, flow));
}

MOPPE_TEST (ice_over_a_flat_lake_requires_a_continuous_inlet_to_open) {
  using namespace moppe;
  const terrain::TerrainDomain grid (4, 4, 20.f * u::m, 20.f * u::m);
  terrain::WaterSheets water (grid);
  const std::vector<terrain::SurfaceElevation> bed (
    16, terrain::surface_elevation_point (10.f * u::m));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (12.f * u::m));
  auto& flow = spatial::get<terrain::water_velocity> (water);
  std::ranges::fill (flow, terrain::WaterVelocity::zero ());
  flow[0] = Vec3 (4.f, -.25f, 0.f) * terrain::water_velocity[u::m / u::s];
  struct Inlet : test::RecordingRenderer {
    speed_t inlet {}, quiet {};
    void set_water_flow (const render::TexturePixels& pixels) override {
      test::RecordingRenderer::set_water_flow (pixels);
      const auto lanes = render::decode_channels (pixels);
      inlet = lanes.at (3).at (0) * u::m / u::s;
      quiet = lanes.at (3).at (1) * u::m / u::s;
    }
  } renderer;
  const auto check = [&] (bool frozen) {
    const terrain::RuntimeWater compact (water, bed);
    for (const auto view :
         { terrain::WaterView (&water), terrain::WaterView (compact) }) {
      MOPPE_CHECK (view.holds_ice (plan_position (0.f * u::m, 0.f * u::m)) ==
                   frozen);
      for (const auto& axis :
           { Vec2 (1, 0), Vec2 (0, -1), Vec2 (.707107f, -.707107f) }) {
        MOPPE_CHECK (view.holds_ice (plan_position (axis.x () * 12.f * u::m,
                                                    axis.z () * 12.f * u::m)) ==
                     frozen);
        MOPPE_CHECK (view.holds_ice (
          plan_position (axis.x () * 14.f * u::m, axis.z () * 14.f * u::m)));
      }
    }
    game::upload_water (renderer,
                        water,
                        bed,
                        10.f * u::m,
                        spatial_extent_in_metres (Vec3 (80, 20, 80)));
    MOPPE_CHECK_NEAR (renderer.water_flow.at (0), 4.f, .001f);
    MOPPE_CHECK_NEAR (renderer.water_descent.at (0), -.25f, .001f);
    MOPPE_CHECK_NEAR (renderer.inlet.numerical_value_in (u::m / u::s),
                      frozen ? 0.f : .5f,
                      .001f);
    MOPPE_CHECK (renderer.quiet == speed_t {});
  };
  // An isolated fast sample surrounded by quiet water, like the
  // landing on the alpine lake. Preserve its actual submerged flow.
  flow[4] = Vec3 (.01f, 0.f, 0.f) * terrain::water_velocity[u::m / u::s];
  check (true);
  // A second fast site across the western seam marks an actual channel.
  flow[3] = flow[0];
  check (false);
  // A step in the water surface also identifies a real inlet.
  flow[3] = terrain::WaterVelocity::zero ();
  spatial::get<terrain::surface_elevation> (water)[15] += .2f * u::m;
  check (false);
}

MOPPE_TEST (water_presentation_names_the_terrain_patches_that_hold_water) {
  using namespace moppe;
  // Two patches a side. The sheet lies on the ground but for one sample
  // on the edge between the lower two, which wets both of them alone.
  const std::size_t patch = render::terrain_patch_cells, side = 2 * patch;
  const terrain::TerrainDomain domain (side, side, 10.0f * u::m, 10.0f * u::m);
  std::vector<float> level_and_amplitude (2 * side * side, 0.0f);
  for (std::size_t offset = 0; offset < side * side; ++offset)
    level_and_amplitude[2 * offset] = 15.0f;
  const std::size_t pool = (patch + 8) * side + patch;
  level_and_amplitude[2 * pool] = 20.0f;
  const std::vector<float> flow (2 * side * side, 0.0f);
  const std::vector ground (
    side * side,
    terrain::SurfaceElevation (15.0f * terrain::surface_elevation[u::m]));

  test::RecordingRenderer renderer;
  game::upload_water (renderer,
                      water_sheets (domain, level_and_amplitude, flow),
                      ground,
                      10.0f * u::m,
                      spatial_extent_in_metres (Vec3 (200, 100, 300)));
  // Both adjacent patches contain two wet tiles on their common edge.
  const std::array<render::OceanSetup::Mask, 4> expected { 0, 0, 0x88, 0x11 };
  MOPPE_CHECK (std::ranges::equal (renderer.ocean.wet_patches, expected));

  // A single wet corner at the origin also belongs to tiles at the
  // three other corners of the period.
  level_and_amplitude[2 * pool] = 15.0f;
  level_and_amplitude[0] = 20.0f;
  game::upload_water (renderer,
                      water_sheets (domain, level_and_amplitude, flow),
                      ground,
                      10.0f * u::m,
                      spatial_extent_in_metres (Vec3 (200, 100, 300)));
  const std::array<render::OceanSetup::Mask, 4> corners {
    0x0001, 0x0008, 0x1000, 0x8000
  };
  MOPPE_CHECK (std::ranges::equal (renderer.ocean.wet_patches, corners));
}

MOPPE_TEST (large_water_sheets_interleave_every_channel_across_worker_edges) {
  using namespace moppe;
  constexpr std::size_t across = 273, high = 259;
  const terrain::TerrainDomain domain (
    across, high, spatial_extent_in_metres (Vec3 (273, 1, 259)));
  std::vector<float> height (2 * across * high), flow (height.size ());
  for (std::size_t i = 0; i < across * high; ++i) {
    height[2 * i] = float (i) * .125f;
    height[2 * i + 1] = float (i % 31) / 32.f;
    flow[2 * i] = float (i % 123) / 8.f;
    flow[2 * i + 1] = -float (i % 237) / 4.f;
  }
  const auto water = water_sheets (domain, height, flow);
  const auto levels =
    render::decode_channels (render::texture_pixels<terrain::surface_elevation,
                                                    terrain::wave_amplitude> (
      water, render::PixelFormat::rg32f));
  const auto current = render::decode_channels (
    render::spatial_texture_pixels<terrain::water_velocity> (
      water, render::PixelFormat::rgba16f));
  MOPPE_CHECK (levels.size () == 2 && current.size () == 4);
  for (std::size_t i = 0; i < across * high; ++i) {
    MOPPE_CHECK (levels[0][i] == height[i * 2]);
    MOPPE_CHECK (levels[1][i] == height[i * 2 + 1]);
    MOPPE_CHECK (current[0][i] == flow[i * 2]);
    MOPPE_CHECK (current[1][i] == flow[i * 2 + 1]);
    MOPPE_CHECK (current[2][i] == 0.f && current[3][i] == 0.f);
  }
}
