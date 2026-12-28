#include <moppe/game/crane_truck.hh>
#include <moppe/game/equipment_step.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/input_frame_adapter.hh>
#include <moppe/game/scan.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/trail_goals.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/terrain/roads.hh>

#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {
  void check_vector (const moppe::Vec3& actual, const moppe::Vec3& expected) {
    MOPPE_CHECK_NEAR (actual[0], expected[0], 1e-6f);
    MOPPE_CHECK_NEAR (actual[1], expected[1], 1e-6f);
    MOPPE_CHECK_NEAR (actual[2], expected[2], 1e-6f);
  }

  void check_position (const moppe::position_t& actual,
                       const moppe::position_t& expected) {
    check_vector (moppe::position_value (actual),
                  moppe::position_value (expected));
  }

  void check_velocity (const moppe::velocity_t& actual,
                       const moppe::velocity_t& expected) {
    check_vector (moppe::velocity_value (actual),
                  moppe::velocity_value (expected));
  }
}

MOPPE_TEST (the_rider_steps_off_beside_the_bike_far_from_the_origin) {
  using namespace moppe;
  static_assert (std::is_same_v<decltype (Vec3 {}[0]), float>);
  static_assert (std::is_same_v<decltype (Vec2 {}[0]), float>);
  static_assert (
    std::is_same_v<decltype (direction_value (direction_t {})), Vec3>);
  static_assert (
    std::is_same_v<decltype (position_value (position_t {})), Vec3>);
  static_assert (
    std::is_same_v<decltype (velocity_value (velocity_t {})), Vec3>);
  static_assert (
    std::is_same_v<decltype (plan_value (plan_position_t {})), Vec2>);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (10000, 300, 10000));
  map::SurfaceGeometry surface (
    terrain::TerrainDomain (128, 128, world.map_size));
  game::GameSession session (world, surface);
  session.bike ().reset (Vec3 (4270, 158, 3860));
  session.bike ().set_heading (Vec3 (0, 0, 1));
  session.start_on_foot ();
  const auto at = session.subject_position ();
  MOPPE_CHECK_NEAR (position_value (at)[0], 4271.8f, 0.01f);
  MOPPE_CHECK_NEAR (position_value (at)[2], 3860.f, 0.01f);
}

MOPPE_TEST (vehicle_state_restores_hidden_simulation_state) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    9, 9, spatial_extent_in_metres (Vec3 (100, 0, 100))));
  for (int y = 0; y < static_cast<int> (surface.domain ().height ()); ++y)
    for (int x = 0; x < static_cast<int> (surface.domain ().width ()); ++x)
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (x), static_cast<std::size_t> (y) }]) =
        moppe::terrain::surface_elevation_point (
          (0.05f * static_cast<float> (x + y)) * 20.0f * mp_units::si::metre);
  map::rebuild_geometry (surface);
  mov::Vehicle vehicle (position (Vec3 (20, 0, 20)),
                        15 * u::deg,
                        surface,
                        1000 * u::N,
                        10 * u::kW,
                        100 * u::kg);
  vehicle.set_thrust (0.8f * control_signal[one]);
  vehicle.set_yaw (25 * u::deg);
  vehicle.set_boost (0.7f * proportion[one], 0.5f * control_signal[one]);
  vehicle.update (moppe::seconds (1.0f / 60.0f));
  const mov::Vehicle::State saved = vehicle.state ();

  vehicle.set_thrust (-1.0f * control_signal[one]);
  vehicle.set_yaw (-70 * u::deg);
  vehicle.update (seconds (0.5f));
  vehicle.restore (saved);
  const mov::Vehicle::State restored = vehicle.state ();

  static_assert (std::is_same_v<decltype (vehicle.position ()), position_t>);
  static_assert (std::is_same_v<decltype (vehicle.velocity ()), velocity_t>);
  check_position (restored.position, saved.position);
  check_velocity (restored.velocity, saved.velocity);
  check_vector (direction_value (restored.heading),
                direction_value (saved.heading));
  MOPPE_CHECK_NEAR (
    radians_value (restored.yaw), radians_value (saved.yaw), 1e-6f);
  MOPPE_CHECK_NEAR (radians_value (restored.yaw_target),
                    radians_value (saved.yaw_target),
                    1e-6f);
  MOPPE_CHECK_NEAR (radians_value (restored.wheel_spin),
                    radians_value (saved.wheel_spin),
                    1e-6f);
  MOPPE_CHECK (restored.boost_flight == saved.boost_flight);
  MOPPE_CHECK_NEAR (restored.thrust.numerical_value_in (one),
                    saved.thrust.numerical_value_in (one),
                    1e-6f);
  MOPPE_CHECK_NEAR (restored.boost_input.numerical_value_in (one),
                    saved.boost_input.numerical_value_in (one),
                    1e-6f);
  MOPPE_CHECK_NEAR (restored.boost_drive.numerical_value_in (one),
                    saved.boost_drive.numerical_value_in (one),
                    1e-6f);
  MOPPE_CHECK_NEAR (restored.boost_level.numerical_value_in (one),
                    saved.boost_level.numerical_value_in (one),
                    1e-6f);
  MOPPE_CHECK_NEAR (restored.boost_charge.numerical_value_in (one),
                    saved.boost_charge.numerical_value_in (one),
                    1e-6f);
  MOPPE_CHECK_NEAR (seconds_value (restored.boost_recharge_delay),
                    seconds_value (saved.boost_recharge_delay),
                    1e-6f);
  MOPPE_CHECK_NEAR (seconds_value (restored.airborne_time),
                    seconds_value (saved.airborne_time),
                    1e-6f);
  MOPPE_CHECK_NEAR (restored.impact.numerical_value_in (u::m / u::s),
                    saved.impact.numerical_value_in (u::m / u::s),
                    1e-6f);
  MOPPE_CHECK_NEAR ((restored.fall_top).numerical_value_in (moppe::u::m),
                    (saved.fall_top).numerical_value_in (moppe::u::m),
                    1e-6f);
  MOPPE_CHECK_NEAR ((restored.fall_drop).numerical_value_in (moppe::u::m),
                    (saved.fall_drop).numerical_value_in (moppe::u::m),
                    1e-6f);
}

MOPPE_TEST (airborne_vehicle_prepares_for_expected_landing_plane) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (160, 0, 160))));
  for (int z = 0; z < static_cast<int> (surface.domain ().height ()); ++z)
    for (int x = 0; x < static_cast<int> (surface.domain ().width ()); ++x)
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (x), static_cast<std::size_t> (z) }]) =
        moppe::terrain::surface_elevation_point ((0.10f + 0.02f * x) * 80.0f *
                                                 mp_units::si::metre);
  map::rebuild_geometry (surface);

  mov::Vehicle vehicle (position (Vec3 (50, 0, 50)),
                        90 * u::deg,
                        surface,
                        1000 * u::N,
                        10 * u::kW,
                        100 * u::kg);
  mov::Vehicle::State flight = vehicle.state ();
  flight.position = position (Vec3 (50, 30, 50));
  flight.velocity = velocity (Vec3 (12, -4, 0));
  flight.heading = unit_direction (Vec3 (1, 0, 0));
  flight.airborne_time = seconds (0.3f);
  flight.fall_top = 30 * u::m;
  vehicle.restore (flight);

  vehicle.update (moppe::seconds (1.0f / 60.0f));

  // The flight velocity points down, but the expected uphill landing tangent
  // points up. The surface normal also banks toward the downhill side.
  MOPPE_CHECK (direction_value (vehicle.forward ())[1] > 0.0f);
  MOPPE_CHECK (direction_value (vehicle.up ())[0] < 0.0f);
}

MOPPE_TEST (air_steering_visibly_whips_the_motocross) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (160, 0, 160))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  mov::Vehicle vehicle (position (Vec3 (50, 30, 50)),
                        0 * u::deg,
                        surface,
                        1000 * u::N,
                        10 * u::kW,
                        100 * u::kg);
  mov::Vehicle::State flight = vehicle.state ();
  flight.position = position (Vec3 (50, 30, 50));
  flight.velocity = velocity (Vec3 (0, 0, 18));
  flight.heading = unit_direction (Vec3 (0, 0, 1));
  flight.airborne_time = seconds (1.0f);
  flight.fall_top = 30 * u::m;
  vehicle.restore (flight);
  vehicle.set_yaw (90 * u::deg);

  for (int i = 0; i < 30; ++i)
    vehicle.update (moppe::seconds (1.0f / 60.0f));

  MOPPE_CHECK (std::abs (direction_value (vehicle.forward ())[0]) > 0.35f);
  MOPPE_CHECK (std::abs (direction_value (vehicle.forward ())[0]) > 0.25f);
}

MOPPE_TEST (trail_goals_wait_for_sleep_and_celebrate_each_badge_once) {
  using namespace moppe;
  using game::TrailGoals;
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (160, 20, 160));
  map::SurfaceGeometry surface (
    terrain::TerrainDomain (17, 17, world.map_size));
  game::GameSession session (world, surface);
  session.start_on_foot ();
  TrailGoals goals;
  goals.start ("");
  auto& logic = session.logic ();
  auto& camp = logic.m_camp;
  camp.resting = true;
  camp.place_rest.kind = game::PlaceRest::Kind::bench;
  logic.m_total_time = game::play_time (7.);
  goals.step (session, .1f * u::s);
  MOPPE_CHECK (!goals.celebration ());
  game::light_fire (session, session.subject_position ());
  camp.rest_time = logic.m_total_time;
  camp.place_rest.kind = game::PlaceRest::Kind::shelter;
  goals.step (session, .1f * u::s);
  MOPPE_CHECK (goals.celebration () == TrailGoals::spark);
  MOPPE_CHECK (!goals.earned (TrailGoals::dreams));
  logic.m_total_time += 3.f * u::s;
  goals.step (session, 3.f * u::s);
  MOPPE_CHECK (goals.earned (TrailGoals::dreams));
  goals.step (session, 1.f * u::s);
  MOPPE_CHECK (goals.celebration () == TrailGoals::dreams);
  goals.step (session, 4.f * u::s);
  MOPPE_CHECK (!goals.celebration ());
  MOPPE_CHECK (goals.total () == 2);
}

MOPPE_TEST (trail_goals_count_movement_on_foot_and_survive_a_restart) {
  using namespace moppe;
  namespace fs = std::filesystem;
  using game::TrailGoals;
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (160, 20, 160));
  map::SurfaceGeometry surface (
    terrain::TerrainDomain (17, 17, world.map_size));
  game::GameSession session (world, surface);
  session.start_on_foot ();
  const auto token = std::chrono::steady_clock::now ().time_since_epoch ();
  const auto file = fs::temp_directory_path () /
                    ("moppe-goals-" + std::to_string (token.count ()));
  TrailGoals goals;
  goals.start (file.string ());
  auto pose = session.walker ().state ();
  pose.runners.kind = game::Walker::Runners::skates;
  pose.body.grounded = true;
  pose.body.velocity = {};
  session.walker ().restore (pose);
  goals.step (session, .1f * u::s);
  MOPPE_CHECK (!goals.earned (TrailGoals::ice));
  pose.body.velocity = velocity (Vec3 (0, 0, 3));
  session.walker ().restore (pose);
  goals.step (session, .1f * u::s);
  MOPPE_CHECK (goals.earned (TrailGoals::ice));
  MOPPE_CHECK (!goals.earned (TrailGoals::moon));
  session.walker ().stow_runners ();
  session.logic ().m_on_moon = true;
  goals.step (session, .1f * u::s);
  TrailGoals next;
  next.start (file.string ());
  fs::remove (file);
  MOPPE_CHECK (next.total () == 2);
  MOPPE_CHECK (next.earned (TrailGoals::moon));
  MOPPE_CHECK (!next.celebration ());
}

MOPPE_TEST (motocross_boost_holds_full_power_until_released) {
  using namespace moppe;
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (160, 20, 160));
  map::SurfaceGeometry surface (
    terrain::TerrainDomain (17, 17, world.map_size));
  game::GameSession session (world, surface);
  auto& bike = session.bike ();
  auto old = bike.state ();
  old.boost_charge = 0.06f * proportion[one];
  bike.restore (old);
  bike.join (b3_nullWorldId, 0);
  bike.set_parked (false);
  constexpr auto full = 1.f * proportion[one];
  game::TrailGoals goals;
  goals.start ("");
  session.logic ().m_doing = game::Doing::driving (game::Machine::bike);
  bike.set_boost (full, {});
  for (int i = 0; i < 12; ++i) {
    bike.update (1.f * u::s);
    goals.step (session, 1.f * u::s);
    MOPPE_CHECK (goals.earned (game::TrailGoals::sky) == (i >= 4));
    MOPPE_CHECK (bike.boost_level () == full);
    MOPPE_CHECK (bike.boost_charge () == full);
  }
  MOPPE_CHECK (!bike.grounded ());
  bike.set_boost (.5f * full, {});
  bike.update (.1f * u::s);
  MOPPE_CHECK (bike.boost_level () == .5f * full);
  bike.set_boost ({}, {});
  bike.update (.1f * u::s);
  MOPPE_CHECK (bike.boost_level () == proportion_t {});
}

