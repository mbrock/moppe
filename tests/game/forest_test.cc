#include <moppe/game/forest.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/places.hh>
#include <moppe/map/surface.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/world/forest_grid.hh>
#include <moppe/renderer/world/forest_slots.hh>

#include <tests/recording_renderer.hh>
#include <tests/surface_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <vector>

static_assert (std::same_as<decltype (moppe::game::ForestSite {}.position),
                            moppe::position_t>);
static_assert (std::same_as<decltype (moppe::game::ForestSite {}.normal),
                            moppe::terrain::TerrainNormal>);
static_assert (std::same_as<decltype (moppe::game::ForestSite {}.cover),
                            moppe::map::ForestCover>);
static_assert (std::same_as<decltype (moppe::game::ForestSite {}.moisture),
                            moppe::map::SurfaceMoisture>);
static_assert (std::same_as<decltype (moppe::game::ForestSite {}.size),
                            moppe::game::TreeSizeFactor>);
static_assert (std::same_as<decltype (moppe::game::ForestPlan {}.period),
                            moppe::spatial_extent_t>);
static_assert (std::same_as<decltype (moppe::render::ForestInstance {}.height),
                            moppe::meters_t>);
static_assert (
  std::same_as<decltype (moppe::render::ForestInstance {}.crown_radius),
               moppe::meters_t>);

MOPPE_TEST (global_forest_sites_are_stable_and_follow_canopy_cover) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (640, 0, 640))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.42f) * 180.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  const map::SurfaceReadings readings = test::complete_readings (
    surface,
    { .moisture = test::uniform_moisture (surface.domain (), 0.48f),
      .seed = 0xdecafbadU });

  const game::ForestPlan first = game::plan_global_forest (
    surface, readings, test::dry_water (surface), 0xa511e9b3U);
  const game::ForestPlan second = game::plan_global_forest (
    surface, readings, test::dry_water (surface), 0xa511e9b3U);
  MOPPE_CHECK (first.sites.size () > 100);
  MOPPE_CHECK (first.sites.size () == second.sites.size ());
  for (std::size_t index = 0; index < first.sites.size (); ++index) {
    const game::ForestSite& site = first.sites[index];
    MOPPE_CHECK (site.seed == second.sites[index].seed);
    MOPPE_CHECK_NEAR (position_value (site.position)[0],
                      position_value (second.sites[index].position)[0],
                      1e-6f);
    MOPPE_CHECK_NEAR (position_value (site.position)[2],
                      position_value (second.sites[index].position)[2],
                      1e-6f);
    // Spruce follows the canopy field; birch may also pioneer open ground
    // inside its groves.
    if (site.form == game::ForestForm::Conifer)
      MOPPE_CHECK (site.cover >= 0.06f * map::forest_cover[mp_units::one]);
    MOPPE_CHECK (site.normal.numerical_value_in (mp_units::one)[1] > 0.99f);
  }
}

MOPPE_TEST (global_forest_sites_leave_materialized_clearings_empty) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.42f) * 180.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  const map::SurfaceReadings readings = test::complete_readings (
    surface,
    { .moisture = test::uniform_moisture (surface.domain (), 0.48f),
      .use = test::uniform_use (surface.domain (), 0.0f, 1.0f),
      .seed = 0xfeed1234U });

  MOPPE_CHECK (game::plan_global_forest (
                 surface, readings, test::dry_water (surface), 0x31415926U)
                 .sites.empty ());
}

MOPPE_TEST (open_stands_and_snags_can_survive_without_a_closed_canopy) {
  using namespace moppe;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    33, 33, spatial_extent_in_metres (Vec3 (160, 0, 160))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (80.f * u::m));
  map::rebuild_geometry (surface);
  map::SurfaceReadings readings (surface.domain ());
  const auto water = test::dry_water (surface);
  const auto grow = [&] {
    return game::plan_global_forest (surface, readings, water, 0x96c41d2bU);
  };
  MOPPE_CHECK (grow ().sites.empty ());

  // The sparse treeline has its own population. A trail keeps it clear.
  std::ranges::fill (spatial::get<map::mountain_birch_abundance> (readings),
                     1.f * map::mountain_birch_abundance[one]);
  const auto fell = grow ();
  MOPPE_CHECK (fell.sites.size () > 100);
  for (const auto& site : fell.sites)
    MOPPE_CHECK (site.form == game::ForestForm::FellBirch);
  std::ranges::fill (spatial::get<map::trail_influence> (readings),
                     1.f * map::trail_influence[one]);
  MOPPE_CHECK (grow ().sites.empty ());

  // Fire leaves full-grown dead trees. A young stand cannot turn these
  // into saplings, even before the canopy grows back.
  std::ranges::fill (spatial::get<map::mountain_birch_abundance> (readings),
                     0.f * map::mountain_birch_abundance[one]);
  std::ranges::fill (spatial::get<map::trail_influence> (readings),
                     0.f * map::trail_influence[one]);
  std::ranges::fill (spatial::get<map::burn_recency> (readings),
                     1.f * map::burn_recency[one]);
  const auto burnt = grow ();
  MOPPE_CHECK (burnt.sites.size () > 100);
  for (const auto& site : burnt.sites) {
    MOPPE_CHECK (site.form == game::ForestForm::Snag);
    MOPPE_CHECK (site.age == game::ForestAge::Mature ||
                 site.age == game::ForestAge::Ancient);
  }
}

