#include <moppe/game/demo_pilot.hh>
#include <moppe/game/equipment_step.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/garage_slab.hh>
#include <moppe/game/grass_floors.hh>
#include <moppe/game/home_start.hh>
#include <moppe/game/lift_bridge.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/rail_route.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/rescue_cutscene.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/trailhead_start.hh>
#include <moppe/game/way_back.hh>
#include <moppe/map/surface.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (bank_shelf_leaves_dry_hills_and_the_lake_level_alone) {
  const terrain::TerrainDomain domain (
    64, 64, spatial_extent_in_metres (Vec3 (64, 100, 64)));
  map::SurfaceGeometry surface (domain);
  map::SurfaceReadings readings (domain);
  auto& ground = spatial::get<terrain::surface_elevation> (surface);
  const auto lake = terrain::surface_elevation_point (80.f * u::m);
  const auto bed = lake - 1.f * u::m;
  const auto bank = lake + .36f * u::m;
  std::ranges::fill (ground, bed);
  std::vector<terrain::SurfaceElevation> sheet (ground.size (), lake);
  ground[2] = sheet[2] = lake + 4.f * u::m;
  terrain::SiteEarthworks pads (plan_extent (64.f * u::m, 64.f * u::m));
  pads.add ({ .center = plan_position (0.f * u::m, 0.f * u::m),
              .half_x = 5.f * u::m,
              .elevation = bank,
              .min_batter = 8.f * u::m,
              .max_batter = 8.f * u::m,
              .raise_bank = true });
  pads.apply_to_surface (surface, &readings, sheet);
  MOPPE_CHECK (ground[0] == bank && ground[63] == bank);
  MOPPE_CHECK (sheet[0] == lake && sheet[63] == lake);
  MOPPE_CHECK (ground[2] == lake + 4.f * u::m);
  MOPPE_CHECK (ground[9] == bed + (bank - bed) * .5f);
  MOPPE_CHECK (ground[13] == bed);
  const auto& tread = spatial::get<map::trail_influence> (readings);
  MOPPE_CHECK (tread[0] == 0.f * map::trail_influence[one]);
}

MOPPE_TEST (garage_cut_does_not_leave_a_water_sheet_above_the_slab) {
  const terrain::TerrainDomain domain (
    32, 32, spatial_extent_in_metres (Vec3 (32, 100, 32)));
  map::SurfaceGeometry surface (domain);
  auto& ground = spatial::get<terrain::surface_elevation> (surface);
  const auto natural = terrain::surface_elevation_point (80.f * u::m);
  std::ranges::fill (ground, natural);
  std::vector<terrain::SurfaceElevation> sheet (ground.size (), natural);
  sheet[1] -= .1f * u::m;
  sheet[2] += .5f * u::m;
  const auto grade = natural - 1.f * u::m;
  terrain::SiteEarthworks pads (plan_extent (32.f * u::m, 32.f * u::m));
  pads.add ({ .center = plan_position (0.f * u::m, 0.f * u::m),
              .half_x = 5.f * u::m,
              .half_z = 4.f * u::m,
              .elevation = grade });
  pads.apply_to_surface (surface, nullptr, sheet);
  MOPPE_CHECK (ground[0] == grade);
  MOPPE_CHECK (sheet[0] == grade);
  MOPPE_CHECK (sheet[1] <= ground[1]);
  MOPPE_CHECK (sheet[2] == natural + .5f * u::m);
  MOPPE_CHECK (sheet[31] == grade);
}

namespace {
  PlaceGround rescue_test_place_ground () {
    return {
      .ground =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (80.0f * u::m);
        },
      .water =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (50.0f * u::m);
        },
      .sea = [] (plan_position_t) { return true; },
      .current =
        [] (plan_position_t) {
          return Vec3 (0.0f, 0.0f, 0.0f) * terrain::water_velocity[u::m / u::s];
        },
      .forest = [] (plan_position_t) { return 0.7f * map::forest_cover[one]; },
      .sea_level = terrain::surface_elevation_point (50.0f * u::m),
      .period = plan_extent (2000.0f * u::m, 2000.0f * u::m),
    };
  }

  struct RescueBaseFixture {
    WorldParams params;
    GeneratedWorld generated;
    mov::TrunkField trunks;

    explicit RescueBaseFixture (bool lake = false, bool bank = false)
        : params (make_params ()), generated (make_world (params, lake, bank)) {
      const plan_extent_t period =
        plan_extent (generated.surface ().domain ().period_x (),
                     generated.surface ().domain ().period_z ());
      trunks.set_trunks ({}, period);
    }

    WorldGround ground () const {
      return {
        .world = params,
        .generated = generated,
        .trunks = trunks,
        .land_relief = 100.0f * u::m,
      };
    }

  private:
    static WorldParams make_params () {
      WorldParams p;
      p.resolution = 32;
      p.map_size = spatial_extent_in_metres (Vec3 (640, 640, 640));
      p.water_level = 50.0f * u::m;
      return p;
    }

    static GeneratedWorld
    make_world (const WorldParams& p, bool lake, bool bank) {
      const terrain::WorldRecipe recipe =
        terrain::make_world_recipe (p.map_size,
                                    p.resolution,
                                    terrain::Seed { 42u },
                                    p.water_level,
                                    terrain::TerrainGenerationProfile::Smoke);
      const terrain::TerrainDomain domain (
        p.resolution, p.resolution, p.map_size);
      map::SurfaceGeometry surface (domain);
      std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                         terrain::surface_elevation_point (80.0f * u::m));
      map::rebuild_geometry (surface);
      terrain::WaterSheets water (domain);
      std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                         terrain::surface_elevation_point (50.0f * u::m));
      if (lake) {
        auto& level = spatial::get<terrain::surface_elevation> (water);
        for (int z = 14; z <= 18; ++z)
          for (int x = 14; x <= 18; ++x)
            level[z * p.resolution + x] =
              terrain::surface_elevation_point (82.f * u::m);
      }
      if (bank) {
        auto& level = spatial::get<terrain::surface_elevation> (water);
        std::ranges::fill (level,
                           terrain::surface_elevation_point (80.f * u::m));
        // A signed bank. At the cell midpoint the coarse water level
        // lies just below the earth, but reeds still grow there.
        for (int z : { 16, 17 })
          for (int x : { 16, 17 })
            level[z * p.resolution + x] = terrain::surface_elevation_point (
              (x == 16 && z == 16 ? 80.08f : 79.94f) * u::m);
      }
      map::SurfaceReadings readings (domain);
      terrain::TrailNetwork trails { .domain = domain,
                                     .use = terrain::TrailUseMap (domain) };
      Hydrology hydro { terrain::FloodField {
                          .surface = terrain::FloodSurface (domain) },
                        terrain::LakeCensus {},
                        terrain::DrainageGraph {
                          .readings = terrain::DrainageReadings (domain) },
                        terrain::RiverNetwork {} };
      return GeneratedWorld (p,
                             recipe,
                             std::move (surface),
                             std::move (hydro),
                             std::move (water),
                             std::move (trails),
                             std::move (readings),
                             terrain::RoadNetwork {},
                             ForestPlan {});
    }
  };
}

MOPPE_TEST (home_start_faces_the_road_and_keeps_the_rider_in_reach) {
  RescueBaseFixture fx;
  const auto road = plan_position (10.f * u::m, 30.f * u::m);
  const auto yard = plan_position (30.f * u::m, 30.f * u::m);
  const std::array drive { road, yard, yard };
  const auto start = home_start (fx.ground (), drive);
  MOPPE_CHECK (start.has_value ());
  MOPPE_CHECK (length (start->bike - yard) == 2.f * u::m);
  MOPPE_CHECK (plan_value (start->out)[0] < -.99f);
  MOPPE_CHECK (length (start->feet - start->bike) < 1.8f * u::m);
  MOPPE_CHECK (!home_start (fx.ground (), {}));
  MOPPE_CHECK (!home_start (fx.ground (), std::array { yard, yard }));
}

MOPPE_TEST (home_start_rejects_a_flooded_drive) {
  RescueBaseFixture fx (true);
  const std::array drive { plan_position (310.f * u::m, 320.f * u::m),
                           plan_position (330.f * u::m, 320.f * u::m) };
  MOPPE_CHECK (!home_start (fx.ground (), drive));
}

MOPPE_TEST (trailhead_start_keeps_both_wheels_and_walker_out_of_reeds) {
  RescueBaseFixture fx (false, true);
  const auto g = fx.ground ();
  const TrailheadBasePlan base;
  const auto side = plan_displacement (-1.8f * u::m, meters_t {});
  const auto choose = [&] (plan_position_t p) {
    return trailhead_bike_spot (g, base, p, side);
  };
  // Neither the old water query nor an open-ground check alone sees
  // this bank. Also try the bike on dry land with the rider in reeds.
  for (const auto x : { 330.f, 341.f }) {
    const auto at = plan_position (x * u::m, 330.f * u::m);
    MOPPE_CHECK (g.open (at, 2.6f * u::m, 1.4f * u::m));
    const auto spot = choose (at);
    MOPPE_CHECK (spot != at && choose (at) == spot);
    MOPPE_CHECK (length (spot - at) <= 16.f * u::m);
    MOPPE_CHECK (choose (spot) == spot);
    for (const auto p : { spot, spot + side }) {
      MOPPE_CHECK (x_of (p) >= 340.f * u::m || z_of (p) >= 340.f * u::m);
    }
  }
  const auto dry = plan_position (10.f * u::m, 30.f * u::m);
  MOPPE_CHECK (choose (dry) == dry);
}

MOPPE_TEST (trailhead_start_recovers_from_a_flooded_parking_spot) {
  RescueBaseFixture fx (true);
  const auto g = fx.ground ();
  const auto lake = plan_position (320.f * u::m, 320.f * u::m);
  const auto side = plan_displacement (1.8f * u::m, meters_t {});
  const auto spot = trailhead_bike_spot (g, {}, lake, side);
  MOPPE_CHECK (g.water_depth (lake) > terrain::ElevationChange {});
  MOPPE_CHECK (g.water_depth (spot) < terrain::ElevationChange {});
  MOPPE_CHECK (g.water_depth (spot + side) < terrain::ElevationChange {});
}

