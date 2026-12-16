#include <moppe/game/bike_model.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/caddy_model.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/vehicle_render.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>

using namespace moppe;

namespace boarding_checks {
  using namespace game;

  void limbs (const AvatarSkeleton& k) {
    namespace size = avatar_size;
    for (int i = 0; i < 2; ++i) {
      const auto length = [] (position_t a, position_t b, meters_t expected) {
        MOPPE_CHECK_NEAR (
          meters_value ((a - b).magnitude ()), meters_value (expected), .0002f);
      };
      length (k.hip[i], k.knee[i], size::thigh);
      length (k.knee[i], k.ankle[i], size::shin);
      length (k.shoulder[i], k.elbow[i], size::upper_arm);
      length (k.elbow[i], k.wrist[i], size::forearm);
    }
  }

  WalkerPose beside (int side, bool cab) {
    WalkerPose walker;
    walker.position =
      position (Vec3 (side * (cab ? 1.31f : .52f), -.29f, -.15f));
    walker.heading = unit_direction (Vec3 (0, 0, -1));
    return walker;
  }
}

MOPPE_TEST (boarding_steps_on_the_peg_and_swings_over_the_saddle) {
  using namespace game;
  VehiclePose bike;
  bike.fork = .12f * u::rad;
  bike.crank = .65f * u::rad;
  for (const auto& seat : { motocross_rider (bike, {}),
                            mountain_bike_rider (bike),
                            long_john_rider (bike) }) {
    for (int side : { -1, 1 }) {
      const auto feet = pose_avatar (boarding_checks::beside (side, false), {});
      const auto at = [&] (auto t) {
        return pose_boarding (feet, seat, side, t * proportion[one], false);
      };
      const auto near = side > 0 ? 1 : 0;
      const auto far = 1 - near;
      const auto over = at (.59f);
      MOPPE_CHECK (y_of (over.ankle[far]) > y_of (seat.pelvis));
      MOPPE_CHECK (z_of (over.ankle[far]) < z_of (seat.pelvis) - .40f * u::m);
      if (seat.full_face_helmet)
        MOPPE_CHECK (y_of (over.pelvis) > y_of (seat.pelvis) + .09f * u::m);
      MOPPE_CHECK ((over.ankle[near] - seat.ankle[near]).magnitude () <
                   .001f * u::m);
      auto last = feet;
      for (int n = 1; n < 240; ++n) {
        const auto next = at (n / 240.f);
        boarding_checks::limbs (next);
        // A pole flipping across the shin can preserve both segment
        // lengths while moving the knee 80 cm in a single sample.
        for (int i = 0; i < 2; ++i)
          MOPPE_CHECK ((next.knee[i] - last.knee[i]).magnitude () <
                       .09f * u::m);
        last = next;
      }
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK ((hand_grip (over, i) - hand_grip (seat, i)).magnitude () <
                     .001f * u::m);
        MOPPE_CHECK ((at (.999f).wrist[i] - seat.wrist[i]).magnitude () <
                     .001f * u::m);
        MOPPE_CHECK ((at (.999f).knee[i] - seat.knee[i]).magnitude () <
                     .001f * u::m);
      }
    }
  }
}

MOPPE_TEST (boarding_steps_out_across_the_stride_wrap_without_a_drop) {
  using namespace game;
  for (int side : { -1, 1 }) {
    FrameActors actors;
    BoardingMotion take;
    take.update (actors, play_time (0));
    actors.active_mode = Doing::on_foot ();
    actors.walker = WalkerPose {};
    actors.walker->position = position (Vec3 (side * 1.8f, -.3f, 0));
    auto last = motocross_rider (actors.fleet.bike, {}).pelvis;
    for (int n = 1; n <= 600; ++n) {
      take.update (actors, play_time (n / 240.));
      const auto pelvis = take.figure ? take.figure->local.pelvis
                                      : pose_avatar (*actors.walker, {}).pelvis;
      MOPPE_CHECK ((pelvis - last).magnitude () < .05f * u::m);
      last = pelvis;
    }
    MOPPE_CHECK (!take.figure);
  }
}

