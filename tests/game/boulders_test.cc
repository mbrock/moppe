#include <moppe/game/boulders.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/map/surface.hh>

#include <tests/recording_renderer.hh>
#include <tests/surface_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

using namespace moppe;

namespace {
  constexpr std::size_t boulder_test_side = 129;
  constexpr float boulder_test_period = 640.0f;
  constexpr float boulder_test_ground = 75.0f;

  map::SurfaceGeometry boulder_test_plateau () {
    map::SurfaceGeometry surface = map::SurfaceGeometry (
      terrain::TerrainDomain (boulder_test_side,
                              boulder_test_side,
                              spatial_extent_in_metres (Vec3 (
                                boulder_test_period, 0, boulder_test_period))));
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       terrain::surface_elevation_point (boulder_test_ground *
                                                         mp_units::si::metre));
    map::rebuild_geometry (surface);
    return surface;
  }

  // Lattice columns run along x.
  float boulder_test_x (const terrain::TerrainDomain& domain,
                        std::size_t offset) {
    return static_cast<float> (domain.index (offset).column) *
           domain.spacing_x ().numerical_value_in (u::m);
  }

  // A trail runs north-south through the middle of the plateau.
  float boulder_test_trail (float x) {
    return std::max (0.0f, 1.0f - std::abs (x - 320.0f) / 14.0f);
  }

  // Dry ground everywhere but a deep lake in one band of columns.
  bool boulder_test_lake (float x) {
    return x > 450.0f && x < 520.0f;
  }

  // Bilinear reconstruction ramps the water across the lattice cell at each
  // shore; past that the lake is metres deep.
  bool boulder_test_deep_lake (float x) {
    return x > 458.0f && x < 517.0f;
  }

  // The waterline band is eight metres wide, as in a generated world.
  float boulder_test_waterline (float x) {
    return std::min ({ 8.0f, std::abs (x - 450.0f), std::abs (x - 520.0f) });
  }

  terrain::WaterSheets
  boulder_test_water (const map::SurfaceGeometry& surface) {
    const terrain::TerrainDomain& domain = surface.domain ();
    terrain::WaterSheets water (domain);
    auto& level = spatial::get<terrain::surface_elevation> (water);
    for (std::size_t offset = 0; offset < domain.size (); ++offset)
      level[offset] = terrain::surface_elevation_point (
        (boulder_test_ground +
         (boulder_test_lake (boulder_test_x (domain, offset)) ? 3.0f : -1.0f)) *
        mp_units::si::metre);
    return water;
  }

  map::SurfaceReadings
  boulder_test_readings (const map::SurfaceGeometry& surface) {
    const terrain::TerrainDomain& domain = surface.domain ();
    std::vector<float> trails (domain.size ());
    for (std::size_t offset = 0; offset < domain.size (); ++offset)
      trails[offset] = boulder_test_trail (boulder_test_x (domain, offset));
    std::vector<float> shore (domain.size ());
    for (std::size_t offset = 0; offset < domain.size (); ++offset)
      shore[offset] = boulder_test_waterline (boulder_test_x (domain, offset));
    const std::vector<float> home (domain.size (), 0.0f);
    return test::complete_readings (
      surface,
      { .waterline = test::waterline_map (domain, shore),
        .use = test::trail_use_map (domain, trails, home) });
  }

  // Sea level 50 m: the plateau stands 25 m above it, so the relief decides
  // whether it is upland erratic country or lowland.
  game::BoulderPlan boulder_test_plan (const map::SurfaceGeometry& surface,
                                       const map::SurfaceReadings& readings,
                                       const terrain::WaterSheets& water,
                                       std::uint32_t seed,
                                       float relief) {
    return game::plan_boulders (surface,
                                readings,
                                water,
                                terrain::RiverNetwork {},
                                seed,
                                terrain::surface_elevation_point (50.0f * u::m),
                                relief * u::m);
  }
}

