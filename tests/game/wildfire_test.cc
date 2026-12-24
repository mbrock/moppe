#include <tests/test.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/demo_staging.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/equipment_step.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/fire_truck.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/rescue_equipment_render.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/world_recipe.hh>
#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>

#include <cmath>
#include <vector>

namespace {
  using namespace moppe;
  using namespace moppe::game;

  struct DryForestFixture {
    WorldParams params;
    GeneratedWorld generated;
    mov::TrunkField trunks;

    DryForestFixture ()
        : params (make_params ()), generated (make_world (params)) {
      std::vector<mov::Trunk> trees;
      // Plant a dry spruce grove 24-36 m ahead of origin along +Z.
      for (int row = 0; row < 3; ++row)
        for (int col = -1; col <= 1; ++col) {
          const float x = 100.0f + col * 5.0f;
          const float z = 124.0f + row * 5.0f;
          trees.push_back ({
            .root = position (Vec3 (x, 80.0f, z)),
            .axis = unit_direction (Vec3 (0, 1, 0)),
            .height = 16.0f * u::m,
            .radius = 0.25f * u::m,
            .clear = 3.5f * u::m,
          });
        }
      const plan_extent_t period =
        plan_extent (generated.surface ().domain ().period_x (),
                     generated.surface ().domain ().period_z ());
      trunks.set_trunks (std::move (trees), period);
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
      p.map_size = spatial_extent_in_metres (Vec3 (320, 320, 320));
      p.water_level = 50.0f * u::m;
      return p;
    }

