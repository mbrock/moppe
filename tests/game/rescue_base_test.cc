#include <moppe/game/demo_pilot.hh>
#include <moppe/game/equipment_step.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/rescue_cutscene.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/way_back.hh>
#include <moppe/map/surface.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>

using namespace moppe;
using namespace moppe::game;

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

    RescueBaseFixture ()
        : params (make_params ()), generated (make_world (params)) {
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

    static GeneratedWorld make_world (const WorldParams& p) {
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

MOPPE_TEST (
  trailhead_base_plans_garage_little_house_and_helipad_with_clearings) {
  const PlaceGround pg = rescue_test_place_ground ();
  const position_t spawn = position (Vec3 (400.0f, 80.0f, 400.0f));
  const direction_t heading = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  const TrailheadBasePlan base = plan_trailhead_base (pg, spawn, heading);
  MOPPE_CHECK (base.garage.valid);
  MOPPE_CHECK (base.house.valid);
  MOPPE_CHECK (base.helipad.valid);
  MOPPE_CHECK (base.runway.valid);
  MOPPE_CHECK (base.has_harvester_spot);

  // Garage, little house, and helipad stay clearly separated, and the runway
  // sits right beside the garage!
  const auto flat = [] (const position_t& a, const position_t& b) {
    const plan_displacement_t d = plan (a) - plan (b);
    return meters_value (hypot (x_of (d), z_of (d)));
  };
  MOPPE_CHECK (flat (base.garage.at, base.house.building.at) >= 17.5f);
  MOPPE_CHECK (flat (base.garage.at, base.helipad.at) >= 21.5f);
  MOPPE_CHECK (flat (base.house.building.at, base.helipad.at) >= 19.5f);
  MOPPE_CHECK (flat (base.garage.at, base.runway.start) <= 26.0f);

  // Clearings cover all structures, the drive lane, and the runway.
  PlacesPlan places;
  places.period = pg.period;
  append_base_clearings (base, places);
  MOPPE_CHECK (cleared (places, base.garage.at));
  MOPPE_CHECK (cleared (places, base.house.building.at));
  MOPPE_CHECK (cleared (places, base.helipad.at));
  MOPPE_CHECK (cleared (places, base.runway.plane_spot));

  // Walkable/drivable floor heights exist inside garage, little house, on
  // helipad, and along the asphalt runway!
  MOPPE_CHECK (base_floor_at (base, plan (base.garage.at)).has_value ());
  MOPPE_CHECK (
    base_floor_at (base, plan (base.house.building.at)).has_value ());
  MOPPE_CHECK (base_floor_at (base, plan (base.helipad.at)).has_value ());
  MOPPE_CHECK (
    base_floor_at (base, plan (base.runway.plane_spot)).has_value ());
  MOPPE_CHECK (base_rooms (base).size () == 2u);

  // Baked geometry and colliders build cleanly without crashing.
  test::RecordingRenderer rr;
  TrailheadBaseLandscape landscape;
  landscape.rebuild (rr, base, pg);
  MOPPE_CHECK (!landscape.colliders ().empty ());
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

MOPPE_TEST (helipad_keeps_its_ramp_and_fill_off_the_road_shoulder) {
  auto ground = rescue_test_place_ground ();
  const auto spawn = position (Vec3 (400, 80, 400));
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  const auto original = plan_trailhead_base (ground, spawn, forward);
  const auto z = z_of (original.helipad.at);
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (int x = 180; x <= 620; x += 4) {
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
  const auto& pad = base.helipad;
  const auto rim = plan_position (x_of (pad.at) + pad.radius, z_of (pad.at));
  const auto deck = base_floor_at (base, plan (pad.at));
  MOPPE_CHECK (deck.has_value ());
  MOPPE_CHECK (*deck > ground.ground (rim) + 0.13f * u::m);
}

MOPPE_TEST (fleet_garage_has_separate_bays_and_shuttle_launch_pad) {
  RescueBaseFixture fx;
  GameSession session (fx.params, fx.generated.surface ());
  const auto ground = fx.ground ();
  const auto spawn = position (Vec3 (250, 80, 250));
  const auto base = plan_trailhead_base (
    ground.place_ground (), spawn, unit_direction (Vec3 (0, 0, 1)));
  PlacesPlan places;
  Parking garage;
  const ParkingLot lot { session, ground, places, fx.trunks, spawn, &base };
  garage.park_spaceship (lot);
  garage.park_nasa_shuttle (lot);
  garage.fill_depot (lot);
  std::vector<plan_position_t> occupied;
  for_each_machine (session.fleet (), [&] (Machine m, const auto& vehicle) {
    const auto at = plan (vehicle.position ());
    if (m == Machine::spaceship) {
      MOPPE_CHECK (length (at - plan (base.depot.launch_pad)) < 0.1f * u::m);
      MOPPE_CHECK (length (at - plan (base.depot.centre)) >= 70.0f * u::m);
      return;
    }
    if (m == Machine::nasa_shuttle) {
      MOPPE_CHECK (length (at - plan (base.depot.nasa_pad)) < 0.1f * u::m);
      MOPPE_CHECK (length (at - plan (base.depot.centre)) >= 74.0f * u::m);
      MOPPE_CHECK (length (at - plan (base.depot.launch_pad)) >= 48.0f * u::m);
      return;
    }
    const auto i = static_cast<std::size_t> (m);
    MOPPE_CHECK (length (at - plan (base.depot.parking[i])) < 0.5f * u::m);
    MOPPE_CHECK (length (at - plan (base.depot.centre)) < 44.0f * u::m);
    for (const auto& other : occupied)
      MOPPE_CHECK (length (at - other) >= 5.5f * u::m);
    occupied.push_back (at);
  });
  MOPPE_CHECK (occupied.size () == machine_count - 2);

  // Verify the realistic NASA Space Shuttle launches briskly under RS-25 main
  // engine burn, retracts its landing gear, and opens its payload bay doors.
  session.set_mode (Doing::driving (Machine::nasa_shuttle));
  WildfireSystem wf;
  WaterCannon wc;
  FireHose fh;
  HeliBucket hb;
  EquipmentSystems eq_sys { wf, wc, fh, hb };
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
      session, launch, false, (1.0f / 60.0f) * u::s, ground, fx.trunks, eq_sys);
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
  session.x_wing ().place (spawn, unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));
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
  WildfireSystem wildfire;
  WaterCannon cannon;
  FireHose hose;
  HeliBucket bucket;
  EquipmentSystems sys { wildfire, cannon, hose, bucket };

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
  step_vehicle_equipment (
    session, grab, false, 0.016f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (hv.held_tree.has_value ());

  // Exercise LEGO X-Wing S-foils and laser cannon fire!
  session.set_mode (Doing::driving (Machine::x_wing));
  InputFrame fire {};
  fire.use_held = true;
  for (int i = 0; i < 30; ++i)
    step_vehicle_equipment (
      session, fire, false, 0.016f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (session.logic ().m_equip.x_wing.attack_position);
  MOPPE_CHECK (session.logic ().m_equip.x_wing.wings_open >
               0.5f * proportion[one]);
  MOPPE_CHECK (!session.logic ().m_equip.x_wing.bolts.empty ());

  // Exercise Garbage Truck compactor & Timber Truck crane!
  session.set_mode (Doing::driving (Machine::garbage_truck));
  step_vehicle_equipment (
    session, fire, false, 0.25f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (session.logic ().m_equip.garbage_truck.compactor_phase >
               0.05f * proportion[one]);

  session.set_mode (Doing::driving (Machine::timber_truck));
  step_vehicle_equipment (
    session, fire, false, 0.25f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (session.logic ().m_equip.timber_truck.crane_active);

  // Exercise Propeller Plane spinning prop & skywriting smoke!
  session.set_mode (Doing::driving (Machine::plane));
  for (int i = 0; i < 15; ++i)
    step_vehicle_equipment (
      session, fire, false, 0.05f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (session.logic ().m_equip.plane.prop_angle > 1.0f * u::rad);
  MOPPE_CHECK (!session.logic ().m_equip.plane.smoke.empty ());

  // Exercise Monster Truck nitro, Ice Cream Truck confetti, and UFO beam!
  session.monster_truck ().place (base.monster_spot, base.monster_forward);
  session.ice_cream_truck ().place (base.ice_cream_spot,
                                    base.ice_cream_forward);
  session.ufo ().place (base.ufo_spot, base.ufo_forward);

  session.set_mode (Doing::driving (Machine::monster_truck));
  step_vehicle_equipment (
    session, fire, false, 0.05f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (session.logic ().m_equip.monster_truck.nitro);

  session.set_mode (Doing::driving (Machine::ice_cream_truck));
  for (int i = 0; i < 6; ++i)
    step_vehicle_equipment (
      session, fire, false, 0.05f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (!session.logic ().m_equip.ice_cream_truck.sparks.empty ());

  session.set_mode (Doing::driving (Machine::ufo));
  for (int i = 0; i < 10; ++i)
    step_vehicle_equipment (
      session, fire, false, 0.05f * u::s, wg, fx.trunks, sys);
  MOPPE_CHECK (session.logic ().m_equip.ufo.beam_power >
               0.5f * proportion[one]);
}

MOPPE_TEST (rescue_cutscene_plays_all_five_acts_and_extinguishes_fire) {
  RescueBaseFixture fx;
  GameSession session (fx.params, fx.generated.surface ());
  const WorldGround wg = fx.ground ();
  const position_t spawn = position (Vec3 (250.0f, 80.0f, 250.0f));
  const TrailheadBasePlan base = plan_trailhead_base (
    wg.place_ground (), spawn, unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));

  WildfireSystem wildfire;
  WaterCannon cannon;
  FireHose hose;
  HeliBucket bucket;
  EquipmentSystems sys { wildfire, cannon, hose, bucket };

  RescueCutscene cutscene;
  cutscene.start (session, base, wg, fx.trunks, wildfire, cannon);
  MOPPE_CHECK (cutscene.active ());
  MOPPE_CHECK (cutscene.act () == RescueCutscene::Act::FireSpreads);
  MOPPE_CHECK (wildfire.active_count () >= 1u);

  bool saw_rollout = false;
  bool saw_tree_fall = false;
  bool saw_harvester = false;
  bool saw_extinguish = false;
  bool saw_door_open = false;
  bool saw_spraying = false;
  bool finished = false;

  for (int i = 0; i < 2400 && !finished; ++i) {
    session.logic ().m_total_time += 0.016f * u::s;
    finished = cutscene.step (0.016f * u::s, session, wg, fx.trunks, sys);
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

MOPPE_TEST (cast_fleet_forwards_special_vehicle_equipment_into_shadow_pass) {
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

  // Five loaded timber logs plus the active garbage bin must cast shadows.
  MOPPE_CHECK (loaded_draws == parked_draws + 6u);
}

MOPPE_TEST (air_machines_never_trigger_ground_stuck_heave) {
  RescueBaseFixture fx;
  const map::SurfaceGeometry& surface = fx.generated.surface ();
  GameSession session (fx.params, surface);
  const position_t pad = position (Vec3 (320.0f, 80.0f, 320.0f));
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

  for (const Machine craft : { Machine::helicopter,
                               Machine::x_wing,
                               Machine::plane,
                               Machine::ufo,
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

  session.ufo ().place (pad, north);
  session.set_mode (Doing::driving (Machine::ufo));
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
  MOPPE_CHECK (session.ufo ().altitude () > 5.0f * u::m);
  MOPPE_CHECK (!session.can_step_out_of_aircraft ());
  const velocity_t craft_vel = session.ufo ().velocity ();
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

  // Flying an X-Wing forward pitches its nose down, yet camera_rig().ahead
  // stays horizontal just like the helicopter's.
  session.x_wing ().place (pad, north);
  session.set_mode (Doing::driving (Machine::x_wing));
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
  MOPPE_CHECK (std::abs (direction_value (session.x_wing ().forward ())[1]) >
               0.02f);
  MOPPE_CHECK (std::abs (direction_value (session.camera_rig ().ahead)[1]) <
               1e-4f);

  // DemoPilot climbs aircraft during the 4..9s window, boosts bikes during
  // 0..1.35s, and never slams the brake (`boost`) on cars like the jeep,
  // monster truck, or ice cream truck.
  DemoPilot pilot;
  Parking parking;
  WorldGround ground { fx.params, fx.generated, fx.trunks };

  session.set_mode (Doing::driving (Machine::x_wing));
  const InputFrame xwing_climb = pilot.steer (
    InputFrame {}, session, parking, ground, 6.0f * u::s, 0.016f * u::s);
  MOPPE_CHECK (xwing_climb.boost > 0.5f * proportion[one]);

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
  WildfireSystem wildfire;
  WaterCannon cannon;
  FireHose hose;
  HeliBucket bucket;
  EquipmentSystems systems { wildfire, cannon, hose, bucket };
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
    session, nitro, false, 0.016f * u::s, ground, fx.trunks, systems, {});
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
                               Machine::x_wing,
                               Machine::plane,
                               Machine::ufo,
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
