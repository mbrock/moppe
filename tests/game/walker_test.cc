#include <moppe/game/blob_shadow.hh>
#include <moppe/game/effects_render.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/mov/live_rules.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/walker.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/roads.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace moppe;

namespace {
  // A 128 m square of terrain at one-metre spacing, its height given by a
  // function of the sample's metre coordinates.
  map::SurfaceGeometry
  walker_test_ground (const std::function<float (float, float)>& height) {
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      128, 128, spatial_extent_in_metres (Vec3 (128, 0, 128))));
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

  game::WorldParams walker_test_world () {
    game::WorldParams world;
    world.map_size = spatial_extent_in_metres (Vec3 (128, 40, 128));
    world.water_level = -100 * u::m;
    return world;
  }

  constexpr float walker_test_step = 1.0f / 120.0f;

  control_signal_t sig (float value) {
    return value * control_signal[one];
  }

  direction_t aim (float x, float y, float z) {
    return unit_direction (Vec3 (x, y, z));
  }

  void walk_for (game::Walker& walker,
                 float seconds,
                 const map::SurfaceGeometry& surface,
                 const game::WorldParams& world,
                 const mov::TrunkField* trunks = nullptr) {
    const int steps =
      static_cast<int> (std::round (seconds / walker_test_step));
    for (int i = 0; i < steps; ++i)
      walker.update (moppe::seconds (walker_test_step), surface, world, trunks);
  }
}

MOPPE_TEST (stride_covers_the_same_number_of_leg_lengths_at_every_size) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  const mov::WalkingGround ground (surface);
  for (bool run : { false, true }) {
    for (auto size : { .125f, .5f, 1.f, 2.f, 5.f, 10.f }) {
      game::Walker walker;
      walker.set_scale (size * scale_factor[one]);
      walker.spawn (position (Vec3 (10, 0, 10)), aim (0, 0, 1));
      walker.set_walk (sig (1));
      walker.set_run (run);
      const auto step = [&] {
        walker.advance (seconds (walker_test_step), ground, {}, nullptr);
      };
      for (int i = 0; i < 180; ++i)
        step ();
      const auto start = walker.position ();
      const auto phase = walker.stride_phase ();
      const auto speed =
        run ? game::Walker::run_speed : game::Walker::walk_speed;
      const auto gait = game::gait_timing (
        speed, {}, walker.heading (), walker.velocity (), aim (0, 1, 0));
      for (int i = 0; i < 10; ++i)
        step ();
      const auto travel = (walker.position () - start).magnitude ();
      MOPPE_CHECK_NEAR (meters_value (travel),
                        speed_value (speed) * std::sqrt (size) / 12.f,
                        .001f);
      const auto turns =
        (walker.stride_phase () - phase).numerical_value_in (one);
      MOPPE_CHECK_NEAR (turns - std::floor (turns),
                        scalar_value (travel / gait.distance) / size,
                        .005f);
    }
  }
}

MOPPE_TEST (tiny_diagonal_strides_keep_their_pace_at_the_far_shore) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  const mov::WalkingGround ground (surface);
  for (bool run : { false, true }) {
    game::Walker walker;
    walker.set_scale (.125f * scale_factor[one]);
    walker.spawn (position (Vec3 (73700, 0, 77100)), aim (.6f, 0, .8f));
    walker.set_walk (sig (1));
    walker.set_run (run);
    for (int i = 0; i < 180; ++i)
      walker.advance (seconds (walker_test_step), ground, {}, nullptr);
    const speed_t speed =
      run ? game::Walker::run_speed : game::Walker::walk_speed;
    MOPPE_CHECK_NEAR (
      speed_value (walker.state ().stride_speed), speed_value (speed), .01f);
  }
}

MOPPE_TEST (eyes_and_held_loads_follow_the_scaled_body) {
  game::Walker walker;
  walker.spawn (position (Vec3 (10, 3, 7)), aim (1, 0, 0));
  auto state = walker.state ();
  state.stride_phase = .17f * proportion[one];
  state.stride_speed = game::Walker::run_speed;
  constexpr scale_factor_t sizes[] = { .125f * scale_factor[one],
                                       10.f * scale_factor[one] };
  for (bool swim : { false, true }) {
    state.swim = swim ? game::Walker::Swim::surface : game::Walker::Swim::none;
    walker.restore (state);
    walker.set_scale (1.f * scale_factor[one]);
    const displacement_t eye = walker.eye_position () - walker.position ();
    for (auto size : sizes) {
      walker.set_scale (size);
      const displacement_t offset = walker.eye_position () - walker.position ();
      MOPPE_CHECK ((offset - scaled_by (eye, size)).magnitude () <
                   .0001f * u::m);
    }
  }
  for (auto size : sizes) {
    game::WalkerPose w;
    w.carry.load = game::Load::pail;
    w.carry.centre = scaled_by (displacement (Vec3 (.02f, 1.14f, .46f)), size);
    const auto k = game::pose_avatar (w, {}, false, { .scale = size });
    const displacement_t grip = (game::hand_grip (k, 0) - w.position +
                                 (game::hand_grip (k, 1) - w.position)) *
                                .5f;
    MOPPE_CHECK ((scaled_by (grip, size) - w.carry.centre).magnitude () <
                 .0001f * u::m);
  }
}

MOPPE_TEST (a_raised_bank_lifts_the_walker_in_place) {
  const meters_t centre = 30.f * u::m;
  const grade_t incline = .19f * grade[one];
  const auto surface = walker_test_ground ([&] (float x, float) {
    return 3.f +
           meters_value (x * u::m - centre) * incline.numerical_value_in (one);
  });
  mov::Character body;
  body.spawn (position (Vec3 (30, 2, 40)));
  body.step (seconds (walker_test_step), {}, surface, nullptr);
  MOPPE_CHECK (body.grounded ());
  MOPPE_CHECK_NEAR (position_value (body.position ())[0], 30.f, .001f);
  MOPPE_CHECK_NEAR (position_value (body.position ())[1], 3.f, .001f);
}

MOPPE_TEST (a_paused_walker_clears_ground_that_rose_beyond_step_height) {
  const auto surface = walker_test_ground ([] (float, float) { return 2.f; });
  for (auto size : { .125f * scale_factor[one],
                     1.f * scale_factor[one],
                     10.f * scale_factor[one] }) {
    const meters_t rise = scaled_by (.5f * u::m, size);
    const auto origin =
      at_height (plan_position (32.f, 32.f), 2.f * u::m - rise);
    const auto k = game::pose_avatar (
      {}, {}, false, { .surface = &surface, .origin = origin, .scale = size });
    for (const auto& foot : k.ankle)
      MOPPE_CHECK_NEAR (meters_value (y_of (foot)), .58f, .001f);
  }
}

MOPPE_TEST (a_shallow_diagonal_walk_keeps_its_heading_at_the_far_shore) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  const mov::CharacterIntent intent { .wish_velocity =
                                        velocity (Vec3 (1.63f, 0.f, .23f)) };
  const auto walk = [&] (position_t at) {
    mov::Character body;
    body.spawn (at);
    for (int i = 0; i < 5 * 120; ++i)
      body.step (seconds (walker_test_step), intent, surface, nullptr);
    return plan (body.position ()) - plan (at);
  };
  const plan_displacement_t near = walk (position (Vec3 (10, 0, 10)));
  const plan_displacement_t far = walk (position (Vec3 (55610, 0, 77352)));
  MOPPE_CHECK (z_of (near) > 1.f * u::m);
  MOPPE_CHECK (length (near - far) < .006f * u::m);
}

MOPPE_TEST (a_walker_can_cross_both_tunnel_mouths_below_a_hiker) {
  const auto surface = walker_test_ground ([] (float, float) { return 32.f; });
  const auto world = walker_test_world ();
  terrain::RoadNetwork network;
  auto& road = network.roads.emplace_back ();
  road.points = { plan_position (64.f, 8.f),
                  plan_position (64.f, 44.f),
                  plan_position (64.f, 84.f),
                  plan_position (64.f, 120.f) };
  road.heights.assign (4, terrain::surface_elevation_point (10.f * u::m));
  road.tunnels.push_back ({ .first = 1, .last = 2 });
  const terrain::RoadSurface roads (network,
                                    plan_extent (128.f * u::m, 128.f * u::m));
  mov::attach_roads (surface, &roads);
  for (const int sign : { -1, 1 }) {
    game::Walker walker;
    walker.spawn (position (Vec3 (65, 10.02f, 64 - sign * 24)),
                  aim (0, 0, sign));
    walker.set_walk (sig (1.f));
    walker.set_run (true);
    walk_for (walker, 4.f, surface, world);
    MOPPE_CHECK (walker.grounded ());
    MOPPE_CHECK_NEAR (meters_value (y_of (walker.position ())), 10.f, .04f);
    MOPPE_CHECK (abs (z_of (walker.position ()) - 64.f * u::m) < 8.f * u::m);
    game::WalkerPose jump;
    jump.grounded = false;
    jump.airborne = .18f * u::s;
    const auto origin = at_height (plan (walker.position ()), 10.7f * u::m);
    const auto inside = game::pose_avatar (
      jump, {}, false, { .surface = &surface, .origin = origin });
    const auto outside = game::pose_avatar (jump, {});
    MOPPE_CHECK (abs (y_of (inside.pelvis) - y_of (outside.pelvis)) <
                 .001f * u::m);
    walk_for (walker, 5.f, surface, world);
    MOPPE_CHECK (walker.grounded ());
    MOPPE_CHECK (sign * (z_of (walker.position ()) - 64.f * u::m) >
                 21.f * u::m);
    // Outside, the feet are in the worn road, or a step over its bumps.
    const auto road_top =
      roads.ground (plan (walker.position ()),
                    terrain::surface_elevation_point (32.f * u::m));
    MOPPE_CHECK_NEAR (meters_value (y_of (walker.position ())),
                      terrain::surface_elevation_value (road_top),
                      .06f);
  }
  game::Walker sideways;
  sideways.spawn (position (Vec3 (64, 10, 64)), aim (1, 0, 0));
  sideways.set_walk (sig (1.f));
  walk_for (sideways, 3.f, surface, world);
  const meters_t across = x_of (sideways.position ()) - 64.f * u::m;
  MOPPE_CHECK (across > 3.f * u::m &&
               across < terrain::RoadSurface::tunnel_half_width);
  MOPPE_CHECK_NEAR (meters_value (y_of (sideways.position ())), 10.f, .05f);
  game::Walker hiker;
  hiker.spawn (position (Vec3 (65, 32, 64)), aim (1, 0, 0));
  hiker.set_walk (sig (1.f));
  walk_for (hiker, 1.f, surface, world);
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (hiker.grounded ());
  MOPPE_CHECK_NEAR (meters_value (y_of (hiker.position ())), 32.f, .01f);
}

MOPPE_TEST (walker_walks_and_runs_on_the_ground_deterministically) {
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float x, float) { return 10.0f + 0.2f * x; });
  const game::WorldParams world = walker_test_world ();

  const auto run = [&] (bool sprint) {
    game::Walker walker;
    walker.spawn (position (Vec3 (20, 15, 64)), aim (1, 0, 0));
    walker.set_walk (sig (1.0f));
    walker.set_run (sprint);
    walk_for (walker, 2.0f, surface, world);
    return walker.state ();
  };
  const game::Walker::State walked = run (false);
  const game::Walker::State again = run (false);
  const game::Walker::State ran = run (true);

  // Feet on the slope, at a pace a little under level speed uphill.
  const Vec3 feet = position_value (walked.body.position);
  MOPPE_CHECK (walked.body.grounded);
  MOPPE_CHECK_NEAR (feet[1], 10.0f + 0.2f * feet[0], 0.02f);
  const float pace = walked.stride_speed.numerical_value_in (u::m / u::s);
  MOPPE_CHECK (pace > 0.8f * speed_value (game::Walker::walk_speed));
  MOPPE_CHECK (pace < speed_value (game::Walker::walk_speed) + 0.01f);
  MOPPE_CHECK (ran.stride_speed > 2.0f * walked.stride_speed);

  // The same inputs on the same ground give bit-identical bodies.
  const Vec3 repeat = position_value (again.body.position);
  MOPPE_CHECK (repeat[0] == feet[0] && repeat[1] == feet[1] &&
               repeat[2] == feet[2]);
  MOPPE_CHECK (again.stride_phase == walked.stride_phase);
}