    static GeneratedWorld make_world (const WorldParams& p) {
      const terrain::WorldRecipe recipe =
        terrain::make_world_recipe (p.map_size,
                                    p.resolution,
                                    terrain::Seed { 77u },
                                    p.water_level,
                                    terrain::TerrainGenerationProfile::Smoke);
      const terrain::TerrainDomain domain (
        p.resolution, p.resolution, p.map_size);
      map::SurfaceGeometry surface (domain);
      auto& elev = spatial::get<terrain::surface_elevation> (surface);
      for (int row = 0; row < domain.height (); ++row) {
        for (int col = 0; col < domain.width (); ++col) {
          // East half (x >= 180 m) forms a 10 m deep open lake (water at 50 m).
          const float x =
            static_cast<float> (col) * meters_value (domain.spacing_x ());
          const meters_t h = (x >= 180.0f ? 40.0f : 80.0f) * u::m;
          elev[static_cast<std::size_t> (row * domain.width () + col)] =
            terrain::surface_elevation_point (h);
        }
      }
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

MOPPE_TEST (campfires_clear_snow_underfoot_even_across_the_world_seam) {
  DryForestFixture valley;
  auto winter = valley.ground ();
  winter.winter = true;
  const auto cover = [&] (meters_t x) {
    return winter.snow_cover (plan_position (x, 128.f * u::m));
  };
  const auto base = position (Vec3 (128, 80, 128));
  GameSession session (valley.params, valley.generated.surface ());
  session.walker ().spawn (base, unit_direction (Vec3 (0, 0, 1)));
  const auto can_ski = [&] {
    return session.walker ().can_ski (winter.surface (), cover (128.f * u::m));
  };
  MOPPE_CHECK (can_ski ());
  winter.snow_melt.add (base, fire_thaw_radius);
  MOPPE_CHECK (cover (128.f * u::m) == proportion_t {});
  MOPPE_CHECK (!can_ski ());
  MOPPE_CHECK (cover (129.3f * u::m) > proportion_t {} &&
               cover (129.3f * u::m) < 1.f * proportion[one]);
  MOPPE_CHECK (cover (130.f * u::m) == 1.f * proportion[one]);
  // The second camp sits one period east of the first one's edge.
  winter.snow_melt.add (position (Vec3 (450, 80, 128)), fire_thaw_radius);
  MOPPE_CHECK (cover (129.3f * u::m) == proportion_t {});
}

MOPPE_TEST (fire_nozzle_coupling_and_stream_share_the_drawn_barrel) {
  const auto grip = position (Vec3 (10, 4, 9));
  const auto carrier = velocity (Vec3 (2, 1, 0));
  for (const auto& aim : { unit_direction (Vec3 (0, 0, 1)),
                           unit_direction (Vec3 (0, 1, 0)),
                           unit_direction (Vec3 (0, -1, 0)),
                           direction_of (displacement (Vec3 (8, -3, 5))) }) {
    const auto nozzle = hand_nozzle (grip, aim);
    const auto source = WaterSource::handheld (nozzle.tip, true, carrier);
    MOPPE_CHECK (source.spraying && source.carrier_velocity == carrier);
    MOPPE_CHECK (source.muzzle_speed == WaterCannon::hose_muzzle_speed);
    MOPPE_CHECK (direction_value (nozzle.up)[1] >= 0);
    const displacement_t barrel = source.nozzle.origin - nozzle.tail;
    MOPPE_CHECK ((barrel - along (aim, .5f * u::m)).magnitude () <
                 .00001f * u::m);
    render::DrawList mesh;
    draw_fire_nozzle (mesh, grip, aim, true);
    // The coupling surrounds the attachment and projects 4 cm behind it.
    const auto inlet = nozzle.tail - as_move (along (aim, .04f * u::m));
    bool at_tip = false, at_inlet = false;
    for (const auto& v : mesh.vertices ()) {
      const auto p = position (Vec3 (v.px, v.py, v.pz));
      at_tip |= (p - source.nozzle.origin).magnitude () < .00001f * u::m;
      at_inlet |= (p - inlet).magnitude () < .00001f * u::m;
      MOPPE_CHECK (std::isfinite (v.nx) && std::isfinite (v.ny) &&
                   std::isfinite (v.nz));
    }
    MOPPE_CHECK (at_tip && at_inlet);
  }
}

MOPPE_TEST (fire_truck_nozzle_tracks_aim_and_clamps_pitch) {
  CarPose truck;
  truck.position = position (Vec3 (100.0f, 80.5f, 100.0f));
  truck.forward = unit_direction (Vec3 (0, 0, 1));
  truck.up = unit_direction (Vec3 (0, 1, 0));

  FireTruckEquip equip;
  for (int i = 0; i < 60; ++i)
    WaterCannon::aim (
      equip, 0.5f * u::rad, 1.5f * inclination[u::rad], 0.05f * u::s);
  MOPPE_CHECK_NEAR (radians_value (equip.cannon_yaw), 0.5f, 1e-3f);
  MOPPE_CHECK (equip.cannon_pitch <= 0.93f * inclination[u::rad]);

  const NozzlePose nozzle = fire_truck_nozzle_pose (truck, equip);
  MOPPE_CHECK (position_value (nozzle.origin)[1] > 82.8f);
  MOPPE_CHECK (direction_value (nozzle.direction)[1] > 0.5f);
  equip.spraying = true;
  const auto jet = WaterSource::monitor (truck, equip, {});
  MOPPE_CHECK (jet.spraying && jet.nozzle.origin == nozzle.origin);
  MOPPE_CHECK (jet.nozzle.direction == nozzle.direction);
  MOPPE_CHECK (jet.muzzle_speed == WaterCannon::muzzle_speed);
}

MOPPE_TEST (
  wildfire_spreads_to_neighbouring_trees_and_water_cannon_puts_it_out) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();

  WildfireSystem fire;
  // Only the centre trunk lies within four metres, even though its
  // neighbours share a broad-phase cell.
  const std::size_t started =
    fire.ignite_near (ground,
                      fix.trunks,
                      position (Vec3 (100.0f, 80.0f, 124.0f)),
                      4.0f * u::m,
                      4);
  MOPPE_CHECK (started == 1);
  MOPPE_CHECK (fire.active_count () == 1);

  // Let the fire burn and spread to adjacent dry trees.
  seconds_t sim_t = 0.0f * u::s;
  for (int step = 0; step < 120; ++step) {
    sim_t += 0.1f * u::s;
    fire.step (0.1f * u::s, sim_t, ground, fix.trunks);
  }
  MOPPE_CHECK (fire.active_count () >= 2);

  // Park the fire truck facing the burning grove and blast the roof water
  // cannon straight into the blaze.
  CarPose truck;
  truck.position = position (Vec3 (100.0f, 80.5f, 100.0f));
  truck.forward = unit_direction (Vec3 (0, 0, 1));
  truck.up = unit_direction (Vec3 (0, 1, 0));
  FireTruckEquip equip;
  equip.spraying = true;
  equip.cannon_yaw = 0.0f * u::rad;
  equip.cannon_pitch = 0.10f * inclination[u::rad];

  WaterCannon cannon;
  bool saw_steam = false;
  for (int step = 0; step < 300 && fire.active_count () > 0; ++step) {
    // Sweep gently across the grove so the jet hits every burning tree.
    equip.cannon_yaw =
      (0.28f * std::sin (static_cast<float> (step) * 0.08f)) * u::rad;
    equip.cannon_pitch =
      (0.08f +
       0.14f * std::abs (std::sin (static_cast<float> (step) * 0.05f))) *
      inclination[u::rad];
    sim_t += (1.0f / 30.0f) * u::s;
    cannon.step ((1.0f / 30.0f) * u::s,
                 sim_t,
                 truck,
                 velocity (Vec3 ()),
                 equip,
                 ground,
                 fire);
    fire.step ((1.0f / 30.0f) * u::s, sim_t, ground, fix.trunks);
    for (const WaterSplash& s : cannon.splashes ())
      if (s.kind == WaterSplash::Kind::steam)
        saw_steam = true;
  }

  MOPPE_CHECK (!cannon.packets ().empty ());
  MOPPE_CHECK (saw_steam);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.extinguished_total () >= 2);
}

MOPPE_TEST (water_meets_the_crown_and_follows_active_trees_across_the_seam) {
  DryForestFixture fix;
  const auto ground = fix.ground ();
  const auto period = ground.period ();
  const auto root = position (Vec3 (100, 80, 124));
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  WildfireSystem fire;
  MOPPE_CHECK (fire.ignite_near (ground, fix.trunks, root, 6.f * u::m, 2) == 2);
  const position_t from = position (Vec3 (420, 80.5f, 100));
  const auto target = fire.sight (from, forward, period, .9f * one);
  MOPPE_CHECK (target == position (Vec3 (420, 80, 124)));
  MOPPE_CHECK (!fire.sight (from, -forward, period, .9f * one));
  const auto high = position (Vec3 (420, 99, 124));
  const auto full = 1.f * proportion[one];
  // Seven metres of horizontal reach should not make a drop put out
  // a flame before the water falls into its crown.
  MOPPE_CHECK (fire.douse (high, 7.5f * u::m, full, period) == proportion_t {});
  MOPPE_CHECK (fire.active_count () == 2);
  MOPPE_CHECK (
    fire.douse (position (Vec3 (420, 95, 124)), 1.f * u::m, full, period) >
    proportion_t {});
  const auto next = fire.sight (from, forward, period, .9f * one);
  MOPPE_CHECK (next && next != target && fire.active_count () == 1);

  FireHose hose;
  const auto reel = position (Vec3 (100, 81, 100));
  hose.step (.01f * u::s, reel, *target, forward, true, ground);
  MOPPE_CHECK (hose.active () && hose.paid_out () < 29.f * u::m);
  MOPPE_CHECK (hose.nodes ().front () == position (Vec3 (420, 81, 100)));
  MOPPE_CHECK (hose.nodes ().back () == *target);
}

MOPPE_TEST (the_fire_demo_stages_the_fire_after_the_truck_and_reaches_it) {
  terrain::RoadNetwork net;
  auto& road = net.roads.emplace_back ();
  for (int x = 70; x <= 430; x += 10) {
    road.points.push_back (plan_position (float (x), 256));
    road.heights.push_back (terrain::surface_elevation_point (80.f * u::m));
  }
  test::RoadFixture scene ([] (float, float) { return 80.f * u::m; },
                           512.f * u::m,
                           64,
                           50.f * u::m,
                           100.f * u::m,
                           std::move (net));
  const auto ground = scene.ground ();
  const auto spawn = position (Vec3 (256, 80, 160));
  scene.trunks.set_trunks ({}, ground.period ());
  GameSession session (scene.params, scene.generated.surface ());
  session.fire_truck ().place (spawn, unit_direction (Vec3 (0, 0, 1)));
  auto& fire = session.firefighting ().wildfire;
  DemoStage stage { session, ground, scene.trunks, spawn };
  const auto demo = DemoOptions::parse ("fire_truck", nullptr, false);
  stage_demo (stage, demo);
  MOPPE_CHECK (demo.automatic_road && fire.active_count () > 0);
  const auto& truck = session.fire_truck ();
  MOPPE_CHECK (ground.on_road (plan (truck.position ()), 1.f * u::m, true));
  MOPPE_CHECK (
    fire
      .sight (truck.position (), truck.forward (), ground.period (), .55f * one)
      .has_value ());
  constexpr auto dt = 1.f * u::s / 60.f;
  for (int i = 0; i < 6 * 60 && fire.active_count (); ++i) {
    session.logic ().m_total_time += dt;
    step_vehicle_equipment (
      session, {}, false, dt, ground, scene.trunks, demo.name);
  }
  MOPPE_CHECK (fire.extinguished_total () > 0 && !fire.active_count ());
  for (const auto* name : { "fire_hose", "pogo_hose" }) {
    stage_demo (stage, DemoOptions::parse (name, nullptr, false));
    MOPPE_CHECK (session.holding_fire_hose ());
    MOPPE_CHECK (fire
                   .sight (session.subject_position (),
                           session.subject_heading (),
                           ground.period (),
                           .35f * one)
                   .has_value ());
  }
}

MOPPE_TEST (fire_truck_camera_can_spray_across_the_verge) {
  DryForestFixture fix;
  const auto ground = fix.ground ();
  GameSession session (fix.params, fix.generated.surface ());
  session.fire_truck ().place (position (Vec3 (100, 80.5f, 100)),
                               unit_direction (Vec3 (1, 0, 0)));
  session.set_mode (Doing::driving (Machine::fire_truck));
  auto& fire = session.firefighting ().wildfire;
  MOPPE_CHECK (
    fire.ignite_near (
      ground, fix.trunks, position (Vec3 (100, 80, 124)), 4.f * u::m, 1) == 1);

  const auto spray = [&] (int frames, bool held) {
    constexpr auto dt = 1.f * u::s / 60.f;
    for (int i = 0; i < frames; ++i) {
      session.logic ().m_total_time += dt;
      step_vehicle_equipment (
        session, { .use_held = held }, false, dt, ground, fix.trunks);
    }
  };
  // No auto-aim at a fire behind the player. A drag across the parked
  // truck then turns the nozzle without turning the wheels.
  session.orbit = unit_direction (Vec3 (0, 0, -1));
  spray (120, true);
  const auto& nozzle = session.logic ().m_equip.fire_truck;
  MOPPE_CHECK (fire.active_count () == 1);
  MOPPE_CHECK_NEAR (radians_value (nozzle.cannon_yaw), -1.571f, .01f);
  const auto checkpoint = session.state ();
  const auto& packets = session.firefighting ().water_cannon.packets ();
  const auto airborne = packets.size ();
  MOPPE_CHECK (airborne > 0);
  session.orbit = unit_direction (Vec3 (0, 0, 1));
  spray (300, true);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK_NEAR (radians_value (nozzle.cannon_yaw), 1.571f, .01f);
  spray (1, false);
  MOPPE_CHECK (!nozzle.spraying);
  session.firefighting ().water_cannon.clear ();
  session.restore (checkpoint);
  MOPPE_CHECK (fire.active_count () == 1 && packets.size () == airborne);
}

MOPPE_TEST (fire_hose_unspools_and_rests_on_terrain) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();
  CarPose truck;
  truck.position = position (Vec3 (100.0f, 80.5f, 100.0f));
  truck.forward = unit_direction (Vec3 (0, 0, 1));
  truck.up = unit_direction (Vec3 (0, 1, 0));
  const position_t reel = fire_truck_hose_reel_position (truck);
  const direction_t aim = unit_direction (Vec3 (0, 0, -1));

