#include <moppe/game/boat_model.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/skiff_pilot.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/jet_ski.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <cmath>
#include <functional>

using namespace moppe;

namespace {
  // A 512 m square of lake bed at two-metre spacing.
  map::SurfaceGeometry
  boat_test_ground (const std::function<float (float, float)>& height) {
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      256, 256, spatial_extent_in_metres (Vec3 (512, 0, 512))));
    for (std::size_t z = 0; z < surface.domain ().height (); ++z)
      for (std::size_t x = 0; x < surface.domain ().width (); ++x)
        spatial::get<terrain::surface_elevation> (
          surface[terrain::TerrainIndex { x, z }]) =
          terrain::surface_elevation_point (
            height (2.0f * static_cast<float> (x),
                    2.0f * static_cast<float> (z)) *
            mp_units::si::metre);
    map::rebuild_geometry (surface);
    return surface;
  }

  auto still_water (Vec3 current = Vec3 ()) {
    return [current] (position_t) {
      return mov::HullSample { 0.0f * u::m, velocity (current) };
    };
  }

  void boat_test_run (mov::Boat& boat,
                      float seconds,
                      mov::BoatWater water = still_water ()) {
    for (int i = 0; i < static_cast<int> (seconds * 60.0f); ++i)
      boat.update (moppe::seconds (1.0f / 60.0f), water);
  }

  // A stick or a throttle held at `x`.
  control_signal_t boat_signal (float x) {
    return x * control_signal[one];
  }

  Vec3 level (Vec3 v) {
    v[1] = 0.0f;
    return v;
  }
}

MOPPE_TEST (the_boat_model_puts_the_long_tail_where_the_physics_does) {
  for (int i = 0; i < 3; ++i) {
    MOPPE_CHECK_NEAR (game::boat_model::pivot[i],
                      displacement_value (mov::Boat::pivot)[i],
                      1e-3f);
    MOPPE_CHECK_NEAR (
      game::boat_model::hub[i], displacement_value (mov::Boat::hub)[i], 1e-3f);
    MOPPE_CHECK_NEAR (game::boat_model::seat_helm[i],
                      displacement_value (mov::Boat::helm)[i],
                      1e-3f);
  }
}

MOPPE_TEST (scaled_hulls_float_at_their_own_draft_and_take_power) {
  const auto lake = boat_test_ground ([] (float, float) { return -30.f; });
  const auto check = [&] (auto& hull, meters_t shallow, meters_t deep) {
    for (const auto k : { .125f, 10.f, 1.f }) {
      hull.set_scale (k * scale_factor[one]);
      hull.set_parked (true);
      hull.place (position (Vec3 (100, 0, 100)),
                  unit_direction (Vec3 (0, 0, 1)),
                  meters_t {});
      for (int i = 0; i < 720; ++i)
        hull.update (seconds (1.f / 60.f), still_water ());
      const auto draft = -y_of (hull.position ()) / k;
      MOPPE_CHECK (draft > shallow && draft < deep);
      hull.set_parked (false);
      hull.set_drive (boat_signal (.7f));
      for (int i = 0; i < 240; ++i)
        hull.update (seconds (1.f / 60.f), still_water ());
      MOPPE_CHECK (z_of (hull.position ()) > 102.f * u::m);
      MOPPE_CHECK (direction_value (hull.up ())[1] > .8f);
    }
  };
  mov::Boat boat (lake);
  mov::JetSki ski (lake);
  check (boat, .02f * u::m, .10f * u::m);
  check (ski, .08f * u::m, .24f * u::m);
}