MOPPE_TEST (boulder_plan_is_deterministic_for_a_seed) {
  const map::SurfaceGeometry surface = boulder_test_plateau ();
  const map::SurfaceReadings readings = boulder_test_readings (surface);
  const terrain::WaterSheets water = boulder_test_water (surface);
  const game::BoulderPlan first =
    boulder_test_plan (surface, readings, water, 0x51a7e5u, 30.0f);
  const game::BoulderPlan second =
    boulder_test_plan (surface, readings, water, 0x51a7e5u, 30.0f);
  const game::BoulderPlan other =
    boulder_test_plan (surface, readings, water, 0x0dd5eedu, 30.0f);
  MOPPE_CHECK (first.sites.size () > 100);
  MOPPE_CHECK (first.sites.size () == second.sites.size ());
  for (std::size_t i = 0; i < first.sites.size (); ++i) {
    MOPPE_CHECK (first.sites[i].seed == second.sites[i].seed);
    for (int axis = 0; axis < 3; ++axis)
      MOPPE_CHECK_NEAR (position_value (first.sites[i].centre)[axis],
                        position_value (second.sites[i].centre)[axis],
                        0.0f);
  }
  const auto different = [&] {
    if (other.sites.size () != first.sites.size ())
      return true;
    for (std::size_t i = 0; i < first.sites.size (); ++i)
      if (other.sites[i].seed != first.sites[i].seed)
        return true;
    return false;
  };
  MOPPE_CHECK (different ());
}

MOPPE_TEST (low_ridges_break_into_blocks_only_on_exposed_dry_stone) {
  const auto surface = boulder_test_plateau ();
  auto readings = boulder_test_readings (surface);
  const auto water = boulder_test_water (surface);
  const auto& domain = surface.domain ();
  auto& moisture = spatial::get<map::surface_moisture> (readings);
  auto& alvar = spatial::get<map::alvar_abundance> (readings);
  auto& basement = spatial::get<map::bedrock_exposure> (readings);
  for (std::size_t i = 0; i < domain.size (); ++i) {
    const auto x = boulder_test_x (domain, i);
    alvar[i] = (x < 330.f ? 0.84f : 0.f) * map::alvar_abundance[one];
    basement[i] = (x > 330.f ? 0.78f : 0.f) * map::bedrock_exposure[one];
    moisture[i] = 0.13f * map::surface_moisture[one];
    spatial::get<map::forest_cover> (readings)[i] =
      0.f * map::forest_cover[one];
    spatial::get<map::home_base_influence> (readings)[i] =
      (x > 80.f && x < 105.f ? 1.f : 0.f) * map::home_base_influence[one];
  }
  const auto plan = [&] {
    return boulder_test_plan (surface, readings, water, 0x9652u, 300.f);
  };
  const auto first = plan ();
  const auto again = plan ();
  MOPPE_CHECK (first.sites.size () == again.sites.size ());
  std::size_t pale = 0, dark = 0, broad = 0, adjacent = 0;
  for (std::size_t i = 0; i < first.sites.size (); ++i) {
    const auto& site = first.sites[i];
    MOPPE_CHECK (site.bed == again.sites[i].bed);
    MOPPE_CHECK (site.centre == again.sites[i].centre);
    const auto x = x_of (site.centre);
    if (site.radius > 1.2f * u::m) {
      MOPPE_CHECK (abs (x - 320.f * u::m) > 3.3f * u::m + 1.3f * site.radius);
      MOPPE_CHECK (x + site.radius < 81.f * u::m ||
                   x - site.radius > 104.f * u::m);
    }
    if (site.bed == render::RockBed {})
      continue;
    MOPPE_CHECK (y_of (site.centre) < boulder_test_ground * u::m);
    MOPPE_CHECK (site.radius < 6.f * u::m);
    MOPPE_CHECK_NEAR (length (plan_value (site.bed.strike)), 1.f, 1.e-5f);
    MOPPE_CHECK (!boulder_test_deep_lake (meters_value (x)));
    if (site.radius > 4.f * u::m)
      ++broad;
    if (site.bed.limestone > 0.8f * proportion[one])
      ++pale;
    else if (site.bed.limestone < 0.2f * proportion[one])
      ++dark;
    if (i && site.bed == first.sites[i - 1].bed)
      ++adjacent;
  }
  MOPPE_CHECK (broad > 8 && adjacent > 20);
  MOPPE_CHECK (pale > 30 && dark > 30);
  std::ranges::fill (alvar, 0.f * map::alvar_abundance[one]);
  std::ranges::fill (basement, 0.f * map::bedrock_exposure[one]);
  const auto no_ledge = [] (const game::BoulderSite& s) {
    return s.bed == render::RockBed {};
  };
  MOPPE_CHECK (std::ranges::all_of (plan ().sites, no_ledge));
  std::ranges::fill (alvar, 0.84f * map::alvar_abundance[one]);
  std::ranges::fill (moisture, 1.f * map::surface_moisture[one]);
  std::ranges::fill (spatial::get<map::erosion_exposure> (readings),
                     0.f * map::erosion_exposure[one]);
  MOPPE_CHECK (std::ranges::all_of (plan ().sites, no_ledge));
}