MOPPE_TEST (walker_uses_distinct_edges_for_swimming_diving_and_wading) {
  using Swim = game::Walker::Swim;
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  game::Walker player;
  player.spawn (position (Vec3 (12, 0, 64)), aim (1, 0, 0));
  const auto observe =
    [&] (Swim from, bool grounded, meters_t depth, control_signal_t lift = {}) {
      auto state = player.state ();
      state.swim = from;
      state.body.grounded = grounded;
      player.restore (state);
      player.advance (
        seconds (walker_test_step), surface, depth, nullptr, nullptr, lift);
      return player.state ().swim;
    };

  // At the shoreline a swimmer needs footing to walk out. Waders
  // wait for deeper water before starting the first stroke.
  MOPPE_CHECK (observe (Swim::none, true, 1.37f * u::m) == Swim::none);
  MOPPE_CHECK (observe (Swim::none, true, 1.38f * u::m) == Swim::surface);
  MOPPE_CHECK (observe (Swim::surface, true, 1.16f * u::m) == Swim::surface);
  MOPPE_CHECK (observe (Swim::surface, true, 1.15f * u::m) == Swim::none);
  MOPPE_CHECK (observe (Swim::surface, false, 1.15f * u::m) == Swim::surface);
  MOPPE_CHECK (observe (Swim::surface, false, {}) == Swim::none);

  const auto deep = 2.f * u::m;
  MOPPE_CHECK (observe (Swim::surface, false, deep, sig (-.1f)) ==
               Swim::surface);
  MOPPE_CHECK (observe (Swim::surface, false, deep, sig (-.11f)) ==
               Swim::submerged);
  MOPPE_CHECK (observe (Swim::submerged, false, 1.37f * u::m) ==
               Swim::submerged);
  MOPPE_CHECK (observe (Swim::submerged, false, (1.28f + .08f) * u::m) ==
               Swim::surface);
}

MOPPE_TEST (walker_swims_at_the_surface_dives_and_walks_ashore) {
  const auto surface = walker_test_ground (
    [] (float x, float) { return std::max (0.0f, 12.0f - 0.4f * x); });
  auto world = walker_test_world ();
  world.water_level = 8.0f * u::m;
  game::Walker walker;
  walker.spawn (position (Vec3 (10, 8, 64)), aim (1, 0, 0));
  walker.set_walk (sig (1));
  const auto height_of = [] (const position_t& at) {
    return position_value (at)[1] * u::m;
  };
  const auto swim = [&] (int ticks, float lift) {
    for (int i = 0; i < ticks; ++i)
      walker.update (seconds (walker_test_step),
                     surface,
                     world,
                     nullptr,
                     nullptr,
                     {},
                     sig (lift));
  };
  swim (120, 0);
  MOPPE_CHECK (!walker.swimming ()); // still wading
  swim (1440, 0);
  MOPPE_CHECK (walker.swimming () && !walker.grounded ());
  MOPPE_CHECK (height_of (walker.eye_position ()) > world.water_level);
  const meters_t afloat = height_of (walker.position ());
  swim (240, -1);
  swim (120, 0);
  const meters_t below = height_of (walker.position ());
  MOPPE_CHECK (below < afloat - 2.0f * u::m);
  const auto checkpoint = walker.state ();
  walker = game::Walker ();
  walker.restore (checkpoint);
  swim (240, 0);
  MOPPE_CHECK (abs (height_of (walker.position ()) - below) < 0.02f * u::m);
  swim (960, -1);
  MOPPE_CHECK_NEAR (meters_value (height_of (walker.position ())), 0.0f, 0.02f);
  swim (960, 1);
  MOPPE_CHECK (abs (height_of (walker.position ()) - afloat) < 0.03f * u::m);
  // Turn and follow the rising bed out. Holding rise cannot launch a jump.
  walker.turn_by (PI * u::rad);
  for (int i = 0;
       i < 7000 && height_of (walker.position ()) <= world.water_level;
       ++i)
    swim (1, 1);
  MOPPE_CHECK (!walker.swimming () && walker.grounded ());
  MOPPE_CHECK (height_of (walker.position ()) > world.water_level);
}

MOPPE_TEST (walker_slides_around_a_trunk_instead_of_sticking) {
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float, float) { return 5.0f; });
  const game::WorldParams world = walker_test_world ();
  mov::TrunkField trunks;
  trunks.set_trunks ({ { position (Vec3 (30, 5, 64)),
                         aim (0, 1, 0),
                         10.0f * u::m,
                         0.4f * u::m } },
                     plan_extent (0.0f * u::m, 0.0f * u::m));
  trunks.focus (position (Vec3 (30, 5, 64)));

  // Straight at it: stopped at the bark, never inside it.
  game::Walker blocked;
  blocked.spawn (position (Vec3 (24, 5, 64)), aim (1, 0, 0));
  blocked.set_walk (sig (1.0f));
  walk_for (blocked, 3.0f, surface, world, &trunks);
  const Vec3 stopped = position_value (blocked.position ());
  MOPPE_CHECK (stopped[0] <
               30.0f - 0.4f - meters_value (mov::Character::radius) + 0.01f);
  MOPPE_CHECK (stopped[0] >
               30.0f - 0.4f - meters_value (mov::Character::radius) - 0.1f);
  MOPPE_CHECK_NEAR (stopped[1], 5.0f, 1e-4f);
  // Pressed against the trunk the legs stop too.
  MOPPE_CHECK (blocked.state ().stride_speed < 0.2f * u::m / u::s);

  // A glancing line slides around the trunk and carries on past it.
  game::Walker glancing;
  glancing.spawn (position (Vec3 (24, 5, 64.3f)), aim (1, 0, 0));
  glancing.set_walk (sig (1.0f));
  walk_for (glancing, 4.2f, surface, world, &trunks);
  const Vec3 past = position_value (glancing.position ());
  MOPPE_CHECK (past[0] > 32.0f);
  MOPPE_CHECK (std::abs (past[2] - 64.0f) >
               0.4f + meters_value (mov::Character::radius) - 0.01f);
}

MOPPE_TEST (a_runner_can_brake_on_foot_and_carry_speed_over_a_gap) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.f; });
  const auto world = walker_test_world ();
  game::Walker runner;
  runner.spawn (position (Vec3 (40, 5, 64)), aim (1, 0, 0));
  runner.set_walk (sig (1));
  runner.set_run (true);
  walk_for (runner, 1.f, surface, world);
  const auto sprint = runner.state ();
  const auto travel = [&] (bool leap, control_signal_t stick) {
    runner.restore (sprint);
    if (leap) {
      runner.jump ();
      walk_for (runner, .05f, surface, world);
    }
    runner.set_walk (stick);
    walk_for (runner, leap ? .65f : .3f, surface, world);
    MOPPE_CHECK (runner.grounded () != leap);
    return x_of (runner.position () - sprint.body.position);
  };
  const auto coast = travel (true, sig (0));
  MOPPE_CHECK (abs (travel (true, sig (.24f)) - coast) < .01f * u::m);
  MOPPE_CHECK (travel (true, sig (-1)) < coast - 1.f * u::m);
  const auto released = travel (false, sig (0));
  MOPPE_CHECK (travel (false, sig (-1)) < released - .15f * u::m);
  MOPPE_CHECK (x_of (runner.velocity ()) < speed_t {});
}

MOPPE_TEST (live_rules_change_a_running_walker_without_respawning) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  const auto world = walker_test_world ();
  game::Walker walker;
  walker.spawn (position (Vec3 (10, 0, 10)), aim (1, 0, 0));
  walker.set_walk (sig (1));
  walk_for (walker, 1.f, surface, world);
  const auto before = velocity_value (walker.velocity ())[0];
  walker.set_walk (sig (0));
  walk_for (walker, walker_test_step, surface, world);
  const auto coasting = velocity_value (walker.velocity ())[0];
  mov::live::evaluate = [] (int channel, int flags) {
    if (!(flags & mov::live::grounded))
      return 1.f;
    if (channel == mov::live::braking)
      return .25f;
    return channel == mov::live::pace   ? 2.f
           : channel == mov::live::jump ? 1.5f
                                        : 1.f;
  };
  walk_for (walker, walker_test_step, surface, world);
  const auto gliding = velocity_value (walker.velocity ())[0];
  walker.set_walk (sig (1));
  walk_for (walker, 1.f, surface, world);
  const auto faster = velocity_value (walker.velocity ())[0];
  walker.jump ();
  walk_for (walker, walker_test_step, surface, world);
  mov::live::evaluate = nullptr;
  MOPPE_CHECK (before > 0.f);
  MOPPE_CHECK (before > coasting);
  MOPPE_CHECK_NEAR (coasting - gliding, .25f * (before - coasting), .001f);
  MOPPE_CHECK_NEAR (faster, 2.f * before, .001f);
  MOPPE_CHECK_NEAR (velocity_value (walker.velocity ())[1],
                    1.5f * speed_value (mov::Character::jump_speed),
                    .001f);
  walk_for (walker, 3.f, surface, world);
  MOPPE_CHECK_NEAR (velocity_value (walker.velocity ())[0], before, .001f);
}

MOPPE_TEST (walker_jump_arc_lands_and_coyote_time_forgives_a_late_press) {
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float, float) { return 5.0f; });
  const game::WorldParams world = walker_test_world ();

  game::Walker walker;
  walker.spawn (position (Vec3 (40, 5, 64)), aim (1, 0, 0));
  walk_for (walker, 0.1f, surface, world);
  walker.jump ();
  float apex = 0.0f;
  int airborne_steps = 0;
  for (int i = 0; i < 240; ++i) {
    walker.update (seconds (walker_test_step), surface, world);
    apex =
      std::max<float> (apex, position_value (walker.position ())[1] - 5.0f);
    if (!walker.grounded ())
      ++airborne_steps;
  }
  const float g =
    mov::Character::gravity.numerical_value_in (u::m / pow<2> (u::s));
  const float v = speed_value (mov::Character::jump_speed);
  MOPPE_CHECK_NEAR (apex, v * v / (2.0f * g), 0.03f);
  MOPPE_CHECK_NEAR (airborne_steps * walker_test_step, 2.0f * v / g, 0.03f);
  MOPPE_CHECK (walker.grounded ());
  MOPPE_CHECK_NEAR (position_value (walker.position ())[1], 5.0f, 1e-4f);
  MOPPE_CHECK_NEAR (
    walker.state ().body.landing_speed.numerical_value_in (u::m / u::s),
    v,
    0.15f);

  // Run off a two-metre ledge and press jump a moment too late: the jump
  // still comes, because the ground was there an instant ago.
  const map::SurfaceGeometry ledge = walker_test_ground (
    [] (float x, float) { return x < 50.0f ? 7.0f : 5.0f; });
  game::Walker late;
  late.spawn (position (Vec3 (46, 7, 64)), aim (1, 0, 0));
  late.set_walk (sig (1.0f));
  int guard = 0;
  while (late.grounded () && guard++ < 600)
    late.update (seconds (walker_test_step), ledge, world);
  MOPPE_CHECK (!late.grounded ());
  walk_for (late, 0.06f, ledge, world);
  late.jump ();
  late.update (seconds (walker_test_step), ledge, world);
  MOPPE_CHECK (velocity_value (late.velocity ())[1] > 0.9f * v);
}