MOPPE_TEST (rail_follows_level_ground_and_stairs_reach_grade) {
  RescueBaseFixture fx;
  const auto ground = fx.ground ();
  const auto line = plan_rail_route (ground, PlacesPlan {}, BusLine {});
  MOPPE_CHECK (line.stops ().size () == 4);
  // This fixture is level at 80 m, including the join across the seam.
  for (meters_t s {}; s <= line.length (); s += 1.f * u::m)
    MOPPE_CHECK_NEAR (meters_value (y_of (line.point (s))), 81.f, .001f);
  test::RecordingRenderer renderer;
  Railway railway;
  railway.rebuild (renderer, ground, line, LiftBridge {});
  for (const auto& stop : line.stops ()) {
    MOPPE_CHECK (std::ranges::any_of (
      railway.platforms (), [&] (const mov::SolidBox& box) {
        const auto top =
          y_of (box.center) + extent_value (box.half_extents)[1] * u::m;
        return box.walkable_floor && abs (top - 80.f * u::m) < .17f * u::m &&
               length (terrain::torus_offset (plan (box.center),
                                              terrain::plan (stop.sign),
                                              ground.period ())) < 14.f * u::m;
      }));
  }
}

MOPPE_TEST (rail_rises_for_a_water_crossing_and_returns_to_grade) {
  RescueBaseFixture fx (true);
  const auto ground = fx.ground ();
  const auto line = plan_rail_route (ground, PlacesPlan {}, BusLine {});
  MOPPE_CHECK (!line.empty ());
  bool crossed = false, low = false;
  auto previous = y_of (line.point (0.f * u::m));
  for (meters_t s {}; s <= line.length (); s += 1.f * u::m) {
    const auto p = line.point (s);
    const auto y = y_of (p);
    MOPPE_CHECK (abs (y - previous) <= .041f * u::m);
    MOPPE_CHECK (y <= 92.f * u::m);
    previous = y;
    if (ground.water_depth (moppe::plan (p)) > 1.f * u::m) {
      MOPPE_CHECK (y >= 90.f * u::m);
      crossed = true;
    }
    low |= y < 82.f * u::m;
  }
  MOPPE_CHECK (crossed && low);
}

MOPPE_TEST (
  trailhead_base_plans_garage_little_house_and_helipad_with_clearings) {
  const PlaceGround pg = rescue_test_place_ground ();
  const position_t spawn = position (Vec3 (400.0f, 80.0f, 400.0f));
  const direction_t heading = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  const TrailheadBasePlan base = plan_trailhead_base (pg, spawn, heading);
  MOPPE_CHECK (base.garage.valid);
  MOPPE_CHECK (base.vehicle_garage.valid);
  MOPPE_CHECK (base.house.valid);
  MOPPE_CHECK (base.helipad.valid);
  MOPPE_CHECK (base.runway.valid);
  MOPPE_CHECK (base.launch_site.valid);
  MOPPE_CHECK (base.nasa_site.valid);
  MOPPE_CHECK (base.has_harvester_spot);
  MOPPE_CHECK (!base.earthworks.empty ());

  // Trailhead buildings stay separated around spawn, while the bush airfield
  // and orbital launch sites sit well outside the trailhead!
  const auto flat = [] (const position_t& a, const position_t& b) {
    const plan_displacement_t d = plan (a) - plan (b);
    return meters_value (hypot (x_of (d), z_of (d)));
  };
  MOPPE_CHECK (flat (base.garage.at, base.vehicle_garage.at) >= 21.5f);
  MOPPE_CHECK (flat (base.garage.at, base.house.building.at) >= 17.5f);
  MOPPE_CHECK (flat (base.vehicle_garage.at, base.house.building.at) >= 19.5f);
  MOPPE_CHECK (flat (spawn, base.runway.start) >= 60.0f);
  MOPPE_CHECK (flat (base.runway.start, base.helipad.at) <= 75.0f);
  MOPPE_CHECK (flat (spawn, base.launch_site.at) >= 75.0f);
  MOPPE_CHECK (flat (spawn, base.nasa_site.at) >= 85.0f);
  MOPPE_CHECK (flat (base.launch_site.at, base.nasa_site.at) >= 65.0f);

  // Clearings cover all structures, the drive lane, airfield, and launch pads.
  PlacesPlan places;
  places.period = pg.period;
  append_base_clearings (base, places);
  MOPPE_CHECK (cleared (places, base.garage.at));
  MOPPE_CHECK (cleared (places, base.vehicle_garage.at));
  MOPPE_CHECK (cleared (places, base.house.building.at));
  MOPPE_CHECK (cleared (places, base.helipad.at));
  MOPPE_CHECK (cleared (places, base.runway.plane_spot));
  MOPPE_CHECK (cleared (places, base.launch_site.at));
  MOPPE_CHECK (cleared (places, base.nasa_site.at));

  // Walkable/drivable floor heights exist inside both garages, little house,
  // helipad, runway, and both launch pads!
  MOPPE_CHECK (base_floor_at (base, plan (base.garage.at)).has_value ());
  MOPPE_CHECK (
    base_floor_at (base, plan (base.vehicle_garage.at)).has_value ());
  MOPPE_CHECK (
    base_floor_at (base, plan (base.house.building.at)).has_value ());
  MOPPE_CHECK (base_floor_at (base, plan (base.helipad.at)).has_value ());
  MOPPE_CHECK (
    base_floor_at (base, plan (base.runway.plane_spot)).has_value ());
  MOPPE_CHECK (base_floor_at (base, plan (base.launch_site.at)).has_value ());
  MOPPE_CHECK (base_floor_at (base, plan (base.nasa_site.at)).has_value ());
  MOPPE_CHECK (base_rooms (base).size () == 4u);

  // Baked geometry and solid box + trunk colliders build cleanly.
  test::RecordingRenderer rr;
  TrailheadBaseLandscape landscape;
  landscape.rebuild (rr, base, pg);
  MOPPE_CHECK (!landscape.colliders ().empty ());
  MOPPE_CHECK (!landscape.box_colliders ().empty ());
  render::DrawList dl;
  landscape.draw (rr, spawn, 0x18000);
  landscape.draw_dynamic (dl,
                          spawn,
                          0.5f * proportion[one],
                          unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
                          1.0f * u::s);
  MOPPE_CHECK (!dl.empty ());
  landscape.draw_glows (rr, spawn, 0.3f * proportion[one], 1.0f * u::s, true);
}

MOPPE_TEST (little_house_has_a_clear_gate_and_solid_yard_fittings) {
  TrailheadBasePlan base;
  base.house.valid = true;
  auto& house = base.house.building;
  house.at =
    at_height (plan_position (400.f * u::m, 400.f * u::m), 80.f * u::m);
  house.forward = unit_direction ({ .6f, 0, .8f });
  const auto ground = rescue_test_place_ground ();
  test::RecordingRenderer renderer;
  TrailheadBaseLandscape scene;
  scene.rebuild (renderer, base, ground);
  mov::TrunkField field;
  field.set_trunks (scene.colliders (), ground.period);
  field.append_boxes (scene.box_colliders ());
  field.focus (house.at);
  const auto frame = building_frame (house);
  const auto hit = [&] (displacement_t local, meters_t depth) {
    const position_t start =
      position (frame.transform_point (displacement_value (local)));
    return field.cast_down (start, .04f * u::m, depth).hit;
  };
  for (meters_t x : { -3.f * u::m, 3.f * u::m })
    MOPPE_CHECK (hit (displacement (x, 1.f * u::m, 4.6f * u::m), .3f * u::m));
  MOPPE_CHECK (
    !hit (displacement (-.9f * u::m, 1.f * u::m, 4.6f * u::m), 1.f * u::m));
  MOPPE_CHECK (
    hit (displacement (3.9f * u::m, 1.2f * u::m, -.7f * u::m), .5f * u::m));
  MOPPE_CHECK (
    hit (LittleHousePlan::gate_stone + displacement ({}, .3f * u::m, {}),
         .4f * u::m));
  MOPPE_CHECK (
    hit (displacement (-.9f * u::m, 6.f * u::m, 3.7f * u::m), 1.5f * u::m));
}

MOPPE_TEST (helipad_keeps_its_ramp_and_fill_off_the_road_shoulder) {
  auto ground = rescue_test_place_ground ();
  const auto spawn = position (Vec3 (400, 80, 400));
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  const auto original = plan_trailhead_base (ground, spawn, forward);
  const auto z = z_of (original.helipad.at);
  const int x_mid =
    static_cast<int> (std::lround (meters_value (x_of (original.helipad.at))));
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (int x = x_mid - 220; x <= x_mid + 220; x += 4) {
    const auto at = plan_position (x * u::m, z);
    road.points.push_back (at);
    road.heights.push_back (ground.ground (at));
  }
  terrain::RoadNetwork network;
  network.roads.push_back (std::move (road));
  const terrain::RoadSurface surface (network, ground.period);
  ground.roads = &surface;
  const auto pad = plan_trailhead_base (ground, spawn, forward).helipad;
  const auto lane = surface.nearest (plan (original.helipad.at));
  MOPPE_CHECK (lane.found);
  MOPPE_CHECK (abs (z_of (pad.at) - z) >
               pad.radius + 1.65f * u::m + lane.half_width + lane.shoulder);
}

MOPPE_TEST (helipad_deck_clears_the_uphill_rim) {
  auto ground = rescue_test_place_ground ();
  ground.ground = [] (plan_position_t at) {
    return terrain::surface_elevation_point (80.0f * u::m +
                                             (x_of (at) - 400.0f * u::m) * .1f);
  };
  const auto base = plan_trailhead_base (
    ground, position (Vec3 (400, 80, 400)), unit_direction (Vec3 (0, 0, 1)));
  // With cut-and-fill earthworks applied, both the helipad rim and the 5-bay
  // trailhead garage footprint are graded dead-level under their concrete
  // slabs.
  const auto& pad = base.helipad;
  const auto rim = plan_position (x_of (pad.at) + pad.radius, z_of (pad.at));
  const auto graded_rim = base.earthworks.ground (rim, ground.ground (rim));
  const auto deck = base_floor_at (base, plan (pad.at));
  MOPPE_CHECK (deck.has_value ());
  MOPPE_CHECK (*deck > graded_rim + 0.08f * u::m);

  // Verify the 5-bay trailhead garage terrace is dead-level across all 5 bays
  // despite the 10% natural hillside slope!
  const auto vg_center =
    base.earthworks.ground (plan (base.vehicle_garage.at),
                            ground.ground (plan (base.vehicle_garage.at)));
  for (std::size_t col = 0; col < VehicleGaragePlan::bay_count; ++col) {
    const plan_position_t bp = plan (base.vehicle_garage.bay_spots[col]);
    const auto graded = base.earthworks.ground (bp, ground.ground (bp));
    MOPPE_CHECK (abs (graded - vg_center) < 0.01f * u::m);
  }
}

