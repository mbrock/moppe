#include <moppe/game/affordances.hh>
#include <moppe/game/air_mail.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/rescue.hh>
#include <moppe/game/step_out.hh>
#include <moppe/game/water_trailer.hh>
#include <moppe/game/way_back.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/world_recipe.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {
  using namespace moppe;

  // A 256 m square at four-metre spacing, its height given by a function
  // of the metre coordinates.
  struct Ground {
    map::SurfaceGeometry surface;
    game::WorldParams world;
  };

  Ground rescue_ground (const std::function<float (float, float)>& height) {
    Ground g { map::SurfaceGeometry (terrain::TerrainDomain (
                 65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256)))),
               {} };
    for (std::size_t z = 0; z < g.surface.domain ().height (); ++z)
      for (std::size_t x = 0; x < g.surface.domain ().width (); ++x)
        spatial::get<terrain::surface_elevation> (
          g.surface[terrain::TerrainIndex { x, z }]) =
          terrain::surface_elevation_point (
            height (4.0f * static_cast<float> (x),
                    4.0f * static_cast<float> (z)) *
            mp_units::si::metre);
    map::rebuild_geometry (g.surface);
    g.world.map_size = spatial_extent_in_metres (Vec3 (256, 60, 256));
    g.world.resolution = static_cast<int> (g.surface.domain ().width ());
    g.world.water_level = 0 * u::m;
    return g;
  }

  struct Runner {
    const Ground& ground;
    game::GameSession& session;
    void operator() (game::InputFrame input, float seconds_held) {
      for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
        game::advance_game_session (
          ground.world, ground.surface, session, input, seconds (1.0f / 60));
        input.toggle_mount = false;
      }
    }
  };
}

MOPPE_TEST (the_jeep_wakes_a_parked_caddy_even_across_periodic_images) {
  const Ground ground = rescue_ground ([] (float, float) { return 10.f; });
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  const meters_t period = ground.surface.domain ().period_z ();
  int reference_frame = 0;
  meters_t reference_travel {};
  for (meters_t seam : { 0.f * u::m, -80000.f * u::m, 80000.f * u::m }) {
    game::GameSession session (ground.world, ground.surface);
    Runner run { ground, session };
    auto& jeep = session.jeep ();
    auto& caddy = session.caddy ();
    const auto spot = [seam] (meters_t x, meters_t dz) {
      return at_height (plan_position (x, seam + dz), 0.f * u::m);
    };
    // Start the Caddy in the next copy of the map on every lap.
    // The pickup alongside should sleep through the collision.
    jeep.place (spot (100.f * u::m, -20.f * u::m), forward);
    caddy.place (spot (100.f * u::m, period), forward);
    session.pickup ().place (spot (108.f * u::m, meters_t {}), forward);
    session.set_mode (game::Doing::driving (game::Machine::jeep));
    run ({}, 4.f);
    MOPPE_CHECK (b3StoreWorldId (jeep.collision_world ()) ==
                 b3StoreWorldId (caddy.collision_world ()));
    MOPPE_CHECK (caddy.asleep () && session.pickup ().asleep ());
    const meters_t start = z_of (caddy.position ());
    MOPPE_CHECK (abs (start - seam) < .5f * u::m);

    // Stop driving at first contact, before continued throttle can shove
    // the Caddy along. Its own momentum should carry it forward.
    int frame = 0;
    for (; frame < 5 * 60 && caddy.asleep (); ++frame) {
      run ({ .drive = 1.f * control_signal[one] }, 1.f / 60.f);
      MOPPE_CHECK (session.pickup ().asleep ());
    }
    MOPPE_CHECK (!caddy.asleep ());
    const meters_t gap = z_of (caddy.position ()) - z_of (jeep.position ());
    MOPPE_CHECK (gap > 2.f * u::m && gap < 5.f * u::m);
    const auto beside = plan_position (95.f * u::m, seam);
    session.walker ().spawn (at_height (beside, 10.f * u::m), forward);
    session.set_mode (game::Doing::on_foot ());
    run ({}, 8.f);
    const meters_t travel = z_of (caddy.position ()) - start;
    MOPPE_CHECK (travel > .3f * u::m);
    MOPPE_CHECK (z_of (jeep.position ()) < z_of (caddy.position ()));
    MOPPE_CHECK (caddy.asleep ());
    if (seam == meters_t {}) {
      reference_frame = frame;
      reference_travel = travel;
    } else {
      MOPPE_CHECK (std::abs (frame - reference_frame) <= 1);
      MOPPE_CHECK (abs (travel - reference_travel) < .15f * u::m);
    }
  }
}

MOPPE_TEST (traffic_changes_shape_and_leaves_no_ghost_for_the_walker) {
  const Ground ground = rescue_ground ([] (float, float) { return 10.f; });
  game::GameSession session (ground.world, ground.surface);
  const mov::MoverScene scene (nullptr, session.physics ().id ());
  const auto probe = [&] (float x) {
    return scene.cast_down (
      position (Vec3 (x, 24, 150)), .18f * u::m, 6.f * u::m);
  };
  game::Bumper bumper { displacement (Vec3 ()), .5f * u::m };
  game::MachineBody traffic[] { { .position = position (Vec3 (100, 20, 150)),
                                  .bumpers = { &bumper, 1 } } };
  session.sync_traffic (traffic);
  MOPPE_CHECK (probe (100).hit && !probe (101).hit);
  traffic[0].position = position (Vec3 (110, 20, 150));
  session.sync_traffic (traffic);
  MOPPE_CHECK (!probe (100).hit && probe (110).hit);
  bumper.radius = 1.5f * u::m;
  session.sync_traffic (traffic);
  MOPPE_CHECK (probe (111).hit);
  session.sync_traffic ({});
  MOPPE_CHECK (!probe (110).hit && !probe (111).hit);
}