MOPPE_TEST (walker_steps_onto_low_rocks_and_is_stopped_by_tall_ones) {
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float, float) { return 5.0f; });
  const game::WorldParams world = walker_test_world ();
  // Buried vertical capsules like the boulder colliders: one whose top is
  // a shin high, one at chest height.
  const auto rock = [] (float x, float top, float radius) {
    return mov::Trunk { position (Vec3 (x, top - 2.0f - radius, 64)),
                        aim (0, 1, 0),
                        2.0f * u::m,
                        radius * u::m };
  };
  mov::TrunkField rocks;
  rocks.set_trunks ({ rock (30, 5.3f, 0.8f), rock (40, 6.3f, 0.8f) },
                    plan_extent (0.0f * u::m, 0.0f * u::m));
  rocks.focus (position (Vec3 (35, 5, 64)));

  game::Walker walker;
  walker.spawn (position (Vec3 (26, 5, 64)), aim (1, 0, 0));
  walker.set_walk (sig (1.0f));
  float highest = 0.0f;
  for (int i = 0; i < 600; ++i) {
    walker.update (seconds (walker_test_step), surface, world, &rocks);
    highest = std::max<float> (highest, position_value (walker.position ())[1]);
  }
  // Up and over the low rock, then held at the tall one's flank.
  MOPPE_CHECK_NEAR (highest, 5.3f, 0.05f);
  MOPPE_CHECK (position_value (walker.position ())[0] > 31.0f);
  MOPPE_CHECK (position_value (walker.position ())[0] < 40.0f - 0.8f);
  MOPPE_CHECK_NEAR (position_value (walker.position ())[1], 5.0f, 1e-3f);
}

MOPPE_TEST (walker_cannot_climb_a_bank_too_steep_to_stand_on) {
  // A 70-degree bank rising from x = 40.
  const map::SurfaceGeometry surface = walker_test_ground (
    [] (float x, float) { return 5.0f + std::max (0.0f, x - 40.0f) * 2.75f; });
  const game::WorldParams world = walker_test_world ();
  game::Walker walker;
  walker.spawn (position (Vec3 (35, 5, 64)), aim (1, 0, 0));
  walker.set_walk (sig (1.0f));
  walk_for (walker, 4.0f, surface, world);
  MOPPE_CHECK (position_value (walker.position ())[1] <
               5.0f + meters_value (mov::Character::step_height));
  MOPPE_CHECK (position_value (walker.position ())[0] < 40.5f);
}

MOPPE_TEST (walker_checkpoint_resumes_the_same_walk) {
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float x, float z) {
      return 8.0f + 1.5f * std::sin (x * 0.2f) * std::cos (z * 0.15f);
    });
  const game::WorldParams world = walker_test_world ();
  mov::TrunkField trunks;
  trunks.set_trunks ({ { position (Vec3 (52, 0, 61)),
                         aim (0, 1, 0),
                         20.0f * u::m,
                         0.35f * u::m },
                       { position (Vec3 (60, 0, 63.5f)),
                         aim (0, 1, 0),
                         20.0f * u::m,
                         0.5f * u::m } },
                     plan_extent (0.0f * u::m, 0.0f * u::m));
  trunks.focus (position (Vec3 (55, 8, 62)));

  const auto drive = [&] (game::Walker& walker, int from, int to) {
    for (int i = from; i < to; ++i) {
      walker.set_walk (sig (1.0f));
      walker.set_run (i > 120);
      walker.set_strafe (sig (i % 200 < 100 ? 0.3f : -0.2f));
      walker.turn_by ((i % 90 < 45 ? 0.004f : -0.003f) * u::rad);
      if (i % 150 == 30)
        walker.jump ();
      walker.update (seconds (walker_test_step), surface, world, &trunks);
    }
  };

  game::Walker live;
  live.spawn (position (Vec3 (45, 12, 62)), aim (1, 0, 0.1f));
  drive (live, 0, 200);
  const game::Walker::State checkpoint = live.state ();
  drive (live, 200, 600);

  game::Walker resumed;
  resumed.spawn (position (Vec3 (0, 0, 0)), aim (0, 0, 1));
  resumed.restore (checkpoint);
  drive (resumed, 200, 600);

  const Vec3 a = position_value (live.position ()),
             b = position_value (resumed.position ());
  MOPPE_CHECK (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]);
  const Vec3 va = velocity_value (live.velocity ()),
             vb = velocity_value (resumed.velocity ());
  MOPPE_CHECK (va[0] == vb[0] && va[1] == vb[1] && va[2] == vb[2]);
  MOPPE_CHECK (live.stride_phase () == resumed.stride_phase ());
  MOPPE_CHECK (live.grounded () == resumed.grounded ());
  // The walk really went somewhere.
  MOPPE_CHECK (length (a - Vec3 (45, 12, 62)) > 10.0f);
}

MOPPE_TEST (avatar_shifts_weight_without_shuffling_or_snapping_at_rest) {
  // Follow a full weight shift and the strap adjustment at 60 Hz. With
  // almost straight legs even a small jump in hip height pops a knee.
  game::WalkerPose w;
  const auto rest = game::pose_avatar (w, 0.f * u::s);
  const auto travel = [] (displacement_t d) { return d.magnitude (); };
  auto last = rest;
  meters_t sway {};
  for (int i = 1; i <= 12 * 60; ++i) {
    const auto t = i * (1.f / 60) * u::s;
    w.adjusting_pack = game::pack_adjustment (t);
    const auto k = game::pose_avatar (w, t);
    MOPPE_CHECK (y_of (k.pelvis) > .935f * u::m);
    sway = std::max (sway, abs (x_of (k.pelvis) - x_of (rest.pelvis)));
    for (int side : { 0, 1 }) {
      MOPPE_CHECK (travel (k.heel[side] - rest.heel[side]) < .0001f * u::m);
      MOPPE_CHECK (travel (k.toe[side] - rest.toe[side]) < .0001f * u::m);
      MOPPE_CHECK (travel (k.knee[side] - last.knee[side]) < .002f * u::m);
    }
    last = k;
  }
  MOPPE_CHECK (sway > .01f * u::m);
}

MOPPE_TEST (a_weight_transfer_changes_the_straighter_leg_with_both_soles_set) {
  game::Physiology body;
  game::WalkerPose w;
  w.body = body.pose ();
  constexpr auto dt = (1.f / 60) * u::s;
  const auto rest = game::pose_avatar (w, {});
  auto last = rest;
  bool loaded[2] {};
  for (int i = 1; i <= 18 * 60; ++i) {
    body.step (dt, {});
    w.body = body.pose ();
    const auto t = i * dt;
    w.adjusting_pack = game::pack_adjustment (t);
    const auto k = game::pose_avatar (w, t);
    const auto support = w.body.posture.support;
    for (int j : { 0, 1 }) {
      MOPPE_CHECK ((k.heel[j] - rest.heel[j]).magnitude () < .0001f * u::m);
      MOPPE_CHECK ((k.toe[j] - rest.toe[j]).magnitude () < .0001f * u::m);
      MOPPE_CHECK ((k.knee[j] - last.knee[j]).magnitude () < .002f * u::m);
      const auto side = j == 0 ? -1 : 1;
      if (side * support > .43f * control_signal[one] &&
          w.body.posture.adjustment < .12f * blend_weight[one]) {
        loaded[j] = true;
        const auto hip_height = y_of (k.hip[j]);
        const auto leg = (k.hip[j] - k.ankle[j]).magnitude ();
        const auto other = (k.hip[1 - j] - k.ankle[1 - j]).magnitude ();
        MOPPE_CHECK (leg > other + .003f * u::m);
        MOPPE_CHECK (leg < game::avatar_size::thigh + game::avatar_size::shin);
        MOPPE_CHECK (hip_height > y_of (k.hip[1 - j]));
        MOPPE_CHECK (y_of (k.shoulder[j]) < y_of (k.shoulder[1 - j]));
        MOPPE_CHECK (side * x_of (k.pelvis) > .04f * u::m);
        MOPPE_CHECK (side * x_of (k.head) < side * x_of (k.ankle[j]));
      }
    }
    last = k;
  }
  MOPPE_CHECK (loaded[0] && loaded[1]);
}

MOPPE_TEST (a_deliberate_look_takes_priority_over_a_passing_glance) {
  game::WalkerPose w;
  w.body.active = true;
  w.look_aside = .73f * u::rad;
  const auto straight = game::pose_avatar (w, {});
  w.body.posture.attention = -.3f * u::rad;
  w.body.posture.head_turn = -.14f * u::rad;
  w.body.posture.chest_turn = -.04f * u::rad;
  const auto busy = game::pose_avatar (w, {});
  MOPPE_CHECK (busy.head_forward == straight.head_forward);
  MOPPE_CHECK (busy.chest_forward == straight.chest_forward);
  MOPPE_CHECK (busy.eyes_aside == straight.eyes_aside);
  w.look_aside = {};
  const auto free = game::pose_avatar (w, {});
  MOPPE_CHECK (free.eyes_aside < -.002f * u::m);
  MOPPE_CHECK (direction_value (free.head_forward)[0] < -.12f);
  MOPPE_CHECK (abs (y_of (free.neck) - y_of (straight.neck)) < .003f * u::m);
}

MOPPE_TEST (avatar_plants_its_stance_foot_while_walking) {
  // Between two poses a few steps apart in mid-stance, the planted foot
  // stays put in the world while the body moves on.
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float, float) { return 5.0f; });
  const game::WorldParams world = walker_test_world ();
  game::Walker walker;
  walker.spawn (position (Vec3 (20, 5, 64)), aim (1, 0, 0));
  walker.set_walk (sig (1.0f));
  walk_for (walker, 2.0f, surface, world);
  // Advance until the left foot is early in its stance.
  int guard = 0;
  while (std::fmod (walker.stride_phase ().numerical_value_in (one), 1.0f) >
           0.05f &&
         guard++ < 400)
    walker.update (seconds (walker_test_step), surface, world);
  const game::AvatarSkeleton before =
    game::pose_avatar (game::walker_pose (walker), 0.0f * u::s);
  walk_for (walker, 0.1f, surface, world);
  const game::AvatarSkeleton after =
    game::pose_avatar (game::walker_pose (walker), 0.0f * u::s);
  MOPPE_CHECK (position_value (after.pelvis)[0] -
                 position_value (before.pelvis)[0] >
               0.20f);
  MOPPE_CHECK_NEAR (position_value (after.ankle[0])[0],
                    position_value (before.ankle[0])[0],
                    0.02f);
  MOPPE_CHECK_NEAR (position_value (after.ankle[0])[1],
                    position_value (before.ankle[0])[1],
                    0.02f);
  // Limbs keep their lengths through the IK.
  MOPPE_CHECK_NEAR (
    length (position_value (after.knee[1]) - position_value (after.hip[1])),
    meters_value (game::avatar_size::thigh),
    1e-3f);
  MOPPE_CHECK_NEAR (
    length (position_value (after.ankle[1]) - position_value (after.knee[1])),
    meters_value (game::avatar_size::shin),
    1e-3f);
}

MOPPE_TEST (avatar_rolls_the_stance_foot_over_sloping_ground) {
  game::WalkerPose walker;
  walker.stride_speed = 3.0f * u::m / u::s;
  walker.velocity = velocity (Vec3 (0, 0, 3));
  walker.ground_normal = unit_direction (normalized (Vec3 (-0.12f, 1, -0.24f)));
  const auto clearance = [&] (const position_t& point) {
    return dot (direction_value (walker.ground_normal),
                position_value (point)) *
           u::m;
  };
  auto foot = [&] (float phase) {
    walker.stride_phase = phase * proportion[one];
    const auto pose = game::pose_avatar (walker, 0.0f * u::s);
    const meters_t heel = clearance (pose.heel[0]),
                   toe = clearance (pose.toe[0]);
    // The rig markers are just inside the boot. At least one end is
    // down throughout stance and neither cuts through the hillside.
    MOPPE_CHECK (std::min (heel, toe) >= 0.0f * u::m);
    MOPPE_CHECK (std::min (heel, toe) < 0.02f * u::m);
    return toe - heel;
  };
  MOPPE_CHECK (foot (0.0f) > 0.03f * u::m);         // heel strike
  MOPPE_CHECK (abs (foot (0.20f)) < 0.001f * u::m); // sole flat to the hill
  MOPPE_CHECK (foot (0.49f) < -0.06f * u::m);       // toe-off
}