MOPPE_TEST (boarding_lifts_the_helmet_before_reaching_for_the_bars) {
  using namespace game;
  for (int side : { -1, 1 }) {
    FrameActors actors;
    actors.active_mode = Doing::on_foot ();
    actors.walker = boarding_checks::beside (side, false);
    BoardingMotion take;
    take.update (actors, play_time (0));
    actors.active_mode = Doing::driving (Machine::bike);
    actors.walker.reset ();
    const auto rest =
      helmet_on_saddle (actors.fleet.bike).transform_point (Vec3 ());
    bool overhead = false;
    bool worn = false;
    auto shell = rest;
    std::optional<AvatarSkeleton> last;
    for (int n = 0; n < 370; ++n) {
      take.update (actors, play_time (.01 + n / 240.));
      MOPPE_CHECK (take.figure && take.figure->helmet);
      const auto& k = take.figure->local;
      const auto now = take.figure->helmet->transform_point (Vec3 ());
      MOPPE_CHECK (length (now - shell) < .06f);
      shell = now;
      if (shell[1] > position_value (k.head)[1] + .08f)
        overhead = true;
      if (k.full_face_helmet) {
        MOPPE_CHECK (overhead);
        worn = true;
      }
      if (last)
        for (int i = 0; i < 2; ++i)
          MOPPE_CHECK ((k.elbow[i] - last->elbow[i]).magnitude () <
                       .09f * u::m);
      last = k;
    }
    MOPPE_CHECK (worn);
    MOPPE_CHECK (length (shell - position_value (last->neck)) < .001f);
  }
}