MOPPE_TEST (garage_terrace_covers_the_staircase_and_apron_lip) {
  auto ground = rescue_test_place_ground ();
  ground.ground = [] (plan_position_t at) {
    return terrain::surface_elevation_point (80.f * u::m +
                                             (x_of (at) - 400.f * u::m) * .1f);
  };
  const auto base = plan_trailhead_base (
    ground, position (Vec3 (400, 80, 400)), unit_direction (Vec3 (0, 0, 1)));
  const auto& g = base.vehicle_garage;
  const auto frame = structure_frame (g.at, g.forward);
  const auto point = [&] (meters_t x, meters_t z) {
    return plan (position (
      frame.transform_point (Vec3 (meters_value (x), 0, meters_value (z)))));
  };
  const auto grade = terrain::surface_elevation_point (y_of (g.at));
  for (const int side : { -1, 1 }) {
    const auto edge = side < 0 ? garage_slab::left : garage_slab::right;
    // Outside vertices can still be part of a triangle crossing the
    // concrete on a coarse heightfield.
    const auto vertex = point (edge + side * 3.f * u::m, garage_slab::front);
    MOPPE_CHECK (abs (base.earthworks.ground (vertex, ground.ground (vertex)) -
                      grade) < .001f * u::m);
    const auto x = edge - side * .05f * u::m;
    const auto deck = base_floor_at (base, point (x, garage_slab::front));
    const auto lip =
      base_floor_at (base, point (x, garage_slab::lip - .02f * u::m));
    MOPPE_CHECK (deck && lip);
    MOPPE_CHECK (abs (*deck - grade - g.floor_height) < .001f * u::m);
    MOPPE_CHECK (abs (*deck - *lip - .025f * u::m) < .001f * u::m);
  }
}

MOPPE_TEST (the_camp_path_can_cross_the_apron_but_not_the_staircase) {
  TrailheadBasePlan base;
  auto& bays = base.vehicle_garage;
  bays.valid = true;
  bays.at = position (Vec3 (400, 80, 400));
  bays.forward = unit_direction (Vec3 (1, 0, 0));
  PlacesPlan yard;
  append_base_clearings (base, yard);
  const auto front = [&] (meters_t x) {
    const auto p = plan (bays.at) + plan_displacement (garage_slab::front, -x);
    for (const auto& c : yard.clearings)
      if (!c.open_ground && length (plan (c.centre) - p) < c.radius)
        return false;
    return true;
  };
  MOPPE_CHECK (front (meters_t {}));
  MOPPE_CHECK (!front (vehicle_garage_half_width + .9f * u::m));
}

MOPPE_TEST (radar_faces_the_road_across_a_valley_and_a_seam) {
  auto ground = rescue_test_place_ground ();
  ground.period = plan_extent (8000.f * u::m, 8000.f * u::m);
  ground.forest = {};
  const auto spawn = position (Vec3 (400, 80, 400));
  const auto heading = unit_direction (Vec3 (0, 0, 1));
  terrain::RouteGraph routes;
  terrain::RoadNetwork network;
  using Tier = terrain::WayTier;
  // The short service road has two flat shoulders. The highway is the
  // only road far enough away for a first sight of the dish.
  for (const auto tier : { Tier::ForestTrack, Tier::Highway }) {
    terrain::Road road { .tier = tier };
    const auto z = (tier == Tier::Highway ? 350.f : 16.f) * u::m;
    for (int i = 0; i <= 20; ++i) {
      const auto p = plan_position ((3100.f + 5.f * i) * u::m, z);
      road.points.push_back (p);
      road.heights.push_back (ground.ground (p));
    }
    routes.ways.push_back ({ .tier = tier, .points = road.points });
    network.roads.push_back (std::move (road));
  }
  const terrain::RoadSurface surface (network, ground.period);
  ground.roads = &surface;
  bool ridge = false;
  ground.ground = [&] (plan_position_t p) {
    const auto z = z_of (terrain::wrap (p, ground.period));
    const auto bed = ridge ? 110.f * u::m : 65.f * u::m;
    return terrain::surface_elevation_point (
      z > 120.f * u::m && z < 250.f * u::m ? bed : 80.f * u::m);
  };
  const auto survey = [&] (const terrain::ElevationField& sheet = {}) {
    return plan_trailhead_base (
      ground, spawn, heading, sheet, nullptr, &routes);
  };
  const auto base = survey ();
  const auto& vg = base.vehicle_garage;
  MOPPE_CHECK (vg.valid && vg.viewpoint && !vg.driveway.empty ());
  MOPPE_CHECK (z_of (*vg.viewpoint) == 350.f * u::m);
  MOPPE_CHECK (z_of (vg.at) < 0.f * u::m);
  MOPPE_CHECK (z_of (vg.driveway.back ()) < 0.f * u::m);
  MOPPE_CHECK (length (vg.driveway.back () - plan (vg.at)) == 16.f * u::m);
  const auto lane = surface.nearest (vg.driveway.front ());
  MOPPE_CHECK (lane.found && lane.tier == Tier::ForestTrack &&
               abs (lane.across) < .01f * u::m);
  PlacesPlan layout;
  layout.period = ground.period;
  append_base_clearings (base, layout);
  for (const auto p : vg.driveway) {
    const auto q = at_height (terrain::wrap (p, base.period), 80.f * u::m);
    MOPPE_CHECK (cleared (layout, q));
    MOPPE_CHECK (!clear_of_trailhead_base (base, q, meters_t {}));
    MOPPE_CHECK (length (p - vg.driveway.front ()) <= 26.f * u::m);
  }
  for (const auto place : { spawn,
                            base.garage.at,
                            base.runway.start,
                            base.helipad.at,
                            base.nasa_site.at,
                            base.launch_site.at })
    MOPPE_CHECK (length (terrain::torus_offset (
                   plan (vg.at), plan (place), base.period)) > 100.f * u::m);
  for (const auto bay : vg.bay_spots)
    MOPPE_CHECK (base_floor_at (base, plan (bay)).has_value ());

  // Flood the crossing of the ditch on the preferred side, then both.
  // The terrace itself stays dry. The other shoulder must win first.
  bool both = false;
  const auto ditch = [&] (plan_position_t p) {
    const auto z = z_of (p);
    const bool wet = abs (z - 2.f * u::m) < 1.f * u::m ||
                     (both && abs (z - 30.f * u::m) < 1.f * u::m);
    return ground.ground (p) + (wet ? .4f : 0.f) * u::m;
  };
  const auto alternate = survey (ditch).vehicle_garage;
  MOPPE_CHECK (alternate.viewpoint && z_of (alternate.at) > 16.f * u::m);
  both = true;
  const auto wet = survey (ditch).vehicle_garage;
  MOPPE_CHECK (!wet.viewpoint && wet.driveway.empty ());
  MOPPE_CHECK (length (plan (wet.at) - plan (spawn)) < 50.f * u::m);
  // Dry ground either side again, but the valley is now a ridge.
  ridge = true;
  const auto hidden = survey ().vehicle_garage;
  MOPPE_CHECK (!hidden.viewpoint && hidden.driveway.empty ());
}

MOPPE_TEST (fire_station_faces_a_built_road_and_leaves_the_yard) {
  auto ground = rescue_test_place_ground ();
  terrain::RouteGraph routes;
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (int i = 0; i <= 80; ++i) {
    const auto p = plan_position ((200.f + 5.f * i) * u::m, 900.f * u::m);
    road.points.push_back (p);
    road.heights.push_back (ground.ground (p));
  }
  routes.ways.push_back ({ .points = road.points });
  terrain::RoadNetwork network;
  network.roads.push_back (std::move (road));
  const terrain::RoadSurface surface (network, ground.period);
  ground.roads = &surface;
  const auto spawn = position (Vec3 (400, 80, 400));
  const auto base = plan_trailhead_base (
    ground, spawn, unit_direction (Vec3 (0, 0, 1)), {}, nullptr, &routes);
  const auto& bay = base.garage;
  MOPPE_CHECK (!bay.driveway.empty ());
  MOPPE_CHECK (length (plan (bay.at) - plan (spawn)) > 400.f * u::m);
  const auto lane = surface.nearest (bay.driveway.front ());
  MOPPE_CHECK (lane.found && abs (lane.across) < 1.f * u::m);
}

MOPPE_TEST (fire_station_skips_an_embankment_and_a_ditch_inside_one_turn) {
  auto ground = rescue_test_place_ground ();
  terrain::RouteGraph routes;
  terrain::RoadNetwork network;
  // Three practically identical roads. The nearest has a raised deck
  // without a driveway ramp. The middle one has a rut beside the left
  // turn that the old 5 m centreline survey missed. Only the far one
  // admits the engine from both directions.
  for (const int z : { 700, 800, 900 }) {
    terrain::Road road { .kind = terrain::Road::Kind::Road };
    for (int i = 0; i <= 20; ++i) {
      const auto p = plan_position ((375.f + 5.f * i) * u::m, z * u::m);
      road.points.push_back (p);
      road.heights.push_back (ground.ground (p) +
                              (z == 700 ? 1.f : 0.f) * u::m);
    }
    routes.ways.push_back (
      { .points = { road.points[0], road.points[5], road.points.back () } });
    network.roads.push_back (std::move (road));
  }
  ground.ground = [] (plan_position_t p) {
    const auto x = x_of (p) - 400.f * u::m;
    const auto z = abs (z_of (p) - 800.f * u::m);
    const bool rut =
      x > .5f * u::m && x < 2.f * u::m && z > 5.3f * u::m && z < 7.f * u::m;
    return terrain::surface_elevation_point ((rut ? 79.f : 80.f) * u::m);
  };
  const terrain::RoadSurface surface (network, ground.period);
  ground.roads = &surface;
  const auto base = plan_trailhead_base (ground,
                                         position (Vec3 (400, 80, 400)),
                                         unit_direction (Vec3 (0, 0, 1)),
                                         {},
                                         nullptr,
                                         &routes);
  MOPPE_CHECK (!base.garage.driveway.empty ());
  MOPPE_CHECK (z_of (base.garage.driveway.front ()) == 900.f * u::m);
}

