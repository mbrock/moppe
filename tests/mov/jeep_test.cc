#include <moppe/game/jeep_model.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/mov/ground_patch.hh>
#include <moppe/mov/vehicle.hh>
#include <moppe/terrain/roads.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace moppe;

namespace {
  // A 256 m square of terrain at one-metre spacing.
  map::SurfaceGeometry
  jeep_test_ground (const std::function<float (float, float)>& height) {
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

  void jeep_test_run (mov::Car& jeep, float seconds) {
    for (int i = 0; i < static_cast<int> (seconds * 120.0f); ++i)
      jeep.update (moppe::seconds (1.0f / 120.0f), -100.0f * u::m);
  }
}

MOPPE_TEST (the_jeep_model_stands_where_the_physics_has_its_wheels) {
  MOPPE_CHECK_NEAR (game::jeep_model::wheel_fl[0],
                    meters_value (mov::jeep_rig.front_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (game::jeep_model::wheel_fl[1], 0.0f, 1e-4f);
  MOPPE_CHECK_NEAR (
    game::jeep_model::wheel_fl[2], meters_value (mov::jeep_rig.axle), 1e-4f);
  MOPPE_CHECK_NEAR (game::jeep_model::wheel_rr[0],
                    -meters_value (mov::jeep_rig.front_track),
                    1e-4f);
  MOPPE_CHECK_NEAR (
    game::jeep_model::wheel_rr[2], -meters_value (mov::jeep_rig.axle), 1e-4f);
  for (int i = 0; i < 3; ++i)
    MOPPE_CHECK_NEAR (game::jeep_model::seat_driver[i],
                      displacement_value (mov::jeep_rig.seat)[i],
                      1e-4f);
  MOPPE_CHECK_NEAR (game::jeep_model::seat_passenger[0],
                    displacement_value (mov::jeep_rig.passenger_seat ())[0],
                    1e-4f);
}

MOPPE_TEST (a_parked_jeep_settles_on_its_springs_and_stays) {
  const map::SurfaceGeometry ground =
    jeep_test_ground ([] (float, float) { return 10.0f; });
  mov::Car jeep (ground, mov::jeep_rig);
  jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  jeep_test_run (jeep, 4.0f);
  MOPPE_CHECK (jeep.asleep ());
  MOPPE_CHECK (jeep.grounded ());
  // The axles stand a wheel's radius off the ground.
  MOPPE_CHECK_NEAR (position_value (jeep.position ())[1],
                    10.0f + meters_value (mov::jeep_rig.wheel_radius),
                    0.03f);
  MOPPE_CHECK (direction_value (jeep.up ())[1] > 0.999f);
  for (int wheel = 0; wheel < mov::Car::wheel_count; ++wheel)
    MOPPE_CHECK_NEAR (meters_value (jeep.wheel_drop (wheel)), 0.0f, 0.03f);
  MOPPE_CHECK_NEAR (position_value (jeep.position ())[0], 100.0f, 0.05f);
  MOPPE_CHECK_NEAR (position_value (jeep.position ())[2], 100.0f, 0.05f);
}

MOPPE_TEST (a_parked_jeep_holds_on_a_hillside) {
  const map::SurfaceGeometry hill =
    jeep_test_ground ([] (float, float z) { return 10.0f + 0.25f * z; });
  mov::Car jeep (hill, mov::jeep_rig);
  jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  jeep_test_run (jeep, 6.0f);
  MOPPE_CHECK_NEAR (position_value (jeep.position ())[2], 100.0f, 0.6f);
  // Nose up the slope.
  MOPPE_CHECK (direction_value (jeep.forward ())[1] > 0.15f);
}

MOPPE_TEST (the_jeep_drives_steers_and_stops) {
  const map::SurfaceGeometry ground =
    jeep_test_ground ([] (float, float) { return 10.0f; });
  mov::Car jeep (ground, mov::jeep_rig);
  jeep.place (position (Vec3 (60, 0, 60)), unit_direction (Vec3 (0, 0, 1)));
  jeep.set_parked (false);
  jeep.set_drive (1.0f * control_signal[one]);
  jeep_test_run (jeep, 4.0f);
  const float speed = length (velocity_value (jeep.velocity ()));
  MOPPE_CHECK (position_value (jeep.position ())[2] > 80.0f);
  MOPPE_CHECK (speed > 12.0f && speed < 40.0f);
  MOPPE_CHECK_NEAR (position_value (jeep.position ())[0], 60.0f, 0.5f);
  MOPPE_CHECK (direction_value (jeep.up ())[1] > 0.98f);

  // Turning right brings the nose round toward -x (x is the driver's
  // left), without rolling over.
  jeep.set_drive (0.3f * control_signal[one]);
  jeep.set_turn (1.0f * control_signal[one]);
  jeep_test_run (jeep, 2.0f);
  MOPPE_CHECK (radians_value (jeep.steer ()) > 0.05f);
  MOPPE_CHECK (direction_value (jeep.forward ())[0] < -0.3f);
  MOPPE_CHECK (direction_value (jeep.up ())[1] > 0.9f);

  jeep.set_turn (0.0f * control_signal[one]);
  jeep.set_drive (0.0f * control_signal[one]);
  jeep.set_brake (true);
  jeep_test_run (jeep, 4.0f);
  MOPPE_CHECK (length (velocity_value (jeep.velocity ())) < 0.3f);

  // And it backs up.
  jeep.set_brake (false);
  jeep.set_drive (-1.0f * control_signal[one]);
  const Vec3 from = position_value (jeep.position ());
  const Vec3 facing = direction_value (jeep.forward ());
  jeep_test_run (jeep, 2.0f);
  MOPPE_CHECK (dot (position_value (jeep.position ()) - from, facing) < -3.0f);
}

MOPPE_TEST (the_jeep_crosses_rough_ground_upright) {
  const map::SurfaceGeometry rough = jeep_test_ground ([] (float x, float z) {
    return 10.0f + 0.5f * std::sin (x * 0.35f) * std::cos (z * 0.27f) +
           0.04f * z;
  });
  mov::Car jeep (rough, mov::jeep_rig);
  jeep.place (position (Vec3 (80, 0, 40)), unit_direction (Vec3 (0, 0, 1)));
  jeep.set_parked (false);
  jeep.set_drive (0.7f * control_signal[one]);
  float lowest_up = 1.0f;
  for (int i = 0; i < 120 * 8; ++i) {
    jeep.update (moppe::seconds (1.0f / 120.0f), -100.0f * u::m);
    lowest_up = std::min (lowest_up,
                          static_cast<float> (direction_value (jeep.up ())[1]));
    MOPPE_CHECK (std::isfinite (
      static_cast<float> (position_value (jeep.position ())[1])));
  }
  MOPPE_CHECK (lowest_up > 0.6f);
  MOPPE_CHECK (position_value (jeep.position ())[2] > 90.0f);
}

MOPPE_TEST (a_jeep_lifts_a_wheel_over_a_one_sided_bump_and_lands) {
  // Approach at about 19 m/s. Only the left wheels climb the crest.
  const auto surface = jeep_test_ground ([] (auto x, auto z) {
    return 10.f + .55f * std::max (0.f, 1.f - std::abs (z - 110.f) * .5f) *
                    std::max (0.f, 1.f - std::abs (x - 101.f) * .8f);
  });
  mov::Car jeep (surface, mov::jeep_rig);
  jeep.place (position (Vec3 (100.5f, 0, 50)), unit_direction (Vec3 (0, 0, 1)));
  jeep.set_parked (false);
  jeep.set_drive (1.f * control_signal[one]);
  bool airborne = false;
  bool leaned = false;
  for (int step = 0; step < 120 * 8; ++step) {
    jeep.update (seconds (1.f / 120.f), -100.f * u::m);
    if (z_of (jeep.position ()) > 105.f * u::m)
      airborne |= !jeep.grounded ();
    leaned |= std::abs (direction_value (jeep.left ())[1]) > .25f;
    MOPPE_CHECK (direction_value (jeep.up ())[1] > .60f);
    if (z_of (jeep.position ()) > 162.f * u::m)
      break;
  }
  MOPPE_CHECK (leaned && airborne);
  MOPPE_CHECK (jeep.grounded ());
  MOPPE_CHECK (z_of (jeep.position ()) > 160.f * u::m);
  MOPPE_CHECK (direction_value (jeep.up ())[1] > .95f);
}

MOPPE_TEST (the_jeep_and_snowmobile_keep_driving_across_staggered_crests) {
  // Build speed on the flat, then weave through successive diagonal
  // bumps. A clean landing on the first one isn't enough.
  const auto field = jeep_test_ground ([] (auto x, auto z) {
    const auto rough = std::clamp ((z - 150.f) / 8.f, 0.f, 1.f);
    return 60.f + rough * (.65f * std::sin (.7f * (x + 128.f) + 7.f) *
                             std::cos (.6f * z) +
                           .35f * std::sin (.51f * z + 7.f));
  });
  for (const auto* rig : { &mov::jeep_rig, &mov::snowmobile_rig }) {
    mov::Car car (field, *rig);
    car.place (position (Vec3 (128.5f, 0, 110)),
               unit_direction (Vec3 (0, 0, 1)));
    car.set_parked (false);
    meters_t farthest {};
    constexpr seconds_t tick = 1.f / 120.f * u::s;
    for (int i = 0; i < 120 * 9 && farthest < 225.f * u::m; ++i) {
      car.set_drive ((farthest < 156.f * u::m ? 1.f : .45f) *
                     control_signal[one]);
      car.set_turn (.28f * std::sin (i * .013f) * control_signal[one]);
      car.update (tick, -100.f * u::m, 1.f * proportion[one]);
      farthest = std::max (farthest, meters_t (z_of (car.position ())));
      MOPPE_CHECK (direction_value (car.up ())[1] > .4f);
    }
    // Cross at least twenty metres of crests, even if the weave turns
    // the machine back across the field.
    MOPPE_CHECK (farthest > 170.f * u::m);
  }
}

MOPPE_TEST (a_tall_truck_still_turns_at_speed_without_tripping_over_its_tyres) {
  const auto surface = jeep_test_ground ([] (auto, auto) { return 10.f; });
  for (const auto* rig :
       { &mov::pickup_rig, &mov::fire_truck_rig, &mov::harvester_rig }) {
    mov::Car truck (surface, *rig);
    truck.place (position (Vec3 (100, 0, 50)), unit_direction (Vec3 (0, 0, 1)));
    truck.set_parked (false);
    truck.set_drive (1.f * control_signal[one]);
    for (int step = 0;
         step < 120 * 10 && z_of (truck.position ()) < 96.f * u::m;
         ++step)
      truck.update (seconds (1.f / 120.f), -100.f * u::m);
    MOPPE_CHECK (z_of (truck.velocity ()) > 10.f * u::m / u::s);
    truck.set_turn (1.f * control_signal[one]);
    bool turned = false;
    for (int step = 0; step < 120 * 5; ++step) {
      truck.update (seconds (1.f / 120.f), -100.f * u::m);
      MOPPE_CHECK (direction_value (truck.up ())[1] > .85f);
      turned |= direction_value (truck.forward ())[0] < -.70f;
    }
    MOPPE_CHECK (turned);
  }
}

MOPPE_TEST (a_free_flying_jeep_keeps_its_spin_until_contact) {
  const auto surface = jeep_test_ground ([] (auto, auto) { return 10.f; });
  mov::Car jeep (surface, mov::jeep_rig);
  jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  jeep.set_parked (false);
  auto jump = jeep.state ();
  const auto lift = Vec3 (0, 8, 0);
  const auto spin = Vec3 (0, 0, 3.5f);
  jump.chassis.position = jump.chassis.position + lift;
  jump.chassis.angular_velocity = spin;
  for (auto& wheel : jump.wheels) {
    wheel.position = wheel.position + lift;
    wheel.angular_velocity = spin;
    wheel.linear_velocity =
      cross (spin,
             wheel.position - jump.chassis.position -
               displacement_value (jeep.rig ().mass_centre));
  }
  jeep.restore (jump);
  jeep.update (seconds (1.f / 120.f), -100.f * u::m);
  MOPPE_CHECK (!jeep.grounded ());
  MOPPE_CHECK (jeep.state ().chassis.angular_velocity[2] > 3.f);
}

MOPPE_TEST (a_tree_stops_the_jeep) {
  const map::SurfaceGeometry ground =
    jeep_test_ground ([] (float, float) { return 10.0f; });
  mov::TrunkField trees;
  trees.set_trunks ({ { .root = position (Vec3 (100, 10, 130)),
                        .axis = unit_direction (Vec3 (0, 1, 0)),
                        .height = 12.0f * u::m,
                        .radius = 0.3f * u::m } },
                    plan_extent (0.0f * u::m, 0.0f * u::m));
  trees.focus (position (Vec3 (100, 10, 110)));
  mov::Car jeep (ground, mov::jeep_rig);
  jeep.set_trunks (&trees);
  jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  jeep.set_parked (false);
  jeep.set_drive (0.5f * control_signal[one]);
  jeep_test_run (jeep, 6.0f);
  // Its nose is two metres ahead of its origin; the trunk stands at 130.
  MOPPE_CHECK (position_value (jeep.position ())[2] < 128.5f);
  MOPPE_CHECK (position_value (jeep.position ())[2] > 120.0f);
  MOPPE_CHECK (direction_value (jeep.up ())[1] > 0.9f);
}

MOPPE_TEST (a_jeep_on_its_back_is_set_on_its_wheels_again) {
  const map::SurfaceGeometry ground =
    jeep_test_ground ([] (float, float) { return 10.0f; });
  mov::Car jeep (ground, mov::jeep_rig);
  jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
  // Turned half round about its length, and lifted clear.
  mov::Car::State upset = jeep.state ();
  const auto centre = upset.chassis.position + Vec3 (0, 1.5f, 0);
  const std::array<float, 4> rolled { 0.0f, 0.0f, 1.0f, 0.0f };
  for (mov::RigidBodyState& wheel : upset.wheels) {
    const Vec3 arm = wheel.position - upset.chassis.position;
    wheel.position = centre + Vec3 (-arm[0], -arm[1], arm[2]);
    wheel.rotation = rolled;
  }
  upset.chassis.position = centre;
  upset.chassis.rotation = rolled;
  jeep.restore (upset);
  MOPPE_CHECK (direction_value (jeep.up ())[1] < -0.9f);
  jeep.set_slung (true);
  jeep_test_run (jeep, 3.f);
  MOPPE_CHECK (direction_value (jeep.up ())[1] < -0.9f);
  jeep.set_slung (false);
  jeep_test_run (jeep, 2.f);
  MOPPE_CHECK (direction_value (jeep.up ())[1] > 0.95f);
  MOPPE_CHECK_NEAR (position_value (jeep.position ())[1],
                    10.0f + meters_value (mov::jeep_rig.wheel_radius),
                    0.05f);
}

MOPPE_TEST (a_restored_jeep_stands_as_it_did) {
  const map::SurfaceGeometry ground =
    jeep_test_ground ([] (float, float) { return 10.0f; });
  mov::Car jeep (ground, mov::jeep_rig);
  jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (1, 0, 1)));
  jeep.set_parked (false);
  jeep.set_drive (1.0f * control_signal[one]);
  jeep_test_run (jeep, 2.0f);
  const mov::Car::State kept = jeep.state ();
  jeep_test_run (jeep, 1.0f);
  jeep.restore (kept);
  // The pose comes back through the body's centre of mass, so to
  // rounding rather than to the bit.
  const mov::RigidBodyState back = jeep.state ().chassis;
  MOPPE_CHECK (length (back.position - kept.chassis.position) < 1e-3f);
  for (int i = 0; i < 4; ++i)
    MOPPE_CHECK_NEAR (back.rotation[i], kept.chassis.rotation[i], 1e-4f);
  MOPPE_CHECK_NEAR (length (velocity_value (jeep.velocity ())),
                    length (kept.chassis.linear_velocity),
                    0.02f);
}

// A bridge's deck carries a jeep over the river and its railings keep it
// there: steered hard into the side half way over, the jeep meets the
// railing rather than dropping off the edge into the river below.
MOPPE_TEST (the_bridge_railing_keeps_a_jeep_on_the_deck) {
  map::SurfaceGeometry valley (terrain::TerrainDomain (
    128, 128, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  for (std::size_t z = 0; z < 128; ++z)
    for (std::size_t x = 0; x < 128; ++x) {
      const float m = 2.5f * static_cast<float> (z);
      spatial::get<terrain::surface_elevation> (
        valley[terrain::TerrainIndex { x, z }]) =
        terrain::surface_elevation_point (
          (m > 150.0f && m < 210.0f ? 4.0f : 10.0f) * mp_units::si::metre);
    }
  map::rebuild_geometry (valley);
  terrain::RoadNetwork network;
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (float z = 40.0f; z <= 300.0f; z += 4.0f) {
    road.points.push_back (plan_position (160.0f, z));
    road.heights.push_back (terrain::surface_elevation_point (10.0f * u::m));
    if (z <= 140.0f)
      road.bridges = { { static_cast<std::uint32_t> (road.points.size () - 1),
                         0 } };
    if (z <= 220.0f)
      road.bridges.front ().last =
        static_cast<std::uint32_t> (road.points.size () - 1);
  }
  network.roads = { road };
  const terrain::RoadSurface roads (network,
                                    plan_extent (320.0f * u::m, 320.0f * u::m));
  mov::attach_roads (valley, &roads);
  mov::Car jeep (valley, mov::jeep_rig);
  jeep.place (position (Vec3 (160, 0, 120)), unit_direction (Vec3 (0, 0, 1)));
  jeep.set_parked (false);
  jeep.set_drive (0.6f * control_signal[one]);
  float lowest = 100.0f, widest = 0.0f;
  for (int i = 0; i < 120 * 10; ++i) {
    if (position_value (jeep.position ())[2] > 165.0f)
      jeep.set_turn (1.0f * control_signal[one]);
    jeep.update (moppe::seconds (1.0f / 120.0f), -100.0f * u::m);
    if (position_value (jeep.position ())[2] > 150.0f &&
        position_value (jeep.position ())[2] < 210.0f) {
      lowest = std::min (
        lowest, static_cast<float> (position_value (jeep.position ())[1]));
      widest = std::max (
        widest, std::abs (position_value (jeep.position ())[0] - 160.0f));
    }
  }
  mov::attach_roads (valley, nullptr);
  MOPPE_CHECK (position_value (jeep.position ())[2] > 170.0f);
  MOPPE_CHECK (lowest >
               10.0f + meters_value (mov::jeep_rig.wheel_radius) - 0.25f);
  const auto approach = roads.nearest (road.points.front ());
  MOPPE_CHECK (widest <
               meters_value (approach.half_width + approach.shoulder) + 0.5f);
}

// A paved lane along an embankment two metres over the fields has
// guardrails along both edges, and they keep a jeep on it: steered hard
// for the edge, it meets the rail and stays on the road, where without
// them it would leave the road down the bank.
MOPPE_TEST (a_guardrail_keeps_a_jeep_on_the_embankment) {
  map::SurfaceGeometry fields (terrain::TerrainDomain (
    128, 128, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  for (std::size_t z = 0; z < 128; ++z)
    for (std::size_t x = 0; x < 128; ++x)
      spatial::get<terrain::surface_elevation> (
        fields[terrain::TerrainIndex { x, z }]) =
        terrain::surface_elevation_point (10.0f * mp_units::si::metre);
  map::rebuild_geometry (fields);
  terrain::RoadNetwork network;
  terrain::Road road { .kind = terrain::Road::Kind::Road, .traffic = 1 };
  for (float z = 20.0f; z <= 300.0f; z += 4.0f) {
    road.points.push_back (plan_position (160.0f, z));
    road.heights.push_back (terrain::surface_elevation_point (12.0f * u::m));
  }
  network.roads = { road };
  const auto drive = [&] (bool guarded, control_signal_t turn) {
    terrain::RoadSurface roads (network,
                                plan_extent (320.0f * u::m, 320.0f * u::m));
    if (guarded)
      roads.place_guardrails (network, [] (plan_position_t) {
        return terrain::surface_elevation_point (10.0f * u::m);
      });
    mov::attach_roads (fields, &roads);
    mov::Car jeep (fields, mov::jeep_rig);
    jeep.place (position (Vec3 (160, 0, 60)), unit_direction (Vec3 (0, 0, 1)));
    jeep.set_parked (false);
    jeep.set_drive (0.8f * control_signal[one]);
    meters_t widest = 0.0f * u::m;
    for (int i = 0; i < 120 * 10; ++i) {
      if (position_value (jeep.position ())[2] > 90.0f)
        jeep.set_turn (turn);
      jeep.update (moppe::seconds (1.0f / 120.0f), -100.0f * u::m);
      widest = std::max (
        widest,
        abs (position_value (jeep.position ())[0] * u::m - 160.0f * u::m));
    }
    mov::attach_roads (fields, nullptr);
    return std::pair (widest, roads.guardrails ().size ());
  };
  const auto [loose, none] = drive (false, 1.0f * control_signal[one]);
  const auto [kept_right, rails] = drive (true, 1.0f * control_signal[one]);
  const auto [kept_left, rails_left] =
    drive (true, -1.0f * control_signal[one]);
  MOPPE_CHECK (none == 0);
  MOPPE_CHECK (rails == 2);
  MOPPE_CHECK (rails_left == 2);
  MOPPE_CHECK (loose > 6.0f * u::m);
  MOPPE_CHECK (kept_right < terrain::RoadSurface::guardrail_offset);
  MOPPE_CHECK (kept_left < terrain::RoadSurface::guardrail_offset);
}

MOPPE_TEST (guardrail_colliders_match_rail_height_on_both_sides_of_road) {
  map::SurfaceGeometry fields (terrain::TerrainDomain (
    128, 128, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  for (std::size_t z = 0; z < 128; ++z)
    for (std::size_t x = 0; x < 128; ++x)
      spatial::get<terrain::surface_elevation> (
        fields[terrain::TerrainIndex { x, z }]) =
        terrain::surface_elevation_point (10.0f * mp_units::si::metre);
  map::rebuild_geometry (fields);
  terrain::RoadNetwork network;
  terrain::Road road { .kind = terrain::Road::Kind::Road, .traffic = 1 };
  for (meters_t z = 20.0f * u::m; z <= 300.0f * u::m; z += 4.0f * u::m) {
    road.points.push_back (plan_position (160.0f * u::m, z));
    road.heights.push_back (terrain::surface_elevation_point (12.0f * u::m));
  }
  network.roads = { road };
  terrain::RoadSurface roads (network,
                              plan_extent (320.0f * u::m, 320.0f * u::m));
  roads.place_guardrails (network, [] (plan_position_t) {
    return terrain::surface_elevation_point (10.0f * u::m);
  });
  MOPPE_CHECK (roads.guardrails ().size () == 2);

  mov::attach_roads (fields, &roads);
  b3WorldDef def = b3DefaultWorldDef ();
  b3WorldId world = b3CreateWorld (&def);
  mov::GroundPatch::Params params;
  params.obstacle_bit = 2;
  params.obstacle_mask = 0xFFFF;
  mov::GroundPatch patch (fields, params);
  int col = 0, row = 0;
  patch.origin_for (Vec3 (160.0f, 12.0f, 160.0f), col, row);
  patch.build (world, nullptr, col, row);

  b3QueryFilter filter = b3DefaultQueryFilter ();
  filter.maskBits = params.obstacle_bit;
  const meters_t rail_y = 12.0f * u::m + terrain::RoadSurface::guardrail_height;
  for (const int dir_x : { -1, 1 }) {
    const b3Pos low_origin { 160.0f,
                             meters_value (rail_y - 0.35f * u::m),
                             160.0f };
    const b3Pos high_origin { 160.0f,
                              meters_value (rail_y + 0.50f * u::m),
                              160.0f };
    const b3Vec3 cast { static_cast<float> (dir_x) * 8.0f, 0.0f, 0.0f };
    const b3RayResult low_hit =
      b3World_CastRayClosest (world, low_origin, cast, filter);
    const b3RayResult high_hit =
      b3World_CastRayClosest (world, high_origin, cast, filter);
    MOPPE_CHECK (low_hit.hit);
    MOPPE_CHECK (!high_hit.hit);
  }

  patch.forget ();
  b3DestroyWorld (world);
  mov::attach_roads (fields, nullptr);
}

MOPPE_TEST (vehicle_ground_tracks_only_local_fine_tiles_and_their_taps) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    1024, 128, spatial_extent_in_metres (Vec3 (1024, 0, 128))));
  auto& heights = spatial::get<terrain::surface_elevation> (surface);
  std::fill (heights.begin (),
             heights.end (),
             terrain::surface_elevation_point (10.0f * u::m));
  terrain::TileRefinementParameters params;
  params.steps = terrain::iteration_count (1);
  terrain::FineTerrainCache cache (surface.domain (), heights, params);
  mov::attach_refinement (surface, &cache);
  mov::TrunkField trunks;
  b3WorldDef def = b3DefaultWorldDef ();
  b3WorldId world = b3CreateWorld (&def);
  mov::GroundPatch patch (surface, {});
  int reads = 0;
  mov::attach_floors (surface, [&] (plan_position_t) {
    ++reads;
    return std::optional<terrain::SurfaceElevation> {};
  });
  const Vec3 parked (-24.5f, 10.0f, 32.0f);
  int col, row;
  patch.origin_for (parked, col, row);
  patch.build (world, &trunks, col, row);

  const auto prime = [&] (int tx) {
    const auto old = patch.ground ();
    reads = 0;
    const auto at = plan_position ((64.0f * tx + 32.0f) * u::m, 32.0f * u::m);
    cache.prime_around (at, 0);
    cache.wait_idle ();
    patch.recentre (world, &trunks, parked);
    const auto current = patch.ground ();
    patch.recentre (world, &trunks, parked);
    MOPPE_CHECK (B3_ID_EQUALS (current, patch.ground ()));
    const bool changed = !B3_ID_EQUALS (old, current);
    const int n = mov::GroundPatch::Params {}.samples;
    MOPPE_CHECK (reads == (changed ? n * n : 0));
    return changed;
  };
  // Windows span [tx - 3, tx + 4]. Start with [7,14], then [8,15].
  MOPPE_CHECK (!prime (10));
  MOPPE_CHECK (prime (11));
  // The last column is at -0.5 m, whose fine coordinate is -0.5.
  // Only the second bilinear tap needs tile zero across the seam.
  const auto old = cache.snapshot ();
  const auto edge = plan_position (-0.5f * u::m, 32.0f * u::m);
  MOPPE_CHECK (prime (12));
  MOPPE_CHECK (!old->sample_height (edge));
  MOPPE_CHECK (cache.sample_height (edge).has_value ());
  MOPPE_CHECK (!prime (13));
  MOPPE_CHECK (!prime (15));
  // Already resident. Merely moving the window evicts 15, which was
  // installed before tile zero. The latest local serial stays the same.
  MOPPE_CHECK (prime (3));
  MOPPE_CHECK (!cache.sample_height (edge));

  // The patch sits west of the seam. Streaming a distant wall should
  // leave it alone, but adding or cutting a local tree must reach it.
  trunks.set_trunks ({}, plan_extent (1024.f * u::m, 128.f * u::m));
  patch.recentre (world, &trunks, parked);
  const auto before = patch.ground ();
  mov::SolidBox wall;
  wall.center = position (Vec3 (500, 10, 32));
  wall.half_extents = spatial_extent_in_metres (Vec3 (1, 1, 1));
  trunks.set_tile_boxes (1, { &wall, 1 });
  patch.recentre (world, &trunks, parked);
  MOPPE_CHECK (B3_ID_EQUALS (before, patch.ground ()));
  const mov::Trunk tree { .root = position (Vec3 (1000, 10, 32)),
                          .axis = unit_direction (Vec3 (0, 1, 0)),
                          .height = 8.f * u::m,
                          .radius = .3f * u::m,
                          .tree_index = 42 };
  trunks.set_tile_trunks (2, { &tree, 1 });
  patch.recentre (world, &trunks, parked);
  MOPPE_CHECK (B3_IS_NON_NULL (patch.obstacles ()));
  MOPPE_CHECK (trunks.remove_tree (42));
  patch.recentre (world, &trunks, parked);
  MOPPE_CHECK (B3_IS_NULL (patch.obstacles ()));
  wall.center = position (parked);
  trunks.set_tile_boxes (1, { &wall, 1 });
  patch.recentre (world, &trunks, parked);
  MOPPE_CHECK (B3_IS_NON_NULL (patch.obstacles ()));
  patch.recentre (world, &trunks, Vec3 (10.0f, 10.0f, 32.0f));
  MOPPE_CHECK (patch.column () != col);

  patch.forget ();
  b3DestroyWorld (world);
  mov::attach_floors (surface, {});
  mov::attach_refinement (surface, nullptr);
}

MOPPE_TEST (vehicle_ground_reuses_only_unchanged_overlapping_samples) {
  auto surface = jeep_test_ground ([] (float, float) { return 0.f; });
  mov::GroundPatch::Params params;
  constexpr int n = 33;
  params.samples = n;
  params.recentre_distance = 4.f * u::m;
  params.ground_bit = 1;
  params.ground_mask = 0xffff;
  mov::GroundPatch patch (surface, params);
  b3WorldDef def = b3DefaultWorldDef ();
  b3WorldId world = b3CreateWorld (&def);
  int reads = 0;
  meters_t lift = 10.f * u::m;
  const auto height = [&] (plan_position_t p) {
    return lift + x_of (p) / 8 + z_of (p) / 4;
  };
  const auto floor = [&] (plan_position_t p) {
    ++reads;
    return terrain::surface_elevation_point (height (p));
  };
  mov::attach_floors (surface, floor);
  int col, row;
  patch.origin_for (Vec3 (32, 0, 32), col, row);
  patch.build (world, nullptr, col, row);
  MOPPE_CHECK (reads == n * n);

  const auto move = [&] (int x, int z, bool fresh = false) {
    const int old_col = patch.column (), old_row = patch.row ();
    reads = 0;
    patch.recentre (world, nullptr, Vec3 (x, 0, z));
    const auto overlap = [] (int d) { return std::max (0, n - std::abs (d)); };
    const int kept =
      overlap (patch.column () - old_col) * overlap (patch.row () - old_row);
    MOPPE_CHECK (reads == n * n - (fresh ? 0 : kept));
    // Raycast all four corners and the reused centre. Asymmetric slopes
    // expose a shifted column or row, including when moving backwards.
    for (int dz : { -7, 0, 7 })
      for (int dx : { -7, 0, 7 }) {
        const auto at =
          plan_position ((x + dx + 0.1f) * u::m, (z + dz + 0.2f) * u::m);
        const b3RayResult hit = b3World_CastRayClosest (
          world,
          { meters_value (x_of (at)), 100, meters_value (z_of (at)) },
          { 0, -120, 0 },
          b3DefaultQueryFilter ());
        MOPPE_CHECK (hit.hit);
        MOPPE_CHECK_NEAR (hit.point.y, meters_value (height (at)), 0.003f);
      }
  };
  move (37, 32);
  move (32, 32);
  move (27, 38);
  move (32, 32);
  move (37, 38);
  move (32, 32);
  move (80, 80);
  lift = 17.f * u::m;
  mov::attach_floors (surface, floor);
  move (80, 80, true);
  // A restore recreates the bodies in a new private physics world. The
  // same terrain needs no reads, but the new bodies must still be there.
  patch.forget ();
  b3DestroyWorld (world);
  world = b3CreateWorld (&def);
  move (80, 80);
  MOPPE_CHECK (B3_IS_NON_NULL (patch.ground ()));
  patch.forget ();
  b3DestroyWorld (world);
  world = b3CreateWorld (&def);
  lift = 20.f * u::m;
  mov::attach_floors (surface, floor);
  move (80, 80, true);
  patch.forget ();
  b3DestroyWorld (world);
  world = b3CreateWorld (&def);
  patch.set_surface (surface);
  move (80, 80, true);
  patch.forget ();
  b3DestroyWorld (world);
  mov::attach_floors (surface, {});
}

MOPPE_TEST (the_wheels_cross_the_drawn_bank_on_both_cut_and_fill) {
  // Twenty-metre land cells give five-metre near triangles. The road is
  // level, with the ground five metres higher or lower on both sides.
  for (const int sign : { 1, -1 }) {
    const auto period = 320.f * u::m;
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      16, 16, spatial_extent_in_metres (Vec3 (320, 0, 320))));
    const auto field = (20.f + 5.f * sign) * u::m;
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       terrain::surface_elevation_point (field));
    map::rebuild_geometry (surface);
    terrain::RoadNetwork network;
    auto& line = network.roads.emplace_back ();
    for (int x = 70; x <= 250; x += 5) {
      line.points.push_back (plan_position (x * u::m, 160.f * u::m));
      line.heights.push_back (terrain::surface_elevation_point (20.f * u::m));
    }
    using enum terrain::WayTier;
    for (const auto tier : { Highway, CountryRoad, ForestTrack }) {
      line.tier = tier;
      const terrain::RoadSurface roads (network, plan_extent (period, period));
      mov::attach_roads (surface, &roads);
      // Probe the actual terrain vertex before laying the ribbon. At
      // this spacing the shader cuts 60 cm under all formed roadbeds,
      // in addition to the 5 cm clearance common to all three treads.
      const auto centre = plan_position (160.f * u::m, 160.f * u::m);
      const auto bed = mov::mesh_triangle (surface, centre, nullptr, &roads);
      const auto expected = 19.35f * u::m;
      MOPPE_CHECK (abs (bed.height - expected) < .001f * u::m);
      // Outside the shoulder the drawn fill is still above the mesh.
      // Test right inside the batter, not only beyond its toe.
      const auto cross = roads.nearest (centre);
      for (const float side : { -1.f, 1.f })
        for (const float off : { .1f, .5f, 1.f, 1.49f }) {
          const auto at =
            centre + plan_displacement (
                       0.f * u::m,
                       side * (cross.half_width + cross.shoulder + off * u::m));
          const auto tyre = mov::ground_height (
            surface, meters_value (x_of (at)), meters_value (z_of (at)));
          MOPPE_CHECK_NEAR (
            tyre, meters_value (mov::mesh_contact (surface, at).height), .002f);
        }
      for (const float side : { -1.f, 1.f }) {
        for (const float x : { 161.f, 164.f }) {
          const auto z = 160.f + side * 7.5f;
          const auto tyre = mov::ground_height (surface, x, z) * u::m;
          const auto bank = mov::mesh_contact (surface, plan_position (x, z));
          MOPPE_CHECK (abs (bank.height - field) > 1.f * u::m);
          MOPPE_CHECK (abs (tyre - bank.height) < .001f * u::m);
        }
      }
      const auto tread = (tier == Highway       ? 20.145f
                          : tier == CountryRoad ? 20.030f
                                                : 20.015f) *
                         u::m;
      const auto level = terrain::surface_elevation_point (field);
      const auto formed =
        roads.ground (centre, level, terrain::RoadSurface::Bed::Formed);
      MOPPE_CHECK_NEAR (
        terrain::surface_elevation_value (formed), meters_value (tread), .001f);
      MOPPE_CHECK_NEAR (
        mov::ground_height (surface, 160.f, 160.f),
        terrain::surface_elevation_value (roads.ground (centre, level)),
        .001f);
      MOPPE_CHECK_NEAR (mov::ground_height (surface, 160.f, 188.f),
                        meters_value (field),
                        .001f);
      mov::attach_roads (surface, nullptr);
    }
  }
}

MOPPE_TEST (a_benched_path_emerges_continuously_from_the_track_bank) {
  // A 1.7 m path crossing a forest track on five-metre triangles.
  // In the 80 km playtest a single 25 cm advance changed the winning
  // road and dropped the wheels by a metre through the visible ground.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    16, 16, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  const auto height = [] (float y) {
    return terrain::surface_elevation_point (y * u::m);
  };
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     height (20.f));
  map::rebuild_geometry (surface);
  terrain::RoadNetwork network;
  auto& track = network.roads.emplace_back ();
  track.tier = terrain::WayTier::ForestTrack;
  track.points = { plan_position (100.f, 160.f), plan_position (220.f, 160.f) };
  track.heights = { height (20.f), height (20.f) };
  auto& trail = network.roads.emplace_back ();
  trail.kind = terrain::Road::Kind::Footpath;
  trail.tier = terrain::WayTier::Trail;
  trail.points = { plan_position (160.f, 160.f), plan_position (160.f, 210.f) };
  trail.outslope.resize (2);
  for (const auto y : { 19.f, 21.f }) {
    trail.heights.assign (2, height (y));
    const terrain::RoadSurface roads (network,
                                      plan_extent (320.f * u::m, 320.f * u::m));
    mov::attach_roads (surface, &roads);
    auto last = mov::ground_height (surface, 160.f, 166.f);
    for (int i = 1; i <= 460; ++i) {
      const auto z = 166.f + .1f * i;
      const auto at = plan_position (160.f, z);
      const auto tyre = mov::ground_height (surface, 160.f, z);
      const auto bank = mov::mesh_triangle (surface, at, nullptr, &roads);
      MOPPE_CHECK (tyre * u::m >= bank.height - .001f * u::m);
      MOPPE_CHECK_NEAR (
        tyre, meters_value (mov::mesh_contact (surface, at).height), .001f);
      MOPPE_CHECK (std::abs (tyre - last) < .16f);
      last = tyre;
    }
    mov::attach_roads (surface, nullptr);
  }
}