MOPPE_TEST (walker_body_follows_the_look_at_a_body_s_pace) {
  const map::SurfaceGeometry surface =
    walker_test_ground ([] (float, float) { return 5.0f; });
  const game::WorldParams world = walker_test_world ();
  const auto yaw = [] (const direction_t& d) {
    const Vec3& v = direction_value (d);
    return std::atan2 (v[0], v[2]);
  };

  // Standing, a glance aside turns the head, not the body.
  game::Walker walker;
  walker.spawn (position (Vec3 (40, 5, 64)), aim (0, 0, 1));
  walker.turn_by ((0.8f) * u::rad);
  walk_for (walker, 1.0f, surface, world);
  MOPPE_CHECK_NEAR (yaw (walker.facing ()), 0.0f, 1e-4f);

  // A look further round than the chest can twist steps the feet round
  // after it, on the spot, until the body faces it -- but not at once.
  walker.turn_by ((1.4f) * u::rad);
  walk_for (walker, 0.1f, surface, world);
  const float early = radians_value (
    abs (game::yaw_between (walker.facing (), walker.heading ())));
  MOPPE_CHECK (early > 1.5f);
  MOPPE_CHECK (
    std::abs (walker.turn_speed ().numerical_value_in (u::rad / u::s)) > 0.5f);
  walk_for (walker, 2.0f, surface, world);
  MOPPE_CHECK_NEAR (
    radians_value (game::yaw_between (walker.facing (), walker.heading ())),
    0.0f,
    0.05f);
  MOPPE_CHECK (length (position_value (walker.position ()) - Vec3 (40, 5, 64)) <
               0.05f);

  // A look spun twice round in a moment: the body keeps stepping round
  // the way the look went rather than snapping or turning back.
  game::Walker spun;
  spun.spawn (position (Vec3 (40, 5, 64)), aim (0, 0, 1));
  for (int i = 0; i < 60; ++i) {
    spun.turn_by ((4.0f * PI / 60.0f) * u::rad);
    spun.update (seconds (walker_test_step), surface, world);
  }
  const float way =
    spun.turn_speed ().numerical_value_in (u::rad / u::s) > 0.0f ? 1.0f : -1.0f;
  MOPPE_CHECK (
    std::abs (spun.turn_speed ().numerical_value_in (u::rad / u::s)) > 1.0f);
  for (int i = 0; i < 120; ++i) {
    MOPPE_CHECK (way * spun.turn_speed ().numerical_value_in (u::rad / u::s) >
                 -1e-3f);
    MOPPE_CHECK (
      std::abs (spun.turn_speed ().numerical_value_in (u::rad / u::s)) < 3.5f);
    spun.update (seconds (walker_test_step), surface, world);
  }

  // Walking, the body comes round briskly but not instantly, and the
  // walker still goes where it looks.
  game::Walker going;
  going.spawn (position (Vec3 (40, 5, 64)), aim (0, 0, 1));
  going.set_walk (sig (1.0f));
  walk_for (going, 1.0f, surface, world);
  going.turn_by ((1.5f) * u::rad);
  going.update (seconds (walker_test_step), surface, world);
  MOPPE_CHECK (std::abs (going.turn_speed ().numerical_value_in (
                 u::rad / u::s)) <= 6.0f + 1e-3f);
  MOPPE_CHECK (abs (game::yaw_between (going.facing (), going.heading ())) >
               1.3f * u::rad);
  walk_for (going, 1.0f, surface, world);
  MOPPE_CHECK_NEAR (
    radians_value (game::yaw_between (going.facing (), going.heading ())),
    0.0f,
    0.02f);
  const Vec3 v = velocity_value (going.velocity ());
  MOPPE_CHECK (dot (Vec3 (v[0], 0, v[2]), direction_value (going.heading ())) >
               0.9f * length (Vec3 (v[0], 0, v[2])));
}

MOPPE_TEST (walker_turns_without_crossing_knees_or_whipping_the_head) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.f; });
  const auto world = walker_test_world ();
  // Reverse the look partway through a step. The knees used to pass
  // through one another and the head would turn well past the target.
  for (const int steps : { 210, 238, 254 }) {
    game::Walker w;
    w.spawn (position (Vec3 (48, 5, 48)), aim (0, 0, 1));
    const auto dt = seconds (walker_test_step);
    w.set_walk (sig (1));
    for (int i = 0; i < steps; ++i)
      w.update (dt, surface, world);
    const auto pose = [&] {
      return game::pose_avatar (game::walker_pose (w), 0.f * u::s);
    };
    auto last = pose ();
    w.turn_by (2.9f * u::rad);
    for (int i = 0; i < 120; ++i) {
      w.update (dt, surface, world);
      const auto k = pose ();
      const auto yaw = game::yaw_between (last.head_forward, k.head_forward);
      MOPPE_CHECK (abs (yaw) < 11.f * u::rad / u::s * dt);
      MOPPE_CHECK ((k.knee[0] - k.knee[1]).magnitude () > .15f * u::m);
      if (i > 55)
        MOPPE_CHECK (abs (game::yaw_between (k.head_forward, w.heading ())) <
                     .09f * u::rad);
      last = k;
    }
  }
}

MOPPE_TEST (avatar_accepts_a_clip_starting_before_the_first_strike) {
  game::WalkerPose w;
  w.stride_speed = game::Walker::walk_speed;
  w.velocity = velocity (Vec3 (0, 0, speed_value (w.stride_speed)));
  w.stride_phase = -.125f * proportion[one];
  const auto lead = game::pose_avatar (w, 0.f * u::s);
  w.stride_phase += 1.f * proportion[one];
  const auto loop = game::pose_avatar (w, 0.f * u::s);
  MOPPE_CHECK ((lead.pelvis - loop.pelvis).magnitude () < .001f * u::m);
  MOPPE_CHECK ((lead.toe[0] - loop.toe[0]).magnitude () < .001f * u::m);
}

MOPPE_TEST (avatar_run_has_flight_knee_drive_and_smooth_support) {
  game::WalkerPose w;
  for (const speed_t speed :
       { game::Walker::walk_speed, game::Walker::run_speed }) {
    w.stride_speed = speed;
    w.velocity = velocity (Vec3 (0, 0, speed_value (speed)));
    int in_flight = 0;
    meters_t high_heel {}, high_wrist {}, peak_change {}, last {}, previous {};
    meters_t last_head {}, head_travel {}, hip_travel {}, peak_step {};
    for (int i = 0; i < 122; ++i) {
      w.stride_phase = (i % 120) / 120.0f * proportion[one];
      const auto p = game::pose_avatar (w, 0.0f * u::s);
      high_heel = std::max (high_heel, y_of (p.heel[0]));
      high_wrist = std::max (high_wrist, y_of (p.wrist[0]));
      const auto clearance = [&] (int j) {
        return std::min (y_of (p.heel[j]), y_of (p.toe[j]));
      };
      if (std::min (clearance (0), clearance (1)) > .04f * u::m)
        ++in_flight;
      // A hard reach clamp used to introduce a second sharp dip as
      // the free leg reached forward. Check the wrap at heel strike too.
      const meters_t height = y_of (p.pelvis);
      if (i > 0) {
        head_travel += abs (y_of (p.head) - last_head);
        hip_travel += abs (height - last);
        peak_step = std::max (peak_step, abs (height - last));
      }
      last_head = y_of (p.head);
      if (i >= 2)
        peak_change =
          std::max (peak_change, abs (height - 2 * last + previous));
      previous = last;
      last = height;
    }
    MOPPE_CHECK (peak_change < .005f * u::m);
    // The neck absorbs part of each step. A rushing dip before
    // touchdown still reads as a jolt even if interpolated smoothly.
    MOPPE_CHECK (head_travel < .92f * hip_travel);
    const auto cadence = game::gait_timing (
      speed, w.turn_speed, w.heading, w.velocity, w.ground_normal);
    const speed_t peak_rise = peak_step * 120.f * cadence.rate;
    if (speed == game::Walker::walk_speed) {
      MOPPE_CHECK (peak_rise < .8f * u::m / u::s);
      MOPPE_CHECK (in_flight == 0);
      MOPPE_CHECK (high_heel < .25f * u::m);
      MOPPE_CHECK (high_wrist < 1.10f * u::m);
    } else {
      MOPPE_CHECK (peak_rise < 1.35f * u::m / u::s);
      MOPPE_CHECK (in_flight > 20);
      MOPPE_CHECK (high_heel > .45f * u::m);
      MOPPE_CHECK (high_wrist > 1.20f * u::m);
    }
  }
}

MOPPE_TEST (avatar_releases_the_knee_once_at_toe_off) {
  // Follow the loaded leg through push-off and early recovery. It can
  // extend, then fold, but a second extension kicks the knee backwards.
  for (const speed_t speed :
       { game::Walker::walk_speed, game::Walker::run_speed }) {
    game::WalkerPose w;
    w.stride_speed = speed;
    w.velocity = velocity (Vec3 (0, 0, speed_value (speed)));
    const auto span = [&] (proportion_t phase) -> meters_t {
      w.stride_phase = phase;
      const auto k = game::pose_avatar (w, 0.f * u::s);
      return (k.hip[0] - k.ankle[0]).magnitude ();
    };
    const bool walk = speed == game::Walker::walk_speed;
    const auto start = (walk ? .34f : .10f) * proportion[one];
    const auto end = (walk ? .75f : .43f) * proportion[one];
    const meters_t first = span (start);
    meters_t last = first, longest = first, total {};
    for (int i = 1; i <= 96; ++i) {
      const meters_t reach = span (start + (end - start) * (i / 96.f));
      total += abs (reach - last);
      longest = std::max (longest, reach);
      last = reach;
    }
    const meters_t single_push = (longest - first) + (longest - last);
    MOPPE_CHECK (total - single_push < .023f * u::m);
  }
}

MOPPE_TEST (avatar_sprint_swings_the_hands_clear_of_the_shirt) {
  game::WalkerPose w;
  w.stride_speed = game::Walker::run_speed;
  w.velocity = velocity (Vec3 (0, 0, speed_value (w.stride_speed)));
  meters_t least = 2.f * u::m;
  for (int i = 0; i < 96; ++i) {
    w.stride_phase = (i / 96.f) * proportion[one];
    const auto k = game::pose_avatar (w, 0.f * u::s);
    for (int side : { 0, 1 }) {
      // The hand can come in towards the centre of the chest at
      // the front of the swing. Beside the belt it needs more room.
      for (const auto& p : { k.wrist[side], game::hand_grip (k, side) }) {
        const auto axis = y_of (p) > y_of (k.waist) ? k.waist : k.pelvis;
        least = std::min (least, length (plan (p - axis)));
      }
    }
  }
  MOPPE_CHECK (least > .235f * u::m);
}

MOPPE_TEST (avatar_pivots_about_the_standing_boot) {
  // A pivot in place and a walking turn. During the flat part of
  // stance the ankle stays still even as the pelvis travels an arc.
  for (const speed_t speed : { speed_t {}, game::Walker::walk_speed }) {
    game::WalkerPose w;
    w.stride_speed = speed;
    w.turn_speed = 2.4f * u::rad / u::s;
    const auto cadence =
      game::gait_timing (speed,
                         w.turn_speed,
                         w.heading,
                         velocity (Vec3 (0, 0, speed_value (speed))),
                         w.ground_normal);
    const auto ankle = [&] (float phase) {
      const auto angle = w.turn_speed * (phase / cadence.rate);
      const meters_t radius = speed / w.turn_speed * u::rad;
      w.position =
        at_height (plan_position (radius * (1.0f - libm::cos (angle)),
                                  radius * libm::sin (angle)),
                   0.0f * u::m);
      w.heading = unit_direction (game::yawed (Vec3 (0, 0, 1), angle));
      w.velocity = velocity (direction_value (w.heading) * speed_value (speed));
      w.stride_phase = phase * proportion[one];
      return game::pose_avatar (w, 0.0f * u::s).ankle[0];
    };
    const position_t start = ankle (.15f);
    const position_t end = ankle (.27f);
    MOPPE_CHECK (length (position_value (start) - position_value (end)) <
                 .002f);
  }
}