MOPPE_TEST (fire_station_truck_clears_the_solid_doorway_both_ways) {
  RescueBaseFixture fx;
  auto ground = fx.ground ().place_ground ();
  terrain::RouteGraph routes;
  terrain::RoadNetwork network;
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (int i = 0; i <= 24; ++i) {
    const auto p = plan_position ((240.f + 5.f * i) * u::m, 390.f * u::m);
    road.points.push_back (p);
    road.heights.push_back (ground.ground (p));
  }
  routes.ways.push_back ({ .points = road.points });
  network.roads.push_back (std::move (road));
  const terrain::RoadSurface surface (network, ground.period);
  ground.roads = &surface;
  const auto base = plan_trailhead_base (ground,
                                         position (Vec3 (300, 80, 100)),
                                         unit_direction (Vec3 (0, 0, 1)),
                                         {},
                                         nullptr,
                                         &routes);
  const auto& bay = base.garage;
  MOPPE_CHECK (!bay.driveway.empty ());
  const auto near = plan (bay.at);
  const auto road_end = bay.driveway.front ();
  const auto out = direction_of (road_end - near);
  PlacesPlan places;
  places.period = ground.period;
  append_base_clearings (base, places);
  for (auto p : bay.driveway)
    MOPPE_CHECK (cleared (places, at_height (p, 80.f * u::m)));
  test::RecordingRenderer rr;
  TrailheadBaseLandscape landscape;
  landscape.rebuild (rr, base, ground);
  fx.trunks.append_trunks (landscape.colliders ());
  fx.trunks.append_boxes (landscape.box_colliders ());
  fx.trunks.focus (bay.at);
  mov::Car engine (fx.generated.surface (), mov::fire_truck_rig);
  engine.set_trunks (&fx.trunks);
  for (bool leaving : { true, false }) {
    engine.place (leaving ? bay.bay_spot : at_height (road_end, 80.f * u::m),
                  leaving ? bay.forward : -bay.forward);
    engine.set_parked (false);
    engine.set_drive (.45f * control_signal[one]);
    const auto goal = leaving ? road_end : near;
    for (int tick = 0;
         tick < 1200 && length (plan (engine.position ()) - goal) > 1.f * u::m;
         ++tick)
      engine.update (seconds (1.f / 120.f), fx.params.water_level);
    MOPPE_CHECK (length (plan (engine.position ()) - goal) <= 1.f * u::m);
    MOPPE_CHECK (direction_value (engine.up ())[1] > .96f);
  }
  // Skipping during tree removal must leave both the engine and the
  // crew's crane clear of the main road, even before a physics tick.
  GameSession session (fx.params, fx.generated.surface ());
  RescueCutscene cutscene;
  cutscene.start (session, base, fx.ground (), fx.trunks);
  session.harvester ().place (
    at_height (near + along (out, 26.f * u::m), 80.f * u::m), bay.forward);
  cutscene.finish (session, fx.ground (), fx.trunks);
  MOPPE_CHECK (length (plan (session.harvester ().position ()) -
                       plan (base.harvester_spot)) < .5f * u::m);
  MOPPE_CHECK (length (plan (session.fire_truck ().position ()) - near) <
               1.f * u::m);
}

MOPPE_TEST (garage_keeps_the_apron_corner_clear_of_the_road_shoulder) {
  auto ground = rescue_test_place_ground ();
  const auto spawn = position (Vec3 (400, 80, 400));
  const auto heading = unit_direction (Vec3 (0, 0, 1));
  const auto original = plan_trailhead_base (ground, spawn, heading);
  const auto corner = [] (const VehicleGaragePlan& g, meters_t x, meters_t z) {
    const auto frame = structure_frame (g.at, g.forward);
    return plan (position (
      frame.transform_point (Vec3 (meters_value (garage_slab::right + x),
                                   0,
                                   meters_value (garage_slab::lip + z)))));
  };
  // The old circular probes miss a road tangent to just one corner.
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (int i = -4; i <= 4; ++i) {
    const auto p =
      corner (original.vehicle_garage, (3.5f + i) * u::m, (3.5f - i) * u::m);
    road.points.push_back (p);
    road.heights.push_back (ground.ground (p));
  }
  terrain::RoadNetwork network;
  network.roads.push_back (std::move (road));
  const terrain::RoadSurface surface (network, ground.period);
  ground.roads = &surface;
  const auto clear = [&] (const VehicleGaragePlan& g) {
    const auto lane = surface.nearest (corner (g, meters_t {}, meters_t {}));
    return !lane.found ||
           abs (lane.across) >= lane.half_width + lane.shoulder + 4.9f * u::m;
  };
  MOPPE_CHECK (!clear (original.vehicle_garage));
  MOPPE_CHECK (
    clear (plan_trailhead_base (ground, spawn, heading).vehicle_garage));
}

MOPPE_TEST (garage_and_neighbours_keep_separate_grass_clearings_on_orbit) {
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  for (int eye : { -12, 0, 12 }) {
    render::UndergrowthParams grass;
    grass.interaction_position = position (Vec3 (0, 80, 0));
    GrassFloors floors (grass, position (Vec3 (eye, 88, 0)), period);
    // Two yards, a house, and a fourth, more distant shed. The
    // player is near the seam. The garage's edge is nearer than
    // the shed's, although its centre is farther away.
    floors.add (position (Vec3 (35, 80, 0)), forward, 2.f * u::m, 3.f * u::m);
    floors.add (position (Vec3 (497, 80, 0)), forward, 3.f * u::m, 3.f * u::m);
    floors.add (position (Vec3 (12, 80, 0)),
                forward,
                4.f * u::m,
                8.f * u::m,
                7.5f * u::m);
    floors.add (position (Vec3 (43, 80, 0)),
                unit_direction (Vec3 (-1, 0, 0)),
                13.f * u::m,
                9.f * u::m,
                2.f * u::m,
                3.f * u::m);
    const auto& [fire, house, garage] = grass.floors;
    MOPPE_CHECK (x_of (fire.centre) == 12.f * u::m);
    MOPPE_CHECK (x_of (house.centre) == -15.f * u::m);
    MOPPE_CHECK (x_of (garage.centre) == 40.f * u::m);
    MOPPE_CHECK (garage.margin == 2.f * u::m);
    MOPPE_CHECK (x_of (fire.centre) + fire.half_x + fire.margin <
                 x_of (garage.centre) - garage.half_z - garage.margin);
  }
}

MOPPE_TEST (grass_stays_out_of_a_room_while_the_walker_is_in_the_square) {
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  render::UndergrowthParams grass;
  grass.interaction_position = position (Vec3 (1, 80, 2));
  GrassFloors floors (grass, position (Vec3 (-19, 81.4f, 2)), period);
  for (int x : { 1, 6, 9, 493 })
    floors.add (position (Vec3 (x, 80, 5)),
                forward,
                2.f * u::m,
                2.f * u::m,
                {},
                -3.f * u::m);
  MOPPE_CHECK (x_of (grass.floors[0].centre) == 1.f * u::m);
  MOPPE_CHECK (x_of (grass.floors[1].centre) == -19.f * u::m);
  MOPPE_CHECK (x_of (grass.floors[2].centre) == 6.f * u::m);
}

MOPPE_TEST (garage_rally_spotlights_need_a_driver_and_the_switch) {
  struct Glows final : test::RecordingRenderer {
    int calls = 0;
    void draw_list (const render::DrawList& dl, std::uint64_t) override {
      if (!dl.empty ())
        ++calls;
    }
  } renderer;
  FrameView frame;
  frame.camera.position = position (Vec3 (0, 2, 8));
  FleetEquip equip;
  const auto glow_calls = [&] (std::uint32_t slot, Doing doing) {
    renderer.calls = 0;
    draw_player_glows (renderer,
                       frame,
                       {
                         .owner_slot = slot,
                         .driven = driven_machine (doing),
                         .fleet = &frame.actors.fleet,
                         .equip = &equip,
                       });
    return renderer.calls;
  };
  for (auto slot : { 0u, 1u }) {
    const auto driving = Doing::driving (Machine::rally_car);
    equip.rally_car.lights_on = false;
    const auto dark = glow_calls (slot, driving);
    equip.rally_car.lights_on = true;
    MOPPE_CHECK (glow_calls (slot, Doing::on_foot ()) == dark);
    MOPPE_CHECK (glow_calls (slot, Doing::driving (Machine::jeep)) == dark);
    MOPPE_CHECK (glow_calls (slot, driving) > dark);
  }
}

MOPPE_TEST (sectional_door_clears_the_bay_and_occupies_the_tracks) {
  const auto ground = rescue_test_place_ground ();
  TrailheadBasePlan base;
  auto& garage = base.garage;
  garage.valid = true;
  garage.at =
    at_height (plan_position (400.f * u::m, 400.f * u::m), 80.f * u::m);
  garage.forward = unit_direction ({ .6f, 0, .8f });
  test::RecordingRenderer rr;
  TrailheadBaseLandscape scene;
  scene.rebuild (rr, base, ground);
  mov::TrunkField field;
  field.set_trunks (scene.colliders (), ground.period);
  field.append_boxes (scene.box_colliders ());
  field.focus (garage.at);
  const auto frame = structure_frame (garage.at, garage.forward);
  const auto blocked = [&] (meters_t y, meters_t x = {}) {
    const auto local = displacement (x, y, 6.f * u::m);
    const position_t from =
      position (frame.transform_point (displacement_value (local)));
    return field.cast_mover (
             from, {}, {}, .05f * u::m, along (garage.forward, -2.f * u::m)) <
           1.f * proportion[one];
  };
  const auto overhead = [&] {
    const auto local = displacement ({}, 4.f * u::m, 2.f * u::m);
    const position_t from =
      position (frame.transform_point (displacement_value (local)));
    return field.cast_down (from, .04f * u::m, .6f * u::m).hit;
  };
  constexpr auto closed = 0.f * proportion[one], half = .5f * proportion[one],
                 open = 1.f * proportion[one];
  sync_garage_door (field, 42, garage, closed);
  MOPPE_CHECK (blocked (1.f * u::m) && !overhead ());
  const auto revision = field.box_revision ();
  sync_garage_door (field, 42, garage, .001f * proportion[one], closed);
  MOPPE_CHECK (field.box_revision () == revision);
  sync_garage_door (field, 42, garage, half, closed);
  MOPPE_CHECK (!blocked (1.f * u::m) && blocked (2.5f * u::m));
  sync_garage_door (field, 42, garage, open, half);
  MOPPE_CHECK (!blocked (2.5f * u::m) && overhead ());
  MOPPE_CHECK (blocked (1.f * u::m, 3.f * u::m)); // The jamb is still there.
  sync_garage_door (field, 42, garage, closed, open);
  MOPPE_CHECK (blocked (1.f * u::m) && !overhead ());
}

MOPPE_TEST (garage_roof_colliders_block_vertical_takeoff) {
  RescueBaseFixture fx;
  const WorldGround wg = fx.ground ();
  const position_t spawn = position (Vec3 (250, 80, 250));
  const TrailheadBasePlan base = plan_trailhead_base (
    wg.place_ground (), spawn, unit_direction (Vec3 (0, 0, 1)));
  test::RecordingRenderer rr;
  TrailheadBaseLandscape landscape;
  landscape.rebuild (rr, base, wg.place_ground ());
  fx.trunks.append_trunks (landscape.colliders ());
  fx.trunks.append_boxes (landscape.box_colliders ());
  fx.trunks.focus (base.vehicle_garage.at);

  // Place a helicopter inside bay 2 of the 5-bay garage and attempt to climb
  // straight up; the solid pitched roof Box3D colliders must stop it beneath
  // the roofline instead of letting it fly through the roof!
  GameSession session (fx.params, fx.generated.surface ());
  session.helicopter ().set_trunks (&fx.trunks);
  const position_t bay_spot = base.vehicle_garage.bay_spots[2];
  session.helicopter ().place (bay_spot, base.vehicle_garage.forward);
  session.set_mode (Doing::driving (Machine::helicopter));
  InputFrame climb {};
  climb.boost = 1.0f * proportion[one];
  const meters_t ridge_top =
    y_of (base.vehicle_garage.at) + vehicle_garage_ridge_height + 0.4f * u::m;
  for (int tick = 0; tick < 240; ++tick)
    advance_game_session (fx.params,
                          fx.generated.surface (),
                          session,
                          climb,
                          (1.0f / 60.0f) * u::s,
                          &fx.trunks);
  MOPPE_CHECK (y_of (session.helicopter ().position ()) < ridge_top);
}