MOPPE_TEST (the_bank_is_cut_only_under_triangles_that_reach_the_deck) {
  // A five metre mesh step. The last planks run at a slant, just
  // beyond a road sample high enough to push soil through the deck.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    16, 16, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  terrain::RoadNetwork network;
  auto& road = network.roads.emplace_back ();
  road.tier = terrain::WayTier::CountryRoad;
  for (int i = -4; i <= 4; ++i) {
    road.points.push_back (plan_position (161.f + i * 10.f, 159.f - i * 5.f));
    road.heights.push_back (terrain::surface_elevation_point (20.f * u::m));
  }
  road.bridges = { { .first = 4, .last = 7 } };
  const terrain::RoadSurface roads (network,
                                    plan_extent (320.f * u::m, 320.f * u::m));
  mov::attach_roads (surface, &roads);
  const auto field = [&] (meters_t y) {
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       terrain::surface_elevation_point (y));
    map::rebuild_geometry (surface);
  };
  const auto mesh = [&] (plan_position_t pt) {
    return mov::mesh_triangle (surface, pt, nullptr, &roads).height;
  };
  field (21.5f * u::m);
  terrain::RoadSurface::DeckClearance deck;
  const auto behind = plan_position (160.f, 160.f);
  MOPPE_CHECK (!roads.nearest (behind, &deck).bridge);
  MOPPE_CHECK (deck.beyond < 5.f * u::m);
  MOPPE_CHECK (mesh (behind) < 19.9f * u::m);
  for (const meters_t side : { -2.35f * u::m, 0.f * u::m, 2.35f * u::m }) {
    const auto at =
      plan_position (161.5f * u::m + .5f * side, 158.75f * u::m + side);
    const auto pt = plan_value (at);
    MOPPE_CHECK (roads.nearest (at).bridge);
    MOPPE_CHECK (mesh (at) < 20.f * u::m);
    MOPPE_CHECK_NEAR (
      mov::ground_height (surface, pt.x (), pt.z ()), 20.f, .001f);
    MOPPE_CHECK (mov::mesh_contact (surface, at).height == 20.f * u::m);
  }
  // Beyond the 3.75 m half-deck and its rails, the bank and feet agree.
  for (const meters_t side : { -4.f * u::m, 4.f * u::m }) {
    const auto at =
      plan_position (170.f * u::m + .5f * side, 154.5f * u::m + side);
    const auto pt = plan_value (at);
    MOPPE_CHECK (roads.nearest (at).bridge);
    MOPPE_CHECK_NEAR (mov::ground_height (surface, pt.x (), pt.z ()),
                      meters_value (mesh (at)),
                      .001f);
  }
  // The approach itself is excavated below the gravel. Test the
  // exposed dry bank outside its shoulder, still above the deck.
  MOPPE_CHECK (mov::ground_height (surface, 150.f, 165.f) > 19.90f);
  const auto dry = plan_position (155.f * u::m, 170.f * u::m);
  const auto bank = roads.nearest (dry, &deck);
  MOPPE_CHECK (bank.found && !bank.bridge);
  MOPPE_CHECK (abs (bank.across) > bank.half_width + bank.shoulder);
  MOPPE_CHECK (deck.beyond >= 5.f * u::m);
  MOPPE_CHECK (mesh (dry) > 20.f * u::m);
  field (12.f * u::m);
  MOPPE_CHECK (mesh (plan_position (175.f, 150.f)) == 12.f * u::m);
  mov::attach_roads (surface, nullptr);
}

