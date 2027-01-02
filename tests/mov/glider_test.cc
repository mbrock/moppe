#include <moppe/game/game_session.hh>
#include <moppe/mov/glider.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace moppe;

namespace {
  // Level ground at ten metres; the world is periodic, so a long glide
  // simply goes round.
  map::SurfaceGeometry glider_test_ground () {
    map::SurfaceGeometry surface (terrain::TerrainDomain (
      33, 33, spatial_extent_in_metres (Vec3 (512, 0, 512))));
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       terrain::surface_elevation_point (10.0f * u::m));
    map::rebuild_geometry (surface);
    return surface;
  }

  const seconds_t glider_test_step = seconds (1.0f / 60.0f);

  void glider_test_fly (mov::Glider& glider, float duration) {
    const bool trace = std::getenv ("MOPPE_GLIDER_TRACE") != nullptr;
    for (int i = 0; i < static_cast<int> (duration * 60.0f); ++i) {
      glider.update (glider_test_step);
      if (trace && i % 30 == 0)
        std::printf ("%5.1f  h %6.1f  v %5.1f  climb %5.2f  bank %5.2f\n",
                     i / 60.0f,
                     float (position_value (glider.position ())[1]),
                     glider.airspeed ().numerical_value_in (u::m / u::s),
                     glider.vertical_speed ().numerical_value_in (u::m / u::s),
                     radians_value (glider.bank ()));
    }
  }

  float glider_test_airspeed (const mov::Glider& glider) {
    return glider.airspeed ().numerical_value_in (u::m / u::s);
  }

  float glider_test_climb (const mov::Glider& glider) {
    return glider.vertical_speed ().numerical_value_in (u::m / u::s);
  }
}

MOPPE_TEST (a_glider_left_alone_settles_into_its_trimmed_glide) {
  const map::SurfaceGeometry ground = glider_test_ground ();
  mov::Glider glider (ground);
  glider.launch (position (Vec3 (100, 600, 100)),
                 velocity (Vec3 (0, 0, 16)),
                 unit_direction (Vec3 (0, 0, 1)));
  glider_test_fly (glider, 30.0f);
  MOPPE_CHECK (!glider.landed ());
  MOPPE_CHECK_NEAR (glider_test_airspeed (glider), 16.0f, 1.0f);
  // Sixteen to one at best, a little less at trim.
  MOPPE_CHECK (glider_test_climb (glider) < -0.8f);
  MOPPE_CHECK (glider_test_climb (glider) > -1.3f);
  // And it stays there rather than porpoising.
  const float settled = glider_test_climb (glider);
  glider_test_fly (glider, 3.0f);
  MOPPE_CHECK_NEAR (glider_test_climb (glider), settled, 0.1f);
}

MOPPE_TEST (a_glider_carrying_the_bike_flies_the_same_slope_faster) {
  const map::SurfaceGeometry ground = glider_test_ground ();
  mov::Glider glider (ground);
  glider.launch (position (Vec3 (100, 600, 100)),
                 velocity (Vec3 (0, 0, 25)),
                 unit_direction (Vec3 (0, 0, 1)),
                 true);
  glider_test_fly (glider, 30.0f);
  MOPPE_CHECK_NEAR (
    glider_test_airspeed (glider), 16.0f * std::sqrt (2.5f), 2.0f);
  const float ratio =
    glider_test_airspeed (glider) / -glider_test_climb (glider);
  MOPPE_CHECK (ratio > 8.0f);
  MOPPE_CHECK (ratio < 16.0f);
}

MOPPE_TEST (a_dive_buys_speed_that_a_pull_up_turns_back_into_height) {
  const map::SurfaceGeometry ground = glider_test_ground ();
  mov::Glider glider (ground);
  glider.launch (position (Vec3 (100, 600, 100)),
                 velocity (Vec3 (0, 0, 16)),
                 unit_direction (Vec3 (0, 0, 1)));
  glider.set_speed_control (1.0f * control_signal[one]);
  glider_test_fly (glider, 8.0f);
  MOPPE_CHECK (glider_test_airspeed (glider) > 21.0f);
  const float low = position_value (glider.position ())[1];
  glider.set_speed_control (-1.0f * control_signal[one]);
  float top = low;
  for (int i = 0; i < 240; ++i) {
    glider.update (glider_test_step);
    top = std::max<float> (top, position_value (glider.position ())[1]);
  }
  MOPPE_CHECK (top > low + 4.0f);
  // Nothing comes free: the zoom gives back less than the speed was worth.
  MOPPE_CHECK (top < low + 25.0f);
}