MOPPE_TEST (a_moored_boat_floats_level_at_its_draft_and_rests) {
  const map::SurfaceGeometry lake =
    boat_test_ground ([] (float, float) { return -4.0f; });
  mov::Boat boat (lake);
  // Dropped a little high and askew, it settles.
  boat.place (position (Vec3 (200, 0, 200)),
              unit_direction (Vec3 (0, 0, 1)),
              0.3f * u::m);
  boat_test_run (boat, 12.0f);
  MOPPE_CHECK (boat.afloat ());
  MOPPE_CHECK (!boat.grounded ());
  MOPPE_CHECK (boat.asleep ());
  // 70 kg on some two square metres of bottom draws a few centimetres.
  MOPPE_CHECK (position_value (boat.position ())[1] < -0.02f);
  MOPPE_CHECK (position_value (boat.position ())[1] > -0.10f);
  MOPPE_CHECK (direction_value (boat.up ())[1] > 0.995f);
  // Left alone, its propeller is out of the water.
  MOPPE_CHECK (boat.propeller_depth ().numerical_value_in (u::m) < 0.0f);
}

MOPPE_TEST (the_boat_settles_deeper_with_the_helmsman_aboard) {
  const map::SurfaceGeometry lake =
    boat_test_ground ([] (float, float) { return -4.0f; });
  mov::Boat boat (lake);
  boat.place (position (Vec3 (200, 0, 200)),
              unit_direction (Vec3 (0, 0, 1)),
              0.0f * u::m);
  boat_test_run (boat, 10.0f);
  const float empty = position_value (boat.position ())[1];
  const float empty_mass = boat.mass ().numerical_value_in (u::kg);
  // Someone steps aboard: 80 kg more, more than the boat and its engine
  // together, on a narrow bottom: some four or five centimetres deeper.
  boat.set_parked (false);
  boat_test_run (boat, 10.0f);
  const float manned = position_value (boat.position ())[1];
  MOPPE_CHECK_NEAR (
    boat.mass ().numerical_value_in (u::kg) - empty_mass, 80.0f, 1e-3f);
  MOPPE_CHECK (manned < empty - 0.025f);
  MOPPE_CHECK (manned > empty - 0.08f);
  // And steps off again: it lifts back to where it floated.
  boat.set_parked (true);
  boat_test_run (boat, 10.0f);
  MOPPE_CHECK_NEAR (position_value (boat.position ())[1], empty, 0.005f);
}

MOPPE_TEST (boat_turns_the_same_at_the_far_shore) {
  const map::SurfaceGeometry lake =
    boat_test_ground ([] (float, float) { return -4.0f; });
  const auto turn = [&] (const Vec3& start) {
    mov::Boat boat (lake);
    boat.place (position (start), unit_direction (Vec3 (0, 0, 1)), 0.0f * u::m);
    boat.set_parked (false);
    boat.set_drive (boat_signal (1.0f));
    boat_test_run (boat, 3.0f);
    boat.set_turn (boat_signal (0.5f));
    boat_test_run (boat, 2.0f);
    return boat.state ().body;
  };
  const auto near = turn (Vec3 ());
  const auto far = turn (Vec3 (78000, 0, 76000));
  MOPPE_CHECK (length (near.linear_velocity) > 2.0f);
  MOPPE_CHECK (length (near.linear_velocity - far.linear_velocity) < 0.001f);
  MOPPE_CHECK (length (near.angular_velocity - far.angular_velocity) < 0.001f);
}