MOPPE_TEST (programming_house_above_garage_is_walkable_with_three_radars) {
  RescueBaseFixture fx;
  const WorldGround wg = fx.ground ();
  const position_t spawn = position (Vec3 (250, 80, 250));
  const TrailheadBasePlan base = plan_trailhead_base (
    wg.place_ground (), spawn, unit_direction (Vec3 (0, 0, 1)));
  MOPPE_CHECK (base.vehicle_garage.valid);

  // 1. base_rooms registers the 2nd-story Programming House loft above the
  // 5-bay garage.
  const std::vector<IndoorRoom> rooms = base_rooms (base);
  bool has_loft_room = false;
  for (const auto& room : rooms) {
    if (abs (room.floor - programming_house_floor_y) < 0.05f * u::m &&
        room.ceiling > programming_house_floor_y + 2.5f * u::m)
      has_loft_room = true;
  }
  MOPPE_CHECK (has_loft_room);

  // 2. Build colliders and verify the elevated Programming House floor, front
  // balcony, flat roof deck, and exterior staircase treads are all solid
  // walkable surfaces for Character::probe.
  test::RecordingRenderer rr;
  TrailheadBaseLandscape landscape;
  landscape.rebuild (rr, base, wg.place_ground ());
  fx.trunks.append_trunks (landscape.colliders ());
  fx.trunks.append_boxes (landscape.box_colliders ());
  fx.trunks.focus (base.vehicle_garage.at);

  const VehicleGaragePlan& vg = base.vehicle_garage;
  const Vec3 f_raw = direction_value (vg.forward);
  const Vec3 fwd = normalized (Vec3 (f_raw[0], 0.0f, f_raw[2]));
  const Vec3 left (fwd[2], 0.0f, -fwd[0]);
  const auto local_pt = [&] (meters_t lx, meters_t ly, meters_t lz) {
    const Vec3 o = position_value (vg.at);
    return position (o + left * meters_value (lx) +
                     Vec3 (0.0f, meters_value (ly), 0.0f) +
                     fwd * meters_value (lz));
  };

  // The back-wall collection board stops a body, not the bay aisle.
  for (int x : { -9, 0, 9 }) {
    const auto shelf = [&] (meters_t z) {
      return fx.trunks
        .cast_down (
          local_pt (x * u::m, 1.6f * u::m, z), .04f * u::m, .6f * u::m)
        .hit;
    };
    MOPPE_CHECK (shelf (-4.f * u::m));
    MOPPE_CHECK (!shelf (-3.f * u::m));
  }
  // Loft floor inside the doorway and front balcony deck both support standing.
  for (const auto& [lx, lz] : std::array<std::pair<meters_t, meters_t>, 3> {
         std::make_pair (8.0f * u::m, 2.0f * u::m),
         std::make_pair (0.0f * u::m, 5.2f * u::m),
         std::make_pair (12.3f * u::m, 5.2f * u::m),
       }) {
    const position_t start =
      local_pt (lx, programming_house_floor_y + 0.55f * u::m, lz);
    const auto hit = fx.trunks.cast_down (start, 0.22f * u::m, 1.2f * u::m);
    MOPPE_CHECK (hit.hit);
    if (hit.hit)
      MOPPE_CHECK (
        abs (y_of (hit.point) - (y_of (vg.at) + programming_house_floor_y)) <
        0.05f * u::m);
  }

  // Flat roof deck above the Programming House is also solid and walkable.
  {
    const position_t start = local_pt (
      0.0f * u::m, programming_house_roof_deck_y + 0.55f * u::m, 0.0f * u::m);
    const auto hit = fx.trunks.cast_down (start, 0.22f * u::m, 1.2f * u::m);
    MOPPE_CHECK (hit.hit);
    if (hit.hit)
      MOPPE_CHECK (abs (y_of (hit.point) -
                        (y_of (vg.at) + programming_house_roof_deck_y)) <
                   0.05f * u::m);
  }

  // Exterior staircase climbs monotonically with small walkable step rises!
  meters_t prev_y = y_of (vg.at) + vg.floor_height;
  const meters_t stair_x = vehicle_garage_half_width + 0.85f * u::m;
  for (int s = 0; s < 15; ++s) {
    const meters_t lz = programming_house_balcony_front_z + 4.20f * u::m -
                        (static_cast<float> (s) + 0.5f) * 0.28f * u::m;
    const auto hit = fx.trunks.cast_down (
      local_pt (stair_x, programming_house_floor_y + 0.8f * u::m, lz),
      0.10f * u::m,
      5.0f * u::m);
    MOPPE_CHECK (hit.hit);
    if (hit.hit) {
      MOPPE_CHECK (y_of (hit.point) >= prev_y - 0.02f * u::m);
      MOPPE_CHECK (y_of (hit.point) - prev_y < 0.35f * u::m);
      prev_y = y_of (hit.point);
    }
  }
  MOPPE_CHECK (abs (prev_y - (y_of (vg.at) + programming_house_floor_y)) <
               0.08f * u::m);

  // 3. A walker spawned inside the Programming House remains firmly grounded
  // on the 2nd-story floor (not airborne / falling).
  {
    GameSession session (fx.params, fx.generated.surface ());
    const position_t loft_spot =
      local_pt (8.1f * u::m, programming_house_floor_y, 2.35f * u::m);
    session.walker ().spawn (loft_spot, unit_direction (Vec3 (-1, 0, 0)));
    session.set_mode (Doing::on_foot ());
    InputFrame idle {};
    for (int tick = 0; tick < 30; ++tick)
      advance_game_session (fx.params,
                            fx.generated.surface (),
                            session,
                            idle,
                            (1.0f / 60.0f) * u::s,
                            &fx.trunks);
    MOPPE_CHECK (session.walker ().grounded ());
    MOPPE_CHECK (abs (y_of (session.walker ().position ()) -
                      (y_of (vg.at) + programming_house_floor_y)) <
                 0.08f * u::m);
    MOPPE_CHECK (!session.can_deploy_parachute (fx.generated.surface ()));

    session.set_rooms (rooms, wg.period ());
    session.orbit = vg.forward;
    session.settle_camera (fx.generated.surface ());
    MOPPE_CHECK (session.interior ().has_value ());
    const auto eye = session.camera ().position ();
    session.orbit = -vg.forward;
    session.orbit_zoom = 1.8f * scale_factor[one];
    session.settle_camera (fx.generated.surface ());
    const auto wide = session.camera ().position ();
    MOPPE_CHECK (y_of (wide) > y_of (eye) + 1.f * u::m);
    MOPPE_CHECK (dot (displacement_value (wide - eye), fwd) > 5.f);
    session.walker ().spawn (
      local_pt (8.1f * u::m, programming_house_roof_deck_y, 2.35f * u::m),
      vg.forward);
    session.settle_camera (fx.generated.surface ());
    MOPPE_CHECK (!session.interior ());
  }

  // 4. Dynamic radar sweep & glow beacon passes emit non-empty geometry.
  render::DrawList dynamic_dl;
  landscape.draw_dynamic (dynamic_dl,
                          vg.at,
                          0.0f * proportion[one],
                          unit_direction (Vec3 (1, 0, 0)),
                          2.5f * u::s);
  MOPPE_CHECK (!dynamic_dl.empty ());
  landscape.draw_glows (rr, vg.at, 0.25f * proportion[one], 2.5f * u::s, false);
}

MOPPE_TEST (scaled_fleet_restores_the_saved_size_before_the_next_tick) {
  RescueBaseFixture fx;
  GameSession s (fx.params, fx.generated.surface ());
  for (auto size :
       { AvatarSize::Tiny, AvatarSize::Colossal, AvatarSize::Normal }) {
    const auto saved = s.state ();
    const auto point = displacement (meters_t {}, 1.f * u::m, meters_t {});
    const auto before = s.bike ().point (point);
    s.logic ().m_customization.avatar.size = size;
    s.apply_avatar_scale ();
    const auto resized = s.state ();
    const auto after = s.bike ().point (point);
    s.restore (saved);
    MOPPE_CHECK ((s.bike ().point (point) - before).magnitude () <
                 .001f * u::m);
    s.restore (resized);
    MOPPE_CHECK ((s.bike ().point (point) - after).magnitude () < .001f * u::m);
  }
}

MOPPE_TEST (giant_parking_clears_an_occupied_return_and_a_wall) {
  RescueBaseFixture fx;
  GameSession s (fx.params, fx.generated.surface ());
  const auto at = position (Vec3 (250, 80, 250));
  const auto way = unit_direction (Vec3 (0, 0, 1));
  PlacesPlan places;
  const ParkingLot lot { s, fx.ground (), places, fx.trunks, at };
  s.logic ().m_customization.avatar.size = AvatarSize::Giant;
  s.jeep ().place (at, way);
  s.caddy ().place (at, way);
  s.set_mode (Doing::driving (Machine::jeep));
  Parking parking;
  parking.make_room (lot, {}, 1);
  MOPPE_CHECK (length (plan (s.caddy ().position () - at)) >= 35.f * u::m);
  const auto wall = position (Vec3 (250, 81, 296));
  fx.trunks.append_boxes (std::array { mov::SolidBox {
    .center = wall,
    .half_extents = spatial_extent_in_metres (Vec3 (1, 2, 1)) } });
  const auto bay = Parking::landing (lot, Machine::jeep, wall, way, {});
  MOPPE_CHECK (bay && length (plan (*bay - wall)) >= 18.f * u::m);
  MOPPE_CHECK (length (plan (*bay - s.caddy ().position ())) >= 35.f * u::m);
  const Parking::Neighbour peer {
    Machine::jeep, *bay, true, 5.f * scale_factor[one]
  };
  for (int i = 0; i < static_cast<int> (AvatarSize::Count); ++i) {
    s.logic ().m_customization.avatar.size = static_cast<AvatarSize> (i);
    s.apply_avatar_scale ();
    s.set_mode (Doing::driving (Machine::jeep));
    const auto next =
      Parking::landing (lot, Machine::jeep, *bay, way, { &peer, 1 });
    MOPPE_CHECK (next && length (plan (*next - *bay)) >= 17.f * u::m);
    step_out (s, Machine::jeep);
    MOPPE_CHECK (s.mount_within_reach () == Machine::jeep);
  }
  s.set_mode (Doing::driving (Machine::jeep));
  const Parking::Neighbour driver {
    Machine::jeep, s.jeep ().position (), true, 5.f * scale_factor[one], true
  };
  parking.make_room (lot, { &driver, 1 }, 1);
  MOPPE_CHECK (length (plan (s.jeep ().position () - driver.at)) >=
               8.9f * u::m);
}