MOPPE_TEST (global_forest_population_has_a_periodic_hard_core) {
  using namespace moppe;
  constexpr meters_t period = 160.0f * u::m;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65,
    65,
    spatial_extent_in_metres (
      Vec3 (meters_value (period), 0, meters_value (period)))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (0.42f * 180.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  map::SurfaceReadings readings = test::complete_readings (surface);
  std::ranges::fill (spatial::get<map::forest_cover> (readings),
                     1.0f * map::forest_cover[mp_units::one]);

  const game::ForestPlan plan = game::plan_global_forest (
    surface, readings, test::dry_water (surface), 0x96c41d2bU);
  MOPPE_CHECK (plan.sites.size () > 700);
  for (std::size_t i = 0; i < plan.sites.size (); ++i)
    for (std::size_t j = i + 1; j < plan.sites.size (); ++j) {
      const displacement_t delta =
        plan.sites[i].position - plan.sites[j].position;
      const meters_t dx = mp_units::abs (x_of (delta));
      const meters_t dz = mp_units::abs (z_of (delta));
      const meters_t periodic_x = std::min (dx, period - dx);
      const meters_t periodic_z = std::min (dz, period - dz);
      MOPPE_CHECK (periodic_x * periodic_x + periodic_z * periodic_z >=
                   (4.0f - 1e-4f) * u::m * u::m);
    }
}

MOPPE_TEST (global_forest_keeps_its_roots_out_of_the_water) {
  using namespace moppe;
  constexpr float period = 160.0f;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (period, 0, period))));
  const auto ground =
    terrain::surface_elevation_point (0.42f * 180.0f * mp_units::si::metre);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     ground);
  map::rebuild_geometry (surface);
  map::SurfaceReadings readings = test::complete_readings (surface);
  std::ranges::fill (spatial::get<map::forest_cover> (readings),
                     1.0f * map::forest_cover[mp_units::one]);

  // A lake a metre deep fills the band 60 m < x < 100 m.
  terrain::WaterSheets water = test::dry_water (surface);
  const terrain::TerrainDomain& domain = surface.domain ();
  auto& level = spatial::get<terrain::surface_elevation> (water);
  for (std::size_t offset = 0; offset < domain.size (); ++offset) {
    const float x = period * static_cast<float> (offset % domain.width ()) /
                    static_cast<float> (domain.width ());
    if (x > 60.0f && x < 100.0f)
      level[offset] = ground + 1.0f * mp_units::si::metre;
  }

  const game::ForestPlan plan =
    game::plan_global_forest (surface, readings, water, 0x96c41d2bU);
  MOPPE_CHECK (plan.sites.size () > 300);
  for (const game::ForestSite& site : plan.sites) {
    const float x = position_value (site.position)[0];
    MOPPE_CHECK (x < 57.5f || x > 102.5f);
  }
}

MOPPE_TEST (global_forest_avoids_bare_bedrock_and_steep_cliffs) {
  using namespace moppe;
  constexpr float period = 160.0f;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (period, 0, period))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (0.42f * 180.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  map::SurfaceReadings readings = test::complete_readings (surface);
  std::ranges::fill (spatial::get<map::forest_cover> (readings),
                     1.0f * map::forest_cover[mp_units::one]);
  std::ranges::fill (spatial::get<map::pine_abundance> (readings),
                     1.0f * map::pine_abundance[mp_units::one]);
  // Expose bare granite bedrock across the entire surface.
  std::ranges::fill (spatial::get<map::bedrock_exposure> (readings),
                     0.65f * map::bedrock_exposure[mp_units::one]);
  const game::ForestPlan bare_rock = game::plan_global_forest (
    surface, readings, test::dry_water (surface), 0x96c41d2bU);
  MOPPE_CHECK (bare_rock.sites.empty ());
}

MOPPE_TEST (baked_forest_plan_round_trips_and_rejects_bad_identity) {
  using namespace moppe;
  const std::filesystem::path path =
    std::filesystem::temp_directory_path () / "moppe-forest-plan-test.bin";
  const spatial_extent_t period = spatial_extent_in_metres (Vec3 (640, 0, 480));
  game::ForestPlan plan;
  plan.period = period;
  plan.sites.push_back (
    { .position = position (Vec3 (12, 34, 56)),
      .normal = Vec3 (0, 1, 0) * terrain::terrain_normal[mp_units::one],
      .cover = 0.7f * map::forest_cover[mp_units::one],
      .moisture = 0.4f * map::surface_moisture[mp_units::one],
      .size = 1.2f * game::tree_size_factor[mp_units::one],
      .seed = 1234,
      .form = game::ForestForm::Conifer,
      .age = game::ForestAge::Ancient });

  game::save_forest_plan (plan, 99, path.string ());
  const std::optional<game::ForestPlan> restored =
    game::try_load_forest_plan (path.string (), 99, period);
  MOPPE_CHECK (restored.has_value ());
  MOPPE_CHECK (restored->sites.size () == 1);
  MOPPE_CHECK (restored->sites[0].seed == 1234);
  MOPPE_CHECK (restored->sites[0].form == game::ForestForm::Conifer);
  MOPPE_CHECK (restored->sites[0].age == game::ForestAge::Ancient);
  MOPPE_CHECK_NEAR (
    position_value (restored->sites[0].position)[1], 34.0f, 0.0f);
  MOPPE_CHECK (!game::try_load_forest_plan (path.string (), 100, period));

  std::ofstream (path, std::ios::binary | std::ios::trunc).put ('x');
  MOPPE_CHECK (!game::try_load_forest_plan (path.string (), 99, period));
  std::filesystem::remove (path);
}

// The production seam carries semantic individuals once. It must not bake or
// retain complete tree meshes: projected detail belongs to the object/mesh
// stages, where reusable organs can be expanded only when visible.
MOPPE_TEST (forest_uploads_typed_individuals_without_baking_tree_meshes) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (2400, 0, 2400))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       0.42f * 180.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  const map::SurfaceReadings readings = test::complete_readings (
    surface,
    { .moisture = test::uniform_moisture (surface.domain (), 0.48f),
      .seed = 0xdecafbadU });

  test::RecordingRenderer renderer;
  game::ForestLandscape forest;
  forest.rebuild (
    renderer, surface, readings, test::dry_water (surface), 0xa511e9b3U);

  MOPPE_CHECK (forest.tree_count () > 1000);
  MOPPE_CHECK (renderer.forest_instances.size () == forest.tree_count ());
  MOPPE_CHECK (renderer.baked_vertex_counts.empty ());
  MOPPE_CHECK (forest.resident_bytes () ==
               forest.tree_count () * sizeof (render::ForestInstance));
  MOPPE_CHECK (extent_value (renderer.forest_setup.period)[0] == 2400.0f);

  std::array<bool, 4> ages {};
  for (const render::ForestInstance& tree : renderer.forest_instances) {
    MOPPE_CHECK (tree.height > 0.0f * u::m);
    MOPPE_CHECK (tree.crown_radius > 0.0f * u::m);
    MOPPE_CHECK (tree.canopy_cover >= 0.0f * proportion[mp_units::one]);
    ages[static_cast<std::size_t> (tree.age)] = true;
  }
  MOPPE_CHECK (std::ranges::count (ages, true) >= 3);

  forest.draw (renderer);
  MOPPE_CHECK (renderer.forest_draws == 1);
}