MOPPE_TEST (the_long_tail_drives_the_boat_up_onto_the_plane_and_steers_it) {
  const map::SurfaceGeometry lake =
    boat_test_ground ([] (float, float) { return -4.0f; });
  mov::Boat boat (lake);
  boat.place (
    position (Vec3 (60, 0, 40)), unit_direction (Vec3 (0, 0, 1)), 0.0f * u::m);
  boat.set_parked (false);
  boat.set_drive (boat_signal (1.0f));
  boat_test_run (boat, 3.0f);
  // The tail is down and the propeller bites.
  MOPPE_CHECK (boat.propeller_depth ().numerical_value_in (u::m) > 0.0f);
  MOPPE_CHECK (boat.thrust ().numerical_value_in (u::N) > 100.0f);
  boat_test_run (boat, 12.0f);
  const float speed = length (level (velocity_value (boat.velocity ())));
  // Some 24 km/h on 4.1 kW, as its builder clocks it alone.
  MOPPE_CHECK (speed > 6.0f);
  MOPPE_CHECK (speed < 7.5f);
  MOPPE_CHECK (direction_value (boat.forward ())[2] > 0.98f);
  // Up on the plane it rides higher than it floats.
  MOPPE_CHECK (position_value (boat.position ())[1] > -0.05f);
  MOPPE_CHECK (direction_value (boat.up ())[1] > 0.97f);

  // With the governor tied back it goes faster still.
  boat.set_boost (1.0f * proportion[one]);
  boat_test_run (boat, 6.0f);
  MOPPE_CHECK (length (level (velocity_value (boat.velocity ()))) >
               speed + 1.0f);
  boat.set_boost (0.0f * proportion[one]);

  // Swinging the tail turns it to the right, toward -x.
  boat.set_turn (boat_signal (1.0f));
  boat_test_run (boat, 3.0f);
  MOPPE_CHECK (direction_value (boat.forward ())[0] < -0.3f);
  MOPPE_CHECK (direction_value (boat.up ())[1] > 0.9f);

  // Throttle off, it comes to a stop.
  boat.set_turn (boat_signal (0.0f));
  boat.set_drive (boat_signal (0.0f));
  boat_test_run (boat, 25.0f);
  MOPPE_CHECK (length (level (velocity_value (boat.velocity ()))) < 0.6f);
}

MOPPE_TEST (a_coasting_skiff_can_steer_only_with_flow_past_the_skeg) {
  const auto lake = boat_test_ground ([] (auto, auto) { return -8.f; });
  const auto coast = [&] (control_signal_t helm, bool drifting) {
    mov::Boat boat (lake);
    boat.place (
      position (Vec3 (80, 0, 80)), unit_direction (Vec3 (0, 0, 1)), 0.f * u::m);
    boat.set_parked (false);
    boat.set_drive (boat_signal (1.f));
    boat_test_run (boat, 12.f);
    boat.set_drive (boat_signal (0.f));
    boat.set_turn (helm);
    // Same speed over the bottom. A drifting hull moves with the water.
    const auto stream =
      drifting ? level (velocity_value (boat.velocity ())) : Vec3 ();
    boat_test_run (boat, 2.f, still_water (stream));
    MOPPE_CHECK (boat.thrust () == newtons_t {});
    MOPPE_CHECK (direction_value (boat.up ())[1] > .94f);
    return direction_value (boat.forward ())[0] * proportion[one];
  };
  const proportion_t port = coast (boat_signal (-1.f), false);
  const proportion_t starboard = coast (boat_signal (1.f), false);
  MOPPE_CHECK (port > .25f * proportion[one] && port < .75f * proportion[one]);
  MOPPE_CHECK (abs (starboard + port) < .02f * proportion[one]);
  MOPPE_CHECK (abs (coast (boat_signal (1.f), true)) < .05f * proportion[one]);
}

MOPPE_TEST (a_river_carries_a_boat_left_on_it) {
  const map::SurfaceGeometry river =
    boat_test_ground ([] (float, float) { return -3.0f; });
  mov::Boat boat (river);
  boat.place (position (Vec3 (100, 0, 100)),
              unit_direction (Vec3 (0, 0, 1)),
              0.0f * u::m);
  const auto flowing = still_water (Vec3 (1.2f, 0, 0));
  boat_test_run (boat, 20.0f, flowing);
  MOPPE_CHECK_NEAR (velocity_value (boat.velocity ())[0], 1.2f, 0.2f);
  MOPPE_CHECK (!boat.asleep ());
}