MOPPE_TEST (a_banked_glider_turns_at_the_rate_its_tilted_lift_gives) {
  const map::SurfaceGeometry ground = glider_test_ground ();
  mov::Glider glider (ground);
  glider.launch (position (Vec3 (100, 600, 100)),
                 velocity (Vec3 (0, 0, 16)),
                 unit_direction (Vec3 (0, 0, 1)));
  glider.set_turn (0.5f * control_signal[one]);
  glider_test_fly (glider, 6.0f);
  const Vec3 before = direction_value (glider.heading ());
  glider_test_fly (glider, 1.0f);
  const Vec3 after = direction_value (glider.heading ());
  const float turned =
    std::acos (std::clamp<float> (dot (before, after), -1.0f, 1.0f));
  const float expected = 9.81f * std::tan (radians_value (glider.bank ())) /
                         glider_test_airspeed (glider);
  MOPPE_CHECK_NEAR (turned, expected, 0.25f * expected);
  // A positive turn swings a wing flying along +z toward +x, the way the
  // bike steers.
  MOPPE_CHECK (cross (before, after)[1] > 0.0f);
}

MOPPE_TEST (a_flare_holds_the_wing_off_while_its_speed_lasts_and_then_stalls) {
  const map::SurfaceGeometry ground = glider_test_ground ();
  mov::Glider glider (ground);
  glider.launch (position (Vec3 (100, 600, 100)),
                 velocity (Vec3 (0, 0, 16)),
                 unit_direction (Vec3 (0, 0, 1)));
  glider_test_fly (glider, 10.0f);
  const float gliding = glider_test_climb (glider);
  const float speed = glider_test_airspeed (glider);
  glider.set_flare (true);
  glider_test_fly (glider, 0.8f);
  MOPPE_CHECK (glider_test_climb (glider) > gliding + 0.3f);
  glider_test_fly (glider, 6.0f);
  MOPPE_CHECK (glider_test_airspeed (glider) < speed - 3.0f);
  MOPPE_CHECK (glider_test_climb (glider) < gliding - 0.5f);
}

MOPPE_TEST (scaled_gliders_fold_when_a_wingtip_clips_a_tree) {
  const auto ground = glider_test_ground ();
  mov::TrunkField trees;
  const auto from = position (Vec3 (100, 60, 100));
  const auto speed = velocity (Vec3 (0, 0, 16));
  for (const auto k : { .125f, 1.f, 10.f }) {
    for (const auto offset : { 4.f, 5.5f }) {
      trees.set_trunks ({ { .root = position (Vec3 (100 + offset * k, 10, 104)),
                            .axis = unit_direction (Vec3 (0, 1, 0)),
                            .height = 80.f * u::m,
                            .radius = .1f * k * u::m } },
                        {});
      trees.focus (from);
      mov::Glider wing (ground);
      wing.launch (from, speed, unit_direction (Vec3 (0, 0, 1)));
      wing.follow (position (Vec3 (100, 60, 120)), speed);
      wing.sweep (from, trees, k * scale_factor[one]);
      MOPPE_CHECK (wing.landed () == (offset == 4.f));
      if (wing.landed ())
        MOPPE_CHECK (z_of (wing.position ()) < 115.f * u::m);
      // Opening the wing can put its leading edge straight into a tree.
      const auto open = position (Vec3 (100, 60, 104 + .46f * k));
      wing.launch (open, speed, unit_direction (Vec3 (0, 0, 1)), true);
      wing.sweep (open, trees, k * scale_factor[one]);
      MOPPE_CHECK (wing.landed () == (offset == 4.f));
    }
    // A roof corner inside the sail, clear of both spars and the bike.
    trees.set_trunks ({}, {});
    const mov::SolidBox roof {
      .center = position (Vec3 (100 + 2 * k, 60 + .2f * k, 100 - .5f * k)),
      .half_extents = spatial_extent_in_metres (Vec3 (.2f, .2f, .2f) * k)
    };
    trees.append_boxes ({ &roof, 1 });
    trees.focus (from);
    mov::Glider wing (ground);
    wing.launch (from, speed, unit_direction (Vec3 (0, 0, 1)), true);
    wing.sweep (from, trees, k * scale_factor[one]);
    MOPPE_CHECK (wing.landed ());
  }
}

MOPPE_TEST (a_glider_touches_down_still_moving) {
  const map::SurfaceGeometry ground = glider_test_ground ();
  mov::Glider glider (ground);
  glider.launch (position (Vec3 (100, 30, 100)),
                 velocity (Vec3 (0, 0, 16)),
                 unit_direction (Vec3 (0, 0, 1)));
  glider_test_fly (glider, 60.0f);
  MOPPE_CHECK (glider.landed ());
  MOPPE_CHECK_NEAR (float (position_value (glider.position ())[1]),
                    10.0f + meters_value (mov::Glider::pilot_clearance),
                    1e-3f);
  const Vec3 v = velocity_value (glider.velocity ());
  MOPPE_CHECK (std::hypot (v[0], v[2]) > 10.0f);
}