MOPPE_TEST (boost_starburst_crosses_each_airtime_mark_once) {
  using namespace moppe;
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (160, 20, 160));
  world.water_level = 0 * u::m;
  world.resolution = 17;
  map::SurfaceGeometry surface (
    terrain::TerrainDomain (17, 17, world.map_size));
  game::GameSession session (world, surface);
  session.logic ().m_doing = game::Doing::driving (game::Machine::bike);
  const auto step = [&] (seconds_t air, bool boost) {
    auto flight = session.bike ().state ();
    flight.position = position (Vec3 (50, 18, 50));
    flight.airborne_time = air;
    flight.fall_top = 18 * u::m;
    session.bike ().restore (flight);
    game::InputFrame input;
    if (boost)
      input.boost = 1.f * proportion[one];
    game::advance_game_session (
      world, surface, session, input, seconds (1.f / 60.f));
    return std::ranges::count_if (
      session.dust ().emissions (), [] (const auto& e) {
        return e.style.additive && e.style.lifetime == 1.48f * u::s;
      });
  };
  MOPPE_CHECK (step (.55f * u::s, true) == 0);
  MOPPE_CHECK (step (.61f * u::s, true) == 124);
  MOPPE_CHECK (step (.68f * u::s, true) == 124);
  MOPPE_CHECK (step (2.61f * u::s, true) == 248);
  MOPPE_CHECK (step (4.61f * u::s, false) == 248);
}

MOPPE_TEST (clean_air_whip_banks_points) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (160, 0, 160))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (160, 20, 160));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;
  game::GameSession session (world, surface);

  mov::Vehicle::State flight = session.bike ().state ();
  flight.position = position (Vec3 (50, 18, 50));
  flight.velocity = velocity (Vec3 (0, 0, 15));
  flight.heading = unit_direction (Vec3 (0, 0, 1));
  flight.airborne_time = seconds (1.5f);
  flight.fall_top = 18 * u::m;
  session.bike ().restore (flight);

  const seconds_t step = seconds (1.0f / 60.0f);
  game::advance_game_session (
    world, surface, session, game::InputFrame {}, step);

  flight = session.bike ().state ();
  flight.velocity = velocity (Vec3 (15, 0, 0));
  flight.heading = unit_direction (Vec3 (1, 0, 0));
  session.bike ().restore (flight);
  game::advance_game_session (
    world, surface, session, game::InputFrame {}, step);
  // The rigid bike's chassis keeps moving through each step, so the measured
  // whip carries a few milliradians of honest flight attitude.
  MOPPE_CHECK_NEAR (
    std::abs (radians_value (session.logic ().m_jump_spin)), 1.5707963f, 0.01f);
  MOPPE_CHECK_NEAR (
    radians_value (session.logic ().m_jump_peak_spin), 1.5707963f, 0.01f);

  flight = session.bike ().state ();
  flight.velocity = velocity (Vec3 (0, 0, 15));
  flight.heading = unit_direction (Vec3 (0, 0, 1));
  session.bike ().restore (flight);
  game::advance_game_session (
    world, surface, session, game::InputFrame {}, step);
  MOPPE_CHECK_NEAR (
    std::abs (radians_value (session.logic ().m_jump_spin)), 0.0f, 0.01f);
  MOPPE_CHECK_NEAR (
    radians_value (session.logic ().m_jump_peak_spin), 1.5707963f, 0.01f);

  flight = session.bike ().state ();
  flight.position = position (
    Vec3 (52, 10.0f + meters_value (mov::RigidBike::ride_height) + 0.085f, 50));
  flight.velocity = velocity (Vec3 (0, -1, 15));
  flight.airborne_time = seconds (1.7f);
  flight.fall_top = 18 * u::m;
  session.bike ().restore (flight);
  game::advance_game_session (
    world, surface, session, game::InputFrame {}, seconds (0.1f));

  MOPPE_CHECK (session.logic ().m_landed_clean);
  MOPPE_CHECK_NEAR (
    session.logic ().m_landed_spin.numerical_value_in (u::deg), 90.0f, 1.0f);
  MOPPE_CHECK (session.logic ().m_landed_points > 350);
  MOPPE_CHECK (session.logic ().m_score == session.logic ().m_landed_points);
  MOPPE_CHECK (!session.dust ().state ().emissions.empty ());
}

MOPPE_TEST (camera_and_walker_state_round_trip) {
  using namespace moppe;
  game::ChaseCamera camera (18 * u::deg, 6.5f * u::m);
  camera.update (position (Vec3 (10, 2, 20)),
                 unit_direction (Vec3 (0, 0, 1)),
                 velocity (Vec3 (4, 0, 2)),
                 seconds (1.0f / 60.0f));
  const game::ChaseCamera::State camera_state = camera.state ();
  camera.place (position (Vec3 (100, 100, 100)), position (Vec3 ()));
  camera.restore (camera_state);
  check_position (camera.state ().position, camera_state.position);
  check_position (camera.state ().target, camera_state.target);
  check_velocity (camera.state ().position_velocity,
                  camera_state.position_velocity);

  game::Walker walker;
  walker.spawn (position (Vec3 (3, 4, 5)), unit_direction (Vec3 (1, 0, 0)));
  walker.set_turn (0.4f * control_signal[one]);
  walker.set_walk (0.8f * control_signal[one]);
  const game::Walker::State walker_state = walker.state ();
  walker.spawn (position (Vec3 (30, 40, 50)), unit_direction (Vec3 (0, 0, -1)));
  walker.restore (walker_state);
  check_position (walker.state ().body.position, walker_state.body.position);
  check_vector (direction_value (walker.state ().heading),
                direction_value (walker_state.heading));
  MOPPE_CHECK_NEAR (walker.state ().turn.numerical_value_in (one),
                    walker_state.turn.numerical_value_in (one),
                    1e-6f);
  MOPPE_CHECK_NEAR (walker.state ().walk.numerical_value_in (one),
                    walker_state.walk.numerical_value_in (one),
                    1e-6f);
}

MOPPE_TEST (glider_polar_and_flight_use_soaring_quantities) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  const auto ratio =
    mov::Glider::glide_ratio_at (16.0f * airspeed[u::m / u::s]);
  static_assert (std::is_same_v<decltype (ratio), const mov::glide_ratio_t>);
  MOPPE_CHECK (ratio.numerical_value_in (one) > 14.0f);

  mov::Glider glider (surface);
  glider.launch (position (Vec3 (80, 50, 80)),
                 velocity (Vec3 (0, 2, 18)),
                 unit_direction (Vec3 (0, 0, 1)));
  glider.set_turn (0.6f * control_signal[one]);
  const float start_y = position_value (glider.position ())[1];
  const float start_z = position_value (glider.position ())[2];
  // The wing heads into the air it flies through, a little upwind of its
  // track over the ground, and turns from there.
  glider.update (moppe::seconds (1.0f / 60.0f));
  const float start_heading = direction_value (glider.heading ())[0];
  for (int i = 0; i < 60; ++i)
    glider.update (moppe::seconds (1.0f / 60.0f));

  MOPPE_CHECK (position_value (glider.position ())[2] > start_z + 10.0f);
  MOPPE_CHECK (position_value (glider.position ())[1] < start_y + 2.0f);
  MOPPE_CHECK (direction_value (glider.heading ())[0] > start_heading + 0.05f);
  MOPPE_CHECK (glider.air_mass_lift ().numerical_value_in (u::m / u::s) ==
               0.0f);

  mov::Glider landing (surface);
  landing.launch (position (Vec3 (100, 14, 100)),
                  velocity (Vec3 (0, 0, 14)),
                  unit_direction (Vec3 (0, 0, 1)));
  for (int i = 0; i < 1800 && !landing.landed (); ++i)
    landing.update (moppe::seconds (1.0f / 60.0f));
  MOPPE_CHECK (landing.landed ());
  MOPPE_CHECK_NEAR (position_value (landing.position ())[1], 10.75f, 1e-4f);
}

MOPPE_TEST (glider_state_restores_the_flight_computer) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.35f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  mov::Glider glider (surface);
  glider.launch (position (Vec3 (40, 70, 40)),
                 velocity (Vec3 (12, -1, 15)),
                 unit_direction (Vec3 (0, 0, 1)),
                 true);
  glider.set_turn (-0.7f * control_signal[one]);
  glider.set_speed_control (0.8f * control_signal[one]);
  glider.set_flare (true);
  glider.update (seconds (0.25f));
  const mov::Glider::State saved = glider.state ();

  glider.set_turn (1.0f * control_signal[one]);
  glider.set_flare (false);
  glider.update (moppe::seconds (1.0f));
  glider.restore (saved);
  const mov::Glider::State restored = glider.state ();

  check_position (restored.position, saved.position);
  check_velocity (restored.velocity, saved.velocity);
  check_vector (direction_value (restored.heading),
                direction_value (saved.heading));
  MOPPE_CHECK_NEAR (
    radians_value (restored.bank), radians_value (saved.bank), 1e-6f);
  MOPPE_CHECK_NEAR (restored.airspeed.numerical_value_in (u::m / u::s),
                    saved.airspeed.numerical_value_in (u::m / u::s),
                    1e-6f);
  MOPPE_CHECK (restored.flare == saved.flare);
  MOPPE_CHECK (restored.bike_attached == saved.bike_attached);
  MOPPE_CHECK (restored.landed == saved.landed);
}

MOPPE_TEST (dropping_bike_reduces_glider_wing_loading) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  mov::Glider loaded (surface);
  loaded.launch (position (Vec3 (80, 100, 80)),
                 velocity (Vec3 (0, 0, 22)),
                 unit_direction (Vec3 (0, 0, 1)),
                 true);
  mov::Glider light (surface);
  light.restore (loaded.state ());
  MOPPE_CHECK (light.drop_bike ());

  for (int i = 0; i < 480; ++i) {
    loaded.update (moppe::seconds (1.0f / 60.0f));
    light.update (moppe::seconds (1.0f / 60.0f));
  }

  MOPPE_CHECK (loaded.bike_attached ());
  MOPPE_CHECK (!light.bike_attached ());
  MOPPE_CHECK (loaded.airspeed () > light.airspeed ());
  MOPPE_CHECK (loaded.vertical_speed () < light.vertical_speed ());
  MOPPE_CHECK (position_value (loaded.position ())[1] <
               position_value (light.position ())[1]);
}

MOPPE_TEST (deploying_glider_carries_then_drops_motocross) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (200, 20, 200));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;
  game::GameSession session (world, surface);

  game::InputFrame held;
  held.use_held = true;
  game::advance_game_session (
    world, surface, session, held, seconds (1.0f / 60.0f));
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::bike));

  mov::Vehicle::State airborne = session.bike ().state ();
  airborne.position = position (Vec3 (80, 40, 80));
  airborne.velocity = velocity (Vec3 (0, 1, 20));
  airborne.heading = unit_direction (Vec3 (0, 0, 1));
  airborne.airborne_time = seconds (0.3f);
  airborne.fall_top = 40 * u::m;
  session.bike ().restore (airborne);

  game::advance_game_session (
    world, surface, session, held, seconds (1.0f / 60.0f));

  MOPPE_CHECK (session.logic ().m_doing == game::Doing::gliding ());
  MOPPE_CHECK (session.glider ().bike_attached ());
  MOPPE_CHECK (session.can_drop_bike ());
  MOPPE_CHECK_NEAR (length (position_value (session.glider ().position ()) -
                            position_value (session.bike ().position ())),
                    meters_value (mov::Glider::bike_hang),
                    1e-4f);

  game::advance_game_session (
    world, surface, session, held, seconds (1.0f / 60.0f));
  MOPPE_CHECK (session.glider ().bike_attached ());

  game::InputFrame drop;
  drop.use = true;
  game::advance_game_session (
    world, surface, session, drop, seconds (1.0f / 60.0f));
  const Vec3 dropped_position = position_value (session.bike ().position ());

  MOPPE_CHECK (session.logic ().m_doing == game::Doing::gliding ());
  MOPPE_CHECK (!session.glider ().bike_attached ());
  MOPPE_CHECK (!session.can_drop_bike ());

  for (int i = 0; i < 60; ++i)
    game::advance_game_session (
      world, surface, session, game::InputFrame {}, seconds (1.0f / 60.0f));
  MOPPE_CHECK (position_value (session.bike ().position ())[1] <
               dropped_position[1]);
  MOPPE_CHECK (length (position_value (session.glider ().position ()) -
                       position_value (session.bike ().position ())) > 2.0f);
}