MOPPE_TEST (newcomers_park_beside_their_landmarks_across_the_world_seam) {
  RescueBaseFixture fx;
  const auto ground = fx.ground ();
  const auto spawn = position (Vec3 (250, 80, 250));
  const auto base = plan_trailhead_base (
    ground.place_ground (), spawn, unit_direction (Vec3 (0, 0, 1)));
  PlacesPlan places;
  std::vector<Parking::Neighbour> peers;
  const auto apart = [&] (position_t a, position_t b) {
    return length (
      terrain::torus_offset (plan (a), plan (b), ground.period ()));
  };
  for (int player = 0; player < 8; ++player) {
    GameSession session (fx.params, fx.generated.surface ());
    session.bike ().reset (position_value (spawn));
    Parking parking;
    const ParkingLot lot { session, ground, places, fx.trunks, spawn, &base };
    parking.park_spaceship (lot);
    parking.park_nasa_shuttle (lot);
    parking.park_land_and_air (lot);
    if (player == 0) {
      const auto& van = session.ice_cream_truck ();
      for (const auto* car :
           { &session.police_car (), &session.school_bus () }) {
        MOPPE_CHECK (apart (van.position (), car->position ()) > 5.0f * u::m);
        const auto gap =
          position_value (car->position ()) - position_value (van.position ());
        MOPPE_CHECK (std::abs (dot (gap, direction_value (van.forward ()))) <
                     0.1f);
        MOPPE_CHECK (dot (direction_value (van.forward ()),
                          direction_value (car->forward ())) > 0.99f);
      }
    } else {
      parking.make_room (lot, peers, player);
      MOPPE_CHECK (apart (session.plane ().position (),
                          base.runway.plane_spot) < 120.0f * u::m);
      for (const auto& peer : peers) {
        for (int i = 0; i < machine_count; ++i) {
          const auto m = static_cast<Machine> (i);
          if (!retired_vehicle (m) && machine_kind (m).medium != Medium::water)
            MOPPE_CHECK (apart (session.machine_body (m).position, peer.at) >=
                         machine_kind (m).shadow_radius +
                           machine_kind (peer.machine).shadow_radius);
        }
      }
    }
    // The senior bikes have left, but the rest of each fleet is still here.
    for_each_machine (session.fleet (), [&] (Machine m, const auto& body) {
      if (!retired_vehicle (m) && m != Machine::bike &&
          machine_kind (m).medium != Medium::water)
        peers.push_back (
          { m,
            position (position_value (body.position ()) + Vec3 (640, 0, 0)),
            true });
    });
    MOPPE_CHECK (apart (session.bike ().position (), spawn) < 0.1f * u::m);
  }
}

MOPPE_TEST (garage_starts_with_motocross_and_unlocks_twenty_rides) {
  RescueBaseFixture fx;
  GameSession session (fx.params, fx.generated.surface ());
  for (int badges = 0; badges <= 4; ++badges) {
    session.set_badges (badges);
    int open = 0;
    for_each_machine (session.fleet (), [&] (Machine m, const auto&) {
      if (session.unlocked (m))
        ++open;
      if (retired_vehicle (m))
        MOPPE_CHECK (!session.unlocked (m));
    });
    MOPPE_CHECK (open == (std::array { 1, 6, 11, 16, 20 }[badges]));
    MOPPE_CHECK (session.unlocked (Machine::bike));
    MOPPE_CHECK (session.unlocked (Machine::pickup) == (badges >= 2));
  }
  session.set_badges (0);
  session.start_on_foot ();
  session.set_mode (Doing::driving (Machine::pickup));
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
}

MOPPE_TEST (trailhead_garage_and_world_landmarks_spread_the_fleet) {
  RescueBaseFixture fx;
  GameSession session (fx.params, fx.generated.surface ());
  const auto ground = fx.ground ();
  const auto spawn = position (Vec3 (250, 80, 250));
  const auto base = plan_trailhead_base (
    ground.place_ground (), spawn, unit_direction (Vec3 (0, 0, 1)));
  PlacesPlan places;
  Parking parking;
  const ParkingLot lot { session, ground, places, fx.trunks, spawn, &base };
  parking.park_spaceship (lot);
  parking.park_nasa_shuttle (lot);
  parking.park_land_and_air (lot);

  const auto dist_between = [&] (const position_t& a, const position_t& b) {
    return length (
      terrain::torus_offset (plan (a), plan (b), ground.period ()));
  };

  // Core 5 land vehicles stand cleanly inside the 5-bay trailhead garage.
  for (std::size_t col = 0; col < VehicleGaragePlan::bay_count; ++col) {
    const Machine m = base.vehicle_garage.bay_machines[col];
    const position_t at = session.machine_body (m).position;
    MOPPE_CHECK (dist_between (at, base.vehicle_garage.bay_spots[col]) <
                 1.5f * u::m);
  }
  // Fire truck stands inside the fire garage.
  MOPPE_CHECK (dist_between (session.fire_truck ().position (),
                             base.garage.bay_spot) < 1.5f * u::m);
  // Bush plane and helicopter stand at the remote airfield (well away from the
  // trailhead garage).
  MOPPE_CHECK (dist_between (session.plane ().position (),
                             base.runway.plane_spot) < 1.5f * u::m);
  MOPPE_CHECK (dist_between (session.helicopter ().position (),
                             base.helipad.at) < 1.5f * u::m);
  MOPPE_CHECK (dist_between (session.plane ().position (),
                             base.vehicle_garage.at) >= 50.0f * u::m);
  // Shuttles stand at their own well-separated remote launch complexes.
  MOPPE_CHECK (dist_between (session.fleet ().spaceship.position (),
                             base.launch_site.pad_spot) < 1.0f * u::m);
  MOPPE_CHECK (dist_between (session.nasa_shuttle ().position (),
                             base.nasa_site.pad_spot) < 1.0f * u::m);
  MOPPE_CHECK (dist_between (base.launch_site.at, base.nasa_site.at) >=
               60.0f * u::m);
  MOPPE_CHECK (dist_between (base.launch_site.at, base.vehicle_garage.at) >=
               60.0f * u::m);
  MOPPE_CHECK (dist_between (base.nasa_site.at, base.vehicle_garage.at) >=
               60.0f * u::m);

  // Verify the realistic NASA Space Shuttle launches briskly under RS-25 main
  // engine burn, retracts its landing gear, and opens its payload bay doors.
  session.set_mode (Doing::driving (Machine::nasa_shuttle));
  InputFrame launch {};
  launch.boost = 1.0f * proportion[one];
  launch.use_held = true;
  launch.hang_hammock = true;
  const auto& orbiter = session.nasa_shuttle ();
  const auto pad_pos = orbiter.position ();
  for (int tick = 0; tick < 240; ++tick) {
    advance_game_session (fx.params,
                          fx.generated.surface (),
                          session,
                          launch,
                          (1.0f / 60.0f) * u::s,
                          &fx.trunks);
    step_vehicle_equipment (
      session, launch, false, (1.0f / 60.0f) * u::s, ground, fx.trunks);
    launch.hang_hammock = false;
  }
  MOPPE_CHECK (position_value (orbiter.position ())[1] >
               position_value (pad_pos)[1] + 35.0f);
  MOPPE_CHECK (session.logic ().m_equip.nasa_shuttle.bay_doors_open);
  MOPPE_CHECK (session.logic ().m_equip.nasa_shuttle.bay_doors >
               0.8f * proportion[one]);
  MOPPE_CHECK (session.logic ().m_equip.nasa_shuttle.gear_down <
               0.5f * proportion[one]);
  MOPPE_CHECK (!session.logic ().m_equip.nasa_shuttle.plume.empty ());

  session.set_mode (Doing::driving (Machine::spaceship));
  InputFrame climb {};
  climb.boost = 1.0f * proportion[one];
  const auto& shuttle = session.fleet ().spaceship;
  const auto takeoff = shuttle.position ();
  for (int tick = 0; tick < 360; ++tick)
    advance_game_session (fx.params,
                          fx.generated.surface (),
                          session,
                          climb,
                          (1.0f / 60.0f) * u::s,
                          &fx.trunks);
  MOPPE_CHECK (position_value (shuttle.position ())[1] >
               position_value (takeoff)[1] + 1.0f);
}