MOPPE_TEST (work_equipment_moves_loose_bodies_and_releases_its_load) {
  const Ground ground = rescue_ground ([] (float, float) { return 10.f; });
  game::GameSession session (ground.world, ground.surface);
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  session.crane_truck ().place (position (Vec3 (100, 10, 150)), forward);
  session.harvester ().place (position (Vec3 (120, 10, 150)), forward);
  session.timber_truck ().place (position (Vec3 (140, 10, 150)), forward);
  session.garbage_truck ().place (position (Vec3 (160, 10, 150)), forward);
  session.fire_truck ().place (position (Vec3 (180, 10, 150)), forward);
  session.ice_cream_truck ().place (position (Vec3 (200, 10, 150)), forward);
  auto& equip = session.logic ().m_equip;
  equip.harvester.held_tree.emplace ();
  equip.timber_truck.crane_yaw = .5f * PI * u::rad;
  equip.garbage_truck.compacting = true;
  session.sync_work_equipment ({});
  const auto& world = session.physics ();
  const mov::MoverScene scene (nullptr, world.id ());
  const auto hit = [&] (position_t above) {
    return scene.cast_down (above, .08f * u::m, 6.f * u::m).hit;
  };
  const auto stem = position (Vec3 (123, 15, 155.1f));
  const auto grapple = position (Vec3 (142.6f, 15, 146.78f));
  const auto bin = position (Vec3 (160, 15, 145.95f));
  MOPPE_CHECK (hit (stem) && hit (grapple) && hit (bin));
  // Stop the probes above the cab, so the chassis cannot mask a miss.
  const auto nozzle = [&] {
    const auto above =
      session.fire_truck ().point (displacement (Vec3 (0, 3.2f, .6f)));
    return scene.cast_down (above, .05f * u::m, .62f * u::m).hit;
  };
  MOPPE_CHECK (nozzle ());
  const auto cherry =
    session.ice_cream_truck ().point (displacement (Vec3 (0, 4, -1.3f)));
  MOPPE_CHECK (scene.cast_down (cherry, .05f * u::m, .7f * u::m).hit);
  equip.fire_truck.cannon_yaw = .5f * PI * u::rad;
  session.sync_work_equipment ({});
  MOPPE_CHECK (!nozzle ());
  equip.harvester.held_tree.reset ();
  equip.timber_truck.crane_yaw = {};
  equip.garbage_truck.compacting = false;

  // A free ball outside the retracted jack must actually be pushed away,
  // not just find the extended beam overlapping it after deployment.
  auto def = b3DefaultBodyDef ();
  def.type = b3_dynamicBody;
  def.gravityScale = 0;
  def.position = mov::world_point (
    session.crane_truck ().point (displacement (Vec3 (1.7f, .48f, .72f))));
  const auto ball = b3CreateBody (world.id (), &def);
  auto shape = b3DefaultShapeDef ();
  shape.filter.categoryBits = mov::loose_bit;
  shape.filter.maskBits = 8;
  const b3Sphere sphere { {}, .12f };
  b3CreateSphereShape (ball, &shape, &sphere);
  const auto dt = seconds (1.f / 120);
  for (int i = 1; i <= 24; ++i) {
    equip.crane_truck.raised = (i / 120.f) * proportion[one];
    session.sync_work_equipment (dt);
    world.step (dt);
  }
  MOPPE_CHECK (!hit (stem) && !hit (grapple) && !hit (bin));
  MOPPE_CHECK (b3Body_GetPosition (ball).x > 102.25f);
  MOPPE_CHECK (b3Body_GetLinearVelocity (ball).x > 1.f);
}

MOPPE_TEST (a_cow_across_the_seam_meets_the_walker_gear_and_jeep) {
  const Ground ground = rescue_ground ([] (float, float) { return 10.f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  // Step physics without AI to hold the animal still through contact.
  game::Animal animal { .species = game::Species::cow,
                        .position = at_height (
                          plan_position (100.f * u::m,
                                         ground.surface.domain ().period_z ()),
                          10.f * u::m) };
  session.walker ().spawn (position (Vec3 (100, 10, -3)), forward);
  session.set_mode (game::Doing::on_foot ());
  const mov::MoverScene scene (nullptr, session.physics ().id ());
  for (auto species : { game::Species::sheep, game::Species::roe_deer }) {
    auto small = animal;
    small.species = species;
    session.animals ().rebuild ({ .animals = { small } });
    run ({}, 1.f / 60.f);
    MOPPE_CHECK (
      scene.cast_down (position (Vec3 (100, 11, 0)), .04f * u::m, .5f * u::m)
        .hit);
  }
  session.animals ().rebuild ({ .animals = { animal } });
  const game::InputFrame ahead { .drive = 1.f * control_signal[one] };
  run (ahead, 2.f);
  const auto stopped = z_of (session.walker ().position ());
  MOPPE_CHECK (stopped > -1.5f * u::m && stopped < -.8f * u::m);

  game::LooseGear stone (game::Load::stone,
                         session.physics ().id (),
                         ground.surface,
                         position (Vec3 (100, 12, 0)));
  run ({}, .5f);
  MOPPE_CHECK (y_of (stone.centre ()) > 11.3f * u::m);
  b3Body_Disable (stone.body);

  session.jeep ().place (position (Vec3 (100, 0, -6)), forward);
  session.set_mode (game::Doing::driving (game::Machine::jeep));
  run (ahead, 2.f);
  const auto bumper = z_of (session.jeep ().position ());
  MOPPE_CHECK (bumper > -4.f * u::m && bumper < -1.f * u::m);
  // Once the herd is gone the road is clear again.
  session.animals ().rebuild ({});
  run (ahead, 2.f);
  MOPPE_CHECK (z_of (session.jeep ().position ()) > 1.f * u::m);
}

MOPPE_TEST (a_machine_that_gets_nowhere_on_the_throttle_is_stuck) {
  using namespace moppe;

  game::Trouble trouble;
  const seconds_t dt = seconds (1.0f / 60.0f);
  // Moving freely, never.
  for (int i = 0; i < 600; ++i)
    MOPPE_CHECK (!game::strain (trouble,
                                position (Vec3 (0, 0, i * 0.05f)),
                                1.0f * control_signal[one],
                                dt));
  MOPPE_CHECK (!trouble.stuck);

  // Standing still with the throttle open, stuck after three seconds,
  // and heaving at once and then every second and a half.
  trouble = {};
  int heaves = 0;
  for (int i = 0; i < 60 * 6; ++i)
    if (game::strain (trouble,
                      position (Vec3 (0.1f, 0, 0)),
                      1.0f * control_signal[one],
                      dt))
      ++heaves;
  MOPPE_CHECK (trouble.stuck);
  MOPPE_CHECK (heaves == 2 || heaves == 3);

  // Standing still with no one trying, it stays as it was.
  game::Trouble idle;
  for (int i = 0; i < 600; ++i)
    game::strain (idle, position (Vec3 ()), 0.0f * control_signal[one], dt);
  MOPPE_CHECK (!idle.stuck);

  // Two-second bursts of throttle, let off between, as in a turn on the
  // spot, never add up to being stuck.
  game::Trouble turning;
  for (int burst = 0; burst < 4; ++burst)
    for (int i = 0; i < 60 * 2 + 10; ++i)
      game::strain (turning,
                    position (Vec3 ()),
                    (i < 120 ? 1.0f : 0.0f) * control_signal[one],
                    dt);
  MOPPE_CHECK (!turning.stuck);

  // Got three metres away, it is free again.
  game::strain (
    trouble, position (Vec3 (4.0f, 0, 0)), 0.0f * control_signal[one], dt);
  MOPPE_CHECK (!trouble.stuck);

  // A heave goes the way the driver wants, and up.
  const Vec3 back = velocity_value (game::heave (
    trouble, unit_direction (Vec3 (0, 0.3f, 1)), -1.0f * control_signal[one]));
  MOPPE_CHECK (back[2] < -1.0f && back[1] > 1.0f);
}

MOPPE_TEST (a_tractor_driven_into_a_wall_gets_stuck_and_heaves) {
  using namespace moppe;

  // Level ground to z = 200, then a cliff.
  const Ground ground = rescue_ground ([] (float, float z) {
    return 10.0f + std::max (0.0f, z - 200.0f) * 10.0f;
  });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  session.tractor ().place (position (Vec3 (60, 0, 194)),
                            unit_direction (Vec3 (0, 0, 1)));
  session.walker ().spawn (position (Vec3 (62, 10.1f, 194)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::tractor));
  run ({ .drive = 1.0f * control_signal[one] }, 6.0f);
  const game::Trouble& trouble =
    logic.m_trouble[static_cast<std::size_t> (game::Machine::tractor)];
  MOPPE_CHECK (trouble.stuck);
  MOPPE_CHECK (trouble.heaves > 0);
  MOPPE_CHECK (session.stuck ());
}

MOPPE_TEST (
  the_helm_can_steer_a_beached_hull_free_but_never_heave_in_open_water) {
  using namespace moppe;
  for (const bool shore : { false, true }) {
    const auto ground =
      rescue_ground ([shore] (float, float) { return shore ? 10.f : -18.f; });
    game::GameSession session (ground.world, ground.surface);
    Runner run { ground, session };
    auto& hull = session.boat ();
    session.set_mode (game::Doing::driving (game::Machine::boat));
    hull.place (position (Vec3 (60, 0, 180)),
                unit_direction (Vec3 (0, 0, 1)),
                0.f * u::m);
    run ({}, 2.f);
    MOPPE_CHECK (hull.grounded () == shore);
    MOPPE_CHECK (hull.afloat () != shore);

    // Reproduce the last tick of trying to make headway. A hull that
    // has just slipped off a stone must cancel the pending heave.
    auto& trouble =
      session.logic ()
        .m_trouble[static_cast<std::size_t> (game::Machine::boat)];
    trouble = { .anchor = hull.position (), .strain = 2.99f * u::s };
    run (
      { .turn = 1.f * control_signal[one], .drive = 1.f * control_signal[one] },
      1.f / 60.f);
    MOPPE_CHECK (session.stuck () == shore);
    MOPPE_CHECK (trouble.heaves == (shore ? 1 : 0));
    const auto v = velocity_value (hull.velocity ());
    if (shore) {
      // Starboard, up and ahead, with the bow still level.
      MOPPE_CHECK (v[0] < -.8f && v[1] > 1.5f && v[2] > 1.4f);
      MOPPE_CHECK (length (hull.state ().body.angular_velocity) < .1f);
    } else {
      MOPPE_CHECK (length (v) < .5f);
    }
  }
}

MOPPE_TEST (the_haul_rope_reaches_the_scaled_tractor_hitch) {
  using namespace moppe;
  using namespace moppe::game;
  const auto ground = rescue_ground ([] (float, float) { return 10.f; });
  GameSession s (ground.world, ground.surface);
  s.start_on_foot ();
  const auto way = unit_direction (Vec3 (0, 0, 1));
  const auto& kind = machine_kind (Machine::tractor);
  for (auto size : { AvatarSize::Tiny, AvatarSize::Colossal }) {
    s.logic ().m_customization.avatar.size = size;
    s.apply_avatar_scale ();
    s.tractor ().place (position (Vec3 (60, 10, 180)), way);
    const auto body = s.machine_body (Machine::tractor);
    const auto k = size == AvatarSize::Tiny ? .125f : 10.f;
    const auto door = body.point (kind.reach_from * k);
    s.walker ().spawn (door - as_move (along (way, 1.1f * kind.reach * k)),
                       way);
    MOPPE_CHECK (!take_rope (s, Machine::tractor));
    s.walker ().spawn (door - as_move (along (way, .9f * kind.reach * k)), way);
    MOPPE_CHECK (take_rope (s, Machine::tractor));
    MOPPE_CHECK ((s.rope_end () - body.point (kind.back_tie * k)).magnitude () <
                 .001f * u::m);
    let_go_rope (s);
  }
}

MOPPE_TEST (a_stuck_tractor_is_hauled_out_on_a_rope) {
  using namespace moppe;

  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  session.tractor ().place (position (Vec3 (60, 0, 180)),
                            unit_direction (Vec3 (0, 0, 1)));
  run ({}, 1.0f);
  const Vec3 start = position_value (session.tractor ().position ());
  game::Trouble& trouble =
    logic.m_trouble[static_cast<std::size_t> (game::Machine::tractor)];
  trouble = { .anchor = position (start),
              .strain = 4.0f * u::s,
              .stuck = true };

  // Behind it, facing away: F takes up the rope rather than climbing up.
  session.walker ().spawn (position (Vec3 (60, 10.1f, 177.5f)),
                           unit_direction (Vec3 (0, 0, -1)));
  MOPPE_CHECK (session.haul_within_reach () == game::Machine::tractor);
  // The prompt says so, and the key does what it says.
  const game::Affordances here =
    game::affordances (session, ground.surface, nullptr);
  MOPPE_CHECK (!here.empty () &&
               here.front ().verb == game::Affordance::Verb::haul &&
               here.front ().machine == game::Machine::tractor);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (session.hauling () == game::Machine::tractor);

  // Walking off, the tractor comes after, with the walker never more
  // than the rope's length ahead of it.
  run ({ .drive = 1.0f * control_signal[one] }, 8.0f);
  const Vec3 moved = position_value (session.tractor ().position ()) - start;
  MOPPE_CHECK (moved[2] < -6.0f);
  MOPPE_CHECK (direction_value (session.tractor ().up ())[1] > 0.9f);
  Vec3 rope = position_value (session.walker ().position ()) -
              position_value (session.rope_end ());
  rope[1] = 0.0f;
  MOPPE_CHECK (length (rope) <
               meters_value (logic.m_haul.rope + game::rope_give) + 0.3f);

  // F lets go, and it is no longer stuck: F again climbs up.
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (!session.hauling ());
  MOPPE_CHECK (!trouble.stuck);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::tractor));
}