  FireHose hose;
  for (int i = 0; i < 60; ++i) {
    const position_t tail =
      position (Vec3 (100.5f, 81.2f, 94.0f - static_cast<float> (i) * 0.25f));
    hose.step ((1.0f / 60.0f) * u::s, reel, tail, aim, true, ground);
  }
  MOPPE_CHECK (hose.active ());
  MOPPE_CHECK (hose.paid_out () > 10.0f * u::m);
  MOPPE_CHECK (quantity_cast<isq::displacement> (hose.nodes ().front () - reel)
                 .magnitude () < 1e-3f * u::m);
  for (const position_t& node : hose.nodes ())
    MOPPE_CHECK (position_value (node)[1] >= 80.0f + 0.03f);
  const auto parked = hose.nodes ();
  render::DrawList mesh;
  draw_fire_hose (mesh, hose, true);
  MOPPE_CHECK (!mesh.vertices ().empty ());
  MOPPE_CHECK (parked == hose.nodes ());
}

MOPPE_TEST (fire_hose_works_on_foot_and_persists_onto_pogo_stick) {
  DryForestFixture fix;
  GameSession session (fix.params, fix.generated.surface ());
  session.fire_truck ().place (position (Vec3 (100.0f, 80.5f, 100.0f)),
                               unit_direction (Vec3 (0, 0, 1)));
  session.set_mode (Doing::on_foot ());
  // Stand beside the fire truck's rear pump panel & hose reel.
  session.walker ().spawn (position (Vec3 (100.5f, 80.0f, 95.5f)),
                           unit_direction (Vec3 (0, 0, -1)));

  MOPPE_CHECK (session.can_take_fire_hose ());
  const auto here = affordances (session, fix.generated.surface (), nullptr);
  const auto take = std::ranges::find_if (here, [] (const Affordance& a) {
    return a.verb == Affordance::Verb::take_hose && a.button == Button::use;
  });
  MOPPE_CHECK (take != here.end ());
  perform (session, fix.generated.surface (), nullptr, *take);
  MOPPE_CHECK (session.holding_fire_hose ());
  MOPPE_CHECK (!session.can_take_fire_hose ());

  // Mount the pogo stick while holding the fire hose: hose stays in hand!
  MOPPE_CHECK (session.can_mount_pogo ());
  mount_pogo (session);
  MOPPE_CHECK (session.logic ().m_doing == Doing::pogoing ());
  MOPPE_CHECK (session.holding_fire_hose ());
  // Parachute stays suppressed while holding the hose so E sprays water.
  session.pogo ().spawn (position (Vec3 (100.5f, 86.0f, 95.5f)),
                         unit_direction (Vec3 (0, 0, -1)),
                         velocity (Vec3 (0, 4.0f, 0)));
  MOPPE_CHECK (!session.can_deploy_parachute (fix.generated.surface ()));

  // Dismount pogo stick: still holding the fire hose on foot.
  dismount_pogo (session);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  MOPPE_CHECK (session.holding_fire_hose ());

  // Drop the hose cleanly via its affordance, then re-take on pogo directly.
  const auto with_hose =
    affordances (session, fix.generated.surface (), nullptr);
  const auto drop = std::ranges::find_if (with_hose, [] (const Affordance& a) {
    return a.verb == Affordance::Verb::drop_hose;
  });
  MOPPE_CHECK (drop != with_hose.end ());
  perform (session, fix.generated.surface (), nullptr, *drop);
  MOPPE_CHECK (!session.holding_fire_hose ());

  // Can also grab the fire hose while already bouncing on the pogo stick.
  mount_pogo (session);
  session.pogo ().spawn (position (Vec3 (100.5f, 80.2f, 95.5f)),
                         unit_direction (Vec3 (0, 0, -1)));
  MOPPE_CHECK (session.can_take_fire_hose ());
  take_fire_hose (session);
  MOPPE_CHECK (session.holding_fire_hose ());

  // Boarding a vehicle stows the hose automatically.
  get_in (session, Machine::fire_truck);
  MOPPE_CHECK (!session.holding_fire_hose ());
}

MOPPE_TEST (handheld_fire_hose_puts_out_fire_while_bouncing_on_pogo) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();
  WildfireSystem fire;
  const std::size_t started =
    fire.ignite_near (ground,
                      fix.trunks,
                      position (Vec3 (100.0f, 80.0f, 124.0f)),
                      4.0f * u::m,
                      1);
  MOPPE_CHECK (started == 1);

  PogoPose pogo;
  pogo.position = position (Vec3 (100.0f, 80.0f, 108.0f));
  pogo.heading = unit_direction (Vec3 (0, 0, 1));
  const direction_t aim =
    unit_direction (normalized (Vec3 (0.0f, 0.24f, 1.0f)));
  pogo.hose = HosePose { .aim = aim, .spraying = true };

  WaterCannon cannon;
  seconds_t sim_t = 0.0f * u::s;
  for (int step = 0; step < 260 && fire.active_count () > 0; ++step) {
    sim_t += (1.0f / 30.0f) * u::s;
    // Simulate continuous pogo bouncing up and down while spraying.
    const float bounce = std::abs (std::sin (seconds_value (sim_t) * 4.5f));
    pogo.position = position (Vec3 (100.0f, 80.0f + 2.8f * bounce, 108.0f));
    pogo.compression = (bounce < 0.15f ? 0.8f : 0.0f) * proportion[one];
    const position_t grip = pogo_hose_grip (pogo, sim_t);
    WaterSource src;
    src.spraying = true;
    src.nozzle = hand_nozzle (grip, aim).tip;
    src.muzzle_speed = WaterCannon::hose_muzzle_speed;
    src.stream_scale = 0.72f * scale_factor[one];
    cannon.step ((1.0f / 30.0f) * u::s, sim_t, src, ground, fire);
    fire.step ((1.0f / 30.0f) * u::s, sim_t, ground, fix.trunks);
  }
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.extinguished_total () >= 1);
}