MOPPE_TEST (avatar_side_steps_clear_the_other_foot) {
  game::WalkerPose w;
  for (const speed_t speed :
       { game::Walker::walk_speed, game::Walker::run_speed }) {
    w.stride_speed = speed;
    for (int angle = 0; angle <= 180; angle += 5) {
      const radians_t bearing = PI * angle / 180.0f * u::rad;
      w.velocity =
        velocity (game::yawed (Vec3 (0, 0, speed_value (speed)), bearing));
      for (int i = 0; i < 60; ++i) {
        w.stride_phase = i / 60.0f * proportion[one];
        const auto p = game::pose_avatar (w, 0.0f * u::s);
        const Vec3 gap =
          position_value (p.ankle[1]) - position_value (p.ankle[0]);
        MOPPE_CHECK (length (gap) > .13f);
        if (angle == 90)
          MOPPE_CHECK (gap[0] > .12f);
        if (angle == 180 && i == 0)
          MOPPE_CHECK (y_of (p.heel[0]) > y_of (p.toe[0]) + .04f * u::m);
      }
    }
  }
}

MOPPE_TEST (avatar_follows_both_triangles_across_a_crest_and_hollow) {
  // A 16 m cell with one high or low corner. Near vertices are 4 m
  // apart, with the shared edge running from (20,16) to (16,20).
  for (const int sign : { -1, 1 }) {
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      8, 8, spatial_extent_in_metres (Vec3 (128, 0, 128))));
    auto& land = spatial::get<terrain::surface_elevation> (surface);
    std::ranges::fill (land, terrain::surface_elevation_point (6.f * u::m));
    spatial::get<terrain::surface_elevation> (
      surface[terrain::TerrainIndex { 2, 2 }]) =
      terrain::surface_elevation_point ((6.f + sign * 32.f) * u::m);
    map::rebuild_geometry (surface);
    const auto near = mov::mesh_contact (surface, plan_position (17.5f, 17.5f));
    const auto far = mov::mesh_contact (surface, plan_position (19.f, 19.f));
    MOPPE_CHECK_NEAR (meters_value (near.height), 6.f, .0001f);
    MOPPE_CHECK_NEAR (meters_value (far.height), 6.f + sign, .0001f);
    MOPPE_CHECK_NEAR (direction_value (far.normal)[0], -.408248f * sign, .001f);
    MOPPE_CHECK_NEAR (direction_value (far.normal)[2], -.408248f * sign, .001f);
    const auto wrapped =
      mov::mesh_contact (surface, plan_position (-109.f, 147.f));
    MOPPE_CHECK_NEAR (meters_value (wrapped.height), 6.f + sign, .0001f);
    const auto h = mov::ground_height (surface, 17.5f, 17.5f);
    MOPPE_CHECK_NEAR (h, 6.f + sign * .28125f, .0001f);
    game::WalkerPose w;
    const auto origin = position (Vec3 (17.5f, h, 17.5f));
    const auto k =
      game::pose_avatar (w, 0.f * u::s, false, { &surface, nullptr, origin });
    const auto flat = game::pose_avatar (w, 0.f * u::s);
    MOPPE_CHECK_NEAR (
      h + meters_value (y_of (k.pelvis) - y_of (flat.pelvis)), 6.f, .001f);
    for (int i = 0; i < 2; ++i) {
      MOPPE_CHECK_NEAR (
        h + meters_value (y_of (k.heel[i]) - y_of (flat.heel[i])), 6.f, .001f);
      MOPPE_CHECK_NEAR (
        h + meters_value (y_of (k.toe[i]) - y_of (flat.toe[i])), 6.f, .001f);
    }
    game::BlobShadow shadow;
    render::DrawList draw;
    shadow.under_walker (draw, surface, k, origin);
    MOPPE_CHECK (draw.vertices ().size () == 30);
    for (const auto& v : draw.vertices ())
      MOPPE_CHECK (v.py > 6.f && v.py < 6.06f);
  }
}

MOPPE_TEST (boots_clear_the_next_triangle_at_a_change_of_grade) {
  const auto surface = walker_test_ground (
    [] (float, float z) { return .55f * std::max (0.f, z - 32.f); });
  for (auto size : { .125f * scale_factor[one],
                     1.f * scale_factor[one],
                     10.f * scale_factor[one] }) {
    const position_t origin =
      position (Vec3 (32, 0, 32 - .08f * size.numerical_value_in (one)));
    const auto k = game::pose_avatar (
      {}, {}, false, { .surface = &surface, .origin = origin, .scale = size });
    for (const auto& toe : k.toe) {
      const position_t p = origin + scaled_by (toe.delta_from_zero (), size);
      const meters_t floor = mov::mesh_contact (surface, plan (p)).height;
      MOPPE_CHECK (y_of (p) >= floor - .0001f * u::m);
    }
  }
}

MOPPE_TEST (avatar_support_resamples_streamed_tiles_at_mesh_vertices) {
  // The GPU vertices are half a fine texel out of phase with the
  // height field. A spike ensures all three surfaces differ here.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    128, 128, spatial_extent_in_metres (Vec3 (2048, 0, 2048))));
  auto& land = spatial::get<terrain::surface_elevation> (surface);
  std::ranges::fill (land, terrain::surface_elevation_point (50.f * u::m));
  spatial::get<terrain::surface_elevation> (
    surface[terrain::TerrainIndex { 32, 32 }]) =
    terrain::surface_elevation_point (57.f * u::m);
  map::rebuild_geometry (surface);
  const auto feet = plan_position (513.f, 513.f);
  const auto coarse = mov::mesh_contact (surface, feet);
  terrain::TileRefinementParameters params;
  params.steps = terrain::iteration_count (1);
  terrain::FineTerrainCache cache (surface.domain (), land, params);
  cache.prime_around (feet, 0);
  cache.wait_idle ();
  const auto vertex = [&] (int x, int z) {
    const auto at = plan_position (x * 1.f * u::m, z * 1.f * u::m);
    return meters_t (cache.sample_height (at).value ().delta_from_zero ());
  };
  const auto expected = .5f * vertex (512, 512) + .25f * vertex (516, 512) +
                        .25f * vertex (512, 516);
  mov::attach_refinement (surface, &cache);
  const auto snapshot = cache.snapshot ();
  const auto support = mov::mesh_contact (surface, feet);
  const auto physics = mov::ground_height (surface, 513.f, 513.f);
  mov::attach_refinement (surface, nullptr);
  // A forest worker may finish this patch after a different refinement
  // has been attached, or after the window moved away from the tree.
  const auto root =
    mov::mesh_triangle (surface, feet, snapshot.get (), nullptr);
  MOPPE_CHECK (root.height == support.height);
  MOPPE_CHECK (dot (direction_value (root.normal),
                    direction_value (support.normal)) > .99999f);
  MOPPE_CHECK_NEAR (
    meters_value (support.height), meters_value (expected), .0001f);
  MOPPE_CHECK (abs (support.height - coarse.height) > .001f * u::m);
  MOPPE_CHECK (abs (support.height - physics * u::m) > .001f * u::m);
}

MOPPE_TEST (avatar_finds_a_different_support_for_each_boot) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.0f; });
  game::WalkerPose w;
  w.position = position (Vec3 (32, 5, 64));
  mov::SolidBox step;
  step.center = position (Vec3 (31.7f, 5.095f, 64));
  step.half_extents = spatial_extent_in_metres (Vec3 (.3f, .095f, 1));
  step.walkable_floor = true;
  mov::TrunkField rocks;
  rocks.set_trunks ({}, plan_extent (0.0f * u::m, 0.0f * u::m));
  rocks.append_boxes ({ &step, 1 });
  rocks.focus (w.position);
  const auto p =
    game::pose_avatar (w, 0.0f * u::s, false, { &surface, &rocks });
  // The left foot is up one stair, the right remains on the trail.
  MOPPE_CHECK_NEAR (meters_value (y_of (p.ankle[0])), 5.27f, .01f);
  MOPPE_CHECK_NEAR (meters_value (y_of (p.ankle[1])), 5.08f, .01f);
  MOPPE_CHECK (z_of (p.knee[0]) > z_of (p.knee[1]) + .10f * u::m);
  w.grounded = false;
  w.airborne = .28f * u::s;
  const auto jump =
    game::pose_avatar (w, 0.0f * u::s, false, { &surface, &rocks });
  MOPPE_CHECK (y_of (jump.ankle[0]) > 5.4f * u::m);
  MOPPE_CHECK (y_of (jump.ankle[1]) > 5.3f * u::m);
  MOPPE_CHECK (z_of (jump.wrist[0]) > z_of (jump.pelvis) + .20f * u::m);
}

MOPPE_TEST (avatar_casts_contact_shadows_on_the_floor_under_each_boot) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.0f; });
  mov::attach_floors (surface, [] (plan_position_t) {
    return terrain::surface_elevation_point (5.3f * u::m);
  });
  game::WalkerPose w;
  w.position = position (Vec3 (32, 5.3f, 64));
  auto k = game::pose_avatar (w, 0.f * u::s, false, { &surface });
  game::BlobShadow shadow;
  render::DrawList draw;
  draw.material (1.f, .2f, 0.f, 0.f); // Loose gear draws first.
  shadow.under_walker (draw, surface, k);
  mov::attach_floors (surface, {});
  MOPPE_CHECK (draw.runs ().size () == 1);
  MOPPE_CHECK (draw.vertices ().size () == 30);
  for (const auto& v : draw.vertices ()) {
    MOPPE_CHECK (v.surface.a == 0);
    MOPPE_CHECK (v.py > 5.3f && v.py < 5.36f);
  }

  const auto local = game::pose_avatar ({}, {});
  const auto origin = position (Vec3 (32, 5, 64));
  for (auto size : { .125f * scale_factor[one], 10.f * scale_factor[one] }) {
    draw.clear ();
    shadow.under_walker (draw, surface, local, origin, {}, size);
    MOPPE_CHECK (draw.vertices ().size () == 30);
    const auto& v = draw.vertices ();
    // Both sides of the first boot's shadow should stay on its side
    // of the body at the same relative distance as the heel.
    const meters_t centre = (.5f * (v[6].px + v[8].px) - 32.f) * u::m;
    MOPPE_CHECK (abs (centre - scaled_by (x_of (local.heel[0]), size)) <
                 scaled_by (.01f * u::m, size));
  }

  // The left foot lifts off. Only the body and the right heel and toe
  // still touch the trail with their shadows.
  k = game::pose_avatar (w, 0.f * u::s);
  k.heel[1] = at_height (plan (k.heel[1]), 5.f * u::m);
  k.toe[1] = at_height (plan (k.toe[1]), 5.f * u::m);
  draw.clear ();
  shadow.under_walker (draw, surface, k);
  MOPPE_CHECK (draw.vertices ().size () == 18);
}

MOPPE_TEST (tyre_shadows_follow_the_floor_and_leave_it_on_a_jump) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.f; });
  mov::attach_floors (surface, [] (plan_position_t) {
    return terrain::surface_elevation_point (5.3f * u::m);
  });
  game::BlobShadow shadow;
  render::DrawList draw;
  const auto hub = position (Vec3 (32, 5.7f, 64));
  const auto tyre = [&] (position_t centre) {
    shadow.under_tyre (
      draw, surface, centre, .4f * u::m, 1.f * proportion[one]);
  };
  tyre (hub);
  tyre (at_height (plan (hub), 5.82f * u::m));
  tyre (at_height (plan (hub), 6.1f * u::m));
  mov::attach_floors (surface, {});
  MOPPE_CHECK (draw.runs ().size () == 1);
  MOPPE_CHECK (draw.vertices ().size () == 12);
  for (const auto& v : draw.vertices ())
    MOPPE_CHECK_NEAR (v.py, 5.317f, .001f);
  MOPPE_CHECK (draw.vertices ()[6].color.a < draw.vertices ()[0].color.a);
}