MOPPE_TEST (scaled_jeeps_stop_at_a_new_wall_and_drive_on_when_it_leaves) {
  const auto ground = jeep_test_ground ([] (float, float) { return 0.f; });
  mov::TrunkField field;
  mov::Car jeep (ground, mov::jeep_rig);
  jeep.set_trunks (&field);
  for (const auto k : { .125f, 10.f, 1.f }) {
    jeep.set_scale (k * scale_factor[one]);
    jeep.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
    jeep.set_parked (true);
    jeep_test_run (jeep, 2.f);
    const auto wall_z = 104.f + 2.f * k;
    const mov::SolidBox wall { .center = position (Vec3 (100, 10, wall_z)),
                               .half_extents = spatial_extent_in_metres (
                                 Vec3 (30, 11, .25f)) };
    field.set_tile_boxes (4, { &wall, 1 });
    jeep.set_parked (false);
    jeep.set_drive (.6f * control_signal[one]);
    jeep_test_run (jeep, 3.f);
    MOPPE_CHECK (z_of (jeep.position ()) > 101.f * u::m);
    MOPPE_CHECK (z_of (jeep.position ()) < (wall_z - 1.5f * k) * u::m);
    field.set_tile_boxes (4, {});
    jeep_test_run (jeep, 4.f);
    MOPPE_CHECK (z_of (jeep.position ()) > wall_z * u::m);
  }
}