MOPPE_TEST (a_boat_run_up_on_the_land_is_dragged_by_its_bow_handle) {
  using namespace moppe;

  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  session.boat ().place (position (Vec3 (60, 10, 180)),
                         unit_direction (Vec3 (0, 0, 1)),
                         -100.0f * u::m);
  run ({}, 2.0f);
  MOPPE_CHECK (session.boat ().grounded () && !session.boat ().afloat ());
  const Vec3 start = position_value (session.boat ().position ());

  // Ahead of its bow: F takes up the rope to the handle rather than
  // taking the helm of a boat that cannot go anywhere.
  session.walker ().spawn (position (Vec3 (60, 10.1f, 184.0f)),
                           unit_direction (Vec3 (0, 0, 1)));
  MOPPE_CHECK (session.haul_within_reach () == game::Machine::boat);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (session.hauling () == game::Machine::boat);
  MOPPE_CHECK (displacement_value (logic.m_haul.tie)[2] > 2.0f);

  // Walking off, the boat slides after on its bottom, upright.
  run ({ .drive = 1.0f * control_signal[one] }, 8.0f);
  const Vec3 moved = position_value (session.boat ().position ()) - start;
  MOPPE_CHECK (moved[2] > 6.0f);
  MOPPE_CHECK (direction_value (session.boat ().up ())[1] > 0.9f);
}