MOPPE_TEST (driven_at_a_shelving_shore_the_boat_runs_aground) {
  // The bed rises out of the water at z = 160.
  const map::SurfaceGeometry shore =
    boat_test_ground ([] (float, float z) { return (z - 160.0f) / 12.0f; });
  mov::Boat boat (shore);
  boat.place (position (Vec3 (100, 0, 100)),
              unit_direction (Vec3 (0, 0, 1)),
              0.0f * u::m);
  boat.set_parked (false);
  boat.set_drive (boat_signal (1.0f));
  boat_test_run (boat, 30.0f);
  MOPPE_CHECK (boat.grounded ());
  MOPPE_CHECK (position_value (boat.position ())[2] > 150.0f);
  MOPPE_CHECK (position_value (boat.position ())[2] < 175.0f);
  MOPPE_CHECK (direction_value (boat.up ())[1] > 0.8f);
}

MOPPE_TEST (driven_against_a_current_the_boat_makes_less_way_over_the_ground) {
  const map::SurfaceGeometry river =
    boat_test_ground ([] (float, float) { return -3.0f; });
  const auto speed_in = [&] (mov::BoatWater water) -> float {
    mov::Boat boat (river);
    boat.place (position (Vec3 (100, 0, 40)),
                unit_direction (Vec3 (0, 0, 1)),
                0.0f * u::m);
    boat.set_parked (false);
    boat.set_drive (boat_signal (1.0f));
    boat_test_run (boat, 15.0f, water);
    const Vec3 v = velocity_value (boat.velocity ());
    return v[2];
  };
  const float still = speed_in (still_water ());
  // A 1.5 m/s current flowing down -z, against the bow.
  const float upstream = speed_in (still_water (Vec3 (0, 0, -1.5f)));
  MOPPE_CHECK_NEAR (still - upstream, 1.5f, 0.5f);
}

MOPPE_TEST (
  two_up_the_boat_sticks_at_its_hump_until_the_governor_is_tied_back) {
  const map::SurfaceGeometry lake =
    boat_test_ground ([] (float, float) { return -4.0f; });
  mov::Boat boat (lake);
  boat.place (
    position (Vec3 (60, 0, 40)), unit_direction (Vec3 (0, 0, 1)), 0.0f * u::m);
  boat.set_parked (false);
  boat.set_passenger (true);
  MOPPE_CHECK_NEAR (boat.mass ().numerical_value_in (u::kg), 230.0f, 1e-3f);
  boat.set_drive (boat_signal (1.0f));
  boat_test_run (boat, 15.0f);
  // Some 16 km/h, as its builder and his father clock it: climbing its
  // own bow wave, short of the plane it makes alone at 24.
  const float stuck = length (level (velocity_value (boat.velocity ())));
  MOPPE_CHECK (stuck > 3.5f);
  MOPPE_CHECK (stuck < 5.0f);
  // Tied back, the engine pushes it over onto the plane.
  boat.set_boost (1.0f * proportion[one]);
  boat_test_run (boat, 10.0f);
  MOPPE_CHECK (length (level (velocity_value (boat.velocity ()))) > 6.0f);
}

MOPPE_TEST (a_swamped_boat_comes_up_awash_rather_than_flying_out) {
  // Pushed under, the cockpit floods over the gunwale: the boat buoys
  // up only as far as the water left outside its sides, and comes up
  // awash, not shot out of the water as a sealed box would be.
  const map::SurfaceGeometry lake =
    boat_test_ground ([] (float, float) { return -8.0f; });
  mov::Boat boat (lake);
  boat.place (
    position (Vec3 (60, 0, 40)), unit_direction (Vec3 (0, 0, 1)), 0.0f * u::m);
  mov::Boat::State sunk = boat.state ();
  sunk.body.position.metres[1] = -4.0f;
  boat.restore (sunk);
  boat.set_parked (false);
  float highest = -10.0f;
  for (int i = 0; i < 600; ++i) {
    boat.update (moppe::seconds (1.0f / 60), still_water ());
    highest = std::max<float> (highest, position_value (boat.position ())[1]);
  }
  MOPPE_CHECK (highest < 0.3f);
}