MOPPE_TEST (new_machines_park_and_operate_equipment_cleanly) {
  RescueBaseFixture fx;
  GameSession session (fx.params, fx.generated.surface ());
  const WorldGround wg = fx.ground ();
  const position_t spawn = position (Vec3 (250.0f, 80.0f, 250.0f));
  const TrailheadBasePlan base = plan_trailhead_base (
    wg.place_ground (), spawn, unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));

  session.fire_truck ().place (base.garage.bay_spot, base.garage.forward);
  session.helicopter ().place (base.helipad.at, base.helipad.forward);
  session.harvester ().place (base.harvester_spot, base.harvester_forward);
  session.garbage_truck ().place (spawn,
                                  unit_direction (Vec3 (1.0f, 0.0f, 0.0f)));
  session.timber_truck ().place (spawn,
                                 unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));
  session.plane ().place (base.runway.plane_spot, base.runway.forward);

  // Fire truck parks inside the garage bay; helicopter parks on the helipad;
  // plane parks on the runway beside the garage!
  const auto flat = [] (const position_t& a, const position_t& b) {
    const plan_displacement_t d = plan (a) - plan (b);
    return meters_value (hypot (x_of (d), z_of (d)));
  };
  MOPPE_CHECK (flat (session.fire_truck ().position (), base.garage.bay_spot) <
               1.0f);
  MOPPE_CHECK (flat (session.helicopter ().position (), base.helipad.at) <
               1.0f);
  MOPPE_CHECK (flat (session.plane ().position (), base.runway.plane_spot) <
               1.0f);

  // Exercise falling tree physics and harvester grabbing a fallen tree.

  HarvesterEquip& hv = session.logic ().m_equip.harvester;
  const position_t tree_root =
    session.harvester ().point (displacement (Vec3 (0.0f, 0.0f, 4.5f)));
  spawn_falling_tree (hv, wg, tree_root, session.harvester ().left ());
  MOPPE_CHECK (hv.fallen_trees.size () == 1u);
  for (int i = 0; i < 240; ++i)
    step_fallen_trees (session, 0.016f * u::s, wg);
  MOPPE_CHECK (hv.fallen_trees.size () == 1u && hv.fallen_trees[0].landed);

  // Drive harvester & press E to pick up the fallen tree!
  session.set_mode (Doing::driving (Machine::harvester));
  InputFrame grab {};
  grab.use = true;
  grab.use_held = true;
  step_vehicle_equipment (session, grab, false, 0.016f * u::s, wg, fx.trunks);
  MOPPE_CHECK (hv.held_tree.has_value ());

  InputFrame fire {};
  fire.use_held = true;
  // Exercise Garbage Truck compactor & Timber Truck crane!
  session.set_mode (Doing::driving (Machine::garbage_truck));
  step_vehicle_equipment (session, fire, false, 0.25f * u::s, wg, fx.trunks);
  MOPPE_CHECK (session.logic ().m_equip.garbage_truck.compactor_phase >
               0.05f * proportion[one]);

  session.set_mode (Doing::driving (Machine::timber_truck));
  step_vehicle_equipment (session, fire, false, 0.25f * u::s, wg, fx.trunks);
  MOPPE_CHECK (session.logic ().m_equip.timber_truck.crane_active);

  // The tree just grabbed is already marked picked up on the ground.
  // Transfer it once from the grapple, then the rack, then a dropped log.
  auto& truck = session.logic ().m_equip.timber_truck;
  session.timber_truck ().place (
    session.harvester ().point (displacement (Vec3 (0, 0, 8))),
    session.harvester ().forward ());
  hv.bunk_logs.push_back (CarriedTree {});
  hv.ground_logs.push_back ({ .centre = session.harvester ().position () });
  const auto lift = [&] (seconds_t dt) {
    step_vehicle_equipment (session, fire, false, dt, wg, fx.trunks);
  };
  lift (0.01f * u::s);
  MOPPE_CHECK (truck.log_count == 1 && !hv.held_tree);
  lift (0.1f * u::s);
  MOPPE_CHECK (hv.bunk_logs.size () == 1 && truck.log_count == 1);
  lift (0.8f * u::s);
  MOPPE_CHECK (hv.bunk_logs.empty () && truck.log_count == 2);
  lift (0.8f * u::s);
  MOPPE_CHECK (hv.ground_logs.empty () && truck.log_count == 3);
  lift (0.8f * u::s);
  MOPPE_CHECK (truck.log_count == 3);
  truck.log_count = TimberTruckEquip::max_logs;
  hv.bunk_logs.push_back (CarriedTree {});
  lift (0.8f * u::s);
  MOPPE_CHECK (hv.bunk_logs.size () == 1 &&
               truck.log_count == TimberTruckEquip::max_logs);

  // Exercise Propeller Plane spinning prop & skywriting smoke!
  session.set_mode (Doing::driving (Machine::plane));
  for (int i = 0; i < 15; ++i)
    step_vehicle_equipment (session, fire, false, 0.05f * u::s, wg, fx.trunks);
  MOPPE_CHECK (session.logic ().m_equip.plane.prop_angle > 1.0f * u::rad);
  MOPPE_CHECK (!session.logic ().m_equip.plane.smoke.empty ());

  // Exercise Monster Truck nitro and Ice Cream Truck confetti!
  session.monster_truck ().place (base.monster_spot, base.monster_forward);
  session.ice_cream_truck ().place (spawn,
                                    unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));

  session.set_mode (Doing::driving (Machine::monster_truck));
  step_vehicle_equipment (session, fire, false, 0.05f * u::s, wg, fx.trunks);
  MOPPE_CHECK (session.logic ().m_equip.monster_truck.nitro);

  session.set_mode (Doing::driving (Machine::ice_cream_truck));
  for (int i = 0; i < 6; ++i)
    step_vehicle_equipment (session, fire, false, 0.05f * u::s, wg, fx.trunks);
  MOPPE_CHECK (!session.logic ().m_equip.ice_cream_truck.sparks.empty ());
}

MOPPE_TEST (rescue_cutscene_plays_all_five_acts_and_extinguishes_fire) {
  RescueBaseFixture fx;
  GameSession session (fx.params, fx.generated.surface ());
  const WorldGround wg = fx.ground ();
  const position_t spawn = position (Vec3 (250.0f, 80.0f, 250.0f));
  const TrailheadBasePlan base = plan_trailhead_base (
    wg.place_ground (), spawn, unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));

  RescueCutscene cutscene;
  cutscene.start (session, base, wg, fx.trunks);
  MOPPE_CHECK (cutscene.active ());
  MOPPE_CHECK (cutscene.act () == RescueCutscene::Act::FireSpreads);
  MOPPE_CHECK (session.firefighting ().wildfire.active_count () >= 1u);

  bool saw_rollout = false;
  bool saw_tree_fall = false;
  bool saw_harvester = false;
  bool saw_extinguish = false;
  bool saw_door_open = false;
  bool saw_spraying = false;
  bool finished = false;

  for (int i = 0; i < 2400 && !finished; ++i) {
    session.logic ().m_total_time += 0.016f * u::s;
    finished = cutscene.step (0.016f * u::s, session, wg, fx.trunks);
    saw_rollout |= cutscene.act () == RescueCutscene::Act::GarageRollout;
    saw_tree_fall |= cutscene.act () == RescueCutscene::Act::DriveAndTreeFall &&
                     !session.logic ().m_equip.harvester.fallen_trees.empty ();
    saw_harvester |= cutscene.act () == RescueCutscene::Act::HarvesterClears;
    saw_extinguish |= cutscene.act () == RescueCutscene::Act::ExtinguishFire;
    saw_door_open |= cutscene.door_open () > 0.9f * proportion[one];
    saw_spraying |= session.logic ().m_equip.fire_truck.spraying;
    if (cutscene.active ())
      MOPPE_CHECK (cutscene.camera (session, wg).has_value ());
  }

  MOPPE_CHECK (saw_rollout);
  MOPPE_CHECK (saw_door_open);
  MOPPE_CHECK (saw_tree_fall);
  MOPPE_CHECK (saw_harvester);
  MOPPE_CHECK (saw_extinguish);
  MOPPE_CHECK (saw_spraying);
  MOPPE_CHECK (finished);
  MOPPE_CHECK (!cutscene.active ());
  // Harvester loaded the cleared fallen tree onto its timber bunk!
  MOPPE_CHECK (!session.logic ().m_equip.harvester.bunk_logs.empty ());
}

MOPPE_TEST (retired_equipment_casts_no_shadows) {
  FleetPoses fleet {};
  FleetEquip parked {};
  parked.timber_truck.log_count = 0;
  parked.garbage_truck.compacting = false;
  parked.garbage_truck.compactor_phase = 0.0f * proportion[one];

  FleetEquip loaded = parked;
  loaded.timber_truck.log_count = 5;
  loaded.garbage_truck.compacting = true;

  moppe::test::RecordingRenderer renderer;
  render::DrawList dl;
  cast_fleet (renderer, dl, fleet, &parked);
  const std::size_t parked_draws = renderer.meshes_drawn;

  renderer.meshes_drawn = 0;
  dl.clear ();
  cast_fleet (renderer, dl, fleet, &loaded);
  const std::size_t loaded_draws = renderer.meshes_drawn;

  // Retired machines must leave no shadows, even with old equipment.
  MOPPE_CHECK (loaded_draws == parked_draws);
}

MOPPE_TEST (air_machines_never_trigger_ground_stuck_heave) {
  RescueBaseFixture fx;
  const map::SurfaceGeometry& surface = fx.generated.surface ();
  GameSession session (fx.params, surface);
  const position_t pad = position (Vec3 (320.0f, 80.0f, 320.0f));
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  for (const Machine craft : { Machine::helicopter,
                               Machine::plane,
                               Machine::spaceship,
                               Machine::nasa_shuttle }) {
    visit (session.fleet (), craft, [&] (Machine, auto& body) {
      if constexpr (requires { body.place (pad, north); })
        body.place (pad, north);
    });
    session.set_mode (Doing::driving (craft));
    session.logic ().m_trouble[static_cast<std::size_t> (craft)] = {};
    InputFrame input {};
    input.drive = 1.0f * control_signal[one];
    for (int i = 0; i < 300; ++i)
      advance_game_session (fx.params,
                            surface,
                            session,
                            input,
                            0.016f * u::s,
                            &fx.trunks,
                            GroundCover {},
                            terrain::WaterView {});
    MOPPE_CHECK (
      session.logic ().m_trouble[static_cast<std::size_t> (craft)].heaves == 0);
  }
}

MOPPE_TEST (all_air_machines_report_airborne_step_out_and_bailout_hop) {
  RescueBaseFixture fx;
  const map::SurfaceGeometry& surface = fx.generated.surface ();
  GameSession session (fx.params, surface);
  const position_t pad = position (Vec3 (320.0f, 80.0f, 320.0f));
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  session.plane ().place (pad, north);
  session.set_mode (Doing::driving (Machine::plane));
  MOPPE_CHECK (session.can_step_out_of_aircraft ());

  // Spool up and climb well above ground: stepping out now counts as an
  // airborne bailout and launches the walker with a clean upward/lateral hop.
  for (int i = 0; i < 250; ++i)
    advance_game_session (fx.params,
                          surface,
                          session,
                          InputFrame {},
                          0.016f * u::s,
                          &fx.trunks,
                          GroundCover {},
                          terrain::WaterView {});
  for (int i = 0; i < 200; ++i) {
    InputFrame climb {};
    climb.boost = 1.0f * proportion[one];
    advance_game_session (fx.params,
                          surface,
                          session,
                          climb,
                          0.016f * u::s,
                          &fx.trunks,
                          GroundCover {},
                          terrain::WaterView {});
  }
  MOPPE_CHECK (session.plane ().altitude () > 5.0f * u::m);
  MOPPE_CHECK (!session.can_step_out_of_aircraft ());
  const velocity_t craft_vel = session.plane ().velocity ();
  InputFrame bail {};
  bail.toggle_mount = true;
  advance_game_session (fx.params,
                        surface,
                        session,
                        bail,
                        0.016f * u::s,
                        &fx.trunks,
                        GroundCover {},
                        terrain::WaterView {});
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  // Bailout hop adds +1.8 m/s upward relative to the craft's velocity (minus
  // one 16 ms gravity step).
  MOPPE_CHECK (velocity_value (session.walker ().velocity ())[1] >
               velocity_value (craft_vel)[1] + 1.0f);
}