MOPPE_TEST (the_jet_ski_is_ridden_out_from_the_shallows_and_got_off_again) {
  using namespace moppe;

  // A shore shelving into the sea toward -z: the water's edge at z = 128.
  const Ground ground =
    rescue_ground ([] (float, float z) { return (z - 128.0f) / 10.0f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  // Afloat in knee-deep water, its bow to the open sea.
  mov::JetSki& ski = session.jet_ski ();
  ski.place (position (Vec3 (120, 0, 123.0f)),
             unit_direction (Vec3 (0, 0, -1)),
             0.0f * u::m);
  session.walker ().spawn (position (Vec3 (140, 1.3f, 140)),
                           unit_direction (Vec3 (0, 0, -1)));
  run ({}, 2.0f);
  MOPPE_CHECK (ski.afloat ());
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::jet_ski);
  MOPPE_CHECK (!game::take_rope (session, game::Machine::jet_ski));
  MOPPE_CHECK_NEAR (ski.mass ().numerical_value_in (u::kg), 205.0f, 1e-3f);

  // Waded out beside it, F gets on, and the rider's weight with them.
  session.walker ().spawn (position (Vec3 (121.2f, -0.2f, 125.4f)),
                           unit_direction (Vec3 (0, 0, -1)));
  run ({}, 0.2f);
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::jet_ski);
  MOPPE_CHECK (!session.haul_within_reach ());
  // The dial can request a rope even while the ski is floating freely.
  MOPPE_CHECK (game::take_rope (session, game::Machine::jet_ski));
  run ({}, 0.2f);
  MOPPE_CHECK (session.hauling () == game::Machine::jet_ski);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (!session.hauling ());
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::jet_ski));
  MOPPE_CHECK_NEAR (ski.mass ().numerical_value_in (u::kg), 285.0f, 1e-3f);
  MOPPE_CHECK (session.machine_body (game::Machine::jet_ski).mass >
               280.0f * u::kg);

  // The throttle open, it is away over deep water at a jet ski's pace,
  // and the odometer counts it.
  run ({ .drive = 1.0f * control_signal[one] }, 6.0f);
  MOPPE_CHECK (position_value (ski.position ())[2] < 70.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) >
               45.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) <
               75.0f);
  MOPPE_CHECK (logic.m_odometer > 40.0 * u::m);
  MOPPE_CHECK (length (position_value (session.subject_position ()) -
                       position_value (ski.position ())) < 1e-3f);

  // Brought back in to the shallows and let run down, F gets off beside
  // it, its engine stops, and it is left afloat.
  ski.place (position (Vec3 (120, 0, 123.0f)),
             unit_direction (Vec3 (0, 0, 1)),
             0.0f * u::m);
  run ({}, 1.0f);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  Vec3 off = position_value (session.walker ().position ()) -
             position_value (ski.position ());
  off[1] = 0.0f;
  MOPPE_CHECK (length (off) < 3.5f);
  run ({ .drive = 1.0f * control_signal[one] }, 1.0f);
  MOPPE_CHECK_NEAR (ski.rpm ().numerical_value_in (one), 0.0f, 0.05f);
  MOPPE_CHECK_NEAR (ski.mass ().numerical_value_in (u::kg), 205.0f, 1e-3f);
}