MOPPE_TEST (helicopter_water_bucket_affordances_and_sling_exclusivity) {
  DryForestFixture fix;
  GameSession session (fix.params, fix.generated.surface ());
  session.helicopter ().place (position (Vec3 (100.0f, 80.0f, 100.0f)),
                               unit_direction (Vec3 (0, 0, 1)));
  session.set_mode (Doing::driving (Machine::helicopter));

  // Deploy water bucket via E (Button::use).
  const auto stowed = affordances (session, fix.generated.surface (), nullptr);
  const auto deploy = std::ranges::find_if (stowed, [] (const Affordance& a) {
    return a.verb == Affordance::Verb::deploy_bucket && a.button == Button::use;
  });
  MOPPE_CHECK (deploy != stowed.end ());
  perform (session, fix.generated.surface (), nullptr, *deploy);
  MOPPE_CHECK (session.logic ().m_heli_bucket);
  MOPPE_CHECK (!session.logic ().m_heli_bucket_dumping);

  // Fill the bucket, then trigger drop_water via E (Button::use).
  session.logic ().m_heli_bucket_fill = 0.85f * proportion[one];
  const auto full = affordances (session, fix.generated.surface (), nullptr);
  const auto drop = std::ranges::find_if (full, [] (const Affordance& a) {
    return a.verb == Affordance::Verb::drop_water && a.button == Button::use;
  });
  MOPPE_CHECK (drop != full.end ());
  perform (session, fix.generated.surface (), nullptr, *drop);
  MOPPE_CHECK (session.logic ().m_heli_bucket_dumping);

  // Hooking a slung machine automatically stows the water bucket.
  hook_load (session, Machine::jeep);
  MOPPE_CHECK (session.logic ().m_sling.hooked);
  MOPPE_CHECK (!session.logic ().m_heli_bucket);

  // Releasing the vehicle lets the pilot deploy and stow the bucket with R.
  let_load_go (session);
  deploy_heli_bucket (session);
  MOPPE_CHECK (session.logic ().m_heli_bucket);
  const auto out = affordances (session, fix.generated.surface (), nullptr);
  const auto stow = std::ranges::find_if (out, [] (const Affordance& a) {
    return a.verb == Affordance::Verb::stow_bucket &&
           a.button == Button::hammock;
  });
  MOPPE_CHECK (stow != out.end ());
  perform (session, fix.generated.surface (), nullptr, *stow);
  MOPPE_CHECK (!session.logic ().m_heli_bucket);
}

MOPPE_TEST (helicopter_bucket_fetches_water_from_lake_and_adds_weight) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();
  WildfireSystem fire;
  HeliBucket bucket;

  // Hovering over dry land never fills the bucket.
  const position_t dry_hook = position (Vec3 (100.0f, 92.0f, 100.0f));
  HeliBucketStep empty_step {};
  for (int i = 0; i < 60; ++i) {
    empty_step = bucket.step ((1.0f / 60.0f) * u::s,
                              (static_cast<float> (i) / 60.0f) * u::s,
                              true,
                              false,
                              dry_hook,
                              velocity (Vec3 ()),
                              ground,
                              fire);
  }
  MOPPE_CHECK (bucket.active ());
  MOPPE_CHECK (!empty_step.scooping);
  MOPPE_CHECK (empty_step.fill < 0.01f * proportion[one]);
  const newtons_t empty_pull =
    -static_cast<float> (force_value (empty_step.hook_pull)[1]) * u::N;

  // Dip into the open lake (east half: water surface at 50 m, lakebed at 40 m).
  const position_t lake_hook = position (Vec3 (240.0f, 57.0f, 100.0f));
  bucket.place (lake_hook, velocity (Vec3 ()), 0.0f * proportion[one], false);
  bool saw_scooping = false;
  for (int i = 0; i < 120; ++i) {
    const HeliBucketStep st =
      bucket.step ((1.0f / 60.0f) * u::s,
                   (1.0f + static_cast<float> (i) / 60.0f) * u::s,
                   true,
                   false,
                   lake_hook,
                   velocity (Vec3 (2.0f, 0.0f, 0.0f)),
                   ground,
                   fire);
    if (st.scooping)
      saw_scooping = true;
  }
  MOPPE_CHECK (saw_scooping);
  MOPPE_CHECK (bucket.fill () > 0.95f * proportion[one]);
  const auto pose = bucket.pose ();
  MOPPE_CHECK (pose.fill == bucket.fill ());
  MOPPE_CHECK (pose.centre == bucket.position_of_bucket ());
  render::DrawList mesh;
  draw_heli_bucket (mesh, pose);
  MOPPE_CHECK (!mesh.vertices ().empty ());
  for (const auto& v : mesh.vertices ())
    MOPPE_CHECK (std::isfinite (v.px) && std::isfinite (v.py) &&
                 std::isfinite (v.pz));
  MOPPE_CHECK (!bucket.splashes ().empty ());

  // Lift out of the lake: full bucket pulls far harder on the helicopter hook.
  const position_t lifted_hook = position (Vec3 (240.0f, 75.0f, 100.0f));
  bucket.place (lifted_hook, velocity (Vec3 ()), bucket.fill (), false);
  HeliBucketStep full_step {};
  for (int i = 0; i < 40; ++i) {
    full_step = bucket.step ((1.0f / 60.0f) * u::s,
                             (3.0f + static_cast<float> (i) / 60.0f) * u::s,
                             true,
                             false,
                             lifted_hook,
                             velocity (Vec3 ()),
                             ground,
                             fire);
  }
  const newtons_t full_pull =
    -static_cast<float> (force_value (full_step.hook_pull)[1]) * u::N;
  MOPPE_CHECK (full_pull > empty_pull + 5000.0f * u::N);
}

MOPPE_TEST (helicopter_bucket_water_drop_extinguishes_forest_fire) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();
  WildfireSystem fire;
  const std::size_t started =
    fire.ignite_near (ground,
                      fix.trunks,
                      position (Vec3 (100.0f, 80.0f, 129.0f)),
                      10.0f * u::m,
                      3);
  MOPPE_CHECK (started == 3);

  HeliBucket bucket;
  const position_t hook = position (Vec3 (100.0f, 102.0f, 129.0f));
  bucket.place (hook, velocity (Vec3 ()), 1.0f * proportion[one], true);

  bool dumping = true;
  seconds_t sim_t = 0.0f * u::s;
  for (int step = 0; step < 180; ++step) {
    sim_t += (1.0f / 30.0f) * u::s;
    const HeliBucketStep st = bucket.step ((1.0f / 30.0f) * u::s,
                                           sim_t,
                                           true,
                                           dumping,
                                           hook,
                                           velocity (Vec3 ()),
                                           ground,
                                           fire);
    dumping = st.dumping;
    fire.step ((1.0f / 30.0f) * u::s, sim_t, ground, fix.trunks);
  }
  MOPPE_CHECK (bucket.fill () < 0.02f * proportion[one]);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.extinguished_total () >= 3);
}