MOPPE_TEST (aircraft_camera_levels_ahead_and_demo_pilot_skips_car_brakes) {
  RescueBaseFixture fx;
  const map::SurfaceGeometry& surface = fx.generated.surface ();
  GameSession session (fx.params, surface);
  const position_t pad = position (Vec3 (320.0f, 80.0f, 320.0f));
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  // Flying a plane forward pitches its nose down, yet camera_rig().ahead
  // stays horizontal just like the helicopter's.
  session.plane ().place (pad, north);
  session.set_mode (Doing::driving (Machine::plane));
  for (int i = 0; i < 250; ++i)
    advance_game_session (fx.params,
                          surface,
                          session,
                          InputFrame {},
                          0.016f * u::s,
                          &fx.trunks,
                          GroundCover {},
                          terrain::WaterView {});
  InputFrame forward {};
  forward.drive = 1.0f * control_signal[one];
  forward.boost = 0.5f * proportion[one];
  for (int i = 0; i < 60; ++i)
    advance_game_session (fx.params,
                          surface,
                          session,
                          forward,
                          0.016f * u::s,
                          &fx.trunks,
                          GroundCover {},
                          terrain::WaterView {});
  MOPPE_CHECK (std::abs (direction_value (session.plane ().forward ())[1]) >
               0.02f);
  MOPPE_CHECK (std::abs (direction_value (session.camera_rig ().ahead)[1]) <
               1e-4f);

  // DemoPilot climbs aircraft during the 4..9s window, boosts bikes during
  // 0..1.35s, and never slams the brake (`boost`) on cars like the jeep,
  // monster truck, or ice cream truck.
  DemoPilot pilot;
  Parking parking;
  WorldGround ground { fx.params, fx.generated, fx.trunks };

  session.set_mode (Doing::driving (Machine::plane));
  const InputFrame plane_climb = pilot.steer (
    InputFrame {}, session, parking, ground, 6.0f * u::s, 0.016f * u::s);
  MOPPE_CHECK (plane_climb.boost > 0.5f * proportion[one]);

  session.set_mode (Doing::driving (Machine::bike));
  const InputFrame bike_boost = pilot.steer (
    InputFrame {}, session, parking, ground, 0.5f * u::s, 0.016f * u::s);
  MOPPE_CHECK (bike_boost.boost > 0.5f * proportion[one]);

  for (const Machine car : { Machine::jeep,
                             Machine::monster_truck,
                             Machine::ice_cream_truck,
                             Machine::police_car }) {
    session.set_mode (Doing::driving (car));
    const InputFrame car_drive = pilot.steer (
      InputFrame {}, session, parking, ground, 0.5f * u::s, 0.016f * u::s);
    MOPPE_CHECK (car_drive.boost == 0.0f * proportion[one]);
  }
}

MOPPE_TEST (monster_truck_nitro_only_pushes_when_grounded_and_below_cap) {
  RescueBaseFixture fx;
  const map::SurfaceGeometry& surface = fx.generated.surface ();
  GameSession session (fx.params, surface);
  WorldGround ground { fx.params, fx.generated, fx.trunks };
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  const position_t high = position (Vec3 (320.0f, 160.0f, 320.0f));

  session.monster_truck ().place (high, north);
  session.set_mode (Doing::driving (Machine::monster_truck));
  // One tick so grounded() reflects being 80 m in the air.
  advance_game_session (fx.params,
                        surface,
                        session,
                        InputFrame {},
                        0.016f * u::s,
                        &fx.trunks,
                        GroundCover {},
                        terrain::WaterView {});
  MOPPE_CHECK (!session.monster_truck ().grounded ());
  const speed_t before_vz = z_of (session.monster_truck ().velocity ());
  InputFrame nitro {};
  nitro.use_held = true;
  step_vehicle_equipment (
    session, nitro, false, 0.016f * u::s, ground, fx.trunks);
  MOPPE_CHECK (session.logic ().m_equip.monster_truck.nitro);
  // Airborne nitro must not add forward impulse.
  MOPPE_CHECK_NEAR (speed_value (z_of (session.monster_truck ().velocity ())),
                    speed_value (before_vz),
                    1e-3f);
}

MOPPE_TEST (teleport_keeps_all_aircraft_hovering_when_airborne) {
  RescueBaseFixture fx;
  const map::SurfaceGeometry& surface = fx.generated.surface ();
  GameSession session (fx.params, surface);
  WorldGround ground { fx.params, fx.generated, fx.trunks };
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  const plan_position_t dest = plan_position (260.0f, 260.0f);
  const meters_t dest_ground =
    terrain::surface_elevation_value (ground.elevation (dest)) * u::m;

  for (const Machine craft : { Machine::helicopter,
                               Machine::plane,
                               Machine::spaceship,
                               Machine::nasa_shuttle }) {
    const position_t airborne = position (Vec3 (320.0f, 120.0f, 320.0f));
    visit (session.fleet (), craft, [&] (Machine, auto& body) {
      if constexpr (std::same_as<std::remove_cvref_t<decltype (body)>,
                                 mov::Helicopter>) {
        body.place (airborne, north);
        mov::Helicopter::State s = body.state ();
        s.body.position = position_value (airborne);
        s.rotor = 1.0f * proportion[one];
        s.grounded = false;
        s.parked = false;
        body.restore (s);
      }
    });
    session.set_mode (Doing::driving (craft));
    teleport_to (session, ground, dest);
    MOPPE_CHECK (session.logic ().m_doing == Doing::driving (craft));
    visit (session.fleet (), craft, [&] (Machine, const auto& body) {
      if constexpr (std::same_as<std::remove_cvref_t<decltype (body)>,
                                 mov::Helicopter>) {
        MOPPE_CHECK (y_of (body.position ()) > dest_ground + 18.0f * u::m);
        MOPPE_CHECK (body.rotor () > 0.9f * proportion[one]);
      }
    });
  }
}

MOPPE_TEST (trailhead_base_clearance_wraps_across_torus_and_guards_runway) {
  auto ground = rescue_test_place_ground ();
  const position_t spawn = position (Vec3 (400.0f, 80.0f, 400.0f));
  const TrailheadBasePlan base =
    plan_trailhead_base (ground, spawn, unit_direction (Vec3 (0, 0, 1)));
  // A point one torus period away from the garage or runway is still on top
  // of the base and must not be treated as clear.
  const position_t wrapped_garage =
    base.garage.at + quantity_cast<isq::position_vector> (
                       displacement (plan_value (base.period).x () * u::m,
                                     0.0f * u::m,
                                     -plan_value (base.period).z () * u::m));
  MOPPE_CHECK (!clear_of_trailhead_base (base, wrapped_garage, 1.0f * u::m));
  const position_t wrapped_runway =
    base.runway.start +
    quantity_cast<isq::position_vector> (displacement (
      -plan_value (base.period).x () * u::m, 0.0f * u::m, 0.0f * u::m));
  MOPPE_CHECK (!clear_of_trailhead_base (base, wrapped_runway, 1.0f * u::m));

  // Zero-length runway profile query must return profile[0] without NaN/OOB.
  RunwayPlan zero_rw {};
  zero_rw.length = 0.0f * u::m;
  zero_rw.profile[0] = 42.0f * u::m;
  MOPPE_CHECK (runway_elevation_at (zero_rw, 5.0f * u::m) == 42.0f * u::m);
}

MOPPE_TEST (local_earthworks_match_overlapping_pads_across_the_seam) {
  terrain::SiteEarthworks pads (plan_extent (500.f * u::m, 300.f * u::m));
  const auto field = terrain::surface_elevation_point (10.f * u::m);
  pads.add ({ .center = plan_position (498.f, 280.f),
              .half_x = 3.f * u::m,
              .half_z = 4.f * u::m,
              .elevation = field + 5.f * u::m,
              .apron_forward = 25.f * u::m,
              .apron_half_x = 6.f * u::m });
  pads.add ({ .center = plan_position (250.f, 150.f),
              .half_x = 10.f * u::m,
              .elevation = field });
  pads.add ({ .center = plan_position (2.f, 1.f),
              .half_x = 4.f * u::m,
              .elevation = field - 2.f * u::m });
  const auto local =
    pads.overlapping (plan_position (500.f, 0.f), 12.f * u::m, 6.f * u::m);
  MOPPE_CHECK (local.size () == 2);
  for (int x = 488; x <= 512; ++x)
    for (int z = -6; z <= 6; ++z) {
      const auto at = plan_position (x * u::m, z * u::m);
      MOPPE_CHECK (local.ground (at, field) == pads.ground (at, field));
    }

  // Batched grading must preserve the order of overlapping cuts and fills,
  // including the apron that reaches across the z seam into tile (0, 0).
  const terrain::TerrainDomain domain (100, 60, 5.f * u::m, 5.f * u::m);
  std::vector<terrain::SurfaceElevation> tile (80 * 80, field);
  pads.apply_to_tile (domain, 0, 0, 20, 4, tile);
  for (int z = 0; z < 80; ++z)
    for (int x = 0; x < 80; ++x) {
      const auto at =
        plan_position ((x - 1.5f) * 1.25f * u::m, (z - 1.5f) * 1.25f * u::m);
      MOPPE_CHECK (tile[z * 80 + x] == pads.ground (at, field));
    }
}

MOPPE_TEST (fleet_shadow_rejects_distant_machines_but_keeps_detached_trailer) {
  FleetPoses fleet {};
  moppe::test::RecordingRenderer renderer;
  render::DrawList dl;
  render::ShadowCascade cascade {};
  cascade.focus = position (Vec3 (1000, 0, 0));
  cascade.focus_light_view_proj = Mat4::ortho (-160, 160, -160, 160, 1, 1280);
  cast_fleet (renderer, dl, fleet, nullptr, &cascade);
  MOPPE_CHECK (renderer.meshes_drawn == 0);
  fleet.tractor.trailer_position = cascade.focus;
  cast_fleet (renderer, dl, fleet, nullptr, &cascade);
  MOPPE_CHECK (renderer.meshes_drawn > 0);
}

MOPPE_TEST (customizer_warms_one_missing_stock_machine_per_pass) {
  FleetPoses fleet {};
  moppe::test::RecordingRenderer renderer;
  render::DrawList dl;
  render::ShadowCascade cascade {};
  cascade.focus = position (Vec3 (1000, 0, 0));
  cascade.focus_light_view_proj = Mat4::ortho (-160, 160, -160, 160, 1, 1280);
  for (int i = 0; i < machine_count; ++i) {
    if (retired_vehicle (static_cast<Machine> (i)))
      continue;
    renderer.meshes_drawn = 0;
    cast_fleet (renderer, dl, fleet, nullptr, &cascade, true);
    MOPPE_CHECK (renderer.meshes_drawn > 0);
  }
  renderer.meshes_drawn = 0;
  cast_fleet (renderer, dl, fleet, nullptr, &cascade, true);
  MOPPE_CHECK (renderer.meshes_drawn == 0);
}