MOPPE_TEST (a_jet_ski_run_up_on_the_land_is_dragged_back_by_its_bow_eye) {
  using namespace moppe;

  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  session.jet_ski ().place (position (Vec3 (60, 10, 180)),
                            unit_direction (Vec3 (0, 0, 1)),
                            -100.0f * u::m);
  session.walker ().spawn (position (Vec3 (90, 10.1f, 90)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({}, 2.0f);
  const mov::JetSki& ski = session.jet_ski ();
  MOPPE_CHECK (ski.grounded () && !ski.afloat ());
  const Vec3 start = position_value (ski.position ());

  // Ahead of its bow: F takes up a rope to the eye in its stem rather
  // than getting on a jet ski whose pump has no water to work on.
  session.walker ().spawn (position (Vec3 (60, 10.1f, 183.4f)),
                           unit_direction (Vec3 (0, 0, 1)));
  MOPPE_CHECK (session.haul_within_reach () == game::Machine::jet_ski);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (session.hauling () == game::Machine::jet_ski);
  MOPPE_CHECK (displacement_value (logic.m_haul.tie)[2] > 1.5f);

  // Walking off, it slides after on its keel.
  run ({ .drive = 1.0f * control_signal[one] }, 8.0f);
  MOPPE_CHECK ((position_value (ski.position ()) - start)[2] > 6.0f);
}

MOPPE_TEST (a_foot_probe_sees_the_jeep_but_not_its_private_ground) {
  using namespace moppe;
  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  mov::Car jeep (ground.surface, mov::jeep_rig);
  jeep.place (position (Vec3 (100, 0, 150)), unit_direction (Vec3 (0, 0, 1)));
  const mov::MoverScene machines (nullptr, jeep.collision_world ());
  const auto probe = [] (const mov::MoverScene& scene, position_t from) {
    return scene.cast_down (from, .18f * u::m, 5.f * u::m);
  };
  const auto above = position (Vec3 (100, 14, 150));
  const auto roof = probe (machines, above);
  MOPPE_CHECK (roof.hit && y_of (roof.point) > 11.5f * u::m);
  MOPPE_CHECK (!probe (machines, position (Vec3 (105, 14, 150))).hit);

  mov::TrunkField field;
  mov::SolidBox deck;
  deck.center = position (Vec3 (100, 13, 150));
  deck.half_extents = spatial_extent_in_metres (Vec3 (2, .1f, 2));
  field.append_boxes (std::span (&deck, 1));
  field.focus (above);
  const auto top =
    probe (mov::MoverScene (&field, jeep.collision_world ()), above);
  MOPPE_CHECK (top.hit && y_of (top.point) > 13.f * u::m);
}

MOPPE_TEST (walking_meets_the_jeep_across_a_world_seam) {
  using namespace moppe;
  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  for (meters_t seam : { 0.f * u::m, 80000.f * u::m, -80000.f * u::m }) {
    game::GameSession session (ground.world, ground.surface);
    Runner run { ground, session };
    session.start_on_foot ();
    const auto forward = unit_direction (Vec3 (0, 0, 1));
    const meters_t period = ground.surface.domain ().period_z ();
    session.jeep ().place (
      at_height (plan_position (100.f * u::m, seam + period), 0.f * u::m),
      forward);
    session.walker ().spawn (
      at_height (plan_position (100.f * u::m, seam - 6.f * u::m), 10.f * u::m),
      forward);
    run ({ .drive = 1.f * control_signal[one] }, 3.f);
    const meters_t stop = z_of (session.walker ().position ()) - seam;
    MOPPE_CHECK (stop > -3.f * u::m && stop < -1.f * u::m);
    run ({ .toggle_mount = true }, 0.1f);
    MOPPE_CHECK (session.logic ().m_doing ==
                 game::Doing::driving (game::Machine::jeep));
  }
}

MOPPE_TEST (the_jeep_bumps_the_tractor_out_of_its_way) {
  using namespace moppe;

  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  session.jeep ().place (position (Vec3 (100, 0, 150)),
                         unit_direction (Vec3 (0, 0, 1)));
  session.tractor ().place (position (Vec3 (100, 0, 170)),
                            unit_direction (Vec3 (1, 0, 0)));
  run ({}, 1.0f);
  const Vec3 tractor_was = position_value (session.tractor ().position ());
  session.walker ().spawn (position (Vec3 (102, 10.1f, 150)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::jeep));

  // Into its side at speed: the tractor is shoved on, neither flies, and
  // the jeep does not pass through it. The trailer pinned behind holds
  // its rear, so it rocks up on its wheels and comes down again, a
  // little way on.
  float fastest = 0.0f;
  for (int i = 0; i < 4 * 60; ++i) {
    run ({ .drive = 1.0f * control_signal[one] }, 1.0f / 60.0f);
    fastest = std::max (
      fastest, length (velocity_value (session.tractor ().velocity ())));
  }
  MOPPE_CHECK (fastest < 15.0f);
  MOPPE_CHECK (position_value (session.tractor ().position ())[1] <
               tractor_was[1] + 2.0f);
  MOPPE_CHECK (position_value (session.jeep ().position ())[2] <
               position_value (session.tractor ().position ())[2]);
  run ({}, 2.0f);
  const Vec3 shoved =
    position_value (session.tractor ().position ()) - tractor_was;
  MOPPE_CHECK (std::hypot (shoved[0], shoved[2]) > 0.3f);
  MOPPE_CHECK (direction_value (session.tractor ().up ())[1] > 0.99f);
  MOPPE_CHECK (direction_value (session.tractor ().trailer_up ())[1] > 0.99f);
}

MOPPE_TEST (the_jeep_bumps_the_trailer_aside) {
  using namespace moppe;

  const Ground ground = rescue_ground ([] (float, float) { return 10.0f; });
  game::GameSession session (ground.world, ground.surface);
  Runner run { ground, session };
  game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();
  // The tractor faces +x, so its trailer stands some 3.7 m toward -x.
  session.tractor ().place (position (Vec3 (100, 0, 170)),
                            unit_direction (Vec3 (1, 0, 0)));
  const Vec3 bed = position_value (session.tractor ().trailer_position ());
  session.jeep ().place (position (Vec3 (bed[0], 0, 150)),
                         unit_direction (Vec3 (0, 0, 1)));
  run ({}, 1.0f);
  const Vec3 tractor_was = position_value (session.tractor ().position ());
  const Vec3 trailer_was =
    position_value (session.tractor ().trailer_position ());
  session.walker ().spawn (position (Vec3 (bed[0] + 2, 10.1f, 150)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::jeep));

  // Into the bed's flank: the jeep meets it rather than passing
  // through, and the trailer swings aside on its hitch, further than
  // the tractor goes.
  float nearest = 1e9f;
  for (int i = 0; i < 4 * 60; ++i) {
    run ({ .drive = 1.0f * control_signal[one] }, 1.0f / 60.0f);
    Vec3 apart = position_value (session.jeep ().position ()) -
                 position_value (session.tractor ().trailer_position ());
    apart[1] = 0.0f;
    nearest = std::min (nearest, length (apart));
  }
  run ({}, 2.0f);
  const Vec3 trailer_shoved =
    position_value (session.tractor ().trailer_position ()) - trailer_was;
  const Vec3 tractor_shoved =
    position_value (session.tractor ().position ()) - tractor_was;
  MOPPE_CHECK (nearest > 1.2f);
  MOPPE_CHECK (trailer_shoved[2] > 0.3f);
  MOPPE_CHECK (trailer_shoved[2] > tractor_shoved[2]);
  MOPPE_CHECK (direction_value (session.tractor ().trailer_up ())[1] > 0.99f);
}

MOPPE_TEST (rider_steps_onto_the_tunnel_road_below_the_ridge) {
  terrain::RoadNetwork roads;
  const auto h = terrain::surface_elevation_point (80.f * u::m);
  roads.roads.push_back ({ .points = { plan_position (160.f, 60.f),
                                       plan_position (160.f, 100.f),
                                       plan_position (160.f, 220.f),
                                       plan_position (160.f, 260.f) },
                           .heights = { h, h, h, h },
                           .tunnels = { { .first = 1, .last = 2 } },
                           .tier = terrain::WayTier::Highway });
  test::RoadFixture fix ([] (float, float) { return 110.f * u::m; },
                         320.f * u::m,
                         32,
                         50.f * u::m,
                         140.f * u::m,
                         std::move (roads));
  const auto ground = fix.ground ();
  const auto& surface = fix.generated.surface ();
  mov::attach_roads (surface, &fix.generated.road_surface ());
  game::GameSession session (fix.params, surface);
  constexpr auto bike = game::Machine::bike;
  session.set_mode (game::Doing::driving (bike));
  session.bike ().reset (Vec3 (160.f, 80.4f, 160.f));
  session.bike ().set_heading (Vec3 (0, 0, 1));
  const bool safe = game::step_out_safely (session, bike, ground);
  if (safe)
    for (int i = 0; i < 120; ++i)
      session.walker ().update (seconds (1.f / 120.f), surface, fix.params);
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (safe);
  MOPPE_CHECK (session.walker ().grounded ());
  MOPPE_CHECK_NEAR (
    meters_value (y_of (session.subject_position ())), 80.f, .05f);
}

MOPPE_TEST (stopped_rider_steps_onto_the_verge_and_stays_there) {
  terrain::RoadNetwork roads;
  const auto h = terrain::surface_elevation_point (80.f * u::m);
  roads.roads.push_back (
    { .points = { plan_position (160.f, 100.f), plan_position (160.f, 220.f) },
      .heights = { h, h },
      .tier = terrain::WayTier::Highway });
  test::RoadFixture fix ([] (float, float) { return 80.f * u::m; },
                         320.f * u::m,
                         32,
                         50.f * u::m,
                         100.f * u::m,
                         std::move (roads));
  const auto ground = fix.ground ();
  const auto& surface = fix.generated.surface ();
  mov::attach_roads (surface, &fix.generated.road_surface ());
  game::GameSession session (fix.params, surface);
  constexpr auto bike = game::Machine::bike;
  session.set_mode (game::Doing::driving (bike));
  session.bike ().reset (Vec3 (158.35f, 80.4f, 160.f));
  session.bike ().set_heading (Vec3 (0, 0, 1));
  auto exiting = session.bike ().state ();
  exiting.rigid.rider_tension = .7f * proportion[one];
  session.bike ().restore (exiting);
  const auto here = session.subject_position ();
  const auto verge = game::step_out_landing (session, bike, ground);
  MOPPE_CHECK (verge && x_of (*verge) < x_of (here) - 1.f * u::m);

  // A fast peer passes the door between now and the end of the step.
  const game::MachineBody passing {
    .machine = game::Machine::jeep,
    .position = position (Vec3 (156.55f, 80.f, 150.f)),
    .velocity = velocity (Vec3 (0, 0, 20)),
  };
  const auto left =
    game::step_out_landing (session, bike, ground, { &passing, 1 });
  MOPPE_CHECK (left && x_of (*left) > x_of (here) + 1.f * u::m);

  // The tractor itself stands well clear. Its trailer does not.
  game::MachineBody tractor;
  tractor.machine = game::Machine::tractor;
  tractor.position = position (Vec3 (160.f, 80.f, 164.f));
  tractor.towing = true;
  tractor.towed_position = position (Vec3 (160.f, 80.f, 160.f));
  const game::MachineBody both[] = { passing, tractor };
  MOPPE_CHECK (!game::step_out_safely (session, bike, ground, both));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::driving (bike));
  MOPPE_CHECK (session.subject_position () == here);
  MOPPE_CHECK (game::step_out_safely (session, bike, ground, { &tractor, 1 }));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (session.walker ().state ().tension == .7f * proportion[one]);
  MOPPE_CHECK (!game::step_out_safely (session, bike, ground));
  for (int i = 0; i < 30; ++i)
    game::advance_game_session (
      fix.params, surface, session, {}, seconds (1.f / 60));
  const auto residue = session.walker ().state ().tension;
  MOPPE_CHECK (residue > .2f * proportion[one]);
  MOPPE_CHECK (residue < .5f * proportion[one]);
  MOPPE_CHECK (verge && length (plan (session.subject_position () - *verge)) <
                          .1f * u::m);
  mov::attach_roads (surface, nullptr);
}

MOPPE_TEST (a_trapped_rider_retains_the_manual_bailout) {
  test::RoadFixture fix ([] (float, float) { return 80.f * u::m; },
                         320.f * u::m,
                         32,
                         50.f * u::m,
                         100.f * u::m);
  const auto ground = fix.ground ();
  game::GameSession session (fix.params, fix.generated.surface ());
  constexpr auto bike = game::Machine::bike;
  session.set_mode (game::Doing::driving (bike));
  session.bike ().reset (Vec3 (160.f, 80.4f, 160.f));
  session.bike ().set_heading (Vec3 (0, 0, 1));
  fix.trunks.set_trunks ({}, ground.period ());
  mov::SolidBox wall;
  wall.half_extents = spatial_extent_in_metres (Vec3 (.1f, 1.f, 2.f));
  wall.center = position (Vec3 (161.f, 81.f, 160.f));
  fix.trunks.append_boxes ({ &wall, 1 });
  fix.trunks.focus (session.subject_position ());
  const auto right = game::step_out_landing (session, bike, ground);
  MOPPE_CHECK (right && x_of (*right) < 159.f * u::m);
  wall.center = position (Vec3 (159.f, 81.f, 160.f));
  fix.trunks.append_boxes ({ &wall, 1 });
  fix.trunks.focus (session.subject_position ());
  MOPPE_CHECK (!game::step_out_safely (session, bike, ground));
  game::step_out (session, bike);
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (x_of (session.subject_position ()) > 161.f * u::m);
}

MOPPE_TEST (air_mail_drops_and_recovers_its_cargo_above_the_water) {
  test::RoadFixture fix ([] (float, float) { return 12.0f * u::m; },
                         400.0f * u::m,
                         40,
                         50.0f * u::m,
                         100.0f * u::m);
  const position_t player = position (Vec3 (200, 50, 200));
  const auto plan = [&] (unsigned seed) {
    return game::AirMail::plan_flight (fix.ground (), player, seed);
  };
  auto flight = plan (4);
  MOPPE_CHECK (flight.cargo == plan (4).cargo);
  MOPPE_CHECK (flight.course != plan (5).course);
  MOPPE_CHECK (flight.cargo != plan (9).cargo);
  const auto initial = flight.shot ();
  flight.time = 5.5f * u::s;
  const auto falling = flight.shot ();
  MOPPE_CHECK (!falling.sling);
  MOPPE_CHECK (direction_value (falling.load.up)[1] < -0.9f);
  MOPPE_CHECK (y_of (falling.load.position) < y_of (initial.load.position));
  flight.time = 7.5f * u::s;
  const auto caught = flight.shot ();
  MOPPE_CHECK (caught.sling.has_value ());
  MOPPE_CHECK (y_of (caught.load.position) > fix.params.water_level);
  MOPPE_CHECK (direction_value (caught.load.up)[1] > 0.9f);
  flight.time = 11.0f * u::s;
  MOPPE_CHECK (y_of (flight.shot ().load.position) >
               y_of (initial.load.position));
}

MOPPE_TEST (only_the_pickup_can_launch_and_recover_watercraft) {
  using namespace moppe::game;
  test::RoadFixture fix (
    [] (auto x, auto) {
      const meters_t east = x * u::m;
      return east >= 180.f * u::m ? 40.f * u::m : 51.f * u::m;
    },
    400.0f * u::m,
    40,
    50.0f * u::m,
    100.0f * u::m);
  const auto g = fix.ground ();
  GameSession s (fix.params, fix.generated.surface ());
  const auto west = unit_direction (Vec3 (-1, 0, 0));
  const position_t bank = position (Vec3 (167, 51, 200));
  const auto inland = position (Vec3 (100, 51, 200));
  const auto launch = [&] (Machine m) {
    return water_trailer::toggle (s, g, m);
  };
  s.set_badges (0);
  s.set_mode (Doing::driving (Machine::bike));
  MOPPE_CHECK (!launch (Machine::jet_ski));
  s.set_badges (2);
  s.pickup ().place (inland, west);
  s.set_mode (Doing::driving (Machine::pickup));
  auto& rack = s.logic ().m_equip.water_cargo;
  MOPPE_CHECK (rack.boat && rack.ski);
  MOPPE_CHECK (!launch (Machine::boat) && rack.boat);
  s.set_mode (Doing::driving (Machine::boat));
  MOPPE_CHECK (s.logic ().m_doing == Doing::driving (Machine::pickup));
  s.pickup ().place (bank, west);
  const auto loaded = s.state ();
  const mov::MoverScene trailer (nullptr, s.physics ().id ());
  const auto trailer_top = [&] {
    s.sync_work_equipment ({});
    const auto hit = trailer.cast_down (
      position (Vec3 (172.1f, 55, 200)), .1f * u::m, 5.f * u::m);
    MOPPE_CHECK (hit.hit);
    return y_of (hit.point);
  };
  const auto loaded_top = trailer_top ();
  MOPPE_CHECK (launch (Machine::boat));
  MOPPE_CHECK (!rack.boat && rack.ski);
  MOPPE_CHECK (launch (Machine::jet_ski));
  MOPPE_CHECK (loaded_top > trailer_top () + .6f * u::m);
  MOPPE_CHECK (!rack.boat && !rack.ski);
  MOPPE_CHECK (g.water_depth (plan (s.boat ().position ())) > .9f * u::m);
  MOPPE_CHECK (g.water_depth (plan (s.jet_ski ().position ())) > .6f * u::m);
  MOPPE_CHECK (
    (s.jet_ski ().position () - s.boat ().position ()).magnitude () >=
    5.f * u::m);
  s.set_mode (Doing::driving (Machine::boat));
  MOPPE_CHECK (s.logic ().m_doing == Doing::driving (Machine::boat));
  s.set_mode (Doing::driving (Machine::pickup));
  s.pickup ().place (inland, west);
  MOPPE_CHECK (!launch (Machine::boat) && !rack.boat);
  s.pickup ().place (bank, west);
  MOPPE_CHECK (launch (Machine::boat) && rack.boat);
  MOPPE_CHECK (launch (Machine::jet_ski) && rack.ski);
  s.bike ().reset (Vec3 (167, 51.4f, 206));
  s.set_mode (Doing::driving (Machine::bike));
  MOPPE_CHECK (!launch (Machine::boat));
  MOPPE_CHECK (!launch (Machine::jet_ski));
  MOPPE_CHECK (rack.boat && rack.ski);
  s.restore (loaded);
  MOPPE_CHECK (rack.boat && rack.ski);
  // Step the shared physics world with the hulls disabled, then
  // verify each restored hull actually responds to the throttle.
  for (auto craft : { Machine::boat, Machine::jet_ski }) {
    s.restore (loaded);
    advance_game_session (
      fix.params, fix.generated.surface (), s, {}, seconds (1.f / 60));
    MOPPE_CHECK (launch (craft));
    s.set_mode (Doing::driving (craft));
    const auto at = s.machine_body (craft).position;
    for (int tick = 0; tick < 120; ++tick)
      advance_game_session (fix.params,
                            fix.generated.surface (),
                            s,
                            { .drive = 1.f * control_signal[one] },
                            seconds (1.f / 60));
    MOPPE_CHECK (length (plan (s.machine_body (craft).position) - plan (at)) >
                 .5f * u::m);
  }
}

MOPPE_TEST (beached_boat_rescues_to_open_water_and_avoids_companions) {
  // West half is dry land (80 m), east half is a 10 m deep bay (water at 50 m).
  test::RoadFixture fix (
    [] (float x, float) { return (x >= 180.0f ? 40.0f : 80.0f) * u::m; },
    400.0f * u::m,
    40,
    50.0f * u::m,
    100.0f * u::m);
  const game::WorldGround ground = fix.ground ();
  game::GameSession session (fix.params, fix.generated.surface ());
  session.set_mode (game::Doing::driving (game::Machine::boat));
  const position_t beached = position (Vec3 (140.0f, 80.0f, 200.0f));
  session.boat ().place (beached, unit_direction (Vec3 (0, 0, 1)), 0.0f * u::m);

  const game::BusLine no_bus;
  const auto place = game::rescue_place_for (session, no_bus, ground, beached);
  MOPPE_CHECK (place.has_value ());
  MOPPE_CHECK (place->water_level.has_value ());
  MOPPE_CHECK (!game::arrives_on_foot (session, *place));
  MOPPE_CHECK (ground.water_depth (plan (place->machine)) >= 0.85f * u::m);
  // Heading points into navigable water ahead.
  const plan_position_t ahead =
    plan (place->machine) + plan (along (place->heading, 22.0f * u::m));
  MOPPE_CHECK (ground.water_depth (ahead) >= 0.75f * u::m);

  game::set_down (session, *place);
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::boat));

  // A second player rescuing from the same spot stays clear of the first.
  const position_t peer_spots[] = { place->machine };
  const auto second =
    game::water_near (ground, beached, 0.85f * u::m, peer_spots);
  MOPPE_CHECK (second.has_value ());
  const plan_displacement_t sep = terrain::torus_offset (
    plan (second->machine), plan (place->machine), ground.period ());
  MOPPE_CHECK (dot (sep, sep) >= (6.5f * u::m) * (6.5f * u::m) - 0.1f * u::m2);
}