MOPPE_TEST (boulders_keep_off_the_trail_tread_and_out_of_deep_water) {
  const map::SurfaceGeometry surface = boulder_test_plateau ();
  const map::SurfaceReadings readings = boulder_test_readings (surface);
  const terrain::WaterSheets water = boulder_test_water (surface);
  const game::BoulderPlan plan =
    boulder_test_plan (surface, readings, water, 0x7a11u, 30.0f);
  MOPPE_CHECK (plan.sites.size () > 100);
  std::size_t beside_trail = 0;
  for (const game::BoulderSite& site : plan.sites) {
    const Vec3 centre = position_value (site.centre);
    const float radius = site.radius.numerical_value_in (u::m);
    // No part of the footprint reaches the tread, which ends 3.5 m from
    // the centreline.
    MOPPE_CHECK (std::abs (centre[0] - 320.0f) > 3.4f + 0.5f * radius);
    MOPPE_CHECK (!boulder_test_deep_lake (centre[0]));
    if (std::abs (centre[0] - 320.0f) < 14.0f)
      ++beside_trail;
  }
  // The verge beside the tread is not cleared.
  MOPPE_CHECK (beside_trail > 0);
}

MOPPE_TEST (boulders_are_sized_and_settled_into_the_ground) {
  const map::SurfaceGeometry surface = boulder_test_plateau ();
  const map::SurfaceReadings readings = boulder_test_readings (surface);
  const terrain::WaterSheets water = boulder_test_water (surface);
  const game::BoulderPlan plan =
    boulder_test_plan (surface, readings, water, 0x5123u, 30.0f);
  MOPPE_CHECK (!plan.sites.empty ());
  float largest = 0.0f;
  std::size_t small = 0;
  for (const game::BoulderSite& site : plan.sites) {
    const float radius = site.radius.numerical_value_in (u::m);
    MOPPE_CHECK (radius >= 0.05f && radius <= 3.0f);
    largest = std::max (largest, radius);
    if (radius <= 1.2f)
      ++small;
    // On level ground the body's centre stands its half-height less its
    // burial above the soil.
    const float rise = position_value (site.centre)[1] - boulder_test_ground;
    MOPPE_CHECK_NEAR (rise,
                      ((game::boulder_squash - game::boulder_burial) * radius)
                        .numerical_value_in (mp_units::one),
                      1e-3f);
  }
  // Mostly knee-high stones, with a tail of large ones.
  MOPPE_CHECK (small * 10 > plan.sites.size () * 8);
  MOPPE_CHECK (largest > 1.2f);
}

MOPPE_TEST (boulders_follow_rockiness) {
  const map::SurfaceGeometry surface = boulder_test_plateau ();
  const map::SurfaceReadings readings = boulder_test_readings (surface);
  const terrain::WaterSheets water = boulder_test_water (surface);
  // The same plateau is high open ground in a world of 30 m relief and a
  // lowland meadow in one of 300 m: erratics belong only to the first.
  const std::size_t upland =
    boulder_test_plan (surface, readings, water, 0x2468u, 30.0f).sites.size ();
  const std::size_t lowland =
    boulder_test_plan (surface, readings, water, 0x2468u, 300.0f).sites.size ();
  MOPPE_CHECK (lowland > 0);
  MOPPE_CHECK (upland > 5 * lowland);
}

MOPPE_TEST (thin_woodland_soil_exposes_glacial_blocks) {
  const map::SurfaceGeometry surface = boulder_test_plateau ();
  map::SurfaceReadings readings = boulder_test_readings (surface);
  const terrain::WaterSheets water = boulder_test_water (surface);
  std::ranges::fill (spatial::get<map::forest_cover> (readings),
                     1.0f * map::forest_cover[mp_units::one]);
  const auto blocks = [&] {
    const auto plan =
      boulder_test_plan (surface, readings, water, 0x9652u, 300.0f);
    return std::ranges::count_if (plan.sites, [] (const auto& site) {
      // Dry forest, clear of the lake's separate shore population.
      return x_of (moppe::plan (site.centre)) < 400.0f * u::m &&
             site.radius > 1.2f * u::m;
    });
  };
  auto& rock = spatial::get<map::bedrock_exposure> (readings);
  std::ranges::fill (rock, 0.0f * map::bedrock_exposure[mp_units::one]);
  const auto soil = blocks ();
  std::ranges::fill (rock, 0.39f * map::bedrock_exposure[mp_units::one]);
  const auto exposed = blocks ();
  MOPPE_CHECK (exposed > soil + 10);
  MOPPE_CHECK (exposed == blocks ());
  std::ranges::fill (spatial::get<map::surface_moisture> (readings),
                     1.0f * map::surface_moisture[mp_units::one]);
  MOPPE_CHECK (blocks () == soil);
}