namespace {
  struct GlideOutcome {
    game::Doing mode;
    float seconds;
    float speed;
    float upright;
    float health_lost;
    float sink;
  };

  // Throws the bike off into the air at speed, opens the wing, and flies
  // it down onto level ground, flaring over the last metres if asked to.
  GlideOutcome glider_test_land_bike (bool flare) {
    const map::SurfaceGeometry surface = glider_test_ground ();
    game::WorldParams world;
    world.map_size = spatial_extent_in_metres (Vec3 (512, 20, 512));
    world.resolution = static_cast<int> (surface.domain ().width ());
    world.water_level = 0 * u::m;
    game::GameSession session (world, surface);

    mov::Vehicle::State flight = session.bike ().state ();
    flight.position = position (Vec3 (100, 50, 100));
    flight.velocity = velocity (Vec3 (0, 0, 24));
    flight.heading = unit_direction (Vec3 (0, 0, 1));
    flight.airborne_time = seconds (1.0f);
    flight.fall_top = 50 * u::m;
    session.bike ().restore (flight);

    const bool trace = std::getenv ("MOPPE_GLIDER_TRACE") != nullptr;
    const float health = session.logic ().m_health.numerical_value_in (one);
    game::InputFrame input;
    input.use = true;
    GlideOutcome outcome {};
    for (int i = 0; i < 60 * 120; ++i) {
      const float agl = position_value (session.bike ().position ())[1] - 10.0f;
      if (flare && agl < 3.0f)
        input.boost = 1.0f * one;
      const float sink = -velocity_value (session.bike ().velocity ())[1];
      game::advance_game_session (
        world, surface, session, input, glider_test_step);
      input.use = false;
      if (i == 0)
        MOPPE_CHECK (session.logic ().m_doing == game::Doing::gliding ());
      if (trace && i % 30 == 0)
        std::printf ("%5.1f  agl %6.2f  v %5.1f  climb %5.2f  up %4.2f\n",
                     i / 60.0f,
                     agl,
                     length (velocity_value (session.bike ().velocity ())),
                     float (velocity_value (session.bike ().velocity ())[1]),
                     float (direction_value (session.bike ().up ())[1]));
      if (session.logic ().m_doing != game::Doing::gliding ()) {
        outcome.seconds = i / 60.0f;
        outcome.sink = sink;
        const Vec3 v = velocity_value (session.bike ().velocity ());
        outcome.speed = std::hypot (v[0], v[2]);
        break;
      }
    }
    // Let the landing play out on the wheels.
    input.boost = 0.0f * one;
    for (int i = 0; i < 30; ++i)
      game::advance_game_session (
        world, surface, session, input, glider_test_step);
    outcome.mode = session.logic ().m_doing;
    outcome.upright = direction_value (session.bike ().up ())[1];
    outcome.health_lost =
      health - session.logic ().m_health.numerical_value_in (one);
    const Vec3 v = velocity_value (session.bike ().velocity ());
    if (trace)
      std::printf ("landed after %.1f s at %.1f m/s sinking %.2f; "
                   "%.1f m/s half a second on, up %.2f, hurt %.1f\n",
                   outcome.seconds,
                   outcome.speed,
                   outcome.sink,
                   std::hypot (v[0], v[2]),
                   outcome.upright,
                   outcome.health_lost);
    outcome.speed = std::min<float> (outcome.speed, std::hypot (v[0], v[2]));
    return outcome;
  }
}

MOPPE_TEST (a_bike_under_the_wing_lands_on_its_wheels_and_rides_on) {
  for (const bool flare : { false, true }) {
    const GlideOutcome landing = glider_test_land_bike (flare);
    MOPPE_CHECK (landing.mode == game::Doing::driving (game::Machine::bike));
    // Forty metres up at better than eight to one is a long way.
    MOPPE_CHECK (landing.seconds > 10.0f);
    // The glide's speed is still the bike's half a second after the wheels
    // touch, less what a flare chose to spend.
    MOPPE_CHECK (landing.speed > (flare ? 9.0f : 18.0f));
    MOPPE_CHECK (landing.upright > 0.9f);
    MOPPE_CHECK (landing.health_lost == 0.0f);
  }
}