MOPPE_TEST (snowmobile_rescues_off_bare_ground_onto_nearest_snowfield) {
  // Low bare ground west (x < 320 m), broad snowy alpine plateau east
  // (elevation 250 m over 50 m water with 200 m land relief -> high snow).
  test::RoadFixture fix (
    [] (float x, float) { return (x >= 320.0f ? 250.0f : 70.0f) * u::m; },
    640.0f * u::m,
    64,
    50.0f * u::m,
    200.0f * u::m);
  const game::WorldGround ground = fix.ground ();
  game::GameSession session (fix.params, fix.generated.surface ());
  session.set_mode (game::Doing::driving (game::Machine::snowmobile));
  const position_t bare = position (Vec3 (220.0f, 70.0f, 320.0f));
  session.fleet ().snowmobile.place (bare, unit_direction (Vec3 (0, 0, 1)));
  session.logic ()
    .m_trouble[static_cast<std::size_t> (game::Machine::snowmobile)]
    .stuck = true;

  const game::BusLine no_bus;
  const auto place = game::rescue_place_for (session, no_bus, ground, bare);
  MOPPE_CHECK (place.has_value ());
  MOPPE_CHECK (!place->stop.has_value ());
  MOPPE_CHECK (ground.snow_cover (plan (place->machine)) >=
               0.55f * proportion[one]);
  const plan_position_t ahead =
    plan (place->machine) + plan (along (place->heading, 22.0f * u::m));
  MOPPE_CHECK (ground.snow_cover (ahead) >= 0.45f * proportion[one]);

  game::set_down (session, *place);
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::snowmobile));
  MOPPE_CHECK (!session.stuck ());
}