MOPPE_TEST (star_state_restores_attraction_and_respawn_state) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (100, 0, 100))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (100, 20, 100));
  world.water_level = 0 * u::m;
  game::Stars stars;
  stars.generate (surface, world, 8);
  const game::Stars::State initial = stars.state ();

  MOPPE_CHECK (stars.update (initial.stars[0].position,
                             game::play_time (0.0),
                             (1.0f / 60.0f) * u::s) == 1);
  MOPPE_CHECK (stars.collected () == 1);
  stars.restore (initial);
  const game::Stars::State restored = stars.state ();

  MOPPE_CHECK (restored.count == 8);
  MOPPE_CHECK (restored.collected == 0);
  check_position (restored.stars[0].position, initial.stars[0].position);
  MOPPE_CHECK_NEAR (restored.stars[0].phase.numerical_value_in (u::deg),
                    initial.stars[0].phase.numerical_value_in (u::deg),
                    1e-6f);
  MOPPE_CHECK_NEAR (seconds_value (restored.stars[0].respawn),
                    seconds_value (initial.stars[0].respawn),
                    1e-6f);
}

MOPPE_TEST (dust_budget_survives_partial_expiry_and_rejected_checkpoints) {
  using namespace moppe;
  game::Dust dust;
  dust.emit ({}, {}, 475, {});
  dust.emit ({}, {}, 20, {}, { .lifetime = .1f * u::s });
  dust.update (.15f * u::s);
  const auto saved = dust.state ();
  dust.emit ({}, {}, 28, {});
  MOPPE_CHECK (dust.emissions ().back ().particle_count == 25);
  dust.restore (saved);
  auto invalid = saved;
  auto& last = invalid.emissions.back ();
  for (auto count : { 0u, 65u, 64u }) {
    last.particle_count = count;
    bool refused = false;
    try {
      dust.restore (invalid);
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    MOPPE_CHECK (refused);
    MOPPE_CHECK (dust.emissions ().size () == saved.emissions.size ());
  }
  dust.emit ({}, {}, 1000, {});
  MOPPE_CHECK (dust.emissions ().back ().particle_count == 25);
  dust.update (1.f * u::s);
  dust.emit ({}, {}, 501, {});
  MOPPE_CHECK (dust.emissions ().size () == 8);
  MOPPE_CHECK (dust.emissions ().back ().particle_count == 52);
}

MOPPE_TEST (dust_state_is_a_bounded_deterministic_emission_log) {
  using namespace moppe;
  game::Dust dust;
  game::Dust::Style style;
  style.lifetime = 2.0f * u::s;
  style.spread = 1.5f * one;
  style.additive = true;
  dust.emit (position (Vec3 (1, 2, 3)),
             velocity (Vec3 (4, 5, 6)),
             90,
             DisplayColor (0.8f, 0.6f, 0.2f),
             style);
  const game::Dust::State saved = dust.state ();
  MOPPE_CHECK (saved.emissions.size () == 2);
  MOPPE_CHECK (saved.emissions[0].particle_count == 64);
  MOPPE_CHECK (saved.emissions[1].particle_count == 26);
  MOPPE_CHECK (saved.emissions[0].id != saved.emissions[1].id);

  dust.update (2.0f * u::s);
  MOPPE_CHECK (dust.state ().emissions.empty ());
  dust.restore (saved);
  const game::Dust::State restored = dust.state ();
  MOPPE_CHECK (restored.emissions.size () == 2);
  MOPPE_CHECK (restored.next_id == saved.next_id);
  MOPPE_CHECK_NEAR (seconds_value (restored.logical_time),
                    seconds_value (saved.logical_time),
                    1e-6f);
  check_position (restored.emissions[0].position, saved.emissions[0].position);
}

MOPPE_TEST (game_state_is_an_independent_value) {
  static_assert (std::is_copy_constructible_v<moppe::game::GameState>);
  static_assert (std::is_copy_assignable_v<moppe::game::GameState>);

  moppe::game::GameState first {};
  first.logic.m_total_time = moppe::game::play_time (12.5);
  first.logic.m_score = 400;
  moppe::game::GameState second = first;
  second.logic.m_total_time = moppe::game::play_time (20.0);
  second.logic.m_score = 900;
  MOPPE_CHECK (first.logic.m_total_time == moppe::game::play_time (12.5));
  MOPPE_CHECK (first.logic.m_score == 400);
}

MOPPE_TEST (game_session_restores_a_same_world_checkpoint) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (200, 20, 200));
  world.water_level = 0 * u::m;

  static_assert (!std::is_copy_constructible_v<game::GameSession>);
  static_assert (!std::is_copy_assignable_v<game::GameSession>);
  static_assert (!std::is_move_constructible_v<game::GameSession>);
  static_assert (!std::is_move_assignable_v<game::GameSession>);

  game::GameSession session (world, surface);
  session.logic ().m_total_time = game::play_time (12.5);
  session.logic ().m_score = 400;
  session.bike ().set_thrust (0.8f * control_signal[one]);
  session.glider ().launch (position (Vec3 (80, 70, 80)),
                            velocity (Vec3 (8, 1, 14)),
                            unit_direction (Vec3 (0, 0, 1)));
  session.glider ().set_turn (0.6f * control_signal[one]);
  session.walker ().spawn (position (Vec3 (3, 4, 5)),
                           unit_direction (Vec3 (1, 0, 0)));
  session.camera ().place (position (Vec3 (8, 9, 10)),
                           position (Vec3 (9, 9, 10)));
  session.stars ().generate (surface, world, 4);
  session.dust ().emit (position (Vec3 (1, 2, 3)),
                        velocity (Vec3 (4, 5, 6)),
                        3,
                        DisplayColor (0.8f, 0.6f, 0.2f));
  const game::GameSession::State saved = session.state ();

  session.logic ().m_total_time = game::play_time (20.0);
  session.logic ().m_score = 900;
  session.bike ().set_thrust (-1.0f * control_signal[one]);
  session.glider ().set_turn (-1.0f * control_signal[one]);
  session.walker ().spawn (position (Vec3 (30, 40, 50)),
                           unit_direction (Vec3 (0, 0, -1)));
  session.camera ().place (position (Vec3 (100, 100, 100)), position (Vec3 ()));
  session.stars ().update (saved.stars.stars[0].position,
                           game::play_time (0.0),
                           (1.0f / 60.0f) * u::s);
  session.dust ().update (1.0f * u::s);
  session.restore (saved);
  const game::GameSession::State restored = session.state ();

  // A checkpoint is a value, not a view into this particular live session.
  // The replacement session is prepared against the same world before its
  // mutable state is restored.
  game::GameSession replacement (world, surface);
  replacement.stars ().generate (surface, world, 4);
  replacement.restore (saved);
  const game::GameSession::State replayed = replacement.state ();

  MOPPE_CHECK (restored.logic.m_total_time == saved.logic.m_total_time);
  MOPPE_CHECK (restored.logic.m_score == saved.logic.m_score);
  MOPPE_CHECK_NEAR (restored.fleet.bike.thrust.numerical_value_in (one),
                    saved.fleet.bike.thrust.numerical_value_in (one),
                    1e-6f);
  check_position (restored.glider.position, saved.glider.position);
  check_vector (direction_value (restored.glider.heading),
                direction_value (saved.glider.heading));
  check_position (restored.walker.body.position, saved.walker.body.position);
  check_position (restored.camera.position, saved.camera.position);
  MOPPE_CHECK (restored.stars.count == saved.stars.count);
  MOPPE_CHECK (restored.stars.collected == saved.stars.collected);
  MOPPE_CHECK (restored.dust.emissions.size () == saved.dust.emissions.size ());
  MOPPE_CHECK (replayed.logic.m_total_time == saved.logic.m_total_time);
  MOPPE_CHECK (replayed.logic.m_score == saved.logic.m_score);
  MOPPE_CHECK_NEAR (replayed.fleet.bike.thrust.numerical_value_in (one),
                    saved.fleet.bike.thrust.numerical_value_in (one),
                    1e-6f);
  check_position (replayed.glider.position, saved.glider.position);
  check_position (replayed.walker.body.position, saved.walker.body.position);
  check_position (replayed.camera.position, saved.camera.position);
  MOPPE_CHECK (replayed.stars.count == saved.stars.count);
  MOPPE_CHECK (replayed.dust.emissions.size () == saved.dust.emissions.size ());
}

MOPPE_TEST (game_session_advance_replays_an_input_tape_on_the_same_world) {
  using namespace moppe;

  using AdvanceGameSession =
    game::GameSessionAdvanceResult (*) (const game::WorldParams&,
                                        const map::SurfaceGeometry&,
                                        game::GameSession&,
                                        const game::InputFrame&,
                                        seconds_t,
                                        const mov::TrunkField*,
                                        const game::GroundCover&,
                                        terrain::WaterView,
                                        std::span<const game::MachineBody>,
                                        const game::Surroundings*);
  static_assert (
    std::is_same_v<decltype (&game::advance_game_session), AdvanceGameSession>);

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (200, 20, 200));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  game::InputFrameAdapter recorder;
  recorder.key (platform::Key::D, true);
  recorder.key (platform::Key::W, true);
  recorder.key (platform::Key::Space, true);
  recorder.key (platform::Key::Tab, true);
  std::vector<game::InputFrame> tape;
  tape.push_back (recorder.take_frame ());
  for (int i = 0; i < 179; ++i)
    tape.push_back (recorder.take_frame ());

  const seconds_t step = seconds (1.0f / 60.0f);
  // The step tends the clock and the camp too, with the world about it.
  const game::Surroundings around { .world = &world,
                                    .surface = &surface,
                                    .day_pace = 0.01 * (si::hour / si::second),
                                    .day_turning = true };
  const auto advance = [&] (game::GameSession& session,
                            const game::InputFrame& frame) {
    game::advance_game_session (
      world, surface, session, frame, step, nullptr, {}, nullptr, {}, &around);
  };
  game::GameSession live (world, surface);
  const game::GameSession::State checkpoint = live.state ();
  for (const game::InputFrame& frame : tape)
    advance (live, frame);
  const game::GameSession::State live_state = live.state ();

  // This must be more than a checkpoint round trip: the recorded keyboard
  // tape drove and steered the bike, while its Tab edge changed the camera.
  MOPPE_CHECK (length2 (position_value (live_state.fleet.bike.position) -
                        position_value (checkpoint.fleet.bike.position)) >
               1.0f);
  MOPPE_CHECK (live_state.logic.m_doing ==
               game::Doing::driving (game::Machine::bike));
  MOPPE_CHECK (live_state.logic.m_cam_mode == game::CAM_FRONT);
  MOPPE_CHECK (live_state.logic.m_odometer > checkpoint.logic.m_odometer);
  MOPPE_CHECK (live_state.logic.m_day_hours > checkpoint.logic.m_day_hours);

  game::GameSession replay (world, surface);
  replay.restore (checkpoint);
  for (const game::InputFrame& frame : tape)
    advance (replay, frame);
  const game::GameSession::State replayed = replay.state ();

  MOPPE_CHECK (replayed.logic.m_doing == live_state.logic.m_doing);
  MOPPE_CHECK (replayed.logic.m_cam_mode == live_state.logic.m_cam_mode);
  MOPPE_CHECK (replayed.logic.m_day_hours == live_state.logic.m_day_hours);
  MOPPE_CHECK_NEAR (replayed.logic.m_odometer.numerical_value_in (u::m),
                    live_state.logic.m_odometer.numerical_value_in (u::m),
                    1e-6f);
  MOPPE_CHECK_NEAR (replayed.logic.m_fov_k.numerical_value_in (one),
                    live_state.logic.m_fov_k.numerical_value_in (one),
                    1e-6f);
  check_position (replayed.fleet.bike.position, live_state.fleet.bike.position);
  check_velocity (replayed.fleet.bike.velocity, live_state.fleet.bike.velocity);
  check_vector (direction_value (replayed.fleet.bike.heading),
                direction_value (live_state.fleet.bike.heading));
  check_position (replayed.camera.position, live_state.camera.position);
  check_position (replayed.camera.target, live_state.camera.target);
  check_velocity (replayed.camera.position_velocity,
                  live_state.camera.position_velocity);
  MOPPE_CHECK (replayed.stars.count == live_state.stars.count);
  MOPPE_CHECK (replayed.stars.collected == live_state.stars.collected);
  MOPPE_CHECK (replayed.dust.next_id == live_state.dust.next_id);
  MOPPE_CHECK (replayed.dust.emissions.size () ==
               live_state.dust.emissions.size ());
  MOPPE_CHECK_NEAR (seconds_value (replayed.dust.logical_time),
                    seconds_value (live_state.dust.logical_time),
                    1e-6f);
}