MOPPE_TEST (wildfire_crdt_merge_converges_across_peers_and_late_joiners) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();
  const plan_extent_t period = ground.period ();

  // Peer A ignites two trees on the west side of the grove; Peer B ignites one
  // overlapping tree plus one different tree on the east side.
  WildfireSystem peer_a;
  WildfireSystem peer_b;
  MOPPE_CHECK (peer_a.ignite_near (ground,
                                   fix.trunks,
                                   position (Vec3 (95.0f, 80.0f, 124.0f)),
                                   6.0f * u::m,
                                   2) == 2);
  MOPPE_CHECK (peer_b.ignite_near (ground,
                                   fix.trunks,
                                   position (Vec3 (105.0f, 80.0f, 124.0f)),
                                   6.0f * u::m,
                                   2) == 2);

  // Advance peer A slightly further (including wind-driven spread) so fuel is
  // lower, char_mark higher, and peer A tracks an extra spread tree; douse one
  // of peer B's trees partially.
  seconds_t sim_t = 0.0f * u::s;
  for (int i = 0; i < 40; ++i) {
    sim_t += 0.1f * u::s;
    peer_a.step (0.1f * u::s, sim_t, ground, fix.trunks);
  }
  peer_b.douse (position (Vec3 (100.0f, 82.0f, 124.0f)),
                3.0f * u::m,
                0.35f * proportion[one],
                period);

  // Exchange snapshots symmetrically (CRDT commutativity & convergence).
  const auto snap_a = peer_a.snapshot ();
  const auto snap_b = peer_b.snapshot ();
  peer_a.merge_remote (snap_b, period, &fix.trunks);
  peer_b.merge_remote (snap_a, period, &fix.trunks);

  const std::size_t merged_count = peer_a.trees ().size ();
  MOPPE_CHECK (merged_count >= 3);
  MOPPE_CHECK (peer_b.trees ().size () == merged_count);
  for (const BurningTree& ta : peer_a.trees ()) {
    const auto it =
      std::ranges::find_if (peer_b.trees (), [&] (const auto& tb) {
        const plan_displacement_t d =
          terrain::torus_offset (plan (ta.root), plan (tb.root), period);
        return dot (d, d) < (1.0f * u::m) * (1.0f * u::m);
      });
    MOPPE_CHECK (it != peer_b.trees ().end ());
    if (it == peer_b.trees ().end ())
      continue;
    MOPPE_CHECK_NEAR (ta.fuel.numerical_value_in (one),
                      it->fuel.numerical_value_in (one),
                      1e-5f);
    MOPPE_CHECK_NEAR (ta.wetness.numerical_value_in (one),
                      it->wetness.numerical_value_in (one),
                      1e-5f);
    MOPPE_CHECK_NEAR (ta.char_mark.numerical_value_in (one),
                      it->char_mark.numerical_value_in (one),
                      1e-5f);
    MOPPE_CHECK_NEAR (ta.intensity.numerical_value_in (one),
                      it->intensity.numerical_value_in (one),
                      1e-5f);
  }

  // Idempotency: merging the same snapshot again changes nothing.
  const std::size_t ext_before = peer_a.extinguished_total ();
  peer_a.merge_remote (snap_b, period, &fix.trunks);
  MOPPE_CHECK (peer_a.trees ().size () == merged_count);
  MOPPE_CHECK (peer_a.extinguished_total () == ext_before);

  // Peer A completely extinguishes all 3 trees, then waits long enough for all
  // wetness to evaporate before a late-joining Peer C arrives with the same
  // grove still burning.
  for (int i = 0; i < 6; ++i)
    peer_a.douse (position (Vec3 (100.0f, 82.0f, 124.0f)),
                  12.0f * u::m,
                  0.6f * proportion[one],
                  period);
  MOPPE_CHECK (peer_a.active_count () == 0);
  for (int i = 0; i < 800; ++i) {
    sim_t += 0.1f * u::s;
    peer_a.step (0.1f * u::s, sim_t, ground, fix.trunks);
  }
  MOPPE_CHECK (peer_a.trees ().front ().wetness <= 0.01f * proportion[one]);

  WildfireSystem late_joiner;
  MOPPE_CHECK (late_joiner.ignite_near (ground,
                                        fix.trunks,
                                        position (Vec3 (100.0f, 80.0f, 124.0f)),
                                        12.0f * u::m,
                                        3) == 3);
  MOPPE_CHECK (late_joiner.active_count () == 3);

  // Even though Peer A's wetness evaporated, the monotone extinguished latch
  // puts out all 3 fires on the late joiner and sets the extinguished notice.
  late_joiner.merge_remote (peer_a.snapshot (), period, &fix.trunks);
  MOPPE_CHECK (late_joiner.active_count () == 0);
  MOPPE_CHECK (late_joiner.take_extinguished_notice ());
}

MOPPE_TEST (
  vehicle_equipment_affordances_cover_fire_truck_harvester_and_rally) {
  DryForestFixture fix;
  GameSession session (fix.params, fix.generated.surface ());
  const auto has_verb =
    [] (const Affordances& list, Affordance::Verb verb, Button button) {
      return std::ranges::any_of (list, [&] (const Affordance& a) {
        return a.verb == verb && a.button == button;
      });
    };

  // Fire truck: water cannon (use) & lights toggle (hammock).
  session.set_mode (Doing::driving (Machine::fire_truck));
  {
    const auto list = affordances (session, fix.generated.surface (), nullptr);
    MOPPE_CHECK (has_verb (list, Affordance::Verb::water_cannon, Button::use));
    MOPPE_CHECK (
      has_verb (list, Affordance::Verb::toggle_lights, Button::hammock));
    const bool was_on = session.logic ().m_equip.fire_truck.lights_on;
    InputFrame in { .hang_hammock = true };
    press_buttons (session, fix.generated.surface (), nullptr, in);
    MOPPE_CHECK (session.logic ().m_equip.fire_truck.lights_on == !was_on);
  }

  // Harvester: cut (use) & lights (hammock) when empty; load (use) & drop
  // (fire) when holding a tree; unload (fire) when bunk holds logs.
  session.set_mode (Doing::driving (Machine::harvester));
  {
    const auto empty_list =
      affordances (session, fix.generated.surface (), nullptr);
    MOPPE_CHECK (
      has_verb (empty_list, Affordance::Verb::harvester_cut, Button::use));
    MOPPE_CHECK (
      has_verb (empty_list, Affordance::Verb::toggle_lights, Button::hammock));
    MOPPE_CHECK (
      !has_verb (empty_list, Affordance::Verb::harvester_drop, Button::fire));

    const bool was_on = session.logic ().m_equip.harvester.lights_on;
    InputFrame toggle_in { .hang_hammock = true };
    press_buttons (session, fix.generated.surface (), nullptr, toggle_in);
    MOPPE_CHECK (session.logic ().m_equip.harvester.lights_on == !was_on);

    // Holding a felled tree exposes load (use) and drop (fire).
    session.logic ().m_equip.harvester.held_tree = CarriedTree {
      .length = 4.8f * u::m,
      .radius = 0.22f * u::m,
      .species = 1,
    };
    const auto held_list =
      affordances (session, fix.generated.surface (), nullptr);
    MOPPE_CHECK (
      has_verb (held_list, Affordance::Verb::harvester_load, Button::use));
    MOPPE_CHECK (
      has_verb (held_list, Affordance::Verb::harvester_drop, Button::fire));

    // Pressing use loads the tree onto the rear bunk.
    InputFrame load_in { .use = true };
    press_buttons (session, fix.generated.surface (), nullptr, load_in);
    MOPPE_CHECK (!session.logic ().m_equip.harvester.held_tree.has_value ());
    MOPPE_CHECK (session.logic ().m_equip.harvester.bunk_logs.size () == 1);

    // With a log on the bunk, drop (fire) unloads it onto the ground.
    const auto bunk_list =
      affordances (session, fix.generated.surface (), nullptr);
    MOPPE_CHECK (
      has_verb (bunk_list, Affordance::Verb::harvester_drop, Button::fire));
    InputFrame drop_in { .light_fire = true };
    press_buttons (session, fix.generated.surface (), nullptr, drop_in);
    MOPPE_CHECK (session.logic ().m_equip.harvester.bunk_logs.empty ());
    MOPPE_CHECK (session.logic ().m_equip.harvester.ground_logs.size () == 1);
  }

  // Rally car: turbo (use) & lights toggle (hammock).
  session.set_mode (Doing::driving (Machine::rally_car));
  {
    const auto list = affordances (session, fix.generated.surface (), nullptr);
    MOPPE_CHECK (has_verb (list, Affordance::Verb::rally_turbo, Button::use));
    MOPPE_CHECK (
      has_verb (list, Affordance::Verb::toggle_lights, Button::hammock));
    const bool was_on = session.logic ().m_equip.rally_car.lights_on;
    InputFrame in { .hang_hammock = true };
    press_buttons (session, fix.generated.surface (), nullptr, in);
    MOPPE_CHECK (session.logic ().m_equip.rally_car.lights_on == !was_on);
  }
}