MOPPE_TEST (helicopter_rescues_to_clear_pad_away_from_trunks_and_peers) {
  test::RoadFixture fix ([] (float, float) { return 80.0f * u::m; },
                         320.0f * u::m,
                         32,
                         50.0f * u::m,
                         100.0f * u::m);
  std::vector<mov::Trunk> trees;
  for (int i = -2; i <= 2; ++i)
    for (int j = -2; j <= 2; ++j)
      trees.push_back ({
        .root = position (Vec3 (160.0f + i * 4.0f, 80.0f, 160.0f + j * 4.0f)),
        .axis = unit_direction (Vec3 (0, 1, 0)),
        .height = 16.0f * u::m,
        .radius = 0.25f * u::m,
        .clear = 3.0f * u::m,
      });
  fix.trunks.set_trunks (std::move (trees), fix.ground ().period ());
  const game::WorldGround ground = fix.ground ();
  game::GameSession session (fix.params, fix.generated.surface ());
  session.set_mode (game::Doing::driving (game::Machine::helicopter));
  const position_t tangled = position (Vec3 (160.0f, 80.0f, 160.0f));

  const game::BusLine no_bus;
  const auto place = game::rescue_place_for (session, no_bus, ground, tangled);
  MOPPE_CHECK (place.has_value ());
  MOPPE_CHECK (ground.open (plan (place->machine),
                            mov::Helicopter::rotor_radius + 2.5f * u::m,
                            1.0f * u::m));

  const position_t peer_spots[] = { place->machine };
  const auto second = game::clearing_near (ground, tangled, peer_spots);
  MOPPE_CHECK (second.has_value ());
  const plan_displacement_t sep = terrain::torus_offset (
    plan (second->machine), plan (place->machine), ground.period ());
  MOPPE_CHECK (dot (sep, sep) >=
               (10.0f * u::m) * (10.0f * u::m) - 0.1f * u::m2);
}

MOPPE_TEST (map_sheet_pick_inverts_whole_and_near_views) {
  game::MapSheet map;
  game::ReliefMap sheet;
  sheet.period = plan_extent (10000.0f * u::m, 10000.0f * u::m);
  map.set_metadata (std::move (sheet));

  const points_t width = 1280.0f * u::pt;
  const points_t height = 720.0f * u::pt;
  const position_t ref = position (Vec3 (6400.0f, 160.0f, 6280.0f));

  // Closed map never picks.
  MOPPE_CHECK (!map.pick (640.0f * u::pt, 360.0f * u::pt, width, height, ref));

  // Whole map: margin 12, pad 26, footer 56 -> side = 720 - 24 - 26 - 56 = 614.
  // paper_x = floor(0.5*(1280-614) - 26) = 307, map_x = 333, center = 640.
  // paper_y = floor(0.5*(720-696)) = 12, map_y = 38, center = 345.
  map.show (game::MapSheet::View::Whole);
  MOPPE_CHECK (!map.pick (10.0f * u::pt, 10.0f * u::pt, width, height, ref));
  const auto whole_center =
    map.pick (640.0f * u::pt, 345.0f * u::pt, width, height, ref);
  MOPPE_CHECK (whole_center.has_value ());
  if (whole_center) {
    MOPPE_CHECK_NEAR (meters_value (x_of (*whole_center)), 5000.0f, 20.0f);
    MOPPE_CHECK_NEAR (meters_value (z_of (*whole_center)), 5000.0f, 20.0f);
  }

  // Near view centres on `ref` with a 1800 m span.
  map.show (game::MapSheet::View::Near);
  const auto near_center =
    map.pick (640.0f * u::pt, 345.0f * u::pt, width, height, ref);
  MOPPE_CHECK (near_center.has_value ());
  if (near_center) {
    MOPPE_CHECK_NEAR (meters_value (x_of (*near_center)), 6400.0f, 5.0f);
    MOPPE_CHECK_NEAR (meters_value (z_of (*near_center)), 6280.0f, 5.0f);
  }
  const auto near_east = map.pick (
    (640.0f + 614.0f * 0.25f) * u::pt, 345.0f * u::pt, width, height, ref);
  MOPPE_CHECK (near_east.has_value ());
  if (near_east) {
    MOPPE_CHECK_NEAR (meters_value (x_of (*near_east)), 6850.0f, 5.0f);
    MOPPE_CHECK_NEAR (meters_value (z_of (*near_east)), 6280.0f, 5.0f);
  }
}