MOPPE_TEST (avatar_slow_steps_keep_a_planted_heel) {
  game::WalkerPose w;
  for (const float v : { .2f, .4f, .7f, 1.f, 1.4f, 2.45f }) {
    w.stride_speed = v * u::m / u::s;
    w.velocity = velocity (Vec3 (0, 0, v));
    const auto gait = game::gait_timing (
      w.stride_speed, w.turn_speed, w.heading, w.velocity, w.ground_normal);
    const auto heel = [&] (float phase) {
      w.position = position (Vec3 (0, 0, meters_value (gait.distance) * phase));
      w.stride_phase = phase * proportion[one];
      return game::pose_avatar (w, 0.f * u::s).heel[0];
    };
    const position_t planted = heel (.11f);
    const position_t later = heel (.22f);
    MOPPE_CHECK (length (plan (later - planted)) < .001f * u::m);
  }
}

MOPPE_TEST (avatar_shortens_the_stride_on_a_steep_trail) {
  game::WalkerPose w;
  for (const speed_t speed :
       { game::Walker::walk_speed, game::Walker::run_speed }) {
    w.stride_speed = speed;
    w.velocity = velocity (Vec3 (0, 0, speed_value (speed)));
    const auto distance = [&] {
      return game::gait_timing (
               speed, w.turn_speed, w.heading, w.velocity, w.ground_normal)
        .distance;
    };
    w.ground_normal = aim (0, 1, 0);
    const meters_t flat = distance ();
    for (const float slope : { -.75f, -.5f, .5f, .75f }) {
      const auto n = normalized (Vec3 (0, 1, -slope));
      w.ground_normal = unit_direction (n);
      MOPPE_CHECK (distance () < .8f * flat);
      for (int i = 0; i < 80; ++i) {
        w.stride_phase = (i / 80.f) * proportion[one];
        const auto k = game::pose_avatar (w, 0.f * u::s);
        MOPPE_CHECK (y_of (k.pelvis) > .73f * u::m);
        for (const auto& tip : { k.heel[0], k.toe[0] })
          MOPPE_CHECK (dot (n, position_value (tip)) > -.005f);
      }
    }
  }
}

MOPPE_TEST (avatar_brakes_backwards_and_leaps_from_either_leg) {
  const auto surface = walker_test_ground ([] (float, float) { return 10.f; });
  const auto world = walker_test_world ();
  for (const float axis : { -1.f, 1.f }) {
    game::Walker walker;
    walker.spawn (position (Vec3 (32, 10, 32)), aim (0, 0, 1));
    walker.set_walk (sig (axis));
    walker.set_run (true);
    walk_for (walker, 1.f, surface, world);
    auto state = walker.state ();
    for (int i = -1; i < 16; ++i) {
      walker.restore (state);
      if (i < 0)
        walker.set_walk (sig (0));
      else
        walker.jump ();
      const auto pose = [&] {
        return game::pose_avatar (game::walker_pose (walker), 0.f * u::s);
      };
      auto last = pose ();
      for (int step = 0; step < 105; ++step) {
        const auto feet = walker.position ();
        walker.update (seconds (walker_test_step), surface, world);
        const auto travel = displacement_value (walker.position () - feet);
        const auto k = pose ();
        for (int leg = 0; leg < 2; ++leg) {
          const auto delta =
            displacement_value (k.ankle[leg] - last.ankle[leg]);
          // In particular, changing the leading knee as the vertical
          // velocity crossed zero used to teleport the trailing foot.
          MOPPE_CHECK (length (delta) < .15f);
          if (!walker.grounded () &&
              abs (y_of (walker.velocity ())) < 1.f * u::m / u::s)
            MOPPE_CHECK (length (delta - travel) < .045f);
        }
        last = k;
      }
      state.stride_phase = (i + 1) / 16.f * proportion[one];
    }
  }
}

MOPPE_TEST (walker_loose_cloth_follows_inertia_and_settles_after_braking) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.f; });
  const auto world = walker_test_world ();
  game::Walker w;
  w.spawn (position (Vec3 (32, 5, 32)), aim (0, 0, 1));
  w.set_walk (sig (1));
  w.set_run (true);
  walk_for (w, .18f, surface, world);
  MOPPE_CHECK (w.state ().cloth_pitch.angle < -.1f * u::rad);
  walk_for (w, .8f, surface, world);
  w.set_walk (sig (0));
  walk_for (w, .15f, surface, world);
  const auto brake = w.state ();
  MOPPE_CHECK (brake.cloth_pitch.angle > .1f * u::rad);
  w.set_strafe (sig (1));
  walk_for (w, .12f, surface, world);
  const auto slide = game::walker_pose (w);
  MOPPE_CHECK (abs (slide.cloth_sway) > .1f * u::rad);
  w.restore (brake);
  w.set_strafe (sig (1));
  walk_for (w, .12f, surface, world);
  MOPPE_CHECK (game::walker_pose (w).cloth_sway == slide.cloth_sway);
  MOPPE_CHECK (game::walker_pose (w).cloth_pitch == slide.cloth_pitch);
  w.set_strafe (sig (0));
  walk_for (w, 2.f, surface, world);
  MOPPE_CHECK (abs (w.state ().cloth_pitch.angle) < .001f * u::rad);
  MOPPE_CHECK (abs (w.state ().cloth_sway.angle) < .001f * u::rad);
}

MOPPE_TEST (the_strap_stays_loaded_before_the_shoulder_releases) {
  game::Physiology body;
  game::WalkerPose w;
  auto last = game::pose_avatar (w, {});
  const auto dt = (1.f / 120) * u::s;
  auto previous = last;
  seconds_t held {};
  for (int i = 1; i <= 8 * 120; ++i) {
    body.step (dt, {});
    w.body = body.pose ();
    w.adjusting_pack = game::pack_adjustment (i * dt);
    const auto now = game::pose_avatar (w, i * dt);
    if (now.strap_pull > .0269f * u::m)
      held += dt;
    // At 120 Hz, bound the change of velocity through contact and
    // release. Looking down or shifting weight can overlap the tug.
    if (i > 5 * 120) {
      const auto change = [] (position_t a, position_t b, position_t c) {
        return ((a - b) - (b - c)).magnitude ();
      };
      MOPPE_CHECK (change (now.head, last.head, previous.head) <
                   .00017f * u::m);
      MOPPE_CHECK (change (now.wrist[1], last.wrist[1], previous.wrist[1]) <
                   .00057f * u::m);
    }
    previous = last;
    last = now;
  }
  MOPPE_CHECK (held >= .13f * u::s);
}

MOPPE_TEST (walker_settles_the_pack_and_can_break_into_a_run) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.f; });
  const auto world = walker_test_world ();
  game::Walker w;
  w.spawn (position (Vec3 (32, 5, 32)), aim (0, 0, 1));
  walk_for (w, 5.5f, surface, world);
  const auto pose = [&] {
    return game::pose_avatar (game::walker_pose (w), 0.f * u::s);
  };
  auto last = pose ();
  auto peak = w.state ();
  const auto dt = seconds (walker_test_step);
  for (int step = 0; step < 240; ++step) {
    w.update (dt, surface, world);
    const auto k = pose ();
    const auto distance =
      length (displacement_value (k.wrist[1] - last.wrist[1])) * u::m;
    MOPPE_CHECK (distance < .02f * u::m);
    if (w.state ().adjusting_pack > peak.adjusting_pack)
      peak = w.state ();
    last = k;
  }
  MOPPE_CHECK (w.state ().adjusting_pack == proportion_t {});
  w.restore (peak);
  const auto carrying = pose ();
  MOPPE_CHECK (carrying.pack_lift > .03f * u::m);
  const auto palm = game::hand_grip (carrying, 1);
  const auto grip = displacement_value (palm - carrying.chest);
  MOPPE_CHECK (dot (grip, direction_value (carrying.chest_up)) > .04f);
  MOPPE_CHECK (dot (grip, direction_value (carrying.chest_forward)) > .15f);
  w.set_walk (sig (1));
  w.set_run (true);
  w.update (dt, surface, world);
  MOPPE_CHECK (game::walker_pose (w).adjusting_pack > .95f * proportion[one]);
  walk_for (w, .38f, surface, world);
  MOPPE_CHECK (game::walker_pose (w).adjusting_pack == proportion_t {});
  MOPPE_CHECK (w.state ().idle == seconds_t {});
}

MOPPE_TEST (walker_pushes_off_without_delaying_the_jump_control) {
  const auto surface = walker_test_ground ([] (float, float) { return 5.f; });
  const auto world = walker_test_world ();
  game::Walker w;
  w.spawn (position (Vec3 (32, 5, 32)), aim (0, 0, 1));
  walk_for (w, .1f, surface, world);
  const auto start = y_of (w.position ());
  w.jump ();
  w.update (seconds (walker_test_step), surface, world);
  const auto rising = game::walker_pose (w);
  MOPPE_CHECK (y_of (w.position ()) - start > .04f * u::m);
  MOPPE_CHECK (y_of (rising.position) > start);
  MOPPE_CHECK (y_of (rising.position) - start < .01f * u::m);
  walk_for (w, .325f, surface, world);
  const auto crest = game::walker_pose (w);
  MOPPE_CHECK (abs (y_of (crest.position) - y_of (w.position ())) <
               .001f * u::m);
}

namespace {
  struct SkatingLake {
    map::SurfaceGeometry surface =
      walker_test_ground ([] (float x, float) { return x < 97.f ? 2.f : 5.f; });
    game::WorldParams world = walker_test_world ();
    game::Walker skater;

    SkatingLake () {
      mov::attach_ice (surface, [] (plan_position_t) {
        return terrain::surface_elevation_point (5.f * u::m);
      });
      skater.spawn (position (Vec3 (18, 5, 64)), aim (1, 0, 0));
      go (.05f);
    }

    ~SkatingLake () {
      mov::attach_ice (surface, {});
    }

    void go (float time) {
      walk_for (skater, time, surface, world);
    }
  };
}

MOPPE_TEST (walker_settles_skates_jump_and_water_on_the_same_contact) {
  SkatingLake lake;
  auto& player = lake.skater;
  MOPPE_CHECK (player.put_on_skates (lake.surface));
  const auto step = seconds (walker_test_step);
  player.jump ();
  const auto takeoff = player.state ();

  // Losing the ice vetoes the blades. A jump in boots is still possible.
  mov::WalkingGround bank (lake.surface);
  bank.ice = {};
  player.advance (step, bank, {});
  MOPPE_CHECK (!player.on_runners () && !player.grounded ());
  MOPPE_CHECK (y_of (player.velocity ()) > speed_t {});

  // Replaying the same press into deep water vetoes the jump as well.
  player.restore (takeoff);
  player.advance (step, bank, 1.5f * u::m, nullptr, nullptr, sig (-1));
  MOPPE_CHECK (!player.on_runners () && player.submerged ());
  MOPPE_CHECK (!player.state ().jump_request);
  MOPPE_CHECK (player.state ().body.jump_buffer == seconds_t {});
  const auto dive = player.state ();
  for (int i = 0; i < 2; ++i) {
    player.restore (dive);
    player.advance (step, bank, 1.5f * u::m);
    MOPPE_CHECK (player.submerged ());
    player.advance (step, bank, 1.28f * u::m);
    MOPPE_CHECK (player.swimming () && !player.submerged ());
    player.advance (step, bank, {});
    MOPPE_CHECK (!player.swimming ());
    MOPPE_CHECK (player.state ().body.jump_buffer == seconds_t {});
  }

  // With the ice restored the original bid can still win on blades.
  player.restore (takeoff);
  player.advance (step, lake.surface, {});
  MOPPE_CHECK (player.skating () && !player.grounded ());
  MOPPE_CHECK (y_of (player.velocity ()) > speed_t {});
}