MOPPE_TEST (machine_kind_carries_snow_and_capture_camera_data) {
  const MachineKind& ft = machine_kind (Machine::fire_truck);
  const MachineKind& hv = machine_kind (Machine::harvester);
  const MachineKind& sm = machine_kind (Machine::snowmobile);
  const MachineKind& rc = machine_kind (Machine::rally_car);

  MOPPE_CHECK (hv.snow.tracked);
  MOPPE_CHECK (sm.snow.tracked);
  MOPPE_CHECK (!ft.snow.tracked);
  MOPPE_CHECK (ft.snow.rear_axle_z < -1.5f * u::m);
  MOPPE_CHECK (ft.snow.tail_z < -2.5f * u::m);
  MOPPE_CHECK (hv.snow.track_half_width > 0.5f * u::m);
  MOPPE_CHECK (rc.snow.track_half_width > 0.5f * u::m);

  // Heavy machines stand further back and aim higher so roof monitor and crane
  // stay unclipped in MOPPE_RIDE_CAMERA captures.
  MOPPE_CHECK (ft.capture_camera.distance >= 10.0f * u::m);
  MOPPE_CHECK (ft.capture_camera.aim_height >= 1.4f * u::m);
  MOPPE_CHECK (hv.capture_camera.distance >= 11.0f * u::m);
  MOPPE_CHECK (hv.capture_camera.aim_height >= 1.5f * u::m);
}

MOPPE_TEST (fire_surveys_cover_isolated_trees_and_join_across_the_seam) {
  WildfireSystem fire;
  const auto period = plan_extent (40000.0f * u::m, 40000.0f * u::m);
  const auto add = [&] (position_t root) {
    const WildfireTreeSnapshot tree { .root = root,
                                      .intensity = .75f * proportion[one] };
    fire.merge_remote ({ &tree, 1 }, period);
  };
  for (std::size_t i = 0; i < WildfireSystem::max_trees; ++i)
    add (position (Vec3 (i * 120.0f, 4, 5)));
  WildfireSystem::Survey first, second;
  const auto all = fire.active_clusters (period, first);
  MOPPE_CHECK (all.size () == WildfireSystem::max_trees);
  fire.clear ();
  MOPPE_CHECK (fire.active_clusters (period, second).empty ());
  add (position (Vec3 (39990, 4, 5)));
  add (position (Vec3 (10, 4, 5)));
  const auto joined = fire.active_clusters (period, second);
  MOPPE_CHECK (joined.size () == 1 && joined.front ().burning_trees == 2);
  MOPPE_CHECK (joined.front ().center == position (Vec3 (40000, 4, 5)));
  MOPPE_CHECK (joined.front ().anchor_seed == fire.trees ().front ().seed);
  MOPPE_CHECK (all.front ().burning_trees == 1);
  fire.clear ();
  MOPPE_CHECK (fire.active_clusters (period, first).empty ());
}

MOPPE_TEST (the_first_forest_fire_has_a_hose_stop_reachable_from_the_garage) {
  terrain::RoadNetwork net;
  // A road through dry woods, with another, disconnected road nearby.
  for (int z : { 1000, 1300 }) {
    auto& road = net.roads.emplace_back ();
    for (int x = 150; x <= 1850; x += 50) {
      road.points.push_back (plan_position (x * u::m, z * u::m));
      road.heights.push_back (terrain::surface_elevation_point (80.f * u::m));
    }
  }
  test::RoadFixture scene ([] (float, float) { return 80.f * u::m; },
                           2000.f * u::m,
                           64,
                           50.f * u::m,
                           100.f * u::m,
                           std::move (net));
  const auto ground = scene.ground ();
  const auto period = ground.period ();
  std::vector<mov::Trunk> trees;
  for (int z = 5; z < 2000; z += 10)
    for (int x = 5; x < 2000; x += 10)
      trees.push_back ({
        .root = position (Vec3 (x, 80.f, z)),
        .axis = unit_direction (Vec3 (0, 1, 0)),
        .height = 15.f * u::m,
        .radius = .24f * u::m,
        .clear = 3.2f * u::m,
      });
  scene.trunks.set_trunks (std::move (trees), period);
  const auto start = position (Vec3 (1000.f, 80.f, 980.f));
  PostGraph graph;
  const auto& roads = ground.generated.roads ();
  (void)plan_fingerposts (roads, period, nullptr, &graph);
  WildfireSystem fire;
  WildfireSystem::Survey report;
  for (auto seed : { 1u, 42u, 129u, 5420u }) {
    fire.seed_outbreaks (ground,
                         scene.trunks,
                         start,
                         seed,
                         clock_time (9.),
                         FireAccess { graph, plan (start) });
    const auto clusters = fire.active_clusters (period, report);
    MOPPE_CHECK (clusters.size () == 1);
    const auto route = plan_drive (graph,
                                   roads,
                                   period,
                                   plan (start),
                                   plan (clusters.front ().center),
                                   "Fire")
                         .route;
    MOPPE_CHECK (route && route->rideable ());
    const auto stop = route->line.points.back ();
    MOPPE_CHECK (abs (z_of (stop) - 1000.f * u::m) < .1f * u::m);
    MOPPE_CHECK (route->distance > 120.f * u::m);
    for (const auto& t : fire.trees ())
      MOPPE_CHECK (
        length (terrain::torus_offset (stop, plan (t.root), period)) <
        FireHose::max_length - 10.f * u::m);
  }
}