MOPPE_TEST (boarding_reverses_without_restarting_and_stays_local) {
  using namespace game;
  for (int side : { -1, 1 }) {
    FrameActors actors;
    auto& car = actors.fleet.caddy;
    car.position = position (Vec3 (71000, 640, 30200));
    const auto walk = [&] {
      actors.active_mode = Doing::on_foot ();
      actors.walker = boarding_checks::beside (side, true);
      actors.walker->position += car.position.delta_from_zero ();
    };
    BoardingMotion take;
    walk ();
    take.update (actors, play_time (60000));
    MOPPE_CHECK (!take.figure);
    actors.active_mode = Doing::driving (Machine::caddy);
    actors.walker.reset ();
    for (int tick = 0; tick <= 60; ++tick) {
      take.update (actors, play_time (60000.01 + tick * .01));
      MOPPE_CHECK (take.figure.has_value ());
      const auto& k = take.figure->local;
      MOPPE_CHECK (std::abs (position_value (k.pelvis)[0]) < 2.f);
      if (tick > 0)
        boarding_checks::limbs (k);
    }
    const auto halfway = take.figure->local;
    MOPPE_CHECK (halfway.loose_pack && !halfway.wearing_pack);
    const auto parked = take.figure->for_shadow ();
    MOPPE_CHECK ((parked.loose_pack->centre - car.position).magnitude () <
                 2.f * u::m);
    const auto open = car.door;
    MOPPE_CHECK (side * open > 1.f * u::rad);
    walk ();
    take.update (actors, play_time (60000.61));
    MOPPE_CHECK (take.figure.has_value ());
    MOPPE_CHECK ((take.figure->local.pelvis - halfway.pelvis).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK_NEAR (radians_value (car.door), radians_value (open), 1e-5f);
    for (int tick = 1; tick <= 65; ++tick)
      take.update (actors, play_time (60000.61 + tick * .01));
    MOPPE_CHECK (!take.figure);
    MOPPE_CHECK (car.door == radians_t {});
  }
}

MOPPE_TEST (boarding_cancel_can_land_on_the_other_side_of_the_bike) {
  using namespace game;
  for (int stop : { 65, 221 }) {
    BoardingMotion take;
    FrameActors actors;
    WalkerPose walker;
    walker.position = position (Vec3 (1.8f, -.29f, 0));
    walker.heading = unit_direction (Vec3 (1, 0, 0));
    actors.active_mode = Doing::on_foot ();
    actors.walker = walker;
    take.update (actors, play_time (0));
    auto last = pose_avatar (walker, {});
    for (int n = 0; n < 590; ++n) {
      if (n == 0) {
        actors.active_mode = Doing::driving (Machine::bike);
        actors.walker.reset ();
      } else if (n == stop) {
        // A safe landing can be 3.6 m across from the starting point.
        actors.active_mode = Doing::on_foot ();
        walker.position = position (Vec3 (-1.8f, -.29f, 0));
        walker.heading = unit_direction (Vec3 (0, 0, 1));
        actors.walker = walker;
      }
      const auto seconds = n / 240.f;
      take.update (actors, play_time (seconds));
      const auto next =
        take.figure ? take.figure->local : pose_avatar (walker, seconds * u::s);
      MOPPE_CHECK ((next.pelvis - last.pelvis).magnitude () < .05f * u::m);
      MOPPE_CHECK ((next.shoulder[0] - last.shoulder[0]).magnitude () <
                   .07f * u::m);
      last = next;
    }
    MOPPE_CHECK (!take.figure);
  }
}

MOPPE_TEST (boarding_does_not_stage_a_bailout_a_cut_or_a_helmet_camera) {
  using namespace game;
  for (int condition = 0; condition < 4; ++condition) {
    BoardingMotion take;
    FrameActors actors;
    actors.active_mode = Doing::driving (Machine::bike);
    take.update (actors, play_time (1.0));
    MOPPE_CHECK (!take.figure);
    actors.active_mode = Doing::on_foot ();
    actors.walker = boarding_checks::beside (1, false);
    actors.helmet_camera = condition == 1;
    if (condition == 0)
      actors.walker->velocity = velocity (Vec3 (3, 5, 6));
    if (condition == 2)
      actors.walker->position = position (Vec3 (12, 0, 0));
    take.update (actors, play_time (condition == 3 ? .5 : 1.02));
    MOPPE_CHECK (!take.figure);
  }
}

MOPPE_TEST (boarding_camera_rounds_the_roof_and_yields_to_driving_or_aim) {
  using namespace game;
  for (int pass = 0; pass < 3; ++pass) {
    BoardingMotion take;
    FrameActors actors;
    auto& car = actors.fleet.caddy;
    car.position = position (Vec3 (71000, 640, 30200));
    actors.active_mode = Doing::on_foot ();
    actors.walker = boarding_checks::beside (1, true);
    actors.walker->position += car.position.delta_from_zero ();
    take.update (actors, play_time (0));
    FrameCameraReading previous;
    previous.position = position (Vec3 (71000, 642, 30205));
    previous.forward = unit_direction (Vec3 (0, 0, -1));
    MOPPE_CHECK (!take.follow (previous, true));

    actors.active_mode = Doing::driving (Machine::caddy);
    actors.walker.reset ();
    for (int tick = 0; tick < 160; ++tick) {
      if (pass == 1 && tick == 6)
        car.position = position (Vec3 (71000, 640, 30201));
      take.update (actors, play_time ((1 + tick) / 120.));
      const auto x = tick < 55 ? 70999.98f : 71000.02f;
      FrameCameraReading camera;
      camera.position = position (Vec3 (x, 642, 30195));
      const auto raw = camera.position;
      const bool change = take.follow (camera, pass != 2 || tick != 6);
      if (pass && tick >= 6) {
        MOPPE_CHECK (!change);
        MOPPE_CHECK ((camera.position - raw).magnitude () < .001f * u::m);
      } else {
        // Even when the chase target passes through a half-turn,
        // keep the camera moving in the same direction.
        MOPPE_CHECK ((camera.position - previous.position).magnitude () <
                     .35f * u::m);
        MOPPE_CHECK ((camera.position - car.position).magnitude () >
                     5.f * u::m);
        MOPPE_CHECK (tick >= 30 || change);
        MOPPE_CHECK (tick < 150 || !change);
      }
      previous = camera;
    }
  }
}

MOPPE_TEST (the_caddy_has_separate_hinges_for_panel_and_glass_on_each_side) {
  using namespace game;
  const auto driver = caddy_driver ({});
  MOPPE_CHECK (position_value (driver.elbow[1])[0] < .70f);
  struct Doors : test::RecordingRenderer {
    int m_count[2] {};
    int m_side = 1;
    void draw_mesh_at (const render::Mesh&,
                       const render::MeshTransform& transform,
                       std::uint64_t) override {
      const auto frame = transform.relative_to (Vec3 ());
      const auto hinge = frame.transform_point (Vec3 ());
      for (int i = 0; i < 2; ++i) {
        const auto anchor =
          i ? caddy_model::hinge_left : caddy_model::hinge_right;
        if (length (hinge - anchor) > 1e-5f)
          continue;
        ++m_count[i];
        const auto swing = frame.transform_vector (Vec3 (0, 0, -1));
        if ((i ? 1 : -1) == m_side)
          MOPPE_CHECK (swing[0] * m_side > .80f);
        else
          MOPPE_CHECK_NEAR (swing[0], 0.f, 1e-6f);
      }
    }
  };
  for (int side : { -1, 1 }) {
    Doors renderer;
    renderer.m_side = side;
    render::DrawList out;
    CarPose car;
    const auto closed = caddy_obstacles (car, side);
    car.door = side * 1.1f * u::rad;
    const auto open = caddy_obstacles (car, side);
    MOPPE_CHECK ((open[0].b - closed[0].b).magnitude () < .001f * u::m);
    MOPPE_CHECK ((open[2].a - closed[2].a).magnitude () < .001f * u::m);
    MOPPE_CHECK (side * position_value (open[2].b)[0] > 1.55f);
    render_caddy (renderer, out, car, {}, 0);
    MOPPE_CHECK (renderer.m_count[0] == 2 && renderer.m_count[1] == 2);
  }
}

MOPPE_TEST (motocross_cloth_obstacles_follow_suspension_lean_and_local_origin) {
  using namespace game;
  VehiclePose bike;
  const auto rest = motocross_obstacles (bike);
  const auto saddle =
    position_value (rest[0].a)[1] + meters_value (rest[0].radius);
  MOPPE_CHECK_NEAR (saddle, bike_model::saddle[1], .01f);
  // The wheel's crown rises with compression, the foam stays put.
  bike.rear_wheel_drop = -.11f * u::m;
  const auto bump = motocross_obstacles (bike);
  MOPPE_CHECK_NEAR (
    meters_value (y_of (bump[5].b) - y_of (rest[5].b)), .11f, .001f);
  MOPPE_CHECK ((bump[0].a - rest[0].a).magnitude () < .001f * u::m);
  // Keep the seat banked with the machine, even at 70 km.
  bike.position = position (Vec3 (71000, 640, 30200));
  bike.render_orientation = unit_direction (Vec3 (1, 0, 0));
  bike.lean = .6f * u::rad;
  const auto turn = motocross_obstacles (bike);
  const auto base = position_value (rest[0].a);
  const auto here = position_value (turn[0].a);
  MOPPE_CHECK_NEAR (here[0], base[2], .001f);
  MOPPE_CHECK_NEAR (here[1], base[1] * libm::cos (bike.lean), .001f);
  MOPPE_CHECK_NEAR (here[2], base[1] * libm::sin (bike.lean), .001f);
  for (const auto& obstacle : turn) {
    MOPPE_CHECK ((obstacle.a - position_t {}).magnitude () < 1.2f * u::m);
    MOPPE_CHECK ((obstacle.b - position_t {}).magnitude () < 1.2f * u::m);
    MOPPE_CHECK (obstacle.radius > .03f * u::m);
  }
}
