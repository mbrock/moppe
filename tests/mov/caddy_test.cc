#include <moppe/game/caddy_model.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/pickup_model.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/trunk_field.hh>

#include <tests/test.hh>

#include <cmath>
#include <functional>

using namespace moppe;

namespace {
  // A 256 m square of terrain at one-metre spacing.
  map::SurfaceGeometry
  caddy_test_ground (const std::function<float (float, float)>& height) {
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      256, 256, spatial_extent_in_metres (Vec3 (256, 0, 256))));
    for (std::size_t z = 0; z < surface.domain ().height (); ++z)
      for (std::size_t x = 0; x < surface.domain ().width (); ++x)
        spatial::get<terrain::surface_elevation> (
          surface[terrain::TerrainIndex { x, z }]) =
          terrain::surface_elevation_point (
            height (static_cast<float> (x), static_cast<float> (z)) *
            mp_units::si::metre);
    map::rebuild_geometry (surface);
    return surface;
  }

  void caddy_test_run (mov::Car& caddy, float seconds) {
    for (int i = 0; i < static_cast<int> (seconds * 120.0f); ++i)
      caddy.update (moppe::seconds (1.0f / 120.0f), -100.0f * u::m);
  }
}

MOPPE_TEST (the_caddy_model_stands_where_the_physics_has_its_wheels) {
  MOPPE_CHECK_NEAR (game::caddy_model::wheel_fl[0],
                    meters_value (mov::caddy_rig.front_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::caddy_model::wheel_fl[1], 0.0f, 1e-4f);
  MOPPE_CHECK_NEAR (
    game::caddy_model::wheel_fl[2], meters_value (mov::caddy_rig.axle), 1e-4f);
  MOPPE_CHECK_NEAR (game::caddy_model::wheel_rr[0],
                    -meters_value (mov::caddy_rig.rear_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (
    game::caddy_model::wheel_rr[2], -meters_value (mov::caddy_rig.axle), 1e-4f);
  for (int i = 0; i < 3; ++i)
    MOPPE_CHECK_NEAR (game::caddy_model::seat_driver[i],
                      displacement_value (mov::caddy_rig.seat)[i],
                      1e-4f);
  MOPPE_CHECK_NEAR (game::caddy_model::seat_passenger[0],
                    displacement_value (mov::caddy_rig.passenger_seat ())[0],
                    1e-4f);
}

MOPPE_TEST (a_parked_caddy_settles_on_its_springs_and_stays) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car caddy (ground, mov::caddy_rig);
  caddy.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  caddy_test_run (caddy, 4.0f);
  MOPPE_CHECK (caddy.asleep ());
  MOPPE_CHECK (caddy.grounded ());
  // The axles stand a wheel's radius off the ground.
  MOPPE_CHECK_NEAR (position_value (caddy.position ())[1],
                    10.0f + meters_value (mov::caddy_rig.wheel_radius),
                    0.03f);
  MOPPE_CHECK (direction_value (caddy.up ())[1] > 0.999f);
  for (int wheel = 0; wheel < mov::Car::wheel_count; ++wheel)
    MOPPE_CHECK_NEAR (meters_value (caddy.wheel_drop (wheel)), 0.0f, 0.03f);
  MOPPE_CHECK_NEAR (position_value (caddy.position ())[0], 100.0f, 0.05f);
  MOPPE_CHECK_NEAR (position_value (caddy.position ())[2], 100.0f, 0.05f);
}

MOPPE_TEST (a_parked_caddy_holds_on_a_hillside) {
  const map::SurfaceGeometry hill =
    caddy_test_ground ([] (float, float z) { return 10.0f + 0.25f * z; });
  mov::Car caddy (hill, mov::caddy_rig);
  caddy.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  caddy_test_run (caddy, 6.0f);
  MOPPE_CHECK_NEAR (position_value (caddy.position ())[2], 100.0f, 0.6f);
  // Nose up the slope.
  MOPPE_CHECK (direction_value (caddy.forward ())[1] > 0.15f);
}

MOPPE_TEST (the_caddy_drives_steers_and_stops) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car caddy (ground, mov::caddy_rig);
  caddy.place (position (Vec3 (60, 0, 60)), unit_direction (Vec3 (0, 0, 1)));
  caddy.set_parked (false);
  caddy.set_drive (1.0f * control_signal[one]);
  caddy_test_run (caddy, 4.0f);
  // Seventy horsepower: a car's pull, nothing like a sports car's.
  const float speed = length (velocity_value (caddy.velocity ()));
  MOPPE_CHECK (position_value (caddy.position ())[2] > 75.0f);
  MOPPE_CHECK (speed > 9.0f && speed < 20.0f);
  MOPPE_CHECK_NEAR (position_value (caddy.position ())[0], 60.0f, 0.5f);
  MOPPE_CHECK (direction_value (caddy.up ())[1] > 0.98f);

  // Turning right brings the nose round toward -x (x is the driver's
  // left), without rolling over.
  caddy.set_drive (0.3f * control_signal[one]);
  caddy.set_turn (1.0f * control_signal[one]);
  caddy_test_run (caddy, 2.0f);
  MOPPE_CHECK (radians_value (caddy.steer ()) > 0.05f);
  MOPPE_CHECK (direction_value (caddy.forward ())[0] < -0.3f);
  MOPPE_CHECK (direction_value (caddy.up ())[1] > 0.9f);

  caddy.set_turn (0.0f * control_signal[one]);
  caddy.set_drive (0.0f * control_signal[one]);
  caddy.set_brake (true);
  caddy_test_run (caddy, 4.0f);
  MOPPE_CHECK (length (velocity_value (caddy.velocity ())) < 0.3f);

  // And it backs up.
  caddy.set_brake (false);
  caddy.set_drive (-1.0f * control_signal[one]);
  const Vec3 from = position_value (caddy.position ());
  const Vec3 facing = direction_value (caddy.forward ());
  caddy_test_run (caddy, 2.0f);
  MOPPE_CHECK (dot (position_value (caddy.position ()) - from, facing) < -3.0f);
}

MOPPE_TEST (the_caddy_crosses_rough_ground_upright) {
  const map::SurfaceGeometry rough = caddy_test_ground ([] (float x, float z) {
    return 10.0f + 0.5f * std::sin (x * 0.35f) * std::cos (z * 0.27f) +
           0.04f * z;
  });
  mov::Car caddy (rough, mov::caddy_rig);
  caddy.place (position (Vec3 (80, 0, 40)), unit_direction (Vec3 (0, 0, 1)));
  caddy.set_parked (false);
  caddy.set_drive (0.7f * control_signal[one]);
  float lowest_up = 1.0f;
  for (int i = 0; i < 120 * 8; ++i) {
    caddy.update (moppe::seconds (1.0f / 120.0f), -100.0f * u::m);
    lowest_up = std::min (
      lowest_up, static_cast<float> (direction_value (caddy.up ())[1]));
    MOPPE_CHECK (std::isfinite (
      static_cast<float> (position_value (caddy.position ())[1])));
  }
  MOPPE_CHECK (lowest_up > 0.6f);
  MOPPE_CHECK (position_value (caddy.position ())[2] > 90.0f);
}

MOPPE_TEST (a_tree_stops_the_caddy) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::TrunkField trees;
  trees.set_trunks ({ { .root = position (Vec3 (100, 10, 130)),
                        .axis = unit_direction (Vec3 (0, 1, 0)),
                        .height = 12.0f * u::m,
                        .radius = 0.3f * u::m } },
                    plan_extent (0.0f * u::m, 0.0f * u::m));
  trees.focus (position (Vec3 (100, 10, 110)));
  mov::Car caddy (ground, mov::caddy_rig);
  caddy.set_trunks (&trees);
  caddy.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  caddy.set_parked (false);
  caddy.set_drive (0.5f * control_signal[one]);
  caddy_test_run (caddy, 6.0f);
  // Its bumper is two metres ahead of its origin; the trunk stands at
  // 130.
  MOPPE_CHECK (position_value (caddy.position ())[2] < 128.3f);
  MOPPE_CHECK (position_value (caddy.position ())[2] > 120.0f);
  MOPPE_CHECK (direction_value (caddy.up ())[1] > 0.9f);
}