MOPPE_TEST (streamed_rocks_distinguish_a_dry_hollow_from_a_lake) {
  // The stored sheet equals the coarse ground in the west. In the east
  // a real lake stands above the very same plateau. Lower the refined
  // ground by two metres under both, without changing either water texel.
  constexpr auto span = 640.f * u::m;
  constexpr auto sea = 50.f * u::m;
  const auto period = plan_extent (span, span);
  const auto extent = spatial_extent_in_metres (Vec3 (640, 200, 640));
  const terrain::TerrainDomain domain (64, 64, extent);
  map::SurfaceGeometry surface (domain);
  const auto field = terrain::surface_elevation_point (80.f * u::m);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface), field);
  map::rebuild_geometry (surface);
  terrain::WaterSheets water (domain);
  map::SurfaceReadings readings (domain);
  for (std::size_t i = 0; i < domain.size (); ++i) {
    const bool wet = domain.index (i).column >= 32;
    spatial::get<terrain::surface_elevation> (water)[i] =
      wet ? field + 3.f * u::m : field;
    spatial::get<map::waterline_distance> (readings)[i] =
      8.f * map::waterline_distance[u::m];
    spatial::get<map::bedrock_exposure> (readings)[i] =
      1.f * map::bedrock_exposure[one];
  }
  game::WorldParams params;
  params.map_size = extent;
  params.resolution = 64;
  params.water_level = sea;
  const auto recipe =
    terrain::make_world_recipe (extent,
                                64,
                                terrain::Seed { 91 },
                                sea,
                                terrain::TerrainGenerationProfile::Smoke);
  game::Hydrology hydro {
    terrain::FloodField { .surface = terrain::FloodSurface (domain) },
    terrain::LakeCensus {},
    terrain::DrainageGraph { .readings = terrain::DrainageReadings (domain) },
    terrain::RiverNetwork {}
  };
  game::GeneratedWorld world (
    params,
    recipe,
    std::move (surface),
    std::move (hydro),
    std::move (water),
    { .domain = domain, .use = terrain::TrailUseMap (domain) },
    std::move (readings),
    {},
    {});
  world.enter_play_fields ();
  terrain::FineTerrainCache fine (
    domain, spatial::get<terrain::surface_elevation> (world.surface ()), {});
  terrain::SiteEarthworks cut (period);
  const auto middle = plan_position (320.f * u::m, 320.f * u::m);
  cut.add ({ .center = middle,
             .half_x = 230.f * u::m,
             .elevation = field - 2.f * u::m });
  fine.set_earthworks (cut);
  fine.prime_around (middle, 0);
  struct Rocks : test::RecordingRenderer {
    void set_boulder_tile (
      int, int, std::span<const render::BoulderInstance> rocks) override {
      boulder_instances.insert (
        boulder_instances.end (), rocks.begin (), rocks.end ());
    }
  } renderer;
  mov::TrunkField trunks;
  trunks.set_trunks ({}, period);
  game::BoulderLandscape landscape;
  landscape.begin_streaming (
    renderer,
    { .generated = &world,
      .fine_terrain = &fine,
      .seed = 0x9652u,
      .sea_level = terrain::surface_elevation_point (sea),
      .land_relief = 300.f * u::m },
    at_height (middle, 80.f * u::m),
    trunks);
  std::size_t in_hollow = 0;
  for (const auto& rock : renderer.boulder_instances) {
    if (length (plan_value (plan (rock.centre) - middle)) > 200.f)
      continue;
    MOPPE_CHECK (x_of (rock.centre) < 320.f * u::m);
    if (rock.bed != render::RockBed {}) {
      MOPPE_CHECK (y_of (rock.centre) < 78.f * u::m);
      ++in_hollow;
    }
  }
  MOPPE_CHECK (in_hollow > 10);
}