MOPPE_TEST (walking_and_riding_each_keep_their_own_view) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     moppe::terrain::surface_elevation_point (
                       (0.5f) * 20.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (200, 20, 200));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto press = [&] (bool game::InputFrame::* control) {
    game::InputFrame input;
    input.*control = true;
    game::advance_game_session (world, surface, session, input, step);
  };
  const game::GameLogicState& logic = session.logic ();

  // The game starts on foot in chase view. The bike also starts in chase.
  session.start_on_foot ();
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_CHASE);

  press (&game::InputFrame::toggle_mount);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::bike));
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_CHASE);

  // Pick front view while walking, then first person on the bike.
  // Mounting and dismounting must restore the two choices independently.
  press (&game::InputFrame::toggle_mount);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_CHASE);
  press (&game::InputFrame::cycle_camera);
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_FRONT);
  press (&game::InputFrame::toggle_mount);
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_CHASE);
  press (&game::InputFrame::cycle_camera);
  press (&game::InputFrame::cycle_camera);
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_HELMET);
  press (&game::InputFrame::toggle_mount);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_FRONT);
  press (&game::InputFrame::toggle_mount);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::bike));
  MOPPE_CHECK (logic.m_cam_mode == game::CAM_HELMET);
}

MOPPE_TEST (the_helicopter_is_boarded_flown_and_left_only_near_the_ground) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto run = [&] (game::InputFrame input, float seconds_held) {
    for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = false;
    }
  };
  const game::GameLogicState& logic = session.logic ();

  session.start_on_foot ();
  // Away from the bike and the jeep, a few steps from the helicopter.
  session.helicopter ().place (position (Vec3 (180, 0, 180)),
                               unit_direction (Vec3 (0, 0, 1)));
  session.walker ().spawn (position (Vec3 (178, 10.1f, 180)),
                           unit_direction (Vec3 (0, 0, 1)));
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::helicopter);
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::jeep);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::helicopter));

  // Spooled up, Space climbs it away; up there, F jumps out into freefall,
  // ready to open the parachute.
  run ({}, 4.0f);
  run ({ .boost = 1.0f * proportion[one] }, 3.0f);
  MOPPE_CHECK (session.helicopter ().altitude ().numerical_value_in (u::m) >
               10.0f);
  MOPPE_CHECK (!session.can_step_out_of_helicopter ());

  // Through the windscreen, follow the nose through a dive. The chase
  // camera still follows the horizontal heading from behind.
  session.logic ().m_cam_mode = game::CAM_HELMET;
  run ({ .drive = 1.f * control_signal[one] }, 1.f);
  const auto nose = session.helicopter ().forward ();
  MOPPE_CHECK (direction_value (nose)[1] < -.06f);
  const auto pilot = session.camera_rig ();
  MOPPE_CHECK_NEAR (
    dot (direction_value (nose), direction_value (pilot.ahead)), 1.f, .001f);
  MOPPE_CHECK ((pilot.eye - logic.m_fp_eye).magnitude () < .01f * u::m);
  session.logic ().m_cam_mode = game::CAM_CHASE;
  MOPPE_CHECK_NEAR (
    direction_value (session.camera_rig ().ahead)[1], 0.f, .001f);

  // Shift brings it down, and on the ground F steps out cleanly.
  run ({ .run = true }, 25.0f);
  MOPPE_CHECK (session.helicopter ().grounded ());
  MOPPE_CHECK (session.can_step_out_of_helicopter ());
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (position_value (session.walker ().position ())[1] < 12.0f);
}

MOPPE_TEST (the_helicopter_hooks_the_machine_it_hovers_over) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto run = [&] (game::InputFrame input, float seconds_held) {
    for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = false;
    }
  };
  const game::GameLogicState& logic = session.logic ();

  session.start_on_foot ();
  session.caddy ().place (position (Vec3 (40, 0, 40)),
                          unit_direction (Vec3 (0, 0, 1)));
  session.helicopter ().place (position (Vec3 (128, 0, 128)),
                               unit_direction (Vec3 (0, 0, 1)));
  // The heaviest machine, standing well off to one side of the hook.
  session.tractor ().place (position (Vec3 (122, 0, 129)),
                            unit_direction (Vec3 (1, 0, 0)));
  session.walker ().spawn (position (Vec3 (126, 10.1f, 128)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::helicopter));
  // Nothing comes along by itself, nor is hooked from the ground.
  MOPPE_CHECK (!logic.m_sling.hooked);
  MOPPE_CHECK (!session.hook_within_reach ());

  // A few metres up, the tractor is in reach, though not under the hook.
  run ({}, 4.0f);
  for (int i = 0;
       i < 600 &&
       session.helicopter ().altitude ().numerical_value_in (u::m) < 4.0f;
       ++i)
    run ({ .boost = 1.0f * proportion[one] }, 1.0f / 60.0f);
  MOPPE_CHECK (session.hook_within_reach () == game::Machine::tractor);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_sling.hooked);
  MOPPE_CHECK (logic.m_sling.load == game::Machine::tractor);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::helicopter));

  // Up it goes, the tractor hanging under it.
  run ({ .boost = 1.0f * proportion[one] }, 8.0f);
  run ({}, 4.0f);
  const float under = position_value (session.helicopter ().position ())[1] -
                      position_value (session.tractor ().position ())[1];
  MOPPE_CHECK (position_value (session.tractor ().position ())[1] > 15.0f);
  MOPPE_CHECK (under > 7.0f && under < 14.0f);
  // Flown on, it follows.
  run ({ .drive = 1.0f * control_signal[one] }, 4.0f);
  MOPPE_CHECK (length (position_value (session.tractor ().position ()) -
                       position_value (session.helicopter ().position ())) <
               14.0f);

  // Let go of, it falls back to the ground, and the helicopter flies on.
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (!logic.m_sling.hooked);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::helicopter));
  run ({}, 8.0f);
  MOPPE_CHECK (position_value (session.tractor ().position ())[1] < 12.0f);
  MOPPE_CHECK (session.helicopter ().altitude ().numerical_value_in (u::m) >
               5.0f);
}

MOPPE_TEST (the_crane_truck_lifts_a_jeep_round_and_sets_it_down) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const game::GameLogicState& logic = session.logic ();
  const auto& crane = logic.m_equip.crane_truck;
  const auto run = [&] (game::InputFrame input, seconds_t held) {
    for (int i = 0; i < static_cast<int> (seconds_value (held) * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = input.use = input.hang_hammock = false;
    }
  };
  const auto height = [&] (game::Machine machine) {
    return y_of (session.machine_body (machine).position);
  };

  session.crane_truck ().place (position (Vec3 (128, 10, 128)),
                                unit_direction (Vec3 (0, 0, 1)));
  // Off to the truck's left, level with its turntable at z = 126.3.
  session.jeep ().place (position (Vec3 (134, 10, 126.3f)),
                         unit_direction (Vec3 (0, 0, 1)));
  session.set_mode (game::Doing::driving (game::Machine::crane_truck));
  run ({}, seconds (2.0f));
  const meters_t jeep_stood = height (game::Machine::jeep);
  const position_t truck_stood = session.crane_truck ().position ();

  // Set up, the levers move the crane and not the truck. Steering left
  // brings the boom round over the left side.
  run ({ .use = true }, seconds (5.0f));
  MOPPE_CHECK (game::operating_crane (session));
  for (int i = 0; i < 900 && radians_value (crane.slew) < 1.5f; ++i)
    run ({ .turn = -1.0f * control_signal[one] }, seconds (1.0f / 30.0f));
  run ({}, seconds (2.0f));
  for (int i = 0; i < 900 && x_of (game::crane_hook (session)) < 133.9f * u::m;
       ++i)
    run ({ .drive = 1.0f * control_signal[one] }, seconds (1.0f / 30.0f));
  MOPPE_CHECK (!game::crane_load_within_reach (session));
  for (int i = 0; i < 900 && !game::crane_load_within_reach (session); ++i)
    run ({ .run = true }, seconds (1.0f / 30.0f));
  run ({ .run = true }, seconds (0.5f));
  MOPPE_CHECK (game::crane_load_within_reach (session) == game::Machine::jeep);

  run ({ .toggle_mount = true }, seconds (0.1f));
  MOPPE_CHECK (crane.load == game::Machine::jeep);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::crane_truck));
  run ({ .boost = 1.0f * proportion[one] }, seconds (3.0f));
  MOPPE_CHECK (height (game::Machine::jeep) > jeep_stood + 1.5f * u::m);

  const auto lifted = session.state ();

  // Steering right carries it back over the front of the truck, which
  // has not moved.
  for (int i = 0; i < 900 && radians_value (crane.slew) > 0.13f; ++i)
    run ({ .turn = 1.0f * control_signal[one] }, seconds (1.0f / 30.0f));
  run ({}, seconds (6.0f));
  const position_t carried = session.jeep ().position ();
  MOPPE_CHECK (abs (x_of (carried) - 128.0f * u::m) < 1.5f * u::m);
  MOPPE_CHECK (z_of (carried) > 131.0f * u::m);
  MOPPE_CHECK ((session.crane_truck ().position () - truck_stood).magnitude () <
               0.2f * u::m);

  // Out past the bumper and down, it stands on its wheels again.
  run ({ .drive = 1.0f * control_signal[one] }, seconds (5.0f));
  run ({ .run = true }, seconds (6.0f));
  MOPPE_CHECK (crane.stretch < 0.0f * u::m);
  run ({ .toggle_mount = true }, seconds (1.0f));
  MOPPE_CHECK (!crane.load);
  MOPPE_CHECK (abs (height (game::Machine::jeep) - jeep_stood) < 0.15f * u::m);
  MOPPE_CHECK (direction_value (session.jeep ().up ())[1] > 0.95f);

  // Packed up, it is a truck again.
  run ({ .hang_hammock = true }, seconds (14.0f));
  MOPPE_CHECK (!crane.working ());
  run ({ .drive = -1.0f * control_signal[one] }, seconds (3.0f));
  MOPPE_CHECK (z_of (session.crane_truck ().position ()) < 126.0f * u::m);

  // Reset with the jeep aloft. Keep it over its landing spot until
  // the wheels take the load, even if the driver presses R twice.
  session.restore (lifted);
  const auto bearing = crane.slew;
  const auto reach = crane.reach;
  const auto line = crane.line;
  const bool lights = crane.lights_on;
  run ({ .hang_hammock = true }, seconds (.1f));
  run ({ .hang_hammock = true }, seconds (.1f));
  MOPPE_CHECK (!crane.rigged && crane.load && crane.line > line);
  MOPPE_CHECK (crane.slew == bearing && crane.reach == reach);
  for (int i = 0; i < 720 && crane.load; ++i)
    run ({}, step);
  MOPPE_CHECK (!crane.load && crane.working ());
  MOPPE_CHECK (abs (height (game::Machine::jeep) - jeep_stood) < .2f * u::m);
  run ({ .hang_hammock = true }, seconds (.1f));
  MOPPE_CHECK (!crane.working () && crane.lights_on == lights);
  MOPPE_CHECK (crane.slew == radians_t {} && crane.reach == proportion_t {});
  MOPPE_CHECK (crane.line == game::CraneTruckEquip::stowed_line);
  MOPPE_CHECK (crane.stretch == meters_t {});
  run ({ .hang_hammock = true }, seconds (.1f));
  MOPPE_CHECK (crane.lights_on != lights);

  // The driver can also cancel a setup before the boom reaches height.
  run ({ .use = true }, seconds (1.f));
  MOPPE_CHECK (crane.rigged && !game::operating_crane (session));
  run ({ .hang_hammock = true }, seconds (2.f));
  MOPPE_CHECK (!crane.working () && crane.lights_on != lights);
}