MOPPE_TEST (open_grown_trees_spread_in_proportion_to_their_species) {
  using namespace moppe;
  using namespace mp_units;
  auto aspect = [] (game::ForestForm form, map::ForestCover cover) {
    game::ForestPlan plan;
    plan.period = spatial_extent_in_metres (Vec3 (240, 0, 240));
    plan.sites.push_back (
      { .position = position (Vec3 (120, 25, 120)),
        .normal = Vec3 (0, 1, 0) * terrain::terrain_normal[one],
        .cover = cover,
        .form = form });
    test::RecordingRenderer renderer;
    game::ForestLandscape forest;
    forest.rebuild (renderer, plan);
    MOPPE_CHECK (renderer.forest_instances.size () == 1);
    const auto& tree = renderer.forest_instances.front ();
    return tree.crown_radius / tree.height;
  };
  using enum game::ForestForm;
  const auto gap = 0.06f * map::forest_cover[one];
  const auto edge = 0.24f * map::forest_cover[one];
  const auto wood = 0.71f * map::forest_cover[one];
  MOPPE_CHECK (aspect (Oak, gap) > aspect (Oak, wood));
  MOPPE_CHECK (aspect (Oak, wood) > aspect (Broadleaf, gap));
  MOPPE_CHECK (aspect (Broadleaf, gap) > aspect (Pine, gap));
  MOPPE_CHECK (aspect (Pine, gap) > aspect (Conifer, gap));
  MOPPE_CHECK (aspect (Conifer, gap) > aspect (Conifer, wood));
  MOPPE_CHECK (aspect (Broadleaf, gap) > aspect (Broadleaf, edge));
  MOPPE_CHECK (aspect (Broadleaf, edge) > aspect (Broadleaf, wood));
  MOPPE_CHECK_NEAR (aspect (FellBirch, gap).numerical_value_in (one),
                    aspect (FellBirch, wood).numerical_value_in (one),
                    1e-5f);
}

MOPPE_TEST (foliage_spheres_reach_past_the_projected_centre_at_wide_angles) {
  using namespace moppe;
  using nhal::core::frustum_radius_scale;
  auto view = Mat4::perspective_reversed (90.f * u::deg, 2, .1f, 5000);
  const auto sides = frustum_radius_scale (view);
  // A 2 m patch centred at (23.5, 0, -10) includes (23, 0, -11.6).
  // Its centre is 1.75 clip units beyond the right edge. Using just
  // the projected x radius would reject it as soon as the gap exceeds 1.
  constexpr auto radius = 2.f * u::m;
  const auto reach = radius * sides[0].numerical_value_in (one);
  MOPPE_CHECK (reach > 1.75f * u::m);
  MOPPE_CHECK (reach < 2.25f * u::m);
  MOPPE_CHECK_NEAR (sides[1].numerical_value_in (one), std::sqrt (2.f), 1e-5f);
  const auto lanes = nhal::core::frustum_cull_lanes (view, 900.f * u::px);
  MOPPE_CHECK (lanes[0] == sides[0].numerical_value_in (one));
  MOPPE_CHECK (lanes[1] == sides[1].numerical_value_in (one));
  MOPPE_CHECK_NEAR (lanes[2] * lanes[3], 900.f, 1e-3f);

  // An off-axis lens can have a different normal on either side.
  for (const float shift : { -.4f, .4f }) {
    view.set (2, 0, shift);
    const auto pad = frustum_radius_scale (view)[0].numerical_value_in (one);
    MOPPE_CHECK_NEAR (pad, std::hypot (.5f, 1.4f), 1e-5f);
  }
  // The orthographic sun still gets its original tight bounds.
  const auto sun = frustum_radius_scale (Mat4::ortho (-8, 8, -4, 4, 0, 100));
  MOPPE_CHECK_NEAR (sun[0].numerical_value_in (one), .125f, 1e-5f);
  MOPPE_CHECK_NEAR (sun[1].numerical_value_in (one), .25f, 1e-5f);
}

MOPPE_TEST (occlusion_covers_the_near_side_of_an_off_axis_crown) {
  using namespace moppe;
  // A wide lens, including the subpixel shifts in the depth buffer and
  // a larger off-axis shift. Check the same bound as hzb-occluded against
  // the exact projection of points on the sphere.
  for (const magnitude_t shift :
       { -.25f * one, -.001f * one, .001f * one, .25f * one }) {
    auto view = Mat4::perspective_reversed (90.f * u::deg, 2, .1f, 5000);
    view.set (2, 0, scalar_value (shift));
    view.set (2, 1, scalar_value (-shift));
    const auto lanes = nhal::core::hzb_cull_lanes (view);
    constexpr meters_t radius = 2.f * u::m;
    const auto project = [&] (displacement_t offset, int row) -> meters_t {
      return (dot (displacement_value (offset),
                   nhal::core::projection_row (view, row)) +
              view.at (3, row)) *
             u::m;
    };
    const displacement_t centre = displacement (Vec3 (14, -6, -10));
    const auto w = project (centre, 3);
    const meters_t nearest = w - radius * lanes[3];
    const auto z = (project (centre, 2) + radius * lanes[2]) / nearest;
    for (const auto& axis : { Vec3 (0, 0, 1),
                              Vec3 (1, 0, 1),
                              Vec3 (-1, 0, 1),
                              Vec3 (0, 1, 1),
                              Vec3 (0, -1, 1) }) {
      const direction_t direction = unit_direction (axis / length (axis));
      const displacement_t point = centre + along (direction, radius);
      const auto pw = project (point, 3);
      MOPPE_CHECK (project (point, 2) / pw <= z + 1e-6f * one);
      for (int i : { 0, 1 }) {
        const auto n = project (centre, i) / w;
        const auto b = n * lanes[3];
        const auto bound = radius * sqrt (lanes[i] * one + b * b) / nearest;
        MOPPE_CHECK (abs (project (point, i) / pw - n) <= bound);
      }
    }
  }
}

