#include <tests/test.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/world_recipe.hh>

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
}

MOPPE_TEST (
  wildfire_spreads_to_neighbouring_trees_and_water_cannon_puts_it_out) {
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
      if (s.steam)
        saw_steam = true;
  }

  MOPPE_CHECK (!cannon.packets ().empty ());
  MOPPE_CHECK (saw_steam);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.extinguished_total () >= 2);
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
    src.nozzle = fire_nozzle_tip (grip, aim);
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