MOPPE_TEST (the_tractor_is_driven_off_and_climbed_down_from) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto run = [&] (game::InputFrame input, float seconds_held) {
    for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = false;
    }
  };
  const game::GameLogicState& logic = session.logic ();

  session.start_on_foot ();
  // Away from everything else, a couple of steps from the tractor.
  session.tractor ().place (position (Vec3 (60, 0, 180)),
                            unit_direction (Vec3 (0, 0, 1)));
  session.walker ().spawn (position (Vec3 (62, 10.1f, 180)),
                           unit_direction (Vec3 (0, 0, 1)));
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::tractor);
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::jeep);
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::helicopter);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::tractor));

  // W drives it off, no faster than a tractor goes.
  run ({ .drive = 1.0f * control_signal[one] }, 5.0f);
  MOPPE_CHECK (position_value (session.tractor ().position ())[2] > 195.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) <
               33.0f);

  // Space brings it to a stand, and F climbs down beside it.
  run ({ .boost = 1.0f * proportion[one] }, 3.0f);
  MOPPE_CHECK (length (velocity_value (session.tractor ().velocity ())) < 0.5f);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  const Vec3 apart = position_value (session.walker ().position ()) -
                     position_value (session.tractor ().position ());
  MOPPE_CHECK (length (apart) < 3.0f);
}

MOPPE_TEST (touring_skis_press_independent_tracks_with_breaks_at_jumps) {
  using namespace moppe;
  using namespace moppe::game;
  WalkerPose w;
  w.runners.kind = Walker::Runners::skis;
  w.stride_speed = 12.f * u::m / u::s;
  SkiTrail trail;
  SnowPack snow;
  Dust dust;
  const auto advance = [&] (meters_t z) {
    w.position = at_height (plan_position (4.f * u::m, z), .0f * u::m);
    trail.cut (w, snow, 1.f * proportion[one], &dust);
  };
  advance (3.f * u::m);
  advance (4.f * u::m);
  const auto moved = snow.revision ();
  MOPPE_CHECK (moved == 2);
  advance (4.f * u::m);
  MOPPE_CHECK (snow.revision () == moved);
  w.grounded = false;
  advance (5.f * u::m);
  w.grounded = true;
  advance (6.f * u::m);
  MOPPE_CHECK (snow.revision () == moved);
  w.runners.brake = 1.f * proportion[one];
  advance (7.f * u::m);
  advance (27.f * u::m);
  MOPPE_CHECK (snow.revision () == moved + 2);
  std::vector<std::uint8_t> image;
  MOPPE_CHECK (snow.read ({ 0, 0 }, image));
  const auto height = [&] (int x, int z) {
    return image.at (z * SnowPack::pixels + x);
  };
  MOPPE_CHECK (height (48, 38) < 112 && height (51, 38) < 112);
  MOPPE_CHECK (height (49, 38) >= 125 && height (50, 38) >= 125);
  for (int x = 42; x < 58; ++x)
    MOPPE_CHECK (height (x, 60) == 128 && height (x, 130) == 128);
  MOPPE_CHECK (
    std::ranges::any_of (dust.state ().emissions, [] (const auto& e) {
      return e.style.powder && e.style.flake;
    }));
  dust.update (2.f * u::s);
  w.grounded = false;
  w.airborne = .56f * u::s;
  advance (33.f * u::m);
  w.grounded = true;
  w.airborne = {};
  advance (33.4f * u::m);
  MOPPE_CHECK (snow.revision () == moved + 4);
  const auto burst = dust.state ();
  MOPPE_CHECK (burst.emissions.size () == 4);
  for (const auto& e : burst.emissions)
    MOPPE_CHECK (e.style.powder && y_of (e.position) > .035f * u::m);
  advance (33.4f * u::m);
  MOPPE_CHECK (dust.state ().next_id == burst.next_id);
}

MOPPE_TEST (boots_press_at_footfall_even_when_the_network_skips_the_strike) {
  using namespace moppe;
  using namespace moppe::game;
  SnowTrail trail;
  SnowPack pack;
  WalkerPose w;
  w.heading = unit_direction (Vec3 (0, 0, 1));
  w.stride_speed = 2.f * u::m / u::s;
  w.velocity = velocity (Vec3 (0, 0, 2));
  const auto step = [&] (meters_t z, proportion_t cycle) {
    w.position = at_height (plan_position (4.f * u::m, z), 10.f * u::m);
    w.stride_phase = cycle;
    press_snow_tracks (pack,
                       trail,
                       Doing::on_foot (),
                       w.position,
                       w.heading,
                       w.grounded,
                       1.f * proportion[one],
                       &w);
  };
  step (3.f * u::m, .0f * proportion[one]);
  step (3.2f * u::m, .12f * proportion[one]);
  MOPPE_CHECK (pack.revision () == 1 && trail.left);
  step (3.4f * u::m, .19f * proportion[one]);
  step (3.6f * u::m, .37f * proportion[one]);
  MOPPE_CHECK (pack.revision () == 1);
  step (3.94f * u::m, .60f * proportion[one]);
  MOPPE_CHECK (pack.revision () == 2 && !trail.left);
  w.grounded = false;
  step (4.7f * u::m, .07f * proportion[one]);
  w.grounded = true;
  step (14.2f * u::m, .60f * proportion[one]);
  MOPPE_CHECK (pack.revision () == 2);
}

MOPPE_TEST (ski_bindings_settle_once_even_without_a_run_up) {
  using namespace moppe;
  using namespace moppe::game;
  WalkerPose w;
  w.runners.kind = Walker::Runners::skis;
  w.position = position (Vec3 (4, 0, 4));
  w.heading = unit_direction (Vec3 (0, 0, 1));
  SkiTrail trail;
  SnowPack pack;
  Dust dust;
  const auto stand = [&] { trail.cut (w, pack, 1.f * proportion[one], &dust); };
  stand ();
  MOPPE_CHECK (pack.revision () == 2);
  std::vector<std::uint8_t> image;
  MOPPE_CHECK (pack.read ({ 0, 0 }, image));
  for (int z : { 46, 50, 54 }) {
    const auto at = [&] (int x) { return image.at (z * SnowPack::pixels + x); };
    MOPPE_CHECK (at (48) < 112 && at (51) < 112);
    MOPPE_CHECK (at (49) >= 122 && at (50) >= 122);
  }
  for (int i = 0; i < 10; ++i)
    stand ();
  MOPPE_CHECK (pack.revision () == 2);
  MOPPE_CHECK (dust.state ().emissions.empty ());
}

MOPPE_TEST (an_edged_ski_pushes_a_broken_bank_outside_the_cut) {
  using namespace moppe;
  using namespace moppe::game;
  // A cut along a tile boundary and across the end of another tile.
  // Read the same crossing twice with the texture window moved.
  const auto stamp = [] (int side) {
    SnowPack snow;
    std::vector<std::uint8_t> first, second;
    const auto edge = [&] {
      snow.press (plan_position (5.12f * u::m, 2.f * u::m),
                  plan_position (5.12f * u::m, 8.f * u::m),
                  .11f * u::m,
                  .083f * u::m,
                  -1.f * u::m,
                  side * control_signal[one]);
    };
    edge ();
    MOPPE_CHECK (snow.read ({ 0, 0 }, first));
    edge ();
    MOPPE_CHECK (snow.read ({ 0, 0 }, second));
    MOPPE_CHECK (first == second);
    MOPPE_CHECK (snow.read ({ -1, -1 }, second));
    int left = 0, right = 0, high = 0, low = 255;
    for (int z = 29; z <= 95; ++z) {
      for (int x = 58; x < 70; ++x) {
        const auto h = first.at (z * SnowPack::pixels + x);
        MOPPE_CHECK (h == second.at ((z + SnowPack::tile) * SnowPack::pixels +
                                     x + SnowPack::tile));
        if (x == 63 || x == 64)
          MOPPE_CHECK (h < 98);
        if (h > 128)
          (x < 64 ? left : right) += h - 128;
        if (x == (side < 0 ? 61 : 66)) {
          high = std::max (high, int (h));
          low = std::min (low, int (h));
        }
      }
    }
    MOPPE_CHECK (high - low > 9);
    MOPPE_CHECK (side < 0 ? left > 2 * right : right > 2 * left);
  };
  stamp (1);
  stamp (-1);
}

MOPPE_TEST (tyre_pressure_and_packing_control_how_far_the_track_yields) {
  using namespace moppe;
  using namespace moppe::game;
  TyreLoad wheel { .half_width = .065f * u::m,
                   .radius = .29f * u::m,
                   .force = 850.f * u::N,
                   .yield = .017f * u::m };
  const auto pressure = wheel.pressure ();
  MOPPE_CHECK (pressure > 81000.f * si::pascal &&
               pressure < 83000.f * si::pascal);
  const auto trail = wheel.imprint ();
  MOPPE_CHECK (trail.depth > .009f * u::m && trail.depth < .010f * u::m);
  wheel.wear = 1.f * proportion[one];
  MOPPE_CHECK (wheel.imprint ().depth < trail.depth);
  wheel.wear = {};
  wheel.yield = .013f * u::m;
  const auto track = wheel.imprint ();
  wheel.yield = .006f * u::m;
  const auto gravel = wheel.imprint ();
  MOPPE_CHECK (gravel.depth < track.depth && track.depth < trail.depth);
  wheel.yield = .017f * u::m;
  wheel.skid = 1.f * proportion[one];
  const auto slide = wheel.imprint ();
  MOPPE_CHECK (slide.depth > trail.depth && slide.berm > 2.f * trail.berm);
  wheel.skid = {};
  wheel.half_width *= 2.f;
  MOPPE_CHECK (2.f * wheel.pressure () == pressure);
  MOPPE_CHECK (wheel.imprint ().depth < trail.depth);
  wheel.force *= 2.f;
  MOPPE_CHECK (wheel.imprint () == trail);
  wheel.force *= 100.f;
  MOPPE_CHECK (wheel.imprint ().depth == .016f * u::m);
  wheel.half_width = .004f * u::m;
  MOPPE_CHECK (wheel.imprint ().depth <= .20f * wheel.half_width);
  wheel.force = {};
  MOPPE_CHECK (wheel.imprint () == render::RutSection {});
}

MOPPE_TEST (a_tyre_sinks_by_what_the_way_is_made_of) {
  using namespace moppe;
  using namespace moppe::game;
  const terrain::BedGround plain;
  const auto walk = top_course_yield (.85f * u::m, plain);
  const auto track = top_course_yield (1.8f * u::m, plain);
  const auto road = top_course_yield (3.f * u::m, plain);
  MOPPE_CHECK (road < track && track < walk && walk < .02f * u::m);
  const auto between = top_course_yield (2.4f * u::m, plain);
  MOPPE_CHECK (road < between && between < track);
  auto mire = plain, till = plain, slab = plain;
  mire.damp = 1.f * proportion[one];
  till.stone = 1.f * proportion[one];
  slab.rock = 1.f * proportion[one];
  MOPPE_CHECK (top_course_yield (1.8f * u::m, mire) > 1.2f * track);
  MOPPE_CHECK (top_course_yield (1.8f * u::m, till) < .8f * track);
  MOPPE_CHECK (top_course_yield (1.8f * u::m, slab) < .1f * track);
}

MOPPE_TEST (tyre_rolling_work_follows_the_soil_moved_per_metre) {
  using namespace moppe;
  using namespace moppe::game;
  TyreLoad wheel { .half_width = .065f * u::m,
                   .radius = .29f * u::m,
                   .force = 850.f * u::N,
                   .yield = .017f * u::m };
  const auto trail = wheel.resistance ();
  const newtons_t loss = trail * wheel.force;
  MOPPE_CHECK (loss > 20.f * u::N && loss < 21.f * u::N);
  wheel.wear = 1.f * proportion[one];
  MOPPE_CHECK (wheel.resistance () < trail);
  wheel.wear = {};
  wheel.yield = .006f * u::m;
  const newtons_t gravel = wheel.resistance () * wheel.force;
  MOPPE_CHECK (gravel > 7.f * u::N && gravel < 8.f * u::N);
  wheel.yield = {};
  MOPPE_CHECK (wheel.resistance () == rolling_resistance_t {});
  wheel.yield = .017f * u::m;
  constexpr auto cap = .025f * isq::rolling_resistance_factor[one];
  for (const scale_factor_t scale : { .1f * scale_factor[one],
                                      1.f * scale_factor[one],
                                      10.f * scale_factor[one] }) {
    const auto size = scale.numerical_value_in (one);
    wheel.half_width = size * .065f * u::m;
    wheel.radius = size * .29f * u::m;
    wheel.force = size * size * size * 850.f * u::N;
    MOPPE_CHECK (wheel.resistance () > rolling_resistance_t {});
    MOPPE_CHECK (wheel.resistance () <= cap);
  }
  wheel.force = {};
  MOPPE_CHECK (wheel.resistance () == rolling_resistance_t {});
}