MOPPE_TEST (skiff_approaches_the_berth_under_power_and_backs_out_again) {
  const auto lake = boat_test_ground ([] (float, float) { return -4.f; });
  mov::Boat boat (lake);
  game::LakeRoute chart;
  for (auto [x, z] :
       { std::pair { 432, 50 }, { 450, 50 }, { 529, 68 }, { 547, 68 } })
    chart.points.push_back (plan_position (x * u::m, z * u::m));
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  boat.place (
    at_height (chart.points.front (), {}), unit_direction (Vec3 (1, 0, 0)), {});
  auto water = still_water ();
  for (bool reverse : { false, true }) {
    std::size_t next = 1;
    boat.set_parked (false);
    bool arrived = false;
    for (int i = 0; i < 60 * 90; ++i) {
      const auto order =
        game::steer_crossing (chart, boat, period, reverse, next);
      if (order.arrived) {
        arrived = true;
        break;
      }
      boat.set_drive (order.drive);
      boat.set_turn (order.turn);
      boat.update (1.f * u::s / 60, water);
    }
    MOPPE_CHECK (arrived);
    const auto target = reverse ? chart.points.front () : chart.points.back ();
    MOPPE_CHECK (length (terrain::torus_offset (
                   plan (boat.position ()), target, period)) < 1.f * u::m);
    MOPPE_CHECK (boat.velocity ().magnitude () < .11f * u::m / u::s);
    boat.set_parked (true);
    boat_test_run (boat, 5.f);
  }
}

namespace {
  template <class Hull>
  proportion_t glance_off_rock (Hull& hull, meters_t cap) {
    // At 9 m/s in a 2 m/s current the rock catches the port chine, just
    // over half a metre from the centreline. Let the solver turn the boat.
    mov::TrunkField rocks;
    rocks.set_trunks (
      { { .root = position (Vec3 (80.55f, meters_value (cap) - 1.6f, 88.f)),
          .axis = unit_direction (Vec3 (0, 1, 0)),
          .height = .9f * u::m,
          .radius = .7f * u::m } },
      plan_extent (512.f * u::m, 512.f * u::m));
    hull.set_trunks (&rocks);
    hull.place (
      position (Vec3 (80, 0, 80)), unit_direction (Vec3 (0, 0, 1)), 0.f * u::m);
    hull.set_parked (false);
    auto state = hull.state ();
    state.body.linear_velocity = Vec3 (0, 0, 9);
    hull.restore (state);
    hull.set_drive (boat_signal (1.f));
    bool touched = false;
    proportion_t heel {};
    for (int step = 0; step < 240; ++step) {
      hull.update (seconds (1.f / 60.f), still_water (Vec3 (0, 0, 2)));
      touched |= hull.grounded ();
      heel = std::max (
        heel, std::abs (direction_value (hull.left ())[1]) * proportion[one]);
      MOPPE_CHECK (direction_value (hull.up ())[1] > .65f);
      MOPPE_CHECK (direction_value (hull.forward ())[2] > .40f);
    }
    MOPPE_CHECK (touched);
    MOPPE_CHECK (x_of (hull.position ()) < 78.f * u::m);
    MOPPE_CHECK (z_of (hull.position ()) > 98.f * u::m);
    hull.set_trunks (nullptr);
    return heel;
  }