MOPPE_TEST (wildfire_waits_for_a_quiet_day_and_never_queues_outbreaks) {
  // Real stands throughout a 2 km valley, so an absence of fires cannot
  // be due to a lack of suitable trees.
  WorldParams params;
  params.resolution = 32;
  params.map_size = spatial_extent_in_metres (Vec3 (2000, 2000, 2000));
  params.water_level = 50.0f * u::m;
  const terrain::WorldRecipe recipe =
    terrain::make_world_recipe (params.map_size,
                                params.resolution,
                                terrain::Seed { 99u },
                                params.water_level,
                                terrain::TerrainGenerationProfile::Smoke);
  const terrain::TerrainDomain domain (
    params.resolution, params.resolution, params.map_size);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  std::ranges::fill (elev, terrain::surface_elevation_point (80.0f * u::m));
  map::rebuild_geometry (surface);
  terrain::WaterSheets water (domain);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (50.0f * u::m));
  map::SurfaceReadings readings (domain);
  terrain::TrailNetwork trails { .domain = domain,
                                 .use = terrain::TrailUseMap (domain) };
  Hydrology hydro {
    terrain::FloodField { .surface = terrain::FloodSurface (domain) },
    terrain::LakeCensus {},
    terrain::DrainageGraph { .readings = terrain::DrainageReadings (domain) },
    terrain::RiverNetwork {}
  };
  GeneratedWorld generated (params,
                            recipe,
                            std::move (surface),
                            std::move (hydro),
                            std::move (water),
                            std::move (trails),
                            std::move (readings),
                            terrain::RoadNetwork {},
                            ForestPlan {});

  const plan_extent_t period =
    plan_extent (generated.surface ().domain ().period_x (),
                 generated.surface ().domain ().period_z ());
  // Plant an even forest lattice across the 2 km valley (every 20 m).
  std::vector<mov::Trunk> trees;
  trees.reserve (100u * 100u);
  for (int gz = 0; gz < 100; ++gz)
    for (int gx = 0; gx < 100; ++gx)
      trees.push_back ({
        .root = position (Vec3 (gx * 20.0f + 10.0f, 80.0f, gz * 20.0f + 10.0f)),
        .axis = unit_direction (Vec3 (0, 1, 0)),
        .height = 15.0f * u::m,
        .radius = 0.24f * u::m,
        .clear = 3.2f * u::m,
      });
  mov::TrunkField trunks;
  trunks.set_trunks (std::move (trees), period);

  const WorldGround ground {
    .world = params,
    .generated = generated,
    .trunks = trunks,
    .land_relief = 100.0f * u::m,
  };
  const position_t spawn = position (Vec3 (1000.0f, 80.0f, 1000.0f));

  WildfireSystem fire;
  fire.seed_outbreaks (ground, trunks, spawn, 42u, clock_time (9.0));
  MOPPE_CHECK (fire.active_cluster_count (period) == 1);
  MOPPE_CHECK (fire.active_count () == 4);
  MOPPE_CHECK (fire.take_new_outbreaks_notice () == 0);

  // The initial stand is reachable from home, away from the garage.
  for (const BurningTree& tree : fire.trees ()) {
    const meters_t dist = length (plan (tree.root) - plan (spawn));
    MOPPE_CHECK (dist > 450.0f * u::m && dist < 910.0f * u::m);
  }
  MOPPE_CHECK (fire.advance_day (clock_time (23.5), ground, trunks) == 0);
  MOPPE_CHECK (fire.days_elapsed () == 0);

  // Leave the fire burning across three midnights. No new stands light.
  MOPPE_CHECK (fire.advance_day (clock_time (25.0), ground, trunks) == 0);
  MOPPE_CHECK (fire.advance_day (clock_time (73.0), ground, trunks) == 0);
  MOPPE_CHECK (fire.active_count () == 4);
  MOPPE_CHECK (fire.take_new_outbreaks_notice () == 0);

  WildfireSystem peer = fire;
  const auto burning = fire.snapshot ();
  for (const auto& tree : fire.trees ())
    fire.douse (tree.root, 1.0f * u::m, 1.0f * proportion[one], period);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.take_extinguished_notice ());
  MOPPE_CHECK (!fire.take_extinguished_notice ());

  // A peer that learned of the last water hit gets the same quiet day.
  // Delayed packets from before the hit cannot relight those trees.
  peer.merge_remote (fire.snapshot (), period);
  peer.merge_remote (burning, period);
  for (auto* system : { &fire, &peer }) {
    MOPPE_CHECK (system->active_count () == 0);
    MOPPE_CHECK (system->advance_day (clock_time (97.0), ground, trunks) == 0);
    MOPPE_CHECK (system->take_new_outbreaks_notice () == 0);
    MOPPE_CHECK (system->advance_day (clock_time (121.0), ground, trunks) == 1);
    MOPPE_CHECK (system->days_elapsed () == 5);
    MOPPE_CHECK (system->active_cluster_count (period) == 1);
    MOPPE_CHECK (system->take_new_outbreaks_notice () == 1);
    MOPPE_CHECK (system->take_new_outbreaks_notice () == 0);
  }
  MOPPE_CHECK (fire.trees ().back ().seed == peer.trees ().back ().seed);

  // Skip several weeks, then re-read the same time and wind it back.
  for (const auto& tree : fire.trees ())
    fire.douse (tree.root, 1.0f * u::m, 1.0f * proportion[one], period);
  MOPPE_CHECK (fire.advance_day (clock_time (720.0), ground, trunks) == 1);
  MOPPE_CHECK (fire.advance_day (clock_time (720.0), ground, trunks) == 0);
  MOPPE_CHECK (fire.advance_day (clock_time (24.0), ground, trunks) == 0);
  MOPPE_CHECK (fire.days_elapsed () == 30);
  MOPPE_CHECK (fire.active_cluster_count (period) == 1);
  MOPPE_CHECK (fire.take_new_outbreaks_notice () == 1);

  // Scripted rescues clear the ambient schedule.
  fire.clear ();
  MOPPE_CHECK (fire.advance_day (clock_time (120.0), ground, trunks) == 0);
}

MOPPE_TEST (wildfire_one_crew_can_contain_an_ambient_fire_in_dense_forest) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();
  const auto period = ground.period ();
  // Cover the dry western half with trees well inside flame reach.
  std::vector<mov::Trunk> trees;
  for (int z = 5; z < 320; z += 5)
    for (int x = 5; x <= 160; x += 5)
      trees.push_back ({
        .root = position (Vec3 (x, 80.0f, z)),
        .axis = unit_direction (Vec3 (0, 1, 0)),
        .height = 15.0f * u::m,
        .radius = 0.24f * u::m,
        .clear = 3.2f * u::m,
      });
  fix.trunks.set_trunks (std::move (trees), period);
  WildfireSystem fire;
  fire.seed_outbreaks (
    ground, fix.trunks, position (Vec3 (80.0f, 80.0f, 160.0f)), 42u);
  seconds_t t {};
  auto run = [&] (int seconds) {
    for (int step = 0; step < 2 * seconds; ++step) {
      t += 0.5f * u::s;
      fire.step (0.5f * u::s, t, ground, fix.trunks);
    }
  };
  run (11);
  MOPPE_CHECK (fire.active_count () == 4);
  run (1);
  MOPPE_CHECK (fire.active_count () == 5);
  run (180);
  MOPPE_CHECK (fire.active_count () == 12);
  MOPPE_CHECK (fire.active_cluster_count (period) == 1);

  // Dousing all but the last tree leaves one target, even after a pause.
  for (std::size_t i = 1; i < fire.trees ().size (); ++i)
    fire.douse (
      fire.trees ()[i].root, 1.0f * u::m, 1.0f * proportion[one], period);
  run (90);
  MOPPE_CHECK (fire.active_count () == 1);
  MOPPE_CHECK (!fire.take_extinguished_notice ());
  fire.douse (
    fire.trees ().front ().root, 1.0f * u::m, 1.0f * proportion[one], period);
  run (90);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.take_extinguished_notice ());
}

MOPPE_TEST (renderer_cached_texture_shares_per_renderer_and_releases) {
  struct TrackedTexture final : render::Texture {
    int* live_count = nullptr;
    explicit TrackedTexture (int* live) : live_count (live) {
      ++(*live_count);
    }
    ~TrackedTexture () override {
      --(*live_count);
    }
  };
  struct TrackingRenderer final : test::RecordingRenderer {
    int* live_textures = nullptr;
    int created = 0;
    explicit TrackingRenderer (int* live) : live_textures (live) {}
    ~TrackingRenderer () override {
      clear_cached_textures ();
    }
    render::TexturePtr create_texture (const render::TextureDesc& desc,
                                       const void*) override {
      ++created;
      auto tex = std::make_shared<TrackedTexture> (live_textures);
      tex->width = desc.width;
      tex->height = desc.height;
      return tex;
    }
  };

  int live = 0;
  {
    TrackingRenderer r1 (&live);
    const render::Texture* a = soft_disc_texture (r1);
    const render::Texture* b = soft_disc_texture (r1);
    MOPPE_CHECK (a != nullptr);
    MOPPE_CHECK (a == b);
    MOPPE_CHECK (r1.created == 1);
    MOPPE_CHECK (live == 1);

    TrackingRenderer r2 (&live);
    const render::Texture* c = soft_disc_texture (r2);
    MOPPE_CHECK (c != nullptr);
    MOPPE_CHECK (c != a);
    MOPPE_CHECK (r2.created == 1);
    MOPPE_CHECK (live == 2);
  }
  MOPPE_CHECK (live == 0);
}