MOPPE_TEST (skateboard_carves_coasts_and_jumps_on_dry_ground) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  const auto world = walker_test_world ();
  game::Walker w;
  w.spawn (position (Vec3 (32, 0, 64)), aim (1, 0, 0));
  walk_for (w, .05f, surface, world);
  MOPPE_CHECK (w.put_on_board ());
  w.set_walk (sig (1));
  walk_for (w, 2.f, surface, world);
  const auto speed = x_of (w.velocity ());
  MOPPE_CHECK (speed > 4.f * u::m / u::s);
  w.set_walk (sig (0));
  w.set_strafe (sig (1));
  walk_for (w, .45f, surface, world);
  MOPPE_CHECK (w.boarding () && !w.skating () && !w.skiing ());
  MOPPE_CHECK (w.state ().stride_speed > .75f * speed);
  MOPPE_CHECK (abs (z_of (w.velocity ())) > 1.f * u::m / u::s);
  w.jump ();
  walk_for (w, .12f, surface, world);
  MOPPE_CHECK (w.boarding () && !w.grounded ());
  w.set_strafe (sig (0));
  walk_for (w, 1.f, surface, world);
  MOPPE_CHECK (w.boarding () && w.grounded ());
  w.advance (seconds (walker_test_step), surface, .04f * u::m);
  MOPPE_CHECK (!w.on_runners ());
}

MOPPE_TEST (skateboard_stance_keeps_both_feet_across_the_deck) {
  game::WalkerPose w;
  w.runners.kind = game::Walker::Runners::board;
  w.stride_speed = 8.f * u::m / u::s;
  w.turn_speed = .8f * u::rad / u::s;
  const auto pose = game::pose_avatar (w, seconds_t {});
  MOPPE_CHECK (pose.board && !pose.skates && !pose.skis);
  MOPPE_CHECK (z_of (pose.ankle[0]) - z_of (pose.ankle[1]) > .35f * u::m);
  for (int i = 0; i != 2; ++i) {
    MOPPE_CHECK (x_of (pose.toe[i]) - x_of (pose.heel[i]) > .20f * u::m);
    MOPPE_CHECK (y_of (pose.toe[i]) == y_of (pose.board->deck));
    MOPPE_CHECK (x_of (pose.knee[i]) > x_of (pose.ankle[i]) + .10f * u::m);
  }
}

MOPPE_TEST (boots_gain_five_percent_only_on_the_frozen_lake) {
  for (bool run : { false, true }) {
    SkatingLake lake;
    auto& w = lake.skater;
    const auto pace = run ? game::Walker::run_speed : game::Walker::walk_speed;
    for (bool ice : { true, false }) {
      if (!ice)
        w.spawn (position (Vec3 (105, 5, 64)), aim (1, 0, 0));
      w.set_walk (sig (1));
      w.set_run (run);
      lake.go (1.f);
      MOPPE_CHECK (w.can_skate (lake.surface) == ice);
      const auto start = w.position ();
      lake.go (.5f);
      MOPPE_CHECK_NEAR (meters_value (x_of (w.position ()) - x_of (start)),
                        .5f * speed_value (pace) * (ice ? 1.05f : 1.f),
                        .001f);
    }
  }
}

MOPPE_TEST (boots_slide_on_ice_then_grip_the_bank) {
  SkatingLake lake;
  auto& w = lake.skater;
  w.set_walk (sig (1));
  lake.go (1.f);
  w.set_walk (sig (0));
  const auto release = w.state ();
  lake.go (.5f);
  MOPPE_CHECK (x_of (w.position ()) >
               x_of (release.body.position) + 1.f * u::m);
  MOPPE_CHECK (w.state ().stride_speed < .01f * u::m / u::s);
  lake.go (2.f);
  MOPPE_CHECK (w.velocity ().magnitude () < .01f * u::m / u::s);

  w.restore (release);
  w.set_strafe (sig (1));
  lake.go (.15f);
  MOPPE_CHECK (x_of (w.velocity ()) > 1.f * u::m / u::s);
  MOPPE_CHECK (abs (z_of (w.velocity ())) > .3f * u::m / u::s);

  w.restore (release);
  w.set_walk (sig (-1));
  lake.go (.35f);
  MOPPE_CHECK (abs (x_of (w.velocity ())) < .5f * u::m / u::s);

  w.spawn (position (Vec3 (94, 5, 64)), aim (1, 0, 0));
  w.set_walk (sig (1));
  lake.go (1.f);
  w.set_walk (sig (0));
  lake.go (1.f);
  MOPPE_CHECK (!w.can_skate (lake.surface));
  MOPPE_CHECK (w.velocity ().magnitude () < .01f * u::m / u::s);
}

MOPPE_TEST (skates_need_solid_ice_and_come_off_on_land) {
  SkatingLake lake;
  auto& w = lake.skater;
  MOPPE_CHECK (w.can_skate (lake.surface));
  auto state = w.state ();
  state.body.position = position (Vec3 (18, 8, 64));
  w.restore (state);
  MOPPE_CHECK (!w.put_on_skates (lake.surface));
  w.spawn (position (Vec3 (92, 5, 64)), aim (1, 0, 0));
  lake.go (.1f);
  MOPPE_CHECK (w.put_on_skates (lake.surface));
  w.set_walk (sig (1));
  lake.go (2.6f);
  MOPPE_CHECK (x_of (w.position ()) > 97.f * u::m);
  MOPPE_CHECK (!w.skating () && !w.put_on_skates (lake.surface));
}

MOPPE_TEST (skates_push_coast_carve_and_brake_without_reversing) {
  SkatingLake lake;
  auto& w = lake.skater;
  MOPPE_CHECK (w.put_on_skates (lake.surface));
  w.set_walk (sig (1));
  lake.go (3.f);
  const auto cruise = w.state ().stride_speed;
  MOPPE_CHECK (cruise > 6.f * u::m / u::s && cruise < 8.6f * u::m / u::s);
  w.set_run (true);
  lake.go (2.f);
  const auto sprint = w.state ().stride_speed;
  MOPPE_CHECK (sprint > 1.35f * cruise);
  w.set_walk (sig (0));
  lake.go (1.f);
  const auto glide = w.state ().stride_speed;
  MOPPE_CHECK (glide > .81f * sprint && glide < sprint);
  MOPPE_CHECK (w.state ().runners.push < .001f * proportion[one]);
  const auto before = w.state ();
  w.set_strafe (sig (1));
  lake.go (.64f);
  const auto turn = w.state ();
  MOPPE_CHECK (abs (z_of (w.velocity ())) > 3.f * u::m / u::s);
  MOPPE_CHECK (abs (game::skate_edge (turn.stride_speed, turn.turn_speed)) >
               sig (.5f));
  MOPPE_CHECK (turn.stride_speed > .79f * glide);
  w.restore (before);
  w.set_strafe (sig (1));
  lake.go (.64f);
  MOPPE_CHECK (w.position () == turn.body.position);
  w.set_strafe (sig (0));
  w.set_walk (sig (-1));
  lake.go (1.3f);
  MOPPE_CHECK (w.state ().stride_speed < .01f * u::m / u::s);
  const auto stopped = w.position ();
  lake.go (.36f);
  MOPPE_CHECK (w.position () == stopped);
}

MOPPE_TEST (skating_stops_finish_the_carve_even_when_looking_back) {
  for (int direction : { -1, 1 }) {
    SkatingLake lake;
    auto& w = lake.skater;
    MOPPE_CHECK (w.put_on_skates (lake.surface));
    w.set_walk (sig (1));
    lake.go (2.f);
    w.set_strafe (sig (direction));
    lake.go (.49f);
    const auto turn = w.state ().turn_speed;
    MOPPE_CHECK (abs (turn) > .3f * u::rad / u::s);
    w.set_walk (sig (-1));
    lake.go (.14f);
    const bool left = turn < radians_per_second_t {};
    MOPPE_CHECK (w.state ().runners.stop_left == left);
    w.set_strafe (sig (-direction));
    w.turn_by (direction * -1.7f * u::rad);
    lake.go (.29f);
    MOPPE_CHECK (w.state ().runners.stop_left == left);
    MOPPE_CHECK (w.state ().runners.brake > .95f * proportion[one]);
  }
}

MOPPE_TEST (skating_jumps_keep_momentum_without_steering_in_flight) {
  SkatingLake lake;
  auto& w = lake.skater;
  MOPPE_CHECK (w.put_on_skates (lake.surface));
  w.set_walk (sig (1));
  lake.go (2.f);
  const auto speed = x_of (w.velocity ());
  w.jump ();
  lake.go (.05f);
  MOPPE_CHECK (w.skating () && !w.grounded () && !w.can_skate (lake.surface));
  w.set_strafe (sig (-1));
  w.set_walk (sig (-1));
  lake.go (.21f);
  MOPPE_CHECK (x_of (w.velocity ()) > .94f * speed);
  MOPPE_CHECK (abs (z_of (w.velocity ())) < .01f * u::m / u::s);
  lake.go (1.f);
  MOPPE_CHECK (w.grounded () && w.skating ());
  w.spawn (position (Vec3 (19, 5, 64)), aim (0, 0, -1));
  MOPPE_CHECK (!w.skating ());
}

MOPPE_TEST (skating_elbows_fold_forward_even_on_the_back_swing) {
  using namespace game;
  WalkerPose w;
  w.runners = { .kind = game::Walker::Runners::skates,
                .push = 1.f * proportion[one] };
  for (int pace : { 2, 6, 9, 13 }) {
    w.stride_speed = pace * 1.f * u::m / u::s;
    std::optional<AvatarSkeleton> previous;
    for (int step = 0; step <= 120; ++step) {
      w.stride_phase = (step % 120) / 120.f * proportion[one];
      const auto pose = pose_avatar (w, 0.f * u::s);
      for (int i = 0; i != 2; ++i) {
        const auto upper = pose.elbow[i] - pose.shoulder[i];
        const auto lower = pose.wrist[i] - pose.elbow[i];
        // Signed bend in the plane of travel. At full reach the old
        // wrist target could pass through the elbow pole and flip it.
        MOPPE_CHECK (z_of (upper) * y_of (lower) > y_of (upper) * z_of (lower));
        if (previous)
          MOPPE_CHECK ((pose.elbow[i] - previous->elbow[i]).magnitude () <
                       .035f * u::m);
      }
      previous = pose;
    }
  }
}

MOPPE_TEST (skating_stroke_keeps_the_loaded_runner_on_the_ice) {
  game::WalkerPose w;
  w.runners = { .kind = game::Walker::Runners::skates,
                .push = 1.f * proportion[one] };
  w.stride_speed = 10.f * u::m / u::s;
  for (int direction : { -1, 0, 1 }) {
    w.turn_speed = direction * .9f * u::rad / u::s;
    std::array<int, 2> lifted {};
    std::optional<game::AvatarSkeleton> previous;
    for (int step = 0; step <= 120; ++step) {
      w.stride_phase = (step % 120) / 120.f * proportion[one];
      const auto pose = game::pose_avatar (w, 0.f * u::s);
      const auto blades = game::skate_blades (w);
      MOPPE_CHECK (pose.skates && (blades[0].down || blades[1].down));
      for (int i = 0; i != 2; ++i) {
        const auto raised =
          y_of (pose.ankle[i]) -
          (game::avatar_size::ankle_height + game::skate_runner) *
            direction_value (blades[i].instep)[1];
        MOPPE_CHECK_NEAR (meters_value (raised),
                          meters_value (y_of (blades[i].contact)),
                          .001f);
        if (!blades[i].down)
          ++lifted[i];
        if (previous) {
          MOPPE_CHECK (length (displacement_value (
                         pose.ankle[i] - previous->ankle[i])) < .049f);
          MOPPE_CHECK (length (displacement_value (
                         pose.wrist[i] - previous->wrist[i])) < .056f);
        }
      }
      previous = pose;
    }
    MOPPE_CHECK (lifted[0] > 28 && lifted[1] > 28);
  }
  w.runners.push = {};
  w.runners.brake = 1.f * proportion[one];
  const auto blades = game::skate_blades (w);
  MOPPE_CHECK (blades[0].down && blades[1].down);
  w.runners.stop_left = true;
  const auto mirror = game::skate_blades (w);
  for (int i = 0; i != 2; ++i) {
    MOPPE_CHECK (direction_value (blades[i].sole)[0] > .89f);
    MOPPE_CHECK (direction_value (mirror[i].sole)[0] < -.89f);
    MOPPE_CHECK (z_of (blades[i].contact) == z_of (mirror[1 - i].contact));
  }
}