MOPPE_TEST (forest_tiles_include_visible_trees_across_periodic_seams) {
  using namespace moppe;
  using Grid = nhal::detail::ForestGrid;
  std::vector<render::ForestInstance> trees;
  constexpr meters_t period = 4096.f * u::m;
  // A dense tile to exercise multiple workgroups and a sparse world
  // whose neighbouring tiles cross both the origin and the antipode.
  for (unsigned i = 0; i < 20000; ++i) {
    const meters_t extent = i < 300 ? 111.f * u::m : period;
    const meters_t x = fmod (i * 1949.25f * u::m, extent);
    const meters_t z = fmod (i * 1277.75f * u::m, extent);
    trees.push_back (
      { .root = at_height (plan_position (x, z), float (i % 47) * u::m),
        .height = (8.f + i % 43) * u::m,
        .crown_radius = (1.f + i % 9) * u::m });
  }
  Grid grid;
  const auto order = grid.build (trees, plan_extent (period, period));
  const auto check = [&] (const Mat4& matrix, Vec3 eye, bool shadow) {
    const auto blocks =
      grid.visible_blocks (matrix, position (eye), 1080.f * u::px, shadow);
    std::vector<bool> selected (trees.size ());
    for (const auto& [first, count] : blocks) {
      MOPPE_CHECK (count > 0 && count <= 64 && first + count <= order.size ());
      for (unsigned n = first; n < first + count; ++n) {
        MOPPE_CHECK (!selected[order[n]]);
        selected[order[n]] = true;
      }
    }
    MOPPE_CHECK (std::ranges::count (selected, true) < trees.size ());
    const auto [sx, sy] = nhal::core::frustum_radius_scale (matrix);
    const float ry = Grid::row_length (matrix, 1);
    const float rz = Grid::row_length (matrix, 2);
    unsigned visible = 0;
    for (size_t i = 0; i < trees.size (); ++i) {
      const auto& tree = trees[i];
      Vec3 p = position_value (tree.root);
      p[0] = terrain::nearest_image (p[0], eye[0], meters_value (period));
      p[2] = terrain::nearest_image (p[2], eye[2], meters_value (period));
      p[1] += .52f * meters_value (tree.height);
      const auto clip = [&] (int r) {
        return p[0] * matrix.element (r) + p[1] * matrix.element (4 + r) +
               p[2] * matrix.element (8 + r) + matrix.element (12 + r);
      };
      const meters_t crown = tree.crown_radius;
      const meters_t bound = .55f * tree.height + 1.4f * crown;
      const auto radius = meters_value (bound);
      const float w = clip (3);
      if (w <= -radius ||
          std::abs (clip (0)) >= w + radius * sx.numerical_value_in (one) ||
          std::abs (clip (1)) >= w + radius * sy.numerical_value_in (one))
        continue;
      if (shadow ? (clip (2) < -radius * rz || clip (2) > w + radius * rz)
                 : (crown * ry * 1080 < 4 * length (p - eye) * u::m))
        continue;
      ++visible;
      MOPPE_CHECK (selected[i]);
    }
    MOPPE_CHECK (visible > 0);
  };
  for (Vec3 eye : { Vec3 (33, 70, 4090), Vec3 (-17321, 130, 17519) }) {
    const auto camera =
      Mat4::look_at (eye, eye + Vec3 (1, -.1f, 1), Vec3 (0, 1, 0));
    check (Mat4::perspective_reversed (64.f * u::deg, 1.7f, .1f, 5000) * camera,
           eye,
           false);
    const auto sun =
      Mat4::look_at (eye + Vec3 (435, 800, 728), eye, Vec3 (0, 1, 0));
    for (meters_t coverage : { 200.f * u::m, 1650.f * u::m }) {
      const auto span = meters_value (coverage);
      check (
        Mat4::ortho (-span, span, -span, span, -5000, 5000) * sun, eye, true);
    }
  }
}

MOPPE_TEST (tree_felling_follows_the_block_from_queue_to_pool) {
  using Block = moppe::nhal::detail::ForestBlock;
  std::vector<Block> pending (2);
  pending[0].number = 72;
  pending[1].number = 4;
  for (std::uint32_t i = 0; i < Block::size; ++i)
    pending[0].plant (i, 900u + i);
  pending[1].plant (0, 0);
  pending[1].plant (1, ~0u);
  int hits = 0;
  const auto bury = [&] (Block::Address at) {
    ++hits;
    MOPPE_CHECK (at.row == 65 && at.slot == 4 * 64 + 1);
  };
  MOPPE_CHECK (Block::fell (pending, ~0u, bury));
  auto resident = std::move (pending);
  MOPPE_CHECK (!Block::fell (resident, ~0u, bury));
  MOPPE_CHECK (!Block::fell (resident, 8, bury));
  MOPPE_CHECK (Block::fell (resident, 0, [&] (Block::Address at) {
    ++hits;
    MOPPE_CHECK (at.row == 64 && at.slot == 4 * 64);
  }));
  MOPPE_CHECK (Block::fell (resident, 963, [&] (Block::Address at) {
    ++hits;
    MOPPE_CHECK (at.row == 63 && at.slot == 72 * 64 + 63);
  }));
  MOPPE_CHECK (hits == 3);
}

MOPPE_TEST (streaming_forest_grid_culls_and_evicts_sparse_tiles) {
  using namespace moppe;
  using Grid = nhal::detail::ForestGrid;
  constexpr meters_t period = 2048.0f * u::m;
  Grid grid;
  grid.init_streaming (plan_extent (period, period), 16, 16);

  const std::array<Grid::Block, 2> near_blocks { { { 512u, 64u },
                                                   { 1024u, 17u } } };
  const std::array<Grid::Block, 1> far_blocks { { { 2048u, 32u } } };
  constexpr Grid::Bounds bounds {
    10.f * u::m, 35.f * u::m, 22.f * u::m, 5.f * u::m
  };
  grid.set_tile (0, 0, near_blocks, 81u, bounds);
  grid.set_tile (8, 8, far_blocks, 32u, bounds);
  MOPPE_CHECK (grid.resident_tile_count () == 2u);
  MOPPE_CHECK (grid.resident_tree_count () == 113u);

  const Vec3 eye (64.0f, 25.0f, 64.0f);
  const Mat4 view =
    Mat4::perspective_reversed (64.0f * u::deg, 1.6f, 0.1f, 5000.0f) *
    Mat4::look_at (eye, eye + Vec3 (1.0f, 0.0f, 1.0f), Vec3 (0.0f, 1.0f, 0.0f));
  const auto visible =
    grid.visible_blocks (view, position (eye), 1080.f * u::px, false);
  MOPPE_CHECK (visible.size () >= 2u);
  MOPPE_CHECK (std::ranges::find (visible, Grid::Block { 512u, 64u }) !=
               visible.end ());
  MOPPE_CHECK (std::ranges::find (visible, Grid::Block { 1024u, 17u }) !=
               visible.end ());

  grid.evict_tile (0, 0);
  MOPPE_CHECK (grid.resident_tile_count () == 1u);
  MOPPE_CHECK (grid.resident_tree_count () == 32u);
  const auto after_evict =
    grid.visible_blocks (view, position (eye), 1080.f * u::px, false);
  MOPPE_CHECK (std::ranges::find (after_evict, Grid::Block { 512u, 64u }) ==
               after_evict.end ());
}

