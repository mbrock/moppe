#include <moppe/game/boarding.hh>
#include <moppe/game/caddy_model.hh>
#include <moppe/game/caddy_render.hh>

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
    car.door = side * 1.1f * u::rad;
    render_caddy (renderer, out, car, {}, 0);
    MOPPE_CHECK (renderer.m_count[0] == 2 && renderer.m_count[1] == 2);
  }
}