MOPPE_TEST (a_flare_softens_the_touchdown) {
  const GlideOutcome plain = glider_test_land_bike (false);
  const GlideOutcome flared = glider_test_land_bike (true);
  MOPPE_CHECK (flared.sink < plain.sink - 0.5f);
  MOPPE_CHECK (flared.speed < plain.speed - 2.0f);
}

MOPPE_TEST (a_pilot_alone_lands_running) {
  const map::SurfaceGeometry surface = glider_test_ground ();
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (512, 20, 512));
  world.resolution = static_cast<int> (surface.domain ().width ());
  world.water_level = 0 * u::m;
  game::GameSession session (world, surface);
  session.set_mode (game::Doing::gliding ());
  session.glider ().launch (position (Vec3 (100, 20, 100)),
                            velocity (Vec3 (0, 0, 16)),
                            unit_direction (Vec3 (0, 0, 1)));
  int steps = 0;
  while (session.logic ().m_doing == game::Doing::gliding () && steps++ < 3600)
    game::advance_game_session (
      world, surface, session, game::InputFrame {}, glider_test_step);
  MOPPE_CHECK (session.logic ().m_doing == game::Doing::on_foot ());
  const Vec3 v = velocity_value (session.walker ().velocity ());
  MOPPE_CHECK (std::hypot (v[0], v[2]) > 6.0f);
  // And the feet bring it to a stand.
  for (int i = 0; i < 120; ++i)
    game::advance_game_session (
      world, surface, session, game::InputFrame {}, glider_test_step);
  MOPPE_CHECK (session.walker ().grounded ());
  MOPPE_CHECK (session.walker ().velocity ().magnitude () < 0.1f * u::m / u::s);
  MOPPE_CHECK_NEAR (
    position_value (session.walker ().position ())[1], 10.0f, 0.01f);
}

MOPPE_TEST (glider_vertical_dive_produces_horizontal_lift) {
  const map::SurfaceGeometry surface = glider_test_ground ();
  mov::Glider glider (surface);
  glider.launch (position (Vec3 (100, 150, 100)),
                 velocity (Vec3 (0, -18, 0)),
                 unit_direction (Vec3 (0, 0, 1)));
  const velocity_t pure_dive = velocity (Vec3 (3.2f, -18.0f, 1.4f));
  const acceleration_t air =
    glider.fly (glider_test_step, position (Vec3 (100, 150, 100)), pure_dive);
  // Lift acts forward (along +Z) to pull out of the vertical dive, not along
  // the vertical velocity vector.
  MOPPE_CHECK (air.numerical_value_ref_in (u::m / pow<2> (u::s))[2] > 5.0f);
}

MOPPE_TEST (glider_guards_nonpositive_dt_nan_controls_and_zero_airspeed) {
  const float nan = std::numeric_limits<float>::quiet_NaN ();
  const mov::glide_ratio_t zero_glide =
    mov::Glider::glide_ratio_at (0.0f * airspeed[u::m / u::s]);
  MOPPE_CHECK (std::isfinite (zero_glide.numerical_value_in (one)));
  MOPPE_CHECK (zero_glide.numerical_value_in (one) > 0.0f);

  const map::SurfaceGeometry surface = glider_test_ground ();
  mov::Glider glider (surface);
  const position_t start = position (Vec3 (100, 80, 100));
  glider.launch (
    start, velocity (Vec3 (0, 0, 16)), unit_direction (Vec3 (0, 0, 1)));
  glider.set_turn (nan * control_signal[one]);
  glider.set_speed_control (nan * control_signal[one]);

  MOPPE_CHECK (!glider.update (0.0f * u::s));
  MOPPE_CHECK (!glider.update (-0.1f * u::s));
  MOPPE_CHECK (!glider.update (nan * u::s));
  MOPPE_CHECK_NEAR (position_value (glider.position ())[1], 80.0f, 1e-5f);

  MOPPE_CHECK (!glider.update (glider_test_step));
  MOPPE_CHECK (std::isfinite (position_value (glider.position ())[1]));
  MOPPE_CHECK (std::isfinite (radians_value (glider.bank ())));

  const mov::glide_ratio_t nan_glide =
    mov::Glider::glide_ratio_at (nan * airspeed[u::m / u::s]);
  MOPPE_CHECK (std::isfinite (nan_glide.numerical_value_in (one)));
  const acceleration_t nan_air =
    glider.fly (glider_test_step,
                position (Vec3 (nan, 80.0f, 100.0f)),
                velocity (Vec3 (0.0f, 0.0f, 16.0f)));
  MOPPE_CHECK (
    std::isfinite (nan_air.numerical_value_ref_in (u::m / pow<2> (u::s))[1]));
}