MOPPE_TEST (tyre_ruts_balance_the_mass_of_the_bed_and_both_berms) {
  using namespace moppe;
  using namespace moppe::game;
  constexpr meters_t w = .065f * u::m;
  constexpr meters_t run = 1.f * u::m;
  TyreLoad wheel { .half_width = w,
                   .radius = .29f * u::m,
                   .force = 850.f * u::N,
                   .yield = .017f * u::m };
  const auto rolling = wheel.imprint ();
  wheel.skid = 1.f * proportion[one];
  const auto sliding = wheel.imprint ();
  const render::TyreMark pass { .from = plan_position (0, 0),
                                .to = plan_position (meters_t {}, run),
                                .half_width = w,
                                .entry = rolling,
                                .exit = sliding };
  // Integrate a metre of each local section as slip changes. A loose
  // volume equal to the ridge volumes leaves the trench. The remaining
  // deficit is pore space, so the bed gets denser and total mass holds.
  constexpr int bins = 512;
  constexpr meters_t dx = 4.f * w / float (bins);
  constexpr square_meters_t strip = run * dx;
  for (int j = 0; j <= 4; ++j) {
    const auto t = .25f * float (j);
    const meters_t along = t * run;
    const meters_t depth = (1.f - t) * rolling.depth + t * sliding.depth;
    const meters_t berm = (1.f - t) * rolling.berm + t * sliding.berm;
    const auto sample = [&] (meters_t side) {
      return sample_tyre_mark (pass, along, side);
    };
    const auto bed = sample (meters_t {});
    MOPPE_CHECK (abs (bed.offset + depth) < .000001f * u::m);
    MOPPE_CHECK (bed.density > TyreSoil::loose);
    MOPPE_CHECK (bed.density < 1.25f * TyreSoil::loose);
    MOPPE_CHECK (sample (1.5f * w).density == TyreSoil::loose);
    MOPPE_CHECK (abs (sample (-1.5f * w).offset - berm) < .000001f * u::m);
    MOPPE_CHECK (sample (2.f * w).offset == meters_t {});
    cubic_meters_t removed {}, left {}, right {};
    kilograms_t mass_change {};
    for (int i = 0; i < bins; ++i) {
      const auto x = (float (i) + .5f) * dx - 2.f * w;
      const auto soil = sample (x);
      const cubic_meters_t change = strip * soil.offset;
      if (change < cubic_meters_t {})
        removed -= change;
      else if (x > meters_t {})
        left += change;
      else
        right += change;
      const auto after = strip * (TyreSoil::layer + soil.offset);
      mass_change +=
        soil.density * after - TyreSoil::loose * (TyreSoil::layer * strip);
    }
    const auto cut = (16.f / 15.f) * w * depth * run;
    const auto ridge = (8.f / 15.f) * w * berm * run;
    MOPPE_CHECK (abs (removed - cut) < .00002f * cut);
    MOPPE_CHECK (abs (left - ridge) < .00002f * ridge);
    MOPPE_CHECK (abs (right - ridge) < .00002f * ridge);
    MOPPE_CHECK (abs (mass_change) < .00001f * u::kg);
    if (j == 0) {
      wheel.skid = {};
      // Integrate the compression and lateral work over a metre
      // of the actual rut, independently of the closed form.
      const auto volume =
        .5f * (removed - left - right) + .25f * (left + right);
      const auto work = volume * wheel.pressure ();
      const auto applied = wheel.resistance () * wheel.force * run;
      MOPPE_CHECK (abs (work - applied) < .00004f * work);
    }
    const auto pore_loss = (removed - left - right) / removed;
    if (j == 0 || j == 4)
      MOPPE_CHECK (abs (pore_loss - (j ? .3f : .6f) * one) < .00002f * one);
    for (auto x : { -.5f * w, .4f * w, 1.2f * w, 1.75f * w }) {
      constexpr auto h = .00002f * u::m;
      const auto slope = quantity_cast<grade> (
        (sample (x + h).offset - sample (x - h).offset) / (2.f * h));
      MOPPE_CHECK (abs (sample (x).crossfall - slope) < .0002f * grade[one]);
    }
  }
}

MOPPE_TEST (tyre_stations_follow_the_wheel_through_bends_and_stops) {
  using namespace moppe;
  using namespace moppe::game;
  TyreTrace trace;
  TyreLoad tyre { .half_width = .065f * u::m,
                  .radius = .29f * u::m,
                  .force = 850.f * u::N,
                  .yield = .017f * u::m };
  const auto wheel = [&] (plan_position_t at, proportion_t skid = {}) {
    tyre.skid = skid;
    trace.roll (Machine::bike, at, tyre);
  };
  wheel (plan_position (79999.75f, 20));
  wheel (plan_position (80000, 20));
  wheel (plan_position (80000.25f, 20));
  wheel (plan_position (80000.25f, 20.25f), 1.f * proportion[one]);
  MOPPE_CHECK (trace.marks ().size () == 2);
  MOPPE_CHECK (trace.marks ()[1].station == .5f * u::m);
  MOPPE_CHECK (trace.marks ()[1].skid == 1.f * proportion[one]);
  MOPPE_CHECK (trace.marks ()[1].entry == trace.marks ()[0].exit);
  MOPPE_CHECK (trace.marks ()[1].exit.berm > trace.marks ()[1].entry.berm);
  const auto parked = trace;
  for (int i = 0; i < 80; ++i)
    wheel (plan_position (80000.25f, 20.25f + .01f * float (i % 2)));
  MOPPE_CHECK (trace == parked);
  trace.lift ();
  wheel (plan_position (80000.25f, 21));
  wheel (plan_position (80000.25f, 21.5f));
  MOPPE_CHECK (trace.marks ().back ().station == meters_t {});
  MOPPE_CHECK (z_of (trace.marks ().back ().from) == 21.f * u::m);
  wheel (plan_position (5, 5));
  MOPPE_CHECK (trace.marks ().size () == 3);
  for (int i = 1; i <= 63; ++i)
    wheel (plan_position (5, 5 + float (i) * .5f));
  const auto tail = trace.marks ();
  MOPPE_CHECK (tail.size () == 40);
  MOPPE_CHECK (tail.back ().station == 4.f * u::m);
  MOPPE_CHECK (length (tail.back ().to - tail.front ().from) == 20.f * u::m);
  tyre.half_width *= 2.f;
  tyre.radius *= 2.f;
  for (int i = 0; i <= 19; ++i)
    wheel (plan_position (10, float (i)));
  MOPPE_CHECK (trace.marks ().back ().station == meters_t {});
}

MOPPE_TEST (tyre_marks_only_follow_the_grounded_bike_on_loose_ways) {
  using namespace moppe;
  using namespace moppe::game;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  const auto h = terrain::surface_elevation_point (10.f * u::m);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface), h);
  map::rebuild_geometry (surface);
  terrain::RoadNetwork network;
  for (int i = 1; i <= 3; ++i) {
    auto& way = network.roads.emplace_back ();
    if (i == 1)
      way.kind = terrain::Road::Kind::Footpath;
    if (i == 2)
      way.tier = terrain::WayTier::Highway;
    for (int z = 10; z <= 210; z += 5) {
      way.points.push_back (plan_position (50.f * i, float (z)));
      way.heights.push_back (h);
    }
    if (i == 3)
      way.bridges.push_back ({ 0, 40 });
  }
  const terrain::RoadSurface ways (network,
                                   plan_extent (256.f * u::m, 256.f * u::m));
  mov::attach_roads (surface, &ways);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = 65;
  world.water_level = meters_t {};
  GameSession session (world, surface);
  auto& bike = session.bike ();
  auto& trace = session.logic ().m_tyre_trace;
  const auto ride = [&] (int ticks, GroundCover ground = {}) {
    for (int i = 0; i < ticks; ++i)
      advance_game_session (world,
                            surface,
                            session,
                            { .drive = 1.f * control_signal[one] },
                            seconds (1.f / 60.f),
                            nullptr,
                            ground);
  };
  const auto start = [&] (meters_t x, meters_t y) {
    const auto at = at_height (plan_position (x, 35.f * u::m), y);
    bike.reset (position_value (at));
    bike.set_heading (Vec3 (0, 0, 1));
  };
  start (50.f * u::m, 11.f * u::m);
  ride (100);
  MOPPE_CHECK (!trace.marks ().empty ());
  MOPPE_CHECK (trace.marks ().back ().exit.depth > meters_t {});
  MOPPE_CHECK (trace.marks ().back ().exit.berm > meters_t {});
  const auto hub = bike.state ().rigid.rear_wheel.position.rounded ();
  MOPPE_CHECK_NEAR (
    meters_value (z_of (trace.marks ().back ().to)), hub[2], .08f);
  MOPPE_CHECK (session.logic ().m_snow.revision () == 0);
  const auto saved = session.state ();
  const auto kept = saved.logic.m_tyre_trace.marks ();
  ride (15, { .snow = 1.f * proportion[one] });
  MOPPE_CHECK (std::ranges::equal (trace.marks (), kept));
  MOPPE_CHECK (session.logic ().m_snow.revision () > 0);
  session.restore (saved);
  MOPPE_CHECK (trace == saved.logic.m_tyre_trace);
  session.set_mode (Doing::on_foot ());
  session.set_mode (Doing::driving (Machine::bike));
  trace.roll (Machine::bike,
              plan_position (50, hub[2] + .5f),
              { .half_width = .065f * u::m,
                .radius = .29f * u::m,
                .force = 850.f * u::N,
                .yield = .017f * u::m });
  MOPPE_CHECK (std::ranges::equal (trace.marks (), kept));
  start (50.f * u::m, 30.f * u::m);
  ride (15);
  MOPPE_CHECK (std::ranges::equal (trace.marks (), kept));
  for (auto x : { 100.f, 150.f, 200.f }) {
    start (x * u::m, 11.f * u::m);
    ride (70);
    MOPPE_CHECK (std::ranges::equal (trace.marks (), kept));
  }
  mov::attach_roads (surface, nullptr);
}

MOPPE_TEST (a_snowmobile_packs_two_runners_and_a_belt_only_in_snow) {
  using namespace moppe;
  using namespace moppe::game;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (10.0f * u::m));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.water_level = meters_t {};
  GameSession session (world, surface);
  auto& sled = session.fleet ().snowmobile;
  const auto forward = unit_direction (Vec3 (0, 0, 1));
  sled.place (position (Vec3 (12, 10, 5)), forward);
  session.start_on_foot ();
  session.walker ().spawn (position (Vec3 (13, 10.1f, 5)), forward);
  const auto step = [&] (InputFrame input, proportion_t powder) {
    advance_game_session (world,
                          surface,
                          session,
                          input,
                          seconds (1.0f / 60),
                          nullptr,
                          { .snow = powder });
  };
  step ({ .toggle_mount = true }, {});
  MOPPE_CHECK (session.logic ().m_doing ==
               Doing::driving (Machine::snowmobile));
  const InputFrame gas { .drive = 1.0f * control_signal[one] };
  for (int i = 0; i < 90; ++i)
    step (gas, {});
  MOPPE_CHECK (session.logic ().m_snow.revision () == 0);
  const auto start = position_value (sled.position ());
  for (int i = 0; i < 150; ++i)
    step (gas, 1.0f * proportion[one]);
  MOPPE_CHECK (position_value (sled.position ())[2] > start[2] + 7.0f);
  std::vector<std::uint8_t> image;
  MOPPE_CHECK (session.logic ().m_snow.read ({ 0, 0 }, image));
  const auto sample = [&] (meters_t x, meters_t z) {
    const auto col = int ((x / SnowPack::spacing).numerical_value_in (one));
    const auto row = int ((z / SnowPack::spacing).numerical_value_in (one));
    return image.at (row * SnowPack::pixels + col);
  };
  const auto at = [&] (float offset) {
    return sample ((start[0] + offset) * u::m, (start[2] + 4) * u::m);
  };
  MOPPE_CHECK (at (0) < 80 && at (-0.48f) < 115 && at (0.48f) < 115);
  MOPPE_CHECK (at (0.31f) > 128 && at (1.0f) == 128);
  MOPPE_CHECK (std::ranges::any_of (
    session.dust ().state ().emissions,
    [] (const auto& e) { return e.style.powder && e.style.flake; }));
  InputFrame turn = gas;
  turn.turn = 1.0f * control_signal[one];
  for (int i = 0; i < 120; ++i)
    step (turn, 1.0f * proportion[one]);
  MOPPE_CHECK (direction_value (sled.forward ())[0] < -0.2f);
  for (int i = 0; i < 240; ++i)
    step ({ .boost = 1.0f * proportion[one] }, 1.0f * proportion[one]);
  MOPPE_CHECK (length (velocity_value (sled.velocity ())) < 0.6f);
  step ({ .toggle_mount = true }, {});
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());

  // Cross untouched snow on foot. The boots alternate instead of
  // ploughing two uninterrupted parallel lines.
  session.walker ().spawn (position (Vec3 (4, 10, 4)), forward);
  for (int i = 0; i < 150; ++i)
    step (gas, 1.0f * proportion[one]);
  MOPPE_CHECK (session.logic ().m_snow.read ({ 0, 0 }, image));
  int left = 0, right = 0, gaps = 0;
  for (meters_t z = 5 * u::m; z < 9 * u::m; z += SnowPack::spacing) {
    const bool l = sample (4.12f * u::m, z) < 115;
    const bool r = sample (3.88f * u::m, z) < 115;
    MOPPE_CHECK (!(l && r));
    left += l;
    right += r;
    gaps += !l && !r;
  }
  MOPPE_CHECK (left && right && gaps);

  session.caddy ().place (position (Vec3 (28, 10, 4)), forward);
  session.set_mode (Doing::driving (Machine::caddy));
  for (int i = 0; i < 160; ++i)
    step (gas, 1.0f * proportion[one]);
  MOPPE_CHECK (session.logic ().m_snow.read ({ 0, 0 }, image));
  MOPPE_CHECK (sample (27.3f * u::m, 8 * u::m) < 115 &&
               sample (28.7f * u::m, 8 * u::m) < 115 &&
               sample (28 * u::m, 8 * u::m) == 128);
}