MOPPE_TEST (a_caddy_on_its_back_is_set_on_its_wheels_again) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car caddy (ground, mov::caddy_rig);
  caddy.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  // Turned half round about its length, and lifted clear.
  mov::Car::State upset = caddy.state ();
  const Vec3 centre = upset.chassis.position + Vec3 (0, 1.5f, 0);
  const std::array<float, 4> rolled { 0.0f, 0.0f, 1.0f, 0.0f };
  for (mov::RigidBodyState& wheel : upset.wheels) {
    const Vec3 arm = wheel.position - upset.chassis.position;
    wheel.position = centre + Vec3 (-arm[0], -arm[1], arm[2]);
    wheel.rotation = rolled;
  }
  upset.chassis.position = centre;
  upset.chassis.rotation = rolled;
  caddy.restore (upset);
  MOPPE_CHECK (direction_value (caddy.up ())[1] < -0.9f);
  caddy_test_run (caddy, 8.0f);
  MOPPE_CHECK (direction_value (caddy.up ())[1] > 0.95f);
  MOPPE_CHECK_NEAR (position_value (caddy.position ())[1],
                    10.0f + meters_value (mov::caddy_rig.wheel_radius),
                    0.05f);
}

MOPPE_TEST (a_restored_caddy_stands_as_it_did) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car caddy (ground, mov::caddy_rig);
  caddy.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (1, 0, 1)));
  caddy.set_parked (false);
  caddy.set_drive (1.0f * control_signal[one]);
  caddy_test_run (caddy, 2.0f);
  const mov::Car::State kept = caddy.state ();
  caddy_test_run (caddy, 1.0f);
  caddy.restore (kept);
  // The pose comes back through the body's centre of mass, so to
  // rounding rather than to the bit.
  const mov::RigidBodyState back = caddy.state ().chassis;
  MOPPE_CHECK (length (back.position - kept.chassis.position) < 1e-3f);
  for (int i = 0; i < 4; ++i)
    MOPPE_CHECK_NEAR (back.rotation[i], kept.chassis.rotation[i], 1e-4f);
  MOPPE_CHECK_NEAR (length (velocity_value (caddy.velocity ())),
                    length (kept.chassis.linear_velocity),
                    0.02f);
}

