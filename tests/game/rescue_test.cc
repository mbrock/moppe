#include <moppe/game/affordances.hh>
#include <moppe/game/air_mail.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/rescue.hh>
#include <moppe/game/step_out.hh>
#include <moppe/game/way_back.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/world_recipe.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {
  using namespace moppe;

  game::MachineBody jeep_at (const Vec3& position, const Vec3& velocity) {
    game::MachineBody body;
    body.machine = game::Machine::jeep;
    body.position = moppe::position (position);
    body.velocity = moppe::velocity (velocity);
    body.mass = 1120.0f * u::kg;
    return body;
  }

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

MOPPE_TEST (machines_that_meet_are_knocked_apart_by_their_masses) {
  using namespace moppe;

  // Two jeeps overlapping head on, closing at 4 m/s.
  const std::vector<game::MachineBody> bodies {
    jeep_at (Vec3 (0, 0, 0), Vec3 (0, 0, 2)),
    jeep_at (Vec3 (0, 0, 3.5f), Vec3 (0, 0, -2)),
  };
  const std::vector<game::Bump> bumps = game::find_bumps (bodies);
  MOPPE_CHECK (bumps.size () == 1);
  const game::Bump& bump = bumps[0];
  MOPPE_CHECK_NEAR (speed_value (bump.speed), 4.0f, 1e-4f);
  // The first is sent back, and more than enough to stop it: they part.
  MOPPE_CHECK (impulse_value (bump.impulse)[2] < -2.0f * 1120.0f);
  MOPPE_CHECK (std::abs (impulse_value (bump.impulse)[0]) < 1e-3f);

  // Apart, or neither of them ours, nothing.
  const std::vector<game::MachineBody> apart {
    jeep_at (Vec3 (0, 0, 0), Vec3 (0, 0, 2)),
    jeep_at (Vec3 (0, 0, 6.0f), Vec3 (0, 0, -2)),
  };
  MOPPE_CHECK (game::find_bumps (apart).empty ());
  std::vector<game::MachineBody> strangers = bodies;
  strangers[0].ours = strangers[1].ours = false;
  MOPPE_CHECK (game::find_bumps (strangers).empty ());

  // A light bike meeting a heavy tractor: each takes the same blow, so
  // it is the bike whose speed changes.
  game::MachineBody bike = jeep_at (Vec3 (0, 0, 0), Vec3 (3, 0, 0));
  bike.machine = game::Machine::bike;
  position_value (bike.position)[1] = 0.6f;
  bike.mass = 150.0f * u::kg;
  game::MachineBody tractor = jeep_at (Vec3 (1.3f, 0, 0), Vec3 ());
  tractor.machine = game::Machine::tractor;
  position_value (tractor.position)[1] = -0.2f;
  tractor.mass = 1840.0f * u::kg;
  const std::vector<game::MachineBody> pair { bike, tractor };
  const std::vector<game::Bump> knock = game::find_bumps (pair);
  MOPPE_CHECK (knock.size () == 1);
  const float bike_change =
    impulse_value (knock[0].impulse)[0] / bike.mass.numerical_value_in (u::kg);
  const float tractor_change = -impulse_value (knock[0].impulse)[0] /
                               tractor.mass.numerical_value_in (u::kg);
  MOPPE_CHECK (bike_change < -3.0f);
  MOPPE_CHECK (tractor_change > 0.0f && tractor_change < 0.5f);

  // Large craft whose noses meet past 10 m centre-to-centre still bump,
  // while a machine with NaN state bumps nothing.
  game::MachineBody shuttle_a = jeep_at (Vec3 (0, 0, 0), Vec3 (0, 0, 2));
  shuttle_a.machine = game::Machine::nasa_shuttle;
  game::MachineBody shuttle_b = jeep_at (Vec3 (0, 0, 14.0f), Vec3 (0, 0, -2));
  shuttle_b.machine = game::Machine::nasa_shuttle;
  shuttle_b.forward = unit_direction (Vec3 (0, 0, -1));
  MOPPE_CHECK (game::find_bumps (std::array { shuttle_a, shuttle_b }).size () ==
               1u);

  game::MachineBody broken = jeep_at (Vec3 (0, 0, 0), Vec3 (0, 0, 0));
  position_value (broken.position)[0] =
    std::numeric_limits<float>::quiet_NaN ();
  MOPPE_CHECK (game::find_bumps (std::array { broken, bike }).empty ());
}

MOPPE_TEST (a_two_millimetre_bumper_overlap_survives_a_lap) {
  using namespace moppe;
  const std::array nose { game::Bumper { displacement (Vec3 (0, 0, .001f)),
                                         1.f * u::m } };
  for (meters_t z : { 0.f * u::m, -80000.f * u::m, 80000.f * u::m }) {
    game::MachineBody a, b;
    a.position = at_height (plan_position (0.f * u::m, z), 0.f * u::m);
    b.position =
      at_height (plan_position (0.f * u::m, z + 2.f * u::m), 0.f * u::m);
    b.forward = unit_direction (Vec3 (0, 0, -1));
    a.bumpers = b.bumpers = nose;
    const auto bumps = game::find_bumps (std::array { a, b });
    MOPPE_CHECK (bumps.size () == 1);
    // 2 mm at 4/s, shared by two 1 kg bodies.
    MOPPE_CHECK_NEAR (impulse_value (bumps.front ().impulse)[2], -.004f, 1e-6f);
  }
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
  const std::vector<game::Affordance> here =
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
  MOPPE_CHECK_NEAR (ski.mass ().numerical_value_in (u::kg), 205.0f, 1e-3f);

  // Waded out beside it, F gets on, and the rider's weight with them.
  session.walker ().spawn (position (Vec3 (121.2f, -0.2f, 125.4f)),
                           unit_direction (Vec3 (0, 0, -1)));
  run ({}, 0.2f);
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::jet_ski);
  MOPPE_CHECK (!session.haul_within_reach ());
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
  const std::array rigs { jeep.collision_world () };
  const mov::MoverScene machines (nullptr, rigs);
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
  const auto top = probe (mov::MoverScene (&field, rigs), above);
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