MOPPE_TEST (tree_shadow_culling_keeps_every_visible_receiver) {
  using namespace moppe;
  const position_t eye = position (Vec3 (0, 0, 0));
  const direction_t up = unit_direction (Vec3 (0, 1, 0));
  const displacement_t offset = displacement (Vec3 (-25, 16, 5));
  const auto proj = Mat4::perspective_reversed (90.f * u::deg, 1, .1f, 5000);
  const auto camera =
    proj *
    Mat4::look_at (position_value (eye), Vec3 (0, 0, 1), direction_value (up));
  const auto light = Mat4::ortho (-80, 80, -80, 80, -2000, 2000);
  const auto accepts = [offset] (const auto& planes) {
    return [planes, offset] (displacement_t p) {
      for (const auto& edge : planes) {
        const auto n = Vec3 (edge[0], edge[1], edge[2]);
        if (dot (n, displacement_value (p - offset)) + edge[3] < -1e-3f)
          return false;
      }
      return true;
    };
  };
  const auto tests = [&] (direction_t sun) {
    const auto map = light * Mat4::look_at (direction_value (sun),
                                            position_value (eye),
                                            direction_value (up));
    return accepts (nhal::detail::forest_receiver_planes (
      camera, map, displacement_value (offset)));
  };
  const auto casts = [&] (direction_t sun) {
    return accepts (nhal::detail::forest_caster_planes (
      camera, sun, displacement_value (offset)));
  };
  // A caster anywhere along a light ray through a visible point
  // is a candidate, even behind the viewer or on a frustum edge.
  for (const auto& axis :
       { Vec3 (9, 2, -7), Vec3 (-7, 5, 1), Vec3 (0, 2, 9), Vec3 (1, 1, 1) }) {
    const direction_t sun = unit_direction (normalized (axis));
    const auto keeps = tests (sun);
    for (const int x : { -1, 0, 1 })
      for (const int y : { -1, 0, 1 }) {
        const displacement_t receiver = displacement (Vec3 (x, y, 1) * 35);
        for (const meters_t reach :
             { -160.f * u::m, 0.f * u::m, 500.f * u::m }) {
          const auto caster = receiver + along (sun, reach);
          MOPPE_CHECK (keeps (caster));
          if (reach >= meters_t {})
            MOPPE_CHECK (casts (sun) (caster));
        }
      }
  }
  const auto side = tests (unit_direction (Vec3 (1, 0, 0)));
  MOPPE_CHECK (side (displacement (Vec3 (250, 12, 20))));
  MOPPE_CHECK (!side (displacement (Vec3 (0, 25, 20))));
  MOPPE_CHECK (!side (displacement (Vec3 (1, 0, -20))));
  const auto aligned = tests (unit_direction (Vec3 (0, 0, 1)));
  const auto behind = displacement (Vec3 (0, 0, -20));
  MOPPE_CHECK (aligned (behind));
  // Looking at the sun, a tree behind the camera can never shade a
  // visible receiver. Looking away, it can.
  MOPPE_CHECK (!casts (unit_direction (Vec3 (0, 0, 1))) (behind));
  MOPPE_CHECK (casts (unit_direction (Vec3 (0, 0, -1))) (behind));
}

MOPPE_TEST (forest_coverage_distinguishes_clearings_from_waiting_tiles) {
  using namespace moppe;
  using Grid = nhal::detail::ForestGrid;
  Grid grid;
  // 625 tiles around the world. The negative neighbour has index
  // 624 in map space but 31 in the camera's 32-wide lookup table.
  grid.init_streaming (plan_extent (80000.f * u::m, 80000.f * u::m), 625, 625);
  const Vec3 eye (2, 46, 5);
  constexpr int west = Grid::coverage_side - 1;
  const std::array<Grid::Block, 1> trees { { { 64u, 13u } } };
  constexpr Grid::Bounds bounds {
    1.f * u::m, 25.f * u::m, 16.f * u::m, 3.f * u::m
  };
  grid.set_tile (624, 0, trees, 13, bounds);
  grid.set_tile (0, 0, {}, 0, {});
  const auto initial = grid.update_coverage (eye, 10);
  MOPPE_CHECK (initial[west] == 1.0f);
  MOPPE_CHECK (initial[0] == 1.0f);
  MOPPE_CHECK (initial[1] == 0.0f);
  MOPPE_CHECK (grid.resident_tree_count () == 13);

  grid.set_tile (4, 0, trees, 13, bounds, 11);
  const auto early = grid.update_coverage (eye, 11);
  const auto later = grid.update_coverage (eye, 21);
  const auto ready = grid.update_coverage (eye, 50);
  MOPPE_CHECK (0.0f < early[4] && early[4] < later[4]);
  MOPPE_CHECK (later[4] < 1.0f && ready[4] == 1.0f);
  grid.evict_tile (-1, 0);
  grid.evict_tile (0, 0);
  const auto gone = grid.update_coverage (eye, 51);
  MOPPE_CHECK (gone[west] == 0.0f && gone[0] == 0.0f);
  MOPPE_CHECK (gone[4] == 1.0f);
  MOPPE_CHECK (grid.resident_tile_count () == 1u);

  // The camera jumps to a new foreground tile then immediately
  // backs away. A tree already seen at full strength must stay put.
  const Vec3 inset (512, 46, 5);
  grid.set_tile (5, 0, trees, 13, bounds, 52);
  MOPPE_CHECK (grid.update_coverage (inset, 52)[5] == 1.0f);
  MOPPE_CHECK (grid.update_coverage (eye, 53)[5] == 1.0f);

  // A tree count with no allocated storage is still missing.
  grid.set_tile (5, 0, {}, 13, bounds);
  MOPPE_CHECK (grid.update_coverage (eye, 54)[5] == 0.0f);
  MOPPE_CHECK (grid.resident_tree_count () == 13);
}