MOPPE_TEST (avatar_size_rebuilds_suspension_and_scales_drive) {
  const auto ground = jeep_test_ground ([] (float, float) { return 0.f; });
  mov::Car car (ground, mov::rally_car_rig);
  for (const auto size : { .125f * scale_factor[one],
                           10.f * scale_factor[one],
                           1.f * scale_factor[one] }) {
    const auto k = size.numerical_value_in (one);
    car.set_parked (true);
    car.place (position (Vec3 (100, 0, 100)), unit_direction (Vec3 (0, 0, 1)));
    car.set_scale (size);
    jeep_test_run (car, 3.f);
    MOPPE_CHECK_NEAR (
      meters_value (y_of (car.position ())), .34f * k, .04f * k + .01f);
    MOPPE_CHECK (car.grounded ());
    car.set_parked (false);
    car.set_drive (.7f * control_signal[one]);
    jeep_test_run (car, 2.f);
    MOPPE_CHECK (z_of (car.position ()) > 103.f * u::m);
    MOPPE_CHECK (direction_value (car.up ())[1] > .8f);
  }
}

MOPPE_TEST (rutted_roads_jolt_the_machines_without_throwing_them_off) {
  // Deep soft ruts, a stony bed, and an ordinary country road, down the
  // middle at a fair pace. The wheels climb in and out of the ruts.
  const auto field = terrain::surface_elevation_point (10.f * u::m);
  const auto surface = jeep_test_ground ([] (float, float) { return 10.f; });
  terrain::RoadNetwork network;
  auto& road = network.roads.emplace_back ();
  for (meters_t z = 8.f * u::m; z <= 248.f * u::m; z += 4.f * u::m) {
    road.points.push_back (plan_position (128.f * u::m, z));
    road.heights.push_back (field);
  }
  for (const auto tier :
       { terrain::WayTier::CountryRoad, terrain::WayTier::ForestTrack })
    for (const auto& ground :
         { terrain::BedGround { .damp = 1.f * proportion[one],
                                .stone = .1f * proportion[one],
                                .care = .3f * proportion[one] },
           terrain::BedGround { .damp = .1f * proportion[one],
                                .stone = 1.f * proportion[one],
                                .care = .3f * proportion[one] },
           terrain::BedGround {} }) {
      road.tier = tier;
      terrain::RoadSurface roads (network,
                                  plan_extent (256.f * u::m, 256.f * u::m));
      roads.read_ground ([&] (plan_position_t) { return ground; });
      mov::attach_roads (surface, &roads);
      const auto ride = [&] (auto& machine, auto&& step) {
        int planted = 0, steps = 0;
        proportion_t upright = 1.f * proportion[one];
        meters_t strayed {};
        while (z_of (machine.position ()) < 200.f * u::m && steps < 30 * 120) {
          step ();
          ++steps;
          planted += machine.grounded ();
          upright = std::min (upright,
                              float (direction_value (machine.up ())[1]) *
                                proportion[one]);
          strayed = std::max (
            strayed,
            meters_t (abs (x_of (machine.position ()) - 128.f * u::m)));
        }
        MOPPE_CHECK (steps < 30 * 120);
        MOPPE_CHECK (float (planted) > .85f * float (steps));
        MOPPE_CHECK (upright > .80f * proportion[one]);
        MOPPE_CHECK (strayed < 1.8f * u::m);
      };
      const auto ahead = unit_direction (Vec3 (0, 0, 1));
      mov::Car jeep (surface, mov::jeep_rig);
      jeep.place (position (Vec3 (128, 0, 24)), ahead);
      jeep.set_parked (false);
      jeep.set_drive (.6f * control_signal[one]);
      ride (jeep,
            [&] { jeep.update (moppe::seconds (1.f / 120.f), -100.f * u::m); });
      // Beside the ruts, in the left one, and on the middle.
      for (const auto x : { 127.05f, 127.5f, 128.f }) {
        mov::Vehicle bike (position (Vec3 (x, 0, 24)),
                           0 * u::deg,
                           surface,
                           1800 * u::N,
                           5.2f * u::kW,
                           175 * u::kg);
        bike.set_thrust (.6f * control_signal[one]);
        ride (bike, [&] {
          // A rider looks some way ahead and leans gently for the middle.
          const auto off = (x_of (bike.position ()) - 128.f * u::m) / u::m;
          const auto way = direction_value (bike.forward ())[0];
          bike.set_yaw (
            std::clamp (
              .12f * off.numerical_value_in (one) + 1.6f * way, -1.f, 1.f) *
            45.f * u::deg);
          bike.update (moppe::seconds (1.f / 120.f));
        });
      }
      mov::attach_roads (surface, nullptr);
    }
}