MOPPE_TEST (the_caddy_is_pulled_by_its_front_wheels) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car caddy (ground, mov::caddy_rig);
  caddy.place (position (Vec3 (60, 0, 60)), unit_direction (Vec3 (0, 0, 1)));
  caddy.set_parked (false);
  caddy.set_drive (1.0f * control_signal[one]);
  caddy_test_run (caddy, 1.5f);
  // The front pair carries more than the rear, over the engine, and the
  // nose squats less than the tail as it pulls away.
  const mov::Car::State s = caddy.state ();
  MOPPE_CHECK (s.load[0] + s.load[1] > s.load[2] + s.load[3]);
  MOPPE_CHECK (s.touching[0] && s.touching[1]);
  MOPPE_CHECK (caddy.throttle () > 0.9f * control_signal[one]);
}

MOPPE_TEST (the_caddy_runs_on_toward_its_top_speed) {
  // A long straight, four metres a sample.
  map::SurfaceGeometry road (terrain::TerrainDomain (
    512, 64, spatial_extent_in_metres (Vec3 (2048, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (road),
    terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (road);
  mov::Car caddy (road, mov::caddy_rig);
  caddy.place (position (Vec3 (30, 0, 128)), unit_direction (Vec3 (1, 0, 0)));
  caddy.set_parked (false);
  caddy.set_drive (1.0f * control_signal[one]);
  caddy_test_run (caddy, 35.0f);
  const float kmh = length (velocity_value (caddy.velocity ())) * 3.6f;
  MOPPE_CHECK (kmh > 110.0f && kmh < 150.0f);
  MOPPE_CHECK (direction_value (caddy.up ())[1] > 0.98f);
}

MOPPE_TEST (the_pickup_model_stands_where_the_physics_has_its_wheels) {
  MOPPE_CHECK_NEAR (game::pickup_model::wheel_fl[0],
                    meters_value (mov::pickup_rig.front_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::pickup_model::wheel_fl[1], 0.0f, 1e-4f);
  MOPPE_CHECK_NEAR (game::pickup_model::wheel_fl[2],
                    meters_value (mov::pickup_rig.axle),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::pickup_model::wheel_rr[0],
                    -meters_value (mov::pickup_rig.rear_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::pickup_model::wheel_rr[2],
                    -meters_value (mov::pickup_rig.axle),
                    1e-4f);
  for (int i = 0; i < 3; ++i)
    MOPPE_CHECK_NEAR (game::pickup_model::seat_driver[i],
                      displacement_value (mov::pickup_rig.seat)[i],
                      1e-4f);
  MOPPE_CHECK_NEAR (game::pickup_model::seat_passenger[0],
                    displacement_value (mov::pickup_rig.passenger_seat ())[0],
                    1e-4f);
}

MOPPE_TEST (the_pickup_settles_drives_in_4wd_and_steers) {
  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car pickup (ground, mov::pickup_rig);
  pickup.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  caddy_test_run (pickup, 4.0f);
  MOPPE_CHECK (pickup.asleep ());
  MOPPE_CHECK (pickup.grounded ());
  MOPPE_CHECK_NEAR (position_value (pickup.position ())[1],
                    10.0f + meters_value (mov::pickup_rig.wheel_radius),
                    0.06f);

  pickup.set_parked (false);
  pickup.set_drive (1.0f * control_signal[one]);
  caddy_test_run (pickup, 2.5f);
  const float speed = length (velocity_value (pickup.velocity ()));
  MOPPE_CHECK (speed > 10.0f);
  MOPPE_CHECK (direction_value (pickup.up ())[1] > 0.98f);

  pickup.set_turn (0.7f * control_signal[one]);
  caddy_test_run (pickup, 1.5f);
  MOPPE_CHECK (direction_value (pickup.forward ())[0] < -0.25f);
}

MOPPE_TEST (the_harvester_model_matches_physics_and_crane_articulates) {
  MOPPE_CHECK_NEAR (game::harvester_model::wheel_fl[0],
                    meters_value (mov::harvester_rig.front_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::harvester_model::wheel_fl[1], 0.0f, 1e-4f);
  MOPPE_CHECK_NEAR (game::harvester_model::wheel_fl[2],
                    meters_value (mov::harvester_rig.axle),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::harvester_model::wheel_rr[0],
                    -meters_value (mov::harvester_rig.rear_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::harvester_model::wheel_rr[2],
                    -meters_value (mov::harvester_rig.axle),
                    1e-4f);
  for (int i = 0; i < 3; ++i)
    MOPPE_CHECK_NEAR (game::harvester_model::seat_driver[i],
                      displacement_value (mov::harvester_rig.seat)[i],
                      1e-4f);

  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car harvester (ground, mov::harvester_rig);
  harvester.place (position (Vec3 (100, 0, 100)),
                   unit_direction (Vec3 (0, 0, 1)));
  caddy_test_run (harvester, 4.0f);
  MOPPE_CHECK (harvester.asleep ());
  MOPPE_CHECK (harvester.grounded ());
  MOPPE_CHECK_NEAR (position_value (harvester.position ())[1],
                    10.0f + meters_value (mov::harvester_rig.wheel_radius),
                    0.08f);

  harvester.set_parked (false);
  harvester.set_drive (1.0f * control_signal[one]);
  caddy_test_run (harvester, 2.5f);
  const float speed = length (velocity_value (harvester.velocity ()));
  MOPPE_CHECK (speed > 6.5f);
  MOPPE_CHECK (direction_value (harvester.up ())[1] > 0.98f);

  // Articulating the forestry crane slews and lowers the saw head cleanly.
  const game::CarPose pose {
    .position = position (Vec3 (0.0f, 0.62f, 0.0f)),
    .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
    .up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
  };
  const position_t raised =
    game::harvester_head_position (pose, game::HarvesterEquip {});
  const game::HarvesterEquip cutting {
    .crane_yaw = 0.5f * u::rad,
    .boom_pitch = -0.20f * u::rad,
    .stick_pitch = -0.25f * u::rad,
    .cutting = true,
  };
  const position_t lowered = game::harvester_head_position (pose, cutting);
  MOPPE_CHECK (position_value (lowered)[1] < position_value (raised)[1] - 0.5f);
  MOPPE_CHECK (position_value (lowered)[0] < -1.0f);
}

MOPPE_TEST (the_rally_car_matches_model_and_accelerates_in_awd) {
  MOPPE_CHECK_NEAR (game::rally_car_model::wheel_fl[0],
                    meters_value (mov::rally_car_rig.front_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::rally_car_model::wheel_fl[1], 0.0f, 1e-4f);
  MOPPE_CHECK_NEAR (game::rally_car_model::wheel_fl[2],
                    meters_value (mov::rally_car_rig.axle),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::rally_car_model::wheel_rr[0],
                    -meters_value (mov::rally_car_rig.rear_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::rally_car_model::wheel_rr[2],
                    -meters_value (mov::rally_car_rig.axle),
                    1e-4f);
  for (int i = 0; i < 3; ++i)
    MOPPE_CHECK_NEAR (game::rally_car_model::seat_driver[i],
                      displacement_value (mov::rally_car_rig.seat)[i],
                      1e-4f);
  MOPPE_CHECK_NEAR (
    game::rally_car_model::seat_passenger[0],
    displacement_value (mov::rally_car_rig.passenger_seat ())[0],
    1e-4f);

  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car rally (ground, mov::rally_car_rig);
  rally.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  caddy_test_run (rally, 4.0f);
  MOPPE_CHECK (rally.asleep ());
  MOPPE_CHECK (rally.grounded ());
  MOPPE_CHECK_NEAR (position_value (rally.position ())[1],
                    10.0f + meters_value (mov::rally_car_rig.wheel_radius),
                    0.06f);

  rally.set_parked (false);
  rally.set_drive (1.0f * control_signal[one]);
  caddy_test_run (rally, 2.5f);
  const float speed = length (velocity_value (rally.velocity ()));
  MOPPE_CHECK (speed > 18.0f);
  MOPPE_CHECK (direction_value (rally.up ())[1] > 0.98f);

  rally.set_turn (0.7f * control_signal[one]);
  caddy_test_run (rally, 1.2f);
  MOPPE_CHECK (direction_value (rally.forward ())[0] < -0.35f);
}

MOPPE_TEST (the_police_car_matches_its_model_and_drives_level) {
  namespace m = game::police_car_model;
  const mov::CarRig& rig = mov::police_car_rig;
  MOPPE_CHECK_NEAR (m::wheel_fl[0], meters_value (rig.front_track), 1e-4f);
  MOPPE_CHECK_NEAR (m::wheel_fl[2], meters_value (rig.axle), 1e-4f);
  MOPPE_CHECK_NEAR (m::wheel_rr[0], -meters_value (rig.rear_track), 1e-4f);
  MOPPE_CHECK_NEAR (m::wheel_rr[2], -meters_value (rig.axle), 1e-4f);
  for (int i = 0; i < 3; ++i)
    MOPPE_CHECK_NEAR (m::seat_driver[i],
                      displacement_value (rig.seat)[i],
                      1e-4f);
  MOPPE_CHECK_NEAR (m::seat_passenger[0],
                    displacement_value (rig.passenger_seat ())[0],
                    1e-4f);

  const map::SurfaceGeometry ground =
    caddy_test_ground ([] (float, float) { return 10.0f; });
  mov::Car car (ground, rig);
  car.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  caddy_test_run (car, 4.0f);
  MOPPE_CHECK (car.asleep ());
  MOPPE_CHECK_NEAR (position_value (car.position ())[1],
                    10.0f + meters_value (rig.wheel_radius),
                    0.06f);

  car.set_parked (false);
  car.set_drive (1.0f * control_signal[one]);
  caddy_test_run (car, 2.5f);
  MOPPE_CHECK (length (velocity_value (car.velocity ())) > 16.0f);
  MOPPE_CHECK (direction_value (car.up ())[1] > 0.98f);
  car.set_turn (0.7f * control_signal[one]);
  caddy_test_run (car, 1.2f);
  MOPPE_CHECK (direction_value (car.forward ())[0] < -0.35f);
}

MOPPE_TEST (trunk_field_removes_felled_tree_collider_cleanly) {
  mov::TrunkField field;
  const mov::Trunk pine {
    .root = position (Vec3 (40.0f, 0.0f, 40.0f)),
    .axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
    .height = 18.0f * u::m,
    .radius = 0.30f * u::m,
    .clear = 6.0f * u::m,
    .tree_index = 0u,
    .species = 2u,
  };
  const mov::Trunk birch {
    .root = position (Vec3 (52.0f, 0.0f, 40.0f)),
    .axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
    .height = 14.0f * u::m,
    .radius = 0.24f * u::m,
    .clear = 5.0f * u::m,
    .tree_index = 1u,
    .species = 1u,
  };
  field.set_trunks ({ pine, birch }, plan_extent (0.0f * u::m, 0.0f * u::m));
  field.focus (pine.root);

  // Before felling: colliding with the pine pushes us out.
  const mov::TrunkContact before =
    field.collide (position (Vec3 (40.1f, 0.5f, 40.0f)),
                   position (Vec3 (40.1f, 1.8f, 40.0f)),
                   0.45f * u::m);
  MOPPE_CHECK (before.hit);

  // Fell the pine; its collider vanishes immediately while the birch stays.
  MOPPE_CHECK (field.remove_tree (0u));
  MOPPE_CHECK (!field.remove_tree (0u));
  const mov::TrunkContact after =
    field.collide (position (Vec3 (40.1f, 0.5f, 40.0f)),
                   position (Vec3 (40.1f, 1.8f, 40.0f)),
                   0.45f * u::m);
  MOPPE_CHECK (!after.hit);
  const mov::TrunkContact neighbor =
    field.collide (position (Vec3 (52.1f, 0.5f, 40.0f)),
                   position (Vec3 (52.1f, 1.8f, 40.0f)),
                   0.45f * u::m);
  MOPPE_CHECK (neighbor.hit);
}