MOPPE_TEST (the_caddy_is_driven_off_and_stepped_out_of) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto run = [&] (game::InputFrame input, float seconds_held) {
    for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = false;
    }
  };
  const game::GameLogicState& logic = session.logic ();

  session.start_on_foot ();
  // Away from everything else, beside the driver's door.
  session.caddy ().place (position (Vec3 (190, 0, 60)),
                          unit_direction (Vec3 (0, 0, 1)));
  session.walker ().spawn (position (Vec3 (191.6f, 10.1f, 60.3f)),
                           unit_direction (Vec3 (0, 0, 1)));
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::caddy);
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::jeep);
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::tractor);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::driving (game::Machine::caddy));

  // W drives it off, faster than the tractor goes.
  run ({ .drive = 1.0f * control_signal[one] }, 5.0f);
  MOPPE_CHECK (position_value (session.caddy ().position ())[2] > 90.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) >
               40.0f);

  // Space brings it to a stand, and F steps out of the driver's door.
  run ({ .boost = 1.0f * proportion[one] }, 4.0f);
  MOPPE_CHECK (length (velocity_value (session.caddy ().velocity ())) < 0.5f);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  const Vec3 out = position_value (session.walker ().position ()) -
                   position_value (session.caddy ().position ());
  MOPPE_CHECK (length (out) < 3.0f);
  MOPPE_CHECK (dot (out, direction_value (session.caddy ().left ())) > 0.8f);
}

MOPPE_TEST (the_mountain_bike_is_ridden_skidded_round_and_got_off) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto run = [&] (game::InputFrame input, float seconds_held) {
    for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = false;
    }
  };
  const game::GameLogicState& logic = session.logic ();

  // It stands apart from the motocross, which keeps still beside it.
  session.start_on_foot ();
  const Vec3 motocross = position_value (session.bike ().position ());
  MOPPE_CHECK (
    length (motocross - position_value (session.mountain_bike ().position ())) >
    2.0f);

  // Away from everything else, beside it.
  mov::Vehicle& bike = session.mountain_bike ();
  bike.set_heading (Vec3 (0, 0, 1));
  bike.reset (Vec3 (
    60, 10.0f + meters_value (mov::mountain_bike_rig.ride_height ()), 40));
  session.walker ().spawn (position (Vec3 (61.0f, 10.1f, 40.0f)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({}, 0.5f);
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::mountain_bike);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::mountain_bike));

  // Pedalled off, at a cyclist's pace.
  run ({ .drive = 1.0f * control_signal[one] }, 8.0f);
  MOPPE_CHECK (position_value (bike.position ())[2] > 80.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) >
               20.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) <
               45.0f);

  // Shift with the bars over skids it round to face back the way it came.
  const Vec3 before = direction_value (bike.forward ());
  run ({ .turn = 1.0f * control_signal[one], .run = true }, 1.2f);
  MOPPE_CHECK (bike.skid () > 0.9f * proportion[one]);
  MOPPE_CHECK (dot (before, direction_value (bike.forward ())) < -0.3f);
  run ({}, 3.0f);
  MOPPE_CHECK (bike.grounded ());
  MOPPE_CHECK (bike.skid () < 0.1f * proportion[one]);

  // F gets off beside it, and it stays where it was left.
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (length (position_value (session.walker ().position ()) -
                       position_value (bike.position ())) < 2.0f);
  const Vec3 left = position_value (bike.position ());
  run ({}, 3.0f);
  MOPPE_CHECK (length (position_value (bike.position ()) - left) < 0.3f);
  MOPPE_CHECK (
    length (position_value (session.bike ().position ()) - motocross) < 0.05f);
}

MOPPE_TEST (the_long_john_is_ridden_from_its_saddle_and_got_off) {
  using namespace moppe;

  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    65, 65, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 20, 256));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;

  const seconds_t step = seconds (1.0f / 60.0f);
  game::GameSession session (world, surface);
  const auto run = [&] (game::InputFrame input, float seconds_held) {
    for (int i = 0; i < static_cast<int> (seconds_held * 60.0f); ++i) {
      game::advance_game_session (world, surface, session, input, step);
      input.toggle_mount = false;
    }
  };
  const game::GameLogicState& logic = session.logic ();
  session.start_on_foot ();

  // Beside its box's far end it is out of reach; beside its saddle, over
  // the back wheel, it is the one to ride.
  mov::Vehicle& bike = session.long_john ();
  bike.set_heading (Vec3 (0, 0, 1));
  bike.reset (
    Vec3 (60, 10.0f + meters_value (mov::long_john_rig.ride_height ()), 40));
  session.walker ().spawn (position (Vec3 (61.0f, 10.1f, 42.2f)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({}, 0.5f);
  MOPPE_CHECK (session.mount_within_reach () != game::Machine::long_john);
  session.walker ().spawn (position (Vec3 (61.0f, 10.1f, 39.2f)),
                           unit_direction (Vec3 (0, 0, 1)));
  run ({}, 0.5f);
  MOPPE_CHECK (session.mount_within_reach () == game::Machine::long_john);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing ==
               game::Doing::driving (game::Machine::long_john));

  // Pedalled off at a loaded cargo bike's pace.
  run ({ .drive = 1.0f * control_signal[one] }, 10.0f);
  MOPPE_CHECK (position_value (bike.position ())[2] > 80.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) >
               18.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) <
               32.0f);

  // Braked to a stand, F gets off beside it, and it stays where it was
  // left.
  run ({ .drive = -1.0f * control_signal[one] }, 1.5f);
  run ({}, 1.0f);
  MOPPE_CHECK (session.subject_speed_kmh ().numerical_value_in (u::km / u::h) <
               1.0f);
  run ({ .toggle_mount = true }, 0.1f);
  MOPPE_CHECK (logic.m_doing == game::Doing::on_foot ());
  MOPPE_CHECK (length (position_value (session.walker ().position ()) -
                       position_value (bike.position ())) < 2.0f);
  const Vec3 left = position_value (bike.position ());
  run ({}, 3.0f);
  MOPPE_CHECK (length (position_value (bike.position ()) - left) < 0.3f);
}

// A cart road helps the rider along it: set off along a straight road a
// few degrees askew and left alone on the bars, the bike comes round to
// the road's way and stays on its tread, where on open ground it would
// have run off the side.
MOPPE_TEST (a_road_steers_a_rider_who_lets_the_bars_be_along_it) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  terrain::RoadNetwork network;
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (float z = 10.0f; z <= 310.0f; z += 4.0f) {
    road.points.push_back (plan_position (160.0f, z));
    road.heights.push_back (terrain::surface_elevation_point (10.0f * u::m));
  }
  network.roads = { road };
  const terrain::RoadSurface roads (network,
                                    plan_extent (320.0f * u::m, 320.0f * u::m));
  mov::attach_roads (surface, &roads);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (320, 20, 320));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;
  game::GameSession session (world, surface);
  session.bike ().reset (Vec3 (160.0f, 11.0f, 30.0f));
  session.bike ().set_heading (
    normalized (Vec3 (std::sin (0.14f), 0.0f, std::cos (0.14f))));
  float widest = 0.0f;
  for (int i = 0;
       i < 60 * 14 && position_value (session.subject_position ())[2] < 290.0f;
       ++i) {
    game::advance_game_session (
      world,
      surface,
      session,
      game::InputFrame { .drive = 1.0f * control_signal[one] },
      seconds (1.0f / 60.0f));
    widest = std::max (
      widest,
      std::abs (position_value (session.subject_position ())[0] - 160.0f));
  }
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (position_value (session.subject_position ())[2] > 200.0f);
  MOPPE_CHECK (widest < meters_value (roads.formation ().half_width +
                                      roads.formation ().shoulder));
}

// The road holds a car through its bends too: the Caddy, flat out with the
// wheel let be along a winding road, is steered round them and slowed for
// the tight ones, and stays on the tread from end to end.
MOPPE_TEST (a_winding_road_keeps_a_flat_out_car_through_its_bends) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (320, 0, 320))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  // Bends some thirty metres round, one way and then the other.
  const auto line = [] (float z) {
    return 160.0f + 22.0f * std::sin (z / 30.0f);
  };
  terrain::RoadNetwork network;
  terrain::Road road { .kind = terrain::Road::Kind::Road };
  for (float z = 10.0f; z <= 310.0f; z += 2.0f) {
    road.points.push_back (plan_position (line (z), z));
    road.heights.push_back (terrain::surface_elevation_point (10.0f * u::m));
  }
  network.roads = { road };
  const terrain::RoadSurface roads (network,
                                    plan_extent (320.0f * u::m, 320.0f * u::m));
  mov::attach_roads (surface, &roads);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (320, 20, 320));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;
  game::GameSession session (world, surface);
  const seconds_t step = seconds (1.0f / 60.0f);
  session.start_on_foot ();
  const Vec3 way = normalized (Vec3 (line (31.0f) - line (29.0f), 0, 2));
  session.caddy ().place (position (Vec3 (line (30.0f), 0, 30.0f)),
                          unit_direction (way));
  session.walker ().spawn (
    position (
      Vec3 (line (30.0f) - 2.2f * way[2], 10.1f, 30.0f + 2.2f * way[0])),
    unit_direction (way));
  game::advance_game_session (
    world, surface, session, game::InputFrame { .toggle_mount = true }, step);
  MOPPE_CHECK (session.logic ().m_doing ==
               game::Doing::driving (game::Machine::caddy));
  float widest = 0.0f, fastest = 0.0f;
  for (int i = 0;
       i < 60 * 30 && position_value (session.subject_position ())[2] < 290.0f;
       ++i) {
    game::advance_game_session (
      world,
      surface,
      session,
      game::InputFrame { .drive = 1.0f * control_signal[one] },
      step);
    const Vec3 at = position_value (session.subject_position ());
    widest = std::max (widest,
                       std::abs (meters_value (
                         roads.nearest (plan_position (at[0], at[2])).across)));
    fastest = std::max (
      fastest, session.subject_speed_kmh ().numerical_value_in (u::km / u::h));
  }
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (position_value (session.subject_position ())[2] > 290.0f);
  MOPPE_CHECK (fastest > 30.0f);
  MOPPE_CHECK (widest < meters_value (roads.formation ().half_width +
                                      roads.formation ().shoulder));
}