namespace {
  struct WayBackFixture {
    game::WorldParams params;
    game::GeneratedWorld generated;
    mov::TrunkField trunks;
    meters_t relief = 200.0f * u::m;

    WayBackFixture (const std::function<meters_t (float, float)>& height,
                    meters_t map_span,
                    int resolution,
                    meters_t water_level,
                    meters_t land_relief,
                    terrain::RoadNetwork roads = {})
        : params (make_params (map_span, resolution, water_level)),
          generated (
            make_world (params, height, water_level, std::move (roads))),
          relief (land_relief) {}

    game::WorldGround ground () const {
      return {
        .world = params,
        .generated = generated,
        .trunks = trunks,
        .land_relief = relief,
      };
    }

  private:
    static game::WorldParams
    make_params (meters_t span, int resolution, meters_t water_level) {
      game::WorldParams p;
      p.resolution = resolution;
      p.map_size = spatial_extent_in_metres (
        Vec3 (meters_value (span), meters_value (span), meters_value (span)));
      p.water_level = water_level;
      return p;
    }

    static game::GeneratedWorld
    make_world (const game::WorldParams& p,
                const std::function<meters_t (float, float)>& height,
                meters_t water_level,
                terrain::RoadNetwork roads) {
      const terrain::WorldRecipe recipe =
        terrain::make_world_recipe (p.map_size,
                                    p.resolution,
                                    terrain::Seed { 91u },
                                    p.water_level,
                                    terrain::TerrainGenerationProfile::Smoke);
      const terrain::TerrainDomain domain (
        p.resolution, p.resolution, p.map_size);
      map::SurfaceGeometry surface (domain);
      auto& elev = spatial::get<terrain::surface_elevation> (surface);
      for (int row = 0; row < domain.height (); ++row)
        for (int col = 0; col < domain.width (); ++col) {
          const float x =
            static_cast<float> (col) * meters_value (domain.spacing_x ());
          const float z =
            static_cast<float> (row) * meters_value (domain.spacing_z ());
          elev[static_cast<std::size_t> (row * domain.width () + col)] =
            terrain::surface_elevation_point (height (x, z));
        }
      map::rebuild_geometry (surface);
      terrain::WaterSheets water (domain);
      std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                         terrain::surface_elevation_point (water_level));
      map::SurfaceReadings readings (domain);
      terrain::TrailNetwork trails { .domain = domain,
                                     .use = terrain::TrailUseMap (domain) };
      game::Hydrology hydro {
        terrain::FloodField { .surface = terrain::FloodSurface (domain) },
        terrain::LakeCensus {},
        terrain::DrainageGraph { .readings =
                                   terrain::DrainageReadings (domain) },
        terrain::RiverNetwork {}
      };
      return game::GeneratedWorld (p,
                                   recipe,
                                   std::move (surface),
                                   std::move (hydro),
                                   std::move (water),
                                   std::move (trails),
                                   std::move (readings),
                                   std::move (roads),
                                   game::ForestPlan {});
    }
  };
}

MOPPE_TEST (stopped_rider_steps_onto_the_verge_and_stays_there) {
  terrain::RoadNetwork roads;
  const auto h = terrain::surface_elevation_point (80.f * u::m);
  roads.roads.push_back (
    { .points = { plan_position (160.f, 100.f), plan_position (160.f, 220.f) },
      .heights = { h, h },
      .tier = terrain::WayTier::Highway });
  WayBackFixture fix ([] (float, float) { return 80.f * u::m; },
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
  const auto here = session.subject_position ();
  const auto verge = game::step_out_landing (session, bike, ground);
  MOPPE_CHECK (verge && x_of (*verge) < x_of (here) - 1.f * u::m);

  // A fast peer passes the door between now and the end of the step.
  auto passing = jeep_at (Vec3 (156.55f, 80.f, 150.f), Vec3 (0, 0, 20));
  passing.ours = false;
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
  MOPPE_CHECK (!game::step_out_safely (session, bike, ground));
  for (int i = 0; i < 30; ++i)
    game::advance_game_session (
      fix.params, surface, session, {}, seconds (1.f / 60));
  MOPPE_CHECK (verge && length (plan (session.subject_position () - *verge)) <
                          .1f * u::m);
  mov::attach_roads (surface, nullptr);
}

MOPPE_TEST (a_trapped_rider_retains_the_manual_bailout) {
  WayBackFixture fix ([] (float, float) { return 80.f * u::m; },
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
  WayBackFixture fix ([] (float, float) { return 12.0f * u::m; },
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
  MOPPE_CHECK (flight.cargo != plan (1).cargo);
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

MOPPE_TEST (beached_boat_rescues_to_open_water_and_avoids_companions) {
  // West half is dry land (80 m), east half is a 10 m deep bay (water at 50 m).
  WayBackFixture fix (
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
  WayBackFixture fix (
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
  WayBackFixture fix ([] (float, float) { return 80.0f * u::m; },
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
  WayBackFixture fix ([] (float, float) { return 40.f * u::m; },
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

MOPPE_TEST (map_teleport_moves_walker_pickup_helicopter_and_boat_cleanly) {
  // West half dry land (80 m), east half open 10 m deep lake (water at 50 m).
  WayBackFixture fix (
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