MOPPE_TEST (low_resolution_forest_reaches_the_stand_handoff) {
  using namespace moppe;
  using Grid = nhal::detail::ForestGrid;
  Grid grid;
  grid.init_streaming (plan_extent (4096.f * u::m, 4096.f * u::m), 32, 32);
  const std::array<Grid::Block, 1> trees { { { 0u, 12u } } };
  grid.set_tile (
    0, 4, trees, 12, { 10.f * u::m, 25.f * u::m, 16.f * u::m, 2.f * u::m });
  const Vec3 eye (64, 15, 64);
  const auto view =
    Mat4::perspective_reversed (86.f * u::deg, 1.7f, .1f, 5000) *
    Mat4::look_at (eye, eye + Vec3 (0, 0, 1), Vec3 (0, 1, 0));
  const auto blocks = grid.visible_blocks (
    view, position (eye), 288.f * u::px, false, false, 550.f * u::m);
  MOPPE_CHECK (blocks.size () == 1);
  MOPPE_CHECK (blocks.front () == trees[0]);
}

MOPPE_TEST (tile_local_forest_is_deterministic_collision_free_and_fells) {
  using namespace moppe;
  constexpr meters_t period = 256.0f * u::m;
  const auto extent = spatial_extent_in_metres (
    Vec3 (meters_value (period), 200.0f, meters_value (period)));
  map::SurfaceGeometry surface (terrain::TerrainDomain (33, 33, extent));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (80.0f * u::m));
  map::rebuild_geometry (surface);
  map::SurfaceReadings readings = test::complete_readings (
    surface,
    { .moisture = test::uniform_moisture (surface.domain (), 0.45f),
      .seed = 0x42424242U });
  std::ranges::fill (spatial::get<map::forest_cover> (readings),
                     0.85f * map::forest_cover[one]);
  // Equal numbers of mature pine and fell birch have very different crowns.
  std::ranges::fill (spatial::get<map::spruce_abundance> (readings),
                     0.0f * map::spruce_abundance[one]);
  std::ranges::fill (spatial::get<map::pine_abundance> (readings),
                     0.5f * map::pine_abundance[one]);
  std::ranges::fill (spatial::get<map::birch_abundance> (readings),
                     0.0f * map::birch_abundance[one]);
  std::ranges::fill (spatial::get<map::mountain_birch_abundance> (readings),
                     0.5f * map::mountain_birch_abundance[one]);
  std::ranges::fill (spatial::get<map::sphagnum_abundance> (readings),
                     0.0f * map::sphagnum_abundance[one]);
  std::ranges::fill (spatial::get<map::burn_recency> (readings),
                     0.0f * map::burn_recency[one]);
  std::ranges::fill (spatial::get<map::stand_recovery> (readings),
                     1.0f * map::stand_recovery[one]);
  terrain::WaterSheets water = test::dry_water (surface);
  terrain::FloodField flood { .surface = terrain::FloodSurface::unallocated (
                                surface.domain ()) };
  terrain::LakeCensus lakes;
  terrain::DrainageGraph drainage {
    .readings = terrain::DrainageReadings::unallocated (surface.domain ())
  };
  terrain::RiverNetwork rivers;
  terrain::TrailNetwork trails { .domain = surface.domain (),
                                 .use = terrain::TrailUseMap::unallocated (
                                   surface.domain ()) };
  terrain::RoadNetwork roads;
  const auto lane = [&] (terrain::WayTier tier, meters_t z) {
    terrain::Road road { .kind = terrain::Road::Kind::Road, .tier = tier };
    for (int k = 0; k <= 4; ++k) {
      road.points.push_back (plan_position (64.0f * k * u::m, z));
      road.heights.push_back (terrain::surface_elevation_point (80.0f * u::m));
    }
    roads.roads.push_back (std::move (road));
  };
  lane (terrain::WayTier::ForestTrack, 62.0f * u::m);
  lane (terrain::WayTier::Highway, 180.0f * u::m);
  game::ForestPlan empty_plan;
  empty_plan.period = extent;
  game::WorldParams params;
  params.map_size = extent;
  params.resolution = 33;
  params.water_level = 20.0f * u::m;
  terrain::WorldRecipe recipe =
    terrain::make_world_recipe (extent,
                                33,
                                terrain::Seed { 77 },
                                20.0f * u::m,
                                terrain::TerrainGenerationProfile::Fast);
  game::GeneratedWorld generated (params,
                                  recipe,
                                  std::move (surface),
                                  game::Hydrology (std::move (flood),
                                                   std::move (lakes),
                                                   std::move (drainage),
                                                   std::move (rivers)),
                                  std::move (water),
                                  std::move (trails),
                                  std::move (readings),
                                  std::move (roads),
                                  std::move (empty_plan));
  generated.enter_play_fields (true);

  const game::GlobalStandRasters stand =
    game::synthesize_global_stand (generated, 0x13572468U);
  {
    namespace fs = std::filesystem;
    const auto file = fs::temp_directory_path () / "moppe-stand-test.bin";
    fs::remove (file);
    game::PlacesPlan places;
    places.period = plan_extent (period, period);
    places.track.resize (65 * 65);
    const auto bake = [&] {
      return game::synthesize_global_stand (
        generated, 0x13572468U, &places, { .cache = file.string () });
    };
    const auto check_stand = [&] (const game::GlobalStandRasters& actual) {
      MOPPE_CHECK (actual.closure_rgba == stand.closure_rgba);
      MOPPE_CHECK (actual.species_rgba == stand.species_rgba);
      MOPPE_CHECK (actual.litter == stand.litter);
      MOPPE_CHECK (actual.autumn.low == stand.autumn.low);
      MOPPE_CHECK (actual.autumn.span == stand.autumn.span);
    };
    check_stand (bake ());
    const auto size = fs::file_size (file);
    fs::last_write_time (
      file, fs::file_time_type::clock::now () - std::chrono::hours (1));
    const auto written = fs::last_write_time (file);
    check_stand (bake ());
    MOPPE_CHECK (fs::last_write_time (file) == written);
    // Two correct planes are insufficient. Repair a truncated litter map.
    fs::resize_file (file, size - 15);
    check_stand (bake ());
    MOPPE_CHECK (fs::file_size (file) == size);
    std::fill (places.track.begin (), places.track.end (), true);
    MOPPE_CHECK (bake ().closure_rgba != stand.closure_rgba);
    std::fill (places.track.begin (), places.track.end (), false);
    check_stand (bake ());
    places.clearings.push_back ({ position (Vec3 ()), 300 * u::m });
    MOPPE_CHECK (bake ().closure_rgba != stand.closure_rgba);
    fs::remove (file);
  }
  MOPPE_CHECK (stand.closure_size >= 256u);
  MOPPE_CHECK (stand.closure_rgba.size () ==
               std::size_t (stand.closure_size) * stand.closure_size * 4u);
  MOPPE_CHECK (stand.species_size == stand.closure_size);
  MOPPE_CHECK (stand.species_rgba.size () ==
               std::size_t (stand.species_size) * stand.species_size * 4u);
  MOPPE_CHECK (stand.litter.size () ==
               std::size_t (stand.litter_size) * stand.litter_size);
  MOPPE_CHECK (std::ranges::any_of (stand.closure_rgba,
                                    [] (std::uint8_t b) { return b > 0; }));
  bool saw_broadleaf = false;
  bool saw_autumn = false;
  bool saw_dilated_peak = false;
  for (std::size_t i = 0;
       i < std::size_t (stand.species_size) * stand.species_size;
       ++i) {
    const std::uint8_t mean_h = stand.closure_rgba[i * 4 + 1];
    const std::uint8_t dens = stand.closure_rgba[i * 4 + 2];
    const std::uint8_t broadleaf = stand.species_rgba[i * 4 + 0];
    const std::uint8_t pine = stand.species_rgba[i * 4 + 1];
    const std::uint8_t autumn = stand.species_rgba[i * 4 + 2];
    const std::uint8_t peak_h = stand.species_rgba[i * 4 + 3];
    // Broadleaf + pine share cannot exceed 100% (within 2-LSB rounding).
    MOPPE_CHECK (unsigned (broadleaf) + unsigned (pine) <= 257u);
    if (dens > 10u) {
      // Conservative 3x3 dilated peak height always encloses stand mean height.
      MOPPE_CHECK (peak_h >= mean_h);
      if (peak_h > mean_h)
        saw_dilated_peak = true;
    }
    if (broadleaf > 16u)
      saw_broadleaf = true;
    if (autumn > 16u)
      saw_autumn = true;
  }
  MOPPE_CHECK (saw_broadleaf);
  MOPPE_CHECK (saw_autumn);
  MOPPE_CHECK (saw_dilated_peak);

  const game::ForestStreamContext ctx {
    .generated = &generated,
    .places = nullptr,
    .fine_terrain = nullptr,
    .seed = 0x13572468U,
    .spacing = 5.0f * u::m,
  };
  const std::unordered_set<std::uint32_t> no_felled;
  std::vector<render::ForestInstance> all_trees;
  std::vector<render::ForestInstance> undergrowth;
  std::unordered_set<std::uint32_t> seen_ids;
  const auto canopy_only = [] (std::vector<render::ForestInstance>& trees,
                               std::vector<mov::Trunk>& trunks) {
    std::erase_if (trees, [] (const auto& t) { return !t.in_canopy (); });
    std::erase_if (trunks, [] (const auto& t) {
      return t.tree_index == mov::Trunk::no_tree;
    });
  };
  mov::TrunkField trunk_field;
  trunk_field.set_trunks ({}, plan_extent (period, period));

  for (int tz = 0; tz < 2; ++tz) {
    for (int tx = 0; tx < 2; ++tx) {
      std::vector<render::ForestInstance> first;
      std::vector<render::ForestInstance> second;
      std::vector<mov::Trunk> trunks;
      game::plan_forest_tile (
        ctx, stand.autumn, 2, 2, tx, tz, no_felled, first, &trunks);
      game::plan_forest_tile (
        ctx, stand.autumn, 2, 2, tx, tz, no_felled, second);
      MOPPE_CHECK (first.size () == second.size ());
      for (std::size_t i = 0; i < first.size (); ++i)
        if (!first[i].in_canopy ()) {
          MOPPE_CHECK (first[i].id == second[i].id);
          MOPPE_CHECK (seen_ids.insert (first[i].id).second);
          undergrowth.push_back (first[i]);
        }
      canopy_only (first, trunks);
      std::erase_if (second, [] (const auto& t) { return !t.in_canopy (); });
      MOPPE_CHECK (first.size () == second.size ());
      MOPPE_CHECK (first.size () == trunks.size ());
      for (std::size_t i = 0; i < first.size (); ++i) {
        MOPPE_CHECK (first[i].id != 0u);
        MOPPE_CHECK (first[i].id == second[i].id);
        MOPPE_CHECK (first[i].seed == second[i].seed);
        MOPPE_CHECK (seen_ids.insert (first[i].id).second);
        MOPPE_CHECK (trunks[i].tree_index == first[i].id);
        // A trunk stands where the picture shows it, however it leans.
        const auto& stem = direction_value (trunks[i].axis);
        for (const int lane : { 0, 1 }) {
          const grade_t lean = first[i].lean[lane];
          const grade_t drawn =
            lean + .08f *
                     first[i].ground_normal.numerical_value_in (one)[2 * lane] *
                     grade[one];
          MOPPE_CHECK (abs (lean) < .4f * grade[one]);
          MOPPE_CHECK_NEAR (
            stem[2 * lane] / stem[1], drawn.numerical_value_in (one), 1e-4f);
        }
      }
      const auto key =
        (static_cast<std::uint64_t> (static_cast<std::uint32_t> (tx)) << 32) |
        static_cast<std::uint32_t> (tz);
      trunk_field.set_tile_trunks (key, trunks);
      all_trees.insert (all_trees.end (), first.begin (), first.end ());
    }
  }
  MOPPE_CHECK (all_trees.size () > 300u);
  MOPPE_CHECK (trunk_field.trunk_count () == all_trees.size ());

  // The two verges have different widths. The old fixed 4.35 m
  // clearing kept trees too far back along tracks, but left some
  // standing on the highway shoulder.
  // Beside a road the pines reach for the open strip, whichever
  // side they stand on.
  std::array<meters_t, 2> gained {};
  std::array<int, 2> beside {};
  for (const auto& tree : all_trees) {
    const auto spot = plan (tree.root);
    const auto road = generated.road_surface ().nearest (spot);
    if (!road.found || tree.species != render::ForestSpecies::Pine ||
        abs (road.across) - road.half_width - road.shoulder > 4.f * u::m)
      continue;
    const auto top = generated.road_surface ().nearest (plan_position (
      x_of (spot) + 20.f * u::m * tree.lean[0].numerical_value_in (one),
      z_of (spot) + 20.f * u::m * tree.lean[1].numerical_value_in (one)));
    const int side = road.across < 0.f * u::m;
    gained[side] += abs (road.across) - abs (top.across);
    ++beside[side];
  }
  for (const int side : { 0, 1 }) {
    MOPPE_CHECK (beside[side] > 0);
    MOPPE_CHECK (gained[side] > .1f * u::m * float (beside[side]));
  }

  bool reclaimed = false;
  for (const auto& tree : all_trees) {
    const auto road = generated.road_surface ().nearest (plan (tree.root));
    if (!road.found)
      continue;
    const auto edge = road.half_width + road.shoulder;
    MOPPE_CHECK (abs (road.across) >= edge + 0.6f * u::m);
    if (road.tier == terrain::WayTier::ForestTrack &&
        abs (road.across) < 4.35f * u::m)
      reclaimed = true;
  }
  MOPPE_CHECK (reclaimed);

  // Young trees and logs keep off the road too, a log at both ends.
  std::size_t logs = 0;
  for (const auto& plant : undergrowth) {
    const Vec3 given = plant.ground_normal.numerical_value_in (one);
    const bool dead = plant.species == render::ForestSpecies::Snag;
    MOPPE_CHECK (dead == (length (given) > 1.5f));
    const bool log = dead && normalized (given)[1] < 0.6f;
    logs += log;
    const position_t tip =
      log ? plant.root + quantity_cast<isq::position_vector> (along (
                           unit_direction (normalized (given)), plant.height))
          : plant.root;
    for (const position_t& end : { plant.root, tip }) {
      const auto road = generated.road_surface ().nearest (plan (end));
      if (road.found)
        MOPPE_CHECK (abs (road.across) > road.half_width + road.shoulder);
    }
  }
  MOPPE_CHECK (logs > 0u);
  MOPPE_CHECK (undergrowth.size () > logs);

  // The aerial mixture should match the visible area of the individual
  // crowns, including the wider pine silhouette and species opacity.
  square_meters_t birch_area = 0.0f * u::m * u::m;
  square_meters_t pine_area = birch_area;
  for (const auto& tree : all_trees) {
    const auto area = tree.crown_radius * tree.crown_radius;
    if (tree.species == render::ForestSpecies::FellBirch)
      birch_area += area * 0.45f;
    else {
      MOPPE_CHECK (tree.species == render::ForestSpecies::Pine);
      pine_area += area * 1.22f * 1.22f * 0.52f;
    }
  }
  double broadleaf_sum = 0;
  for (std::size_t i = 0; i < stand.species_rgba.size (); i += 4)
    broadleaf_sum += stand.species_rgba[i] / 255.0;
  const auto stand_share = broadleaf_sum / (stand.species_rgba.size () / 4);
  const auto tree_share =
    (birch_area / (birch_area + pine_area)).numerical_value_in (one);
  MOPPE_CHECK (std::abs (stand_share - tree_share) < 0.05);

  // Hard-core separation holds across tile boundaries and periodic seams.
  const square_meters_t min_sep_sq = (2.0f * u::m) * (2.0f * u::m);
  for (std::size_t i = 0; i < all_trees.size (); ++i) {
    const plan_position_t a = plan (all_trees[i].root);
    for (std::size_t j = i + 1; j < all_trees.size (); ++j) {
      const plan_position_t b = plan (all_trees[j].root);
      const meters_t dx =
        terrain::minimum_image_delta (x_of (a) - x_of (b), period);
      const meters_t dz =
        terrain::minimum_image_delta (z_of (a) - z_of (b), period);
      MOPPE_CHECK (dx * dx + dz * dz >= min_sep_sq - 1e-3f * u::m * u::m);
    }
  }

  // Felling removes a tree from TrunkField and prevents reload resurrection.
  const std::uint32_t target_id = all_trees.front ().id;
  MOPPE_CHECK (trunk_field.remove_tree (target_id));
  MOPPE_CHECK (trunk_field.trunk_count () == all_trees.size () - 1u);
  const std::unordered_set<std::uint32_t> felled { target_id };
  std::vector<render::ForestInstance> reloaded;
  game::plan_forest_tile (ctx, stand.autumn, 2, 2, 0, 0, felled, reloaded);
  MOPPE_CHECK (std::ranges::none_of (
    reloaded, [target_id] (const render::ForestInstance& t) {
      return t.id == target_id;
    }));

  // Two retained shade trees share a clearing across the world seam.
  // A disused farm still owns its seven IDs after the wild population.
  game::PlacesPlan planted { .period = plan_extent (period, period) };
  planted.farms.push_back ({
    .buildings = { { .kind = game::Building::Kind::house } },
    .kept = false,
  });
  planted.clearings.push_back ({ position (Vec3 (0, 80, 36)), 8.f * u::m });
  planted.plantings = {
    { plan_position (254.f, 36.f), 13.f * u::m, 3.1f * u::m },
    { plan_position (2.f, 36.f),
      17.f * u::m,
      4.f * u::m,
      render::ForestSpecies::Oak },
  };
  auto garden = ctx;
  garden.places = &planted;
  std::unordered_set<std::uint32_t> chopped;
  for (int tile : { -1, 0 }) {
    std::vector<mov::Trunk> stems;
    game::plan_forest_tile (
      garden, stand.autumn, 2, 2, tile, 0, chopped, reloaded, &stems);
    canopy_only (reloaded, stems);
    const auto& kept = planted.plantings[tile + 1];
    const auto it = std::ranges::find_if (
      reloaded, [&] (const auto& t) { return plan (t.root) == kept.at; });
    MOPPE_CHECK (it != reloaded.end ());
    MOPPE_CHECK (it->id > 2 * 51 * 51 + 7);
    MOPPE_CHECK (seen_ids.insert (it->id).second);
    MOPPE_CHECK (it->height == kept.height && it->species == kept.species);
    MOPPE_CHECK (it->crown_radius == kept.crown_radius);
    MOPPE_CHECK (stems.size () == reloaded.size ());
    MOPPE_CHECK (stems[it - reloaded.begin ()].tree_index == it->id);
    chopped.insert (it->id);
    game::plan_forest_tile (
      garden, stand.autumn, 2, 2, tile + 2, 0, chopped, reloaded, &stems);
    MOPPE_CHECK (std::ranges::none_of (
      reloaded, [&] (const auto& t) { return chopped.contains (t.id); }));
    MOPPE_CHECK (std::ranges::none_of (stems, [&] (const auto& trunk) {
      return chopped.contains (trunk.tree_index);
    }));
  }
}