  template <class Hull>
  void drift_inverted (Hull& hull, seconds_t delay) {
    hull.place (
      position (Vec3 (80, 0, 80)), unit_direction (Vec3 (0, 0, 1)), 0.f * u::m);
    hull.set_parked (false);
    auto state = hull.state ();
    state.body.rotation = { 0.f, 0.f, 1.f, 0.f };
    state.body.position.metres[1] = .28f;
    state.body.linear_velocity = Vec3 (0, 0, 5);
    state.drive = boat_signal (1.f);
    state.rpm = 1.f * proportion[one];
    hull.restore (state);
    const auto step = seconds (1.f / 60.f);
    const auto river = still_water (Vec3 (0, 0, 5));
    for (seconds_t t {}; t < delay - .1f * u::s; t += step) {
      hull.update (step, river);
      MOPPE_CHECK (hull.thrust () == newtons_t {});
      MOPPE_CHECK (direction_value (hull.up ())[1] < -.75f);
      MOPPE_CHECK (y_of (hull.position ()) > -.4f * u::m);
    }
    for (int i = 0; i < 12; ++i)
      hull.update (step, river);
    MOPPE_CHECK (direction_value (hull.up ())[1] > .95f);
    MOPPE_CHECK (z_of (hull.position ()) > 88.f * u::m);
    MOPPE_CHECK (velocity_value (hull.velocity ())[2] > 4.f);
    MOPPE_CHECK (!hull.state ().parked);
  }
}

MOPPE_TEST (the_skiff_and_jet_ski_glance_off_a_rock_under_power) {
  const auto lake = boat_test_ground ([] (auto, auto) { return -18.f; });
  mov::Boat boat (lake);
  const auto solo = glance_off_rock (boat, .32f * u::m);
  MOPPE_CHECK (solo > .12f * proportion[one]);
  // The fore passenger braces the boat on the same strike. A taller
  // rock should still make the loaded hull heel appreciably.
  boat.set_passenger (true);
  const auto laden = glance_off_rock (boat, .32f * u::m);
  MOPPE_CHECK (laden > .04f * proportion[one] && laden < solo);
  MOPPE_CHECK (glance_off_rock (boat, .44f * u::m) > .12f * proportion[one]);
  mov::JetSki ski (lake);
  MOPPE_CHECK (glance_off_rock (ski, .58f * u::m) > .12f * proportion[one]);
}

MOPPE_TEST (a_capsized_hull_cuts_power_floats_and_rights_in_a_fast_current) {
  const auto lake = boat_test_ground ([] (auto, auto) { return -18.f; });
  mov::Boat boat (lake);
  drift_inverted (boat, 3.f * u::s);
  boat.set_passenger (true);
  drift_inverted (boat, 3.f * u::s);
  MOPPE_CHECK (boat.state ().passenger);
  mov::JetSki ski (lake);
  drift_inverted (ski, 2.f * u::s);
}

MOPPE_TEST (
  watercraft_shove_through_the_loaded_centre_and_spray_by_water_speed) {
  const auto lake = boat_test_ground ([] (auto, auto) { return -18.f; });
  const auto check = [] (auto& hull) {
    hull.place (
      position (Vec3 (80, 0, 80)), unit_direction (Vec3 (0, 0, 1)), 0.f * u::m);
    hull.set_parked (false);
    auto state = hull.state ();
    state.body.linear_velocity = Vec3 (3, 0, 4);
    hull.restore (state);
    hull.update (seconds (1.f / 60.f), still_water (Vec3 (3, 0, 4)));
    // A craft drifting at 5 m/s in the stream hardly cuts the surface.
    MOPPE_CHECK (hull.speed_through_water () < .15f * u::m / u::s);
    const auto before = hull.state ().body;
    const auto kick = velocity (Vec3 (-1.2f, 2.2f, 1.8f));
    hull.push_off (quantity_cast<isq::impulse> (kick * hull.mass ()));
    const auto after = hull.state ().body;
    MOPPE_CHECK (length (after.linear_velocity - before.linear_velocity -
                         velocity_value (kick)) < .001f);
    MOPPE_CHECK (length (after.angular_velocity - before.angular_velocity) <
                 .001f);
    MOPPE_CHECK_NEAR (
      speed_value (hull.speed_through_water ()), std::hypot (1.2f, 1.8f), .15f);
  };
  mov::Boat boat (lake);
  check (boat);
  boat.set_passenger (true);
  check (boat);
  MOPPE_CHECK (boat.state ().passenger);
  mov::JetSki ski (lake);
  check (ski);
}