MOPPE_TEST (blade_traces_break_at_jumps_teleports_and_lift_off) {
  game::IceTrail trail;
  game::Dust dust;
  game::WalkerPose p;
  p.runners.kind = game::Walker::Runners::skates;
  p.stride_speed = 8.f * u::m / u::s;
  auto place = [&] (float z, double t) {
    p.position = position (Vec3 (14, 5, z));
    trail.cut (p, game::play_time (t), dust);
  };
  place (0, 0);
  place (40, .1);
  p.grounded = false;
  place (40.3f, .15);
  p.grounded = true;
  place (40.7f, .2);
  MOPPE_CHECK (!trail.visible (game::play_time (.2)));
  place (41, .25);
  MOPPE_CHECK (trail.visible (game::play_time (.25)));
  MOPPE_CHECK (dust.state ().emissions.empty ());
  p.turn_speed = 1.15f * u::rad / u::s;
  place (41.3f, .3);
  MOPPE_CHECK (!dust.state ().emissions.empty ());
  const auto count = dust.state ().emissions.size ();
  p.turn_speed = {};
  p.runners.brake = 1.f * proportion[one];
  place (41.65f, .35);
  MOPPE_CHECK (dust.state ().emissions.size () > count);
  trail.lift ();
  render::DrawList dl;
  dl.clear ();
  game::draw_ice_trail (dl, trail, game::play_time (.45));
  MOPPE_CHECK (!dl.empty ());
  MOPPE_CHECK (!trail.visible (game::play_time (7.0)));
}

namespace {
  struct SkiSlope {
    map::SurfaceGeometry snow;
    game::WorldParams world = walker_test_world ();
    game::Walker player;
    explicit SkiSlope (grade_t slope = {})
        : snow (walker_test_ground ([=] (float x, float) {
            return 30.f - (x - 26.f) * slope.numerical_value_in (one);
          })) {
      player.spawn (position (Vec3 (26, 30, 64)), aim (1, 0, 0));
      go (.1f * u::s);
    }
    void go (seconds_t time, proportion_t cover = 1.f * proportion[one]) {
      for (int i = 0; i < std::lround (seconds_value (time) / walker_test_step);
           ++i)
        player.update (seconds (walker_test_step),
                       snow,
                       world,
                       nullptr,
                       nullptr,
                       {},
                       {},
                       1.f * scale_factor[one],
                       cover);
    }
    bool equip () {
      return player.put_on_skis (snow, 1.f * proportion[one]);
    }
  };
}

MOPPE_TEST (skis_gain_speed_downhill_climb_on_momentum_and_carve) {
  SkiSlope down (.32f * grade[one]);
  auto& w = down.player;
  MOPPE_CHECK (!w.put_on_skis (down.snow, .15f * proportion[one]));
  MOPPE_CHECK (down.equip () && w.skiing () && !w.skating ());
  down.go (3.f * u::s);
  const auto coast = w.state ().stride_speed;
  MOPPE_CHECK (coast > 6.f * u::m / u::s);
  const auto checkpoint = w.state ();
  down.go (2.f * u::s);
  const auto upright = w.state ().stride_speed;
  MOPPE_CHECK (upright > coast);
  w.restore (checkpoint);
  w.set_run (true);
  down.go (2.f * u::s);
  MOPPE_CHECK (w.state ().stride_speed > upright);
  MOPPE_CHECK (w.state ().runners.tuck > .97f * proportion[one]);
  w.set_strafe (sig (1));
  down.go (.95f * u::s);
  MOPPE_CHECK (abs (w.state ().turn_speed) > .52f * u::rad / u::s);
  MOPPE_CHECK (abs (z_of (w.position ()) - 64.f * u::m) > 2.1f * u::m);
  w.set_walk (sig (-1));
  w.set_strafe ({});
  down.go (2.6f * u::s);
  MOPPE_CHECK (w.state ().stride_speed < .01f * u::m / u::s);
  MOPPE_CHECK (w.state ().runners.brake > .99f * proportion[one]);

  SkiSlope up (-.32f * grade[one]);
  auto uphill = up.player.state ();
  uphill.body.velocity = velocity (Vec3 (9, 0, 0));
  up.player.restore (uphill);
  MOPPE_CHECK (up.equip ());
  up.go (1.f * u::s);
  MOPPE_CHECK (up.player.state ().stride_speed > 4.f * u::m / u::s);
  MOPPE_CHECK (up.player.state ().stride_speed < 6.5f * u::m / u::s);
}

MOPPE_TEST (skis_release_over_a_walkable_lip_and_allow_a_late_jump) {
  SkiSlope lip;
  lip.snow = walker_test_ground ([] (float x, float) {
    constexpr grade_t descent = .42f * grade[one];
    return 30.f - descent.numerical_value_in (one) * std::max (0.f, x - 28.f);
  });
  auto state = lip.player.state ();
  state.body.velocity = velocity (Vec3 (16, 0, 0));
  lip.player.restore (state);
  MOPPE_CHECK (lip.equip ());
  lip.go (.18f * u::s);
  MOPPE_CHECK (!lip.player.grounded ());
  lip.player.jump ();
  lip.go (.02f * u::s);
  MOPPE_CHECK (y_of (lip.player.velocity ()) > 1.f * u::m / u::s);
  MOPPE_CHECK (x_of (lip.player.velocity ()) > 15.f * u::m / u::s);
}

MOPPE_TEST (ski_jump_is_measured_above_the_slope_even_when_descending_fast) {
  using namespace game;
  const grade_t slope = .34f * grade[one];
  SkiSlope down (slope);
  auto& w = down.player;
  auto state = w.state ();
  state.body.velocity = velocity (Vec3 (18, 0, 0));
  w.restore (state);
  MOPPE_CHECK (down.equip ());
  w.jump ();
  down.go (.33f * u::s);
  const meters_t height = y_of (w.position ());
  const meters_t base = mov::ground_under (down.snow, w.position ());
  MOPPE_CHECK (height - base > .75f * u::m);
  MOPPE_CHECK (height - base < 1.15f * u::m);
  MOPPE_CHECK (w.skiing () && !w.grounded ());
  down.go (.5f * u::s);
  MOPPE_CHECK (w.grounded ());
  MOPPE_CHECK (w.state ().body.landing_speed < 6.f * u::m / u::s);
  MOPPE_CHECK (w.state ().stride_speed > 17.f * u::m / u::s);
}

MOPPE_TEST (touring_skis_push_jump_and_cross_only_short_bare_patches) {
  SkatingLake lake;
  MOPPE_CHECK (!lake.skater.put_on_skis (lake.surface, 1.f * proportion[one]));
  SkiSlope flat;
  auto& w = flat.player;
  MOPPE_CHECK (flat.equip ());
  flat.go (.3f * u::s);
  MOPPE_CHECK (w.state ().stride_speed < .03f * u::m / u::s);
  w.set_walk (sig (1));
  flat.go (2.f * u::s);
  const auto launch = w.state ().stride_speed;
  MOPPE_CHECK (launch > 4.5f * u::m / u::s);
  w.jump ();
  w.set_walk ({});
  flat.go (.25f * u::s, 0.f * proportion[one]);
  MOPPE_CHECK (!w.grounded () && w.skiing ());
  MOPPE_CHECK (abs (w.state ().stride_speed - launch) < .3f * u::m / u::s);
  flat.go (1.3f * u::s);
  MOPPE_CHECK (w.grounded () && w.skiing ());
  flat.go (.24f * u::s, 0.f * proportion[one]);
  MOPPE_CHECK (w.skiing ());
  flat.go (.2f * u::s, 1.f * proportion[one]);
  flat.go (.43f * u::s, 0.f * proportion[one]);
  MOPPE_CHECK (w.skiing ());
  flat.go (.2f * u::s, 0.f * proportion[one]);
  MOPPE_CHECK (!w.on_runners ());
}

MOPPE_TEST (bracing_survives_a_stop_then_leaves_the_standing_leg_long) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  const auto world = walker_test_world ();
  game::Walker w;
  w.spawn (position (Vec3 (32, 0, 40)), aim (0, 0, 1));
  w.set_walk (sig (1));
  w.set_run (true);
  walk_for (w, 2.f, surface, world);
  MOPPE_CHECK (w.state ().tension > .7f * proportion[one]);
  w.set_walk (sig (0));
  walk_for (w, .44f, surface, world);
  const auto stopped = w.state ();
  MOPPE_CHECK (stopped.tension > .4f * proportion[one]);
  walk_for (w, 3.f, surface, world);
  MOPPE_CHECK (w.state ().tension < .03f * proportion[one]);
  w.restore (stopped);
  MOPPE_CHECK (game::walker_pose (w).tension == stopped.tension);

  // Vary only the muscle tone, not the clock, ground or motion.
  game::WalkerPose pose;
  const auto loose = game::pose_avatar (pose, {});
  pose.tension = 1.f * proportion[one];
  const auto ready = game::pose_avatar (pose, {});
  // The right leg bears the load, even at full alert. Compare the
  // directions of thigh and shin (16 and 7 degrees respectively).
  // A pelvis height check misses a reversal of the hip tilt.
  for (const auto* stance : { &loose, &ready }) {
    for (int i = 0; i < 2; ++i) {
      const auto thigh = direction_of (stance->knee[i] - stance->hip[i]);
      const auto shin = direction_of (stance->ankle[i] - stance->knee[i]);
      MOPPE_CHECK (dot (direction_value (thigh), direction_value (shin)) >
                   (i == 1 ? .9925f : .9613f));
    }
  }
  MOPPE_CHECK (std::abs (position_value (loose.chest)[2] -
                         position_value (loose.pelvis)[2]) < .01f);
  MOPPE_CHECK (loose.relax[0] > ready.relax[0]);
  MOPPE_CHECK (loose.focus < ready.focus);
  for (int i = 0; i < 2; ++i) {
    MOPPE_CHECK ((loose.heel[i] - ready.heel[i]).magnitude () < .0001f * u::m);
    MOPPE_CHECK ((loose.toe[i] - ready.toe[i]).magnitude () < .0001f * u::m);
    MOPPE_CHECK (y_of (loose.shoulder[i] - loose.pelvis) <
                 y_of (ready.shoulder[i] - ready.pelvis));
  }
}

MOPPE_TEST (avatar_size_changes_jump_height_and_running_speed) {
  const auto surface = walker_test_ground ([] (float, float) { return 0.f; });
  for (const auto size :
       { .125f * scale_factor[one], 10.f * scale_factor[one] }) {
    mov::Character body;
    body.set_scale (size);
    body.spawn (position (Vec3 (30, 0, 40)));
    const auto dt = seconds (walker_test_step);
    const auto k = size.numerical_value_in (one);
    const mov::CharacterIntent run { .wish_velocity =
                                       velocity (Vec3 (2, 0, 0)) };
    for (int i = 0; i < 120; ++i)
      body.step (dt, run, surface, nullptr);
    MOPPE_CHECK_NEAR (
      velocity_value (body.velocity ())[0], 2.f * std::sqrt (k), .03f);
    meters_t apex {};
    for (int i = 0; i < 360; ++i) {
      body.step (dt, { .jump = i == 0 }, surface, nullptr);
      apex = std::max (apex, y_of (body.position ()));
    }
    MOPPE_CHECK_NEAR (meters_value (apex) / k, .972f, .09f);
    MOPPE_CHECK (body.grounded ());
  }
}