MOPPE_TEST (a_rock_needs_clearance_below_the_deck_even_at_a_bridge_end) {
  using u::m;
  // A short highway span above a rising bank, as on the approach to
  // the pass in seed 126. Its deck is almost flush at the bend.
  terrain::Road road { .kind = terrain::Road::Kind::Road,
                       .tier = terrain::WayTier::Highway };
  for (int i = 0; i < 4; ++i) {
    road.points.push_back (plan_position ((80.f + 20.f * i) * m, 100.f * m));
    road.heights.push_back (terrain::surface_elevation_point ((427.f + i) * m));
  }
  road.bridges.push_back ({ .first = 1, .last = 2 });
  terrain::RoadNetwork network;
  network.roads.push_back (road);
  const terrain::RoadSurface roads (network,
                                    plan_extent (500.f * m, 500.f * m));
  for (bool solid : { false, true }) {
    const auto clear =
      [&] (meters_t x, meters_t y, meters_t z, meters_t radius) {
        return game::boulder_clears_road (
          { .centre = at_height (plan_position (x, z), y),
            .radius = radius,
            .solid = solid },
          roads);
      };
    MOPPE_CHECK (!clear (110.f * m, 428.475f * m, 99.55f * m, .589f * m));
    MOPPE_CHECK (!clear (119.97f * m, 428.88f * m, 105.55f * m, .31f * m));
    MOPPE_CHECK (!clear (90.f * m, 427.5f * m, 100.f * m, .18f * m));
    MOPPE_CHECK (clear (110.f * m, 423.f * m, 100.f * m, .589f * m));
    MOPPE_CHECK (clear (110.f * m, 420.f * m, 100.f * m, 2.f * m));
    MOPPE_CHECK (clear (110.f * m, 428.f * m, 112.f * m, .589f * m));
  }
  network.roads.front ().bridges.clear ();
  network.roads.front ().tunnels.push_back ({ .first = 1, .last = 2 });
  const terrain::RoadSurface bore (network, plan_extent (500.f * m, 500.f * m));
  const auto in_cut = [&] (meters_t height) {
    return game::boulder_clears_road (
      { .centre = at_height (plan_position (110.f * m, 100.f * m), height),
        .radius = 1.f * m },
      bore);
  };
  MOPPE_CHECK (!in_cut (429.f * m));
  MOPPE_CHECK (in_cut (445.f * m));
}

MOPPE_TEST (buried_ledge_collider_runs_along_the_visible_face) {
  const game::BoulderSite site {
    .centre = position ({ 15.f, 73.8f, 20.f }),
    .normal = Vec3 (0, 1, 0) * terrain::terrain_normal[one],
    .radius = 4.f * u::m,
    .seed = 0x84a6u,
    .bed = { plan_unit_direction (Vec2 (-0.6f, 0.8f)), 1.f * proportion[one] }
  };
  game::BoulderPlan plan;
  plan.sites.push_back (site);
  test::RecordingRenderer renderer;
  game::BoulderLandscape landscape;
  landscape.rebuild (renderer, plan);
  MOPPE_CHECK (renderer.boulder_instances.size () == 1);
  MOPPE_CHECK (renderer.boulder_instances.front ().bed == site.bed);
  MOPPE_CHECK (landscape.colliders ().size () == 1);
  const auto& capsule = landscape.colliders ().front ();
  const auto axis = direction_value (capsule.axis);
  MOPPE_CHECK_NEAR (dot (axis, Vec3 (-0.6f, 0, 0.8f)), 1.f, 1.e-5f);
  const auto middle = capsule.point (0.5f * (capsule.height + capsule.radius));
  MOPPE_CHECK ((middle - site.centre).magnitude () < 0.001f * u::m);
  MOPPE_CHECK (capsule.height + capsule.radius > 1.8f * site.radius);
  MOPPE_CHECK (y_of (middle) + capsule.radius > boulder_test_ground * u::m);
}

MOPPE_TEST (boulder_landscape_uploads_rocks_and_solid_colliders) {
  const map::SurfaceGeometry surface = boulder_test_plateau ();
  const map::SurfaceReadings readings = boulder_test_readings (surface);
  const terrain::WaterSheets water = boulder_test_water (surface);
  const game::BoulderPlan plan =
    boulder_test_plan (surface, readings, water, 0x1357u, 30.0f);
  test::RecordingRenderer renderer;
  game::BoulderLandscape landscape;
  landscape.rebuild (renderer, plan);
  landscape.draw (renderer);
  MOPPE_CHECK (renderer.boulder_instances.size () == plan.sites.size ());
  MOPPE_CHECK (renderer.boulder_draws == 1);
  MOPPE_CHECK (landscape.colliders ().size () == plan.sites.size ());
  MOPPE_CHECK (
    std::ranges::any_of (landscape.colliders (), [] (const auto& rock) {
      return rock.radius < .4f * u::m;
    }));
  for (const mov::Trunk& collider : landscape.colliders ()) {
    MOPPE_CHECK (collider.radius > meters_t {});
    MOPPE_CHECK (collider.height > collider.radius);
    // The capsule's crown stays near the top of the rock it stands for.
    const meters_t crown = position_value (collider.root)[1] * u::m +
                           collider.height + collider.radius;
    MOPPE_CHECK (crown > boulder_test_ground * u::m);
  }
}