MOPPE_TEST (vehicle_equipment_and_felled_trees_round_trip_through_game_state) {
  using namespace moppe;
  const spatial_extent_t extent =
    spatial_extent_in_metres (Vec3 (160, 20, 160));
  const terrain::TerrainDomain domain (33, 33, extent);
  map::SurfaceGeometry surface (domain);
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  terrain::WaterSheets water (domain);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (0.0f * u::m));
  game::WorldParams world;
  world.map_size = extent;
  world.resolution = 33;
  world.water_level = 0.0f * u::m;
  const terrain::WorldRecipe recipe =
    terrain::make_world_recipe (extent,
                                33,
                                terrain::Seed { 7 },
                                0.0f * u::m,
                                terrain::TerrainGenerationProfile::Fast);
  game::Hydrology hydro {
    terrain::FloodField { .surface = terrain::FloodSurface (domain) },
    terrain::LakeCensus {},
    terrain::DrainageGraph { .readings = terrain::DrainageReadings (domain) },
    terrain::RiverNetwork {}
  };
  game::GeneratedWorld generated (
    world,
    recipe,
    std::move (surface),
    std::move (hydro),
    std::move (water),
    terrain::TrailNetwork { .domain = domain,
                            .use = terrain::TrailUseMap (domain) },
    map::SurfaceReadings (domain),
    terrain::RoadNetwork {},
    game::ForestPlan {});

  game::GameSession session (world, generated.surface ());
  session.harvester ().place (position (Vec3 (80, 10, 80)),
                              unit_direction (Vec3 (0, 0, 1)));
  session.set_mode (game::Doing::driving (game::Machine::harvester));

  // Place a standing tree 4.5 m directly ahead of the harvester crane.
  mov::TrunkField trunks;
  trunks.set_trunks (
    { mov::Trunk { .root = position (Vec3 (80.0f, 10.0f, 84.5f)),
                   .axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
                   .height = 14.0f * u::m,
                   .radius = 0.22f * u::m,
                   .tree_index = 42u,
                   .species = 2 } },
    plan_extent (160.0f * u::m, 160.0f * u::m));

  const game::WorldGround wg { world, generated, trunks };

  // Hold use to saw through the tree in front of the harvester.
  std::vector<std::uint32_t> felled;
  const seconds_t dt = seconds (1.0f / 60.0f);
  for (int i = 0; i < 60; ++i) {
    session.logic ().m_total_time += dt;
    const auto res = game::step_vehicle_equipment (
      session, game::InputFrame { .use_held = true }, false, dt, wg, trunks);
    felled.insert (
      felled.end (), res.felled_trees.begin (), res.felled_trees.end ());
    if (!felled.empty ())
      break;
  }
  MOPPE_CHECK (felled.size () == 1 && felled[0] == 42u);
  MOPPE_CHECK (session.logic ().m_felled_trees.size () == 1);
  MOPPE_CHECK (session.logic ().m_equip.harvester.held_tree.has_value ());
  MOPPE_CHECK (session.logic ().m_equip.harvester.stumps.size () == 1);

  // Fresh E press loads the felled tree onto the rear timber bunk.
  game::step_vehicle_equipment (
    session, game::InputFrame { .use = true }, false, dt, wg, trunks);
  MOPPE_CHECK (!session.logic ().m_equip.harvester.held_tree.has_value ());
  MOPPE_CHECK (session.logic ().m_equip.harvester.bunk_logs.size () == 1);

  // Customize avatar, fire truck aim, rally car, special fleet equipment, and
  // trailhead garage door state, then checkpoint and restore through GameState.
  session.logic ().m_equip.fire_truck.cannon_yaw = 0.75f * u::rad;
  session.logic ().m_equip.fire_truck.lights_on = false;
  session.logic ().m_equip.rally_car.turbo = true;
  session.logic ().m_equip.garbage_truck.compacting = true;
  session.logic ().m_equip.garbage_truck.compactor_phase =
    0.45f * proportion[one];
  session.logic ().m_equip.timber_truck.log_count = 3;
  session.logic ().m_equip.plane.smoke_on = true;
  session.logic ().m_equip.monster_truck.nitro = true;
  session.logic ().m_equip.ice_cream_truck.party_on = true;
  session.logic ().m_garage_door_open = 0.35f * proportion[one];
  session.logic ().m_customization.avatar.jacket = 3;
  session.logic ()
    .m_customization.vehicle
    .paints[static_cast<std::size_t> (game::Machine::pickup)]
    .paint = 5;

  const game::GameState saved = session.state ();
  session.logic ().m_equip = game::FleetEquip {};
  session.logic ().m_garage_door_open = 1.0f * proportion[one];
  session.logic ().m_felled_trees.clear ();
  session.logic ().m_customization = game::PlayerCustomization {};

  session.restore (saved);
  MOPPE_CHECK (session.logic ().m_felled_trees.size () == 1 &&
               session.logic ().m_felled_trees[0].tree_index == 42u);
  MOPPE_CHECK (session.logic ().m_equip.harvester.bunk_logs.size () == 1);
  MOPPE_CHECK_NEAR (
    radians_value (session.logic ().m_equip.fire_truck.cannon_yaw),
    0.75f,
    1e-6f);
  MOPPE_CHECK (!session.logic ().m_equip.fire_truck.lights_on);
  MOPPE_CHECK (session.logic ().m_equip.rally_car.turbo);
  MOPPE_CHECK (session.logic ().m_equip.garbage_truck.compacting);
  MOPPE_CHECK_NEAR (
    session.logic ().m_equip.garbage_truck.compactor_phase.numerical_value_in (
      one),
    0.45f,
    1e-6f);
  MOPPE_CHECK (session.logic ().m_equip.timber_truck.log_count == 3);
  MOPPE_CHECK (session.logic ().m_equip.plane.smoke_on);
  MOPPE_CHECK (session.logic ().m_equip.monster_truck.nitro);
  MOPPE_CHECK (session.logic ().m_equip.ice_cream_truck.party_on);
  MOPPE_CHECK_NEAR (
    session.logic ().m_garage_door_open.numerical_value_in (one), 0.35f, 1e-6f);
  MOPPE_CHECK (session.logic ().m_customization.avatar.jacket == 3);
  MOPPE_CHECK (session.logic ()
                 .m_customization.vehicle
                 .paints[static_cast<std::size_t> (game::Machine::pickup)]
                 .paint == 5);
}

MOPPE_TEST (session_guards_nan_input_dt_and_helmet_camera_gaze) {
  using namespace moppe;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (160, 0, 160))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    moppe::terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (160, 20, 160));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;
  game::GameSession session (world, surface);

  const radians_t nan_rad = std::numeric_limits<float>::quiet_NaN () * u::rad;
  const seconds_t nan_sec = seconds (std::numeric_limits<float>::quiet_NaN ());
  game::InputFrame bad;
  bad.look_pitch = nan_rad;
  bad.look_yaw = nan_rad;
  bad.boost = std::numeric_limits<float>::quiet_NaN () * proportion[one];

  session.logic ().m_cam_mode = game::CAM_HELMET;
  game::advance_game_session (world, surface, session, bad, nan_sec);
  game::advance_game_session (world, surface, session, bad, seconds (-0.25f));
  game::advance_game_session (
    world, surface, session, bad, seconds (1.0f / 60.0f));

  MOPPE_CHECK (std::isfinite (radians_value (session.logic ().m_look_pitch)));
  MOPPE_CHECK (std::isfinite (radians_value (session.logic ().m_look_yaw)));
  MOPPE_CHECK (
    std::isfinite (session.logic ().m_controls.boost.numerical_value_in (one)));
  MOPPE_CHECK (
    std::isfinite (session.logic ().m_fov_k.numerical_value_in (one)));
  const direction_t fwd = session.camera ().forward ();
  MOPPE_CHECK (std::isfinite (direction_value (fwd)[0]) &&
               std::isfinite (direction_value (fwd)[1]) &&
               std::isfinite (direction_value (fwd)[2]));
  MOPPE_CHECK_NEAR (length (direction_value (fwd)), 1.0f, 1e-4f);
}

MOPPE_TEST (dust_and_snow_pack_guard_nan_zero_lifetime_and_huge_spans) {
  using namespace moppe;
  const meters_t nan_m = std::numeric_limits<float>::quiet_NaN () * u::m;
  const seconds_t nan_s = seconds (std::numeric_limits<float>::quiet_NaN ());

  game::Dust dust;
  game::Dust::Style bad_style;
  bad_style.lifetime = 0.0f * u::s;
  dust.emit (
    position (Vec3 (1, 2, 3)), velocity (Vec3 (0, 1, 0)), 4, {}, bad_style);
  dust.emit (position (Vec3 (meters_value (nan_m), 2, 3)),
             velocity (Vec3 (0, 1, 0)),
             4,
             {});
  MOPPE_CHECK (dust.state ().emissions.empty ());

  game::Dust::Style good;
  good.powder = true;
  good.lifetime = 1.0f * u::s;
  dust.emit (position (Vec3 (1, 2, 3)), velocity (Vec3 (0, 1, 0)), 4, {}, good);
  MOPPE_CHECK (dust.state ().emissions.size () == 1);
  dust.update (nan_s);
  dust.update (seconds (-1.0f));
  MOPPE_CHECK (std::isfinite (seconds_value (dust.state ().logical_time)));
  MOPPE_CHECK (dust.state ().emissions.size () == 1);

  game::SnowPack snow;
  const auto bad_key = game::SnowPack::tile_at (plan_position (nan_m, nan_m));
  MOPPE_CHECK (bad_key[0] == 0 && bad_key[1] == 0);
  snow.press (plan_position (nan_m, 0.0f * u::m),
              plan_position (1.0f * u::m, 0.0f * u::m),
              0.2f * u::m,
              0.1f * u::m);
  snow.press (plan_position (0.0f * u::m, 0.0f * u::m),
              plan_position (1000.0f * u::m, 0.0f * u::m),
              0.2f * u::m,
              0.1f * u::m);
  snow.press (plan_position (0.0f * u::m, 0.0f * u::m),
              plan_position (1.0f * u::m, 0.0f * u::m),
              0.2f * u::m,
              0.0f * u::m);
  MOPPE_CHECK (snow.revision () == 0);

  game::SnowTrail trail;
  game::press_snow_tracks (snow,
                           trail,
                           game::Doing::on_foot (),
                           position (Vec3 (meters_value (nan_m), 0.0f, 0.0f)),
                           unit_direction (Vec3 (0, 0, 1)),
                           true,
                           std::numeric_limits<float>::quiet_NaN () *
                             proportion[one]);
  MOPPE_CHECK (snow.revision () == 0);
  MOPPE_CHECK (!trail.last.has_value ());
}

MOPPE_TEST (stars_and_scan_guard_underwater_generation_and_nan_inputs) {
  using namespace moppe;
  const meters_t nan_m = std::numeric_limits<float>::quiet_NaN () * u::m;
  const seconds_t nan_s = seconds (std::numeric_limits<float>::quiet_NaN ());

  // All-underwater terrain terminates Stars::generate instead of looping.
  map::SurfaceGeometry underwater (terrain::TerrainDomain (
    9, 9, spatial_extent_in_metres (Vec3 (128, 0, 128))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (underwater),
    terrain::surface_elevation_point (0.0f * mp_units::si::metre));
  map::rebuild_geometry (underwater);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (128, 20, 128));
  world.resolution = 9;
  world.water_level = 50.0f * u::m;
  game::Stars stars;
  stars.generate (underwater, world, 10);
  MOPPE_CHECK (stars.state ().count == 0);

  // Dry terrain places stars, and NaN/negative updates leave them finite.
  world.water_level = -10.0f * u::m;
  stars.generate (underwater, world, 4);
  MOPPE_CHECK (stars.state ().count == 4);
  MOPPE_CHECK (stars.update (position (Vec3 (meters_value (nan_m), 0.0f, 0.0f)),
                             game::play_time (1.0),
                             seconds (0.016f)) == 0);
  MOPPE_CHECK (stars.update (position (Vec3 (0.0f, 0.0f, 0.0f)),
                             game::play_time (1.0),
                             nan_s) == 0);
  MOPPE_CHECK (stars.update (position (Vec3 (0.0f, 0.0f, 0.0f)),
                             game::play_time (1.0),
                             seconds (-1.0f)) == 0);
  const game::Stars::State star_state = stars.state ();
  for (std::size_t i = 0; i < star_state.count; ++i) {
    const auto& s = star_state.stars[i];
    MOPPE_CHECK (std::isfinite (position_value (s.position)[0]));
    MOPPE_CHECK (std::isfinite (seconds_value (s.respawn)));
  }

  // Scan mushroom lookup guards NaN origin and Scan::shown guards NaN time.
  game::MushroomPatch empty_patch;
  MOPPE_CHECK (
    game::scan_mushrooms (empty_patch,
                          position (Vec3 (meters_value (nan_m), 0.0f, 0.0f)))
      .empty ());
  game::Scan scan;
  game::ScanFind find;
  find.at = position (Vec3 (5.0f, 0.0f, 0.0f));
  scan.start (
    position (Vec3 (0.0f, 0.0f, 0.0f)), game::play_time (10.0), { find });
  const proportion_t shown_nan = scan.shown (
    find, game::play_time (std::numeric_limits<double>::quiet_NaN ()));
  MOPPE_CHECK (std::isfinite (shown_nan.numerical_value_in (one)));
}