MOPPE_TEST (wildfire_spreads_downwind_farther_than_upwind) {
  DryForestFixture fix;
  WildfireSystem fire;
  const direction_t wind = fire.wind_direction (0.0f * u::s);
  const Vec3 wv = direction_value (wind);
  const position_t origin = position (Vec3 (100.0f, 80.0f, 100.0f));
  const position_t downwind = position (position_value (origin) + wv * 11.0f);
  const position_t upwind = position (position_value (origin) - wv * 11.0f);

  std::vector<mov::Trunk> trees;
  for (const position_t& root : { origin, downwind, upwind })
    trees.push_back ({
      .root = root,
      .axis = unit_direction (Vec3 (0, 1, 0)),
      .height = 16.0f * u::m,
      .radius = 0.25f * u::m,
      .clear = 3.5f * u::m,
    });
  const plan_extent_t period =
    plan_extent (fix.generated.surface ().domain ().period_x (),
                 fix.generated.surface ().domain ().period_z ());
  fix.trunks.set_trunks (std::move (trees), period);

  const WorldGround g = fix.ground ();
  MOPPE_CHECK (fire.ignite_near (g, fix.trunks, origin, 2.0f * u::m, 1) == 1);
  // Step long enough for the source tree to reach full intensity and trigger
  // spread checks while wind stays along `wind_direction(0)`.
  for (int i = 0; i < 20; ++i)
    fire.step (0.5f * u::s, 0.0f * u::s, g, fix.trunks);

  MOPPE_CHECK (fire.active_count () == 2);
  bool downwind_lit = false;
  bool upwind_lit = false;
  for (const BurningTree& t : fire.trees ()) {
    if (length (plan (t.root) - plan (downwind)) < 0.5f * u::m)
      downwind_lit = true;
    if (length (plan (t.root) - plan (upwind)) < 0.5f * u::m)
      upwind_lit = true;
  }
  MOPPE_CHECK (downwind_lit);
  MOPPE_CHECK (!upwind_lit);
}

MOPPE_TEST (
  wildfire_douse_ignores_non_positive_radius_and_step_ignores_zero_dt) {
  DryForestFixture fix;
  WildfireSystem fire;
  const WorldGround g = fix.ground ();
  const position_t origin = position (Vec3 (100.0f, 80.0f, 100.0f));
  MOPPE_CHECK (fire.ignite_near (g, fix.trunks, origin, 6.0f * u::m, 1) == 1);
  const proportion_t before_intensity = fire.trees ().front ().intensity;
  const proportion_t before_wet = fire.trees ().front ().wetness;

  const proportion_t steam =
    fire.douse (origin, 0.0f * u::m, 1.0f * proportion[one], g.period ());
  MOPPE_CHECK (steam == 0.0f * proportion[one]);
  MOPPE_CHECK (
    std::isfinite (fire.trees ().front ().intensity.numerical_value_in (one)));
  MOPPE_CHECK (
    std::isfinite (fire.trees ().front ().wetness.numerical_value_in (one)));
  MOPPE_CHECK (fire.trees ().front ().intensity == before_intensity);
  MOPPE_CHECK (fire.trees ().front ().wetness == before_wet);

  fire.step (-1.0f * u::s, -5.0f * u::s, g, fix.trunks);
  MOPPE_CHECK (fire.trees ().front ().intensity == before_intensity);

  // WaterCannon::aim and step must stay finite on non-positive and hitch dt.
  FireTruckEquip equip;
  equip.cannon_yaw = 0.25f * u::rad;
  equip.cannon_pitch = 0.15f * inclination[u::rad];
  WaterCannon::aim (
    equip, 1.0f * u::rad, 0.5f * inclination[u::rad], -0.5f * u::s);
  MOPPE_CHECK (equip.cannon_yaw == 0.25f * u::rad);
  MOPPE_CHECK (equip.cannon_pitch == 0.15f * inclination[u::rad]);

  WaterCannon cannon;
  WaterSource src;
  src.spraying = true;
  src.nozzle = { .origin = position (Vec3 (100.0f, 82.0f, 100.0f)),
                 .direction = unit_direction (Vec3 (0.0f, 0.3f, 1.0f)) };
  cannon.step (0.0f * u::s, 0.0f * u::s, src, g, fire);
  MOPPE_CHECK (cannon.packets ().empty ());
  cannon.step (2.0f * u::s, 2.0f * u::s, src, g, fire);
  MOPPE_CHECK (!cannon.packets ().empty ());
  for (const WaterPacket& pkt : cannon.packets ())
    MOPPE_CHECK (std::isfinite (position_value (pkt.position)[1]));

  // Non-finite step/douse and corrupt remote snapshots must never poison state.
  fire.step (std::numeric_limits<float>::quiet_NaN () * u::s,
             1.0f * u::s,
             g,
             fix.trunks);
  fire.douse (position (Vec3 (100.0f, 80.0f, 100.0f)),
              std::numeric_limits<float>::quiet_NaN () * u::m,
              1.0f * proportion[one],
              g.period ());
  WildfireTreeSnapshot corrupt;
  corrupt.root =
    position (Vec3 (std::numeric_limits<float>::quiet_NaN (), 80.0f, 100.0f));
  corrupt.height = std::numeric_limits<float>::quiet_NaN () * u::m;
  const std::size_t before_count = fire.trees ().size ();
  fire.merge_remote (
    std::span<const WildfireTreeSnapshot> (&corrupt, 1), g.period (), nullptr);
  MOPPE_CHECK (fire.trees ().size () == before_count);
  MOPPE_CHECK (
    std::isfinite (fire.trees ().front ().intensity.numerical_value_in (one)));

  // Equipment modules guard NaN dt, NaN targets, and NaN hook positions.
  const seconds_t nan_s = std::numeric_limits<float>::quiet_NaN () * u::s;
  const radians_t nan_rad = std::numeric_limits<float>::quiet_NaN () * u::rad;
  WaterCannon::aim (equip, nan_rad, 0.5f * inclination[u::rad], 0.1f * u::s);
  WaterCannon::aim (equip, 1.0f * u::rad, 0.5f * inclination[u::rad], nan_s);
  MOPPE_CHECK (std::isfinite (radians_value (equip.cannon_yaw)));
  MOPPE_CHECK (std::isfinite (equip.cannon_pitch.numerical_value_in (u::rad)));
  cannon.step (nan_s, 0.0f * u::s, src, g, fire);

  FireHose hose;
  const position_t reel = position (Vec3 (100.0f, 81.0f, 100.0f));
  const position_t tip = position (Vec3 (104.0f, 81.0f, 100.0f));
  hose.step (
    1.0f / 60.0f * u::s, reel, tip, unit_direction (Vec3 (1, 0, 0)), true, g);
  hose.step (nan_s, reel, tip, unit_direction (Vec3 (1, 0, 0)), true, g);
  for (const position_t& n : hose.nodes ())
    MOPPE_CHECK (std::isfinite (position_value (n)[0]) &&
                 std::isfinite (position_value (n)[1]) &&
                 std::isfinite (position_value (n)[2]));

  HeliBucket bucket;
  bucket.place (position (Vec3 (100.0f, 110.0f, 100.0f)),
                velocity (Vec3 ()),
                std::numeric_limits<float>::quiet_NaN () * proportion[one],
                true);
  MOPPE_CHECK (std::isfinite (bucket.fill ().numerical_value_in (one)));
  const HeliBucketStep bad_b =
    bucket.step (nan_s,
                 0.0f * u::s,
                 true,
                 true,
                 position (Vec3 (100.0f, 110.0f, 100.0f)),
                 velocity (Vec3 ()),
                 g,
                 fire);
  MOPPE_CHECK (std::isfinite (position_value (bad_b.bucket_position)[1]));
}