MOPPE_TEST (map_travel_uses_the_deck_at_a_crossing_and_water_beyond_it) {
  terrain::RoadNetwork roads;
  const auto deck = terrain::surface_elevation_point (55.f * u::m);
  roads.roads.push_back (
    { .points = { plan_position (100.f, 160.f), plan_position (220.f, 160.f) },
      .heights = { deck, deck },
      .bridges = { { .first = 0, .last = 1 } },
      .tier = terrain::WayTier::Highway });
  test::RoadFixture fix ([] (float, float) { return 40.f * u::m; },
                         320.f * u::m,
                         32,
                         50.f * u::m,
                         100.f * u::m,
                         std::move (roads));
  const auto ground = fix.ground ();
  const auto& surface = fix.generated.surface ();
  mov::attach_roads (surface, &fix.generated.road_surface ());
  game::GameSession session (fix.params, surface);
  const auto span = plan_position (160.f, 160.f);
  const auto bike = game::Doing::driving (game::Machine::bike);
  session.set_mode (bike);
  game::teleport_to (session, ground, span);
  MOPPE_CHECK (session.logic ().m_doing == bike);
  MOPPE_CHECK (y_of (session.bike ().position ()) > 55.f * u::m);
  game::teleport_to (session, ground, plan_position (160.f, 181.f));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());
  MOPPE_CHECK_NEAR (
    meters_value (y_of (session.walker ().position ())), 50.f, .05f);
  game::teleport_to (session, ground, span);
  MOPPE_CHECK_NEAR (
    meters_value (y_of (session.walker ().position ())), 55.08f, .05f);
  mov::attach_roads (surface, nullptr);
}

MOPPE_TEST (sandbox_arrival_keeps_the_ride_and_the_chosen_bearing) {
  test::RoadFixture fix ([] (float, float) { return 80.f * u::m; },
                         320.f * u::m,
                         32,
                         50.f * u::m,
                         100.f * u::m);
  game::GameSession session (fix.params, fix.generated.surface ());
  for (auto machine : { game::Machine::pickup, game::Machine::boat }) {
    session.set_mode (game::Doing::driving (machine));
    game::set_down (session,
                    game::sandbox_arrival (session,
                                           fix.ground (),
                                           plan_position (80.f, 140.f),
                                           unit_direction (Vec3 (1, 0, 0))));
    MOPPE_CHECK (session.logic ().m_doing == game::Doing::driving (machine));
    MOPPE_CHECK_NEAR (
      position_value (session.subject_position ())[0], 80.f, 2.f);
    MOPPE_CHECK_NEAR (
      position_value (session.subject_position ())[2], 140.f, 2.f);
    MOPPE_CHECK_NEAR (
      direction_value (session.subject_heading ())[0], 1.f, .02f);
  }
}

MOPPE_TEST (map_teleport_moves_walker_pickup_helicopter_and_boat_cleanly) {
  // West half dry land (80 m), east half open 10 m deep lake (water at 50 m).
  test::RoadFixture fix (
    [] (float x, float) { return (x >= 160.0f ? 40.0f : 80.0f) * u::m; },
    320.0f * u::m,
    32,
    50.0f * u::m,
    100.0f * u::m);
  const game::WorldGround ground = fix.ground ();
  game::GameSession session (fix.params, fix.generated.surface ());

  // 1. Walker teleports to dry land and onto open water.
  session.set_mode (game::Doing::on_foot ());
  game::teleport_to (session, ground, plan_position (60.0f, 90.0f));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());
  MOPPE_CHECK_NEAR (
    position_value (session.walker ().position ())[0], 60.0f, 2.0f);
  MOPPE_CHECK_NEAR (
    position_value (session.walker ().position ())[1], 80.08f, 0.5f);

  game::teleport_to (session, ground, plan_position (240.0f, 90.0f));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());
  MOPPE_CHECK_NEAR (
    position_value (session.walker ().position ())[1], 50.0f, 0.5f);

  // 2. Pickup truck teleports across land intact; clicking water steps out.
  session.set_mode (game::Doing::driving (game::Machine::pickup));
  game::teleport_to (session, ground, plan_position (80.0f, 140.0f));
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::pickup));
  MOPPE_CHECK_NEAR (
    position_value (session.pickup ().position ())[0], 80.0f, 4.0f);
  MOPPE_CHECK_NEAR (
    position_value (session.pickup ().position ())[2], 140.0f, 4.0f);
  game::teleport_to (session, ground, plan_position (240.0f, 140.0f));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());

  // 3. Helicopter teleports over water hovering safely with rotor spun up.
  session.set_mode (game::Doing::driving (game::Machine::helicopter));
  game::teleport_to (session, ground, plan_position (240.0f, 200.0f));
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::helicopter));
  MOPPE_CHECK (position_value (session.helicopter ().position ())[1] > 65.0f);
  MOPPE_CHECK (session.helicopter ().rotor () > 0.9f * proportion[one]);

  // 4. Boat teleports across lake afloat, and steps out on foot onto dry land.
  session.set_mode (game::Doing::driving (game::Machine::boat));
  game::teleport_to (session, ground, plan_position (250.0f, 220.0f));
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::boat));
  MOPPE_CHECK_NEAR (
    position_value (session.boat ().position ())[0], 250.0f, 2.0f);
  game::teleport_to (session, ground, plan_position (50.0f, 220.0f));
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());

  // Rescue helpers reject zero mass and non-finite inputs cleanly.
  game::Trouble bad_trouble;
  MOPPE_CHECK (!game::strain (bad_trouble,
                              position (Vec3 ()),
                              1.0f * control_signal[one],
                              std::numeric_limits<float>::quiet_NaN () * u::s));
  MOPPE_CHECK (std::isfinite (seconds_value (bad_trouble.strain)));

  game::MachineBody zero_mass;
  zero_mass.mass = 0.0f * u::kg;
  const game::HaulForce hf =
    game::haul_force (game::Haul {},
                      zero_mass,
                      position (Vec3 (3.0f, 0.0f, 0.0f)),
                      velocity (Vec3 ()));
  MOPPE_CHECK_NEAR (newtons_value (hf.pull.magnitude ()), 0.0f, 0.0f);

  game::Sling sling;
  sling.hooked = true;
  const force_t bad_pull =
    game::sling_pull (sling,
                      position (Vec3 (0.0f, 20.0f, 0.0f)),
                      position (Vec3 (0.0f, 0.0f, 0.0f)),
                      std::numeric_limits<float>::quiet_NaN () * u::s);
  MOPPE_CHECK_NEAR (newtons_value (bad_pull.magnitude ()), 0.0f, 0.0f);
  MOPPE_CHECK (std::isfinite (meters_value (sling.stretch)));
  MOPPE_CHECK (std::isfinite (meters_value (sling.payout)));

  // WayBack ignores NaN/negative ticks and finishes cleanly on finite ticks.
  game::WayBack wb;
  game::FrameCameraReading from_cam;
  from_cam.position = position (Vec3 (50.0f, 15.0f, 50.0f));
  from_cam.forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  from_cam.field_of_view = 60.0f * u::deg;
  wb.start (from_cam,
            position (Vec3 (50.0f, 10.0f, 50.0f)),
            position (Vec3 (80.0f, 10.0f, 80.0f)),
            game::RoadsidePlace {},
            ground);
  MOPPE_CHECK (wb.active ());
  MOPPE_CHECK (!wb.tick (std::numeric_limits<float>::quiet_NaN () * u::s));
  MOPPE_CHECK (!wb.tick (-1.0f * u::s));
  MOPPE_CHECK (wb.active ());
  MOPPE_CHECK (std::isfinite (wb.motion_blur ().numerical_value_in (one)));
  MOPPE_CHECK (wb.tick (20.0f * u::s));
  MOPPE_CHECK (!wb.active ());
}
