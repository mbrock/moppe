#include <moppe/environment.hh>
#include <moppe/game/bike_model.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/long_john_render.hh>
#include <moppe/game/market.hh>
#include <moppe/game/mountain_bike_render.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/world_places.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/caddy_model.hh>
#include <moppe/shared/figure.hh>

#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace moppe;

namespace boarding_checks {
  using namespace game;

  struct Casters : test::RecordingRenderer {
    std::vector<render::MeshTransform> limbs;

    void draw_mesh_at (const render::Mesh&,
                       const render::MeshTransform& transform,
                       std::uint64_t) override {
      limbs.push_back (transform);
    }
  };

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

MOPPE_TEST (a_capture_lens_keeps_its_subject_width_on_a_phone) {
  using Lens = game::CaptureCameras::Lens;
  for (const auto& lens : { Lens::portrait (9.f * u::deg, 1.67f * u::m),
                            Lens::portrait (26.f * u::deg, 2.45f * u::m),
                            Lens { 36.5f * u::deg, 1.08f * aspect_ratio[one] },
                            Lens { 34.f * u::deg, .89f * aspect_ratio[one] },
                            Lens { 75.f * u::deg } }) {
    for (const aspect_ratio_t aspect : { .47f * aspect_ratio[one],
                                         (9.f / 16.f) * aspect_ratio[one],
                                         .75f * aspect_ratio[one],
                                         1.f * aspect_ratio[one],
                                         1.16f * aspect_ratio[one],
                                         (16.f / 9.f) * aspect_ratio[one] }) {
      const degrees_t view = lens.field_of_view (aspect);
      if (aspect >= lens.min_aspect)
        MOPPE_CHECK (view == lens.vertical);
      const aspect_ratio_t width = std::max (aspect, lens.min_aspect);
      MOPPE_CHECK_NEAR (
        libm::tan (view / 2.f) * aspect.numerical_value_in (one),
        libm::tan (lens.vertical / 2.f) * width.numerical_value_in (one),
        1e-5f);
    }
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

MOPPE_TEST (wheelie_balance_keeps_the_eyes_ahead_and_the_wrists_on_the_bars) {
  using namespace game;
  for (const int side : { -1, 1 }) {
    VehiclePose bike;
    bike.fork = side * .70f * u::rad;
    bike.lean = side * .35f * u::rad;
    bike.rider_tension = 1.f * proportion[one];
    bike.body.active = true;
    bike.body.depth = bike.body.breath = .89f * blend_weight[one];
    for (const auto pitch : { .9f * u::rad, 1.57f * u::rad }) {
      bike.render_orientation =
        unit_direction (Vec3 (0, libm::sin (pitch), libm::cos (pitch)));
      bike.render_normal =
        unit_direction (Vec3 (0, libm::cos (pitch), -libm::sin (pitch)));
      bike.rider_lean = -.60f * control_signal[one];
      const auto seated = motocross_rider (bike, {});
      auto prev = seated;
      for (int n = -59; n <= 100; ++n) {
        bike.rider_lean = n * .01f * control_signal[one];
        const auto k = motocross_rider (bike, {});
        MOPPE_CHECK (direction_value (k.head_forward)[2] > .85f);
        for (int i = 0; i < 2; ++i) {
          MOPPE_CHECK ((k.elbow[i] - prev.elbow[i]).magnitude () <
                       .025f * u::m);
          MOPPE_CHECK ((hand_grip (k, i) - hand_grip (seated, i)).magnitude () <
                       .001f * u::m);
          const auto arm = direction_of (k.wrist[i] - k.elbow[i]);
          MOPPE_CHECK (dot (direction_value (arm),
                            direction_value (k.hand[i]->fingers)) > 0.f);
        }
        prev = k;
      }
    }
  }
}

MOPPE_TEST (riders_breathe_and_brace_without_shedding_contacts) {
  using namespace game;
  const auto solve = [] (const BodyPose& body) {
    VehiclePose bike;
    bike.fork = .25f * u::rad;
    bike.crank = .65f * u::rad;
    bike.body = body;
    CarPose car;
    car.steer = .21f * u::rad;
    car.body = body;
    return std::array { motocross_rider (bike, {}),
                        mountain_bike_rider (bike),
                        long_john_rider (bike),
                        caddy_driver (car) };
  };
  BodyPose body;
  body.active = true;
  body.depth = .72f * blend_weight[one];
  const auto rest = solve (body);
  for (auto signal :
       { &BodyPose::breath, &BodyPose::fatigue, &BodyPose::tension }) {
    body.*signal = body.depth;
    const auto now = solve (body);
    for (std::size_t n = 0; n < now.size (); ++n) {
      const auto& k = now[n];
      MOPPE_CHECK (k.body.active && k.body.*signal == body.depth);
      MOPPE_CHECK ((k.head - rest[n].head).magnitude () > .004f * u::m);
      boarding_checks::limbs (k);
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK ((k.ankle[i] - rest[n].ankle[i]).magnitude () <
                     .001f * u::m);
        MOPPE_CHECK ((hand_grip (k, i) - hand_grip (rest[n], i)).magnitude () <
                     .001f * u::m);
      }
    }
    body.*signal = {};
  }
}

MOPPE_TEST (boarding_follows_live_breath_through_helmet_and_saddle) {
  using namespace game;
  FrameActors actors;
  auto& bike = actors.fleet.bike;
  bike.body.active = true;
  bike.body.depth = .8f * blend_weight[one];
  actors.active_mode = Doing::on_foot ();
  actors.walker = boarding_checks::beside (1, false);
  actors.walker->body = bike.body;
  BoardingMotion take;
  take.update (actors, play_time (0));
  actors.active_mode = Doing::driving (Machine::bike);
  actors.walker.reset ();
  for (int n = 1; n <= 90; ++n) {
    bike.body.breath = (n / 120.f) * blend_weight[one];
    take.update (actors, play_time (n / 60.));
    MOPPE_CHECK (take.figure.has_value ());
    MOPPE_CHECK (take.figure->local.body.breath == bike.body.breath);
  }

  // Park with the shoulders still braced. The walker's inherited
  // tension supplies the departure pose after the springs release.
  bike.rider_tension = 1.f * proportion[one];
  take.update (actors, play_time (1.72));
  MOPPE_CHECK (!take.figure);
  const auto riding = motocross_rider (bike, 1.73f * u::s);
  actors.active_mode = Doing::on_foot ();
  actors.walker = boarding_checks::beside (1, false);
  actors.walker->body = bike.body;
  actors.walker->tension = bike.rider_tension;
  bike.rider_tension = {};
  take.update (actors, play_time (1.73));
  MOPPE_CHECK (take.figure.has_value ());
  MOPPE_CHECK ((take.figure->local.head - riding.head).magnitude () <
               .001f * u::m);
}

MOPPE_TEST (boarding_keeps_the_collar_and_the_turned_grips) {
  using namespace game;
  VehiclePose bike;
  bike.fork = .70f * u::rad;
  bike.lean = .17f * u::rad;
  const auto riding = motocross_rider (bike, {});
  const auto feet = pose_avatar (boarding_checks::beside (-1, false), {});
  const auto at = [&] (auto t) {
    return pose_boarding (feet, riding, -1, t * proportion[one], false);
  };
  const auto begin = at (.001f);
  const auto over = at (.59f);
  MOPPE_CHECK ((begin.neck - feet.neck).magnitude () < .001f * u::m);
  for (int i = 0; i < 2; ++i) {
    MOPPE_CHECK ((begin.elbow[i] - feet.elbow[i]).magnitude () < .001f * u::m);
    MOPPE_CHECK ((hand_grip (over, i) - hand_grip (riding, i)).magnitude () <
                 .001f * u::m);
  }
  MOPPE_CHECK ((over.ankle[0] - riding.ankle[0]).magnitude () < .001f * u::m);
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
    for (int tick = 0; tick <= 100; ++tick) {
      take.update (actors, play_time (60000.01 + tick * .01));
      MOPPE_CHECK (take.figure.has_value ());
      const auto& k = take.figure->local;
      MOPPE_CHECK (std::abs (position_value (k.pelvis)[0]) < 2.f);
      if (tick > 0)
        boarding_checks::limbs (k);
    }
    const auto halfway = take.figure->local;
    MOPPE_CHECK (halfway.loose_pack && !halfway.wearing_pack);
    boarding_checks::Casters casters;
    figure::cast_shadow (casters, halfway, take.figure->origin);
    // The stowed bag keeps its own submillimetre centre at 71 km.
    MOPPE_CHECK (std::ranges::any_of (casters.limbs, [&] (const auto& limb) {
      const auto relative = limb.relative_to (position_value (car.position));
      return length (relative.transform_point (Vec3 ()) -
                     position_value (halfway.loose_pack->centre)) < .00001f;
    }));
    const auto open = car.door;
    MOPPE_CHECK (side * open > 1.f * u::rad);
    walk ();
    take.update (actors, play_time (60001.01));
    MOPPE_CHECK (take.figure.has_value ());
    MOPPE_CHECK ((take.figure->local.pelvis - halfway.pelvis).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK_NEAR (radians_value (car.door), radians_value (open), 1e-5f);
    for (int tick = 1; tick <= 105; ++tick)
      take.update (actors, play_time (60001.01 + tick * .01));
    MOPPE_CHECK (!take.figure);
    MOPPE_CHECK (car.door == radians_t {});
  }
}

MOPPE_TEST (walker_and_resting_casters_keep_the_local_skeleton_at_71km) {
  using namespace game;
  const test::RoadFixture flat ([] (float, float) { return 16.f * u::m; },
                                80000.f * u::m,
                                32,
                                2.f * u::m,
                                300.f * u::m);
  const auto cast = [&] (float at, bool sitting, bool hanging) {
    WalkerPose walker;
    walker.position = position (Vec3 (at, 16, at + .5f));
    walker.heading = unit_direction (Vec3 (.6f, 0, -.8f));
    walker.body.active = true;
    walker.body.breath = .37f * blend_weight[one];
    walker.body.depth = .59f * blend_weight[one];
    PlayerRest rest;
    auto origin = walker.position;
    if (sitting) {
      rest.place_rest.kind = PlaceRest::Kind::bench;
      origin = rest.place_rest.seat = position (Vec3 (at, 16, at));
      rest.place_rest_load = .43f * proportion[one];
    }
    if (hanging) {
      rest.hung = true;
      rest.hammock.strap[0] = position (Vec3 (at - 2, 17.5f, at));
      rest.hammock.strap[1] = position (Vec3 (at + 2, 17.5f, at));
      rest.hammock_load = .67f * proportion[one];
      origin = hammock_middle (rest.hammock);
    }
    boarding_checks::Casters r;
    cast_player_shadow (r, .34f * u::s, flat.ground (), walker, true, rest);
    MOPPE_CHECK (!r.limbs.empty ());
    for (const auto& limb : r.limbs)
      MOPPE_CHECK ((limb.origin - origin).magnitude () < .00001f * u::m);
    return r.limbs;
  };
  // Move the entire shot onto a far corner of an equally level surface.
  // Neither translations nor the independent limb axes should move.
  for (int mode = 0; mode < 3; ++mode) {
    const auto near = cast (32.f, mode == 1, mode == 2);
    const auto far = cast (71000.f, mode == 1, mode == 2);
    MOPPE_CHECK (near.size () == far.size ());
    for (std::size_t n = 0; n < near.size (); ++n)
      for (int i = 0; i < 16; ++i)
        MOPPE_CHECK_NEAR (
          near[n].local.element (i), far[n].local.element (i), .00001f);
  }
}

MOPPE_TEST (boarding_hands_the_shadow_to_the_seated_rider) {
  using namespace game;
  for (const auto machine : { Machine::bike,
                              Machine::mountain_bike,
                              Machine::long_john,
                              Machine::caddy }) {
    FrameActors actors;
    const auto at = position (Vec3 (71000, 640, 30200));
    visit (
      actors.fleet, machine, [&] (Machine, auto& pose) { pose.position = at; });
    actors.active_mode = Doing::on_foot ();
    actors.walker = boarding_checks::beside (1, machine == Machine::caddy);
    actors.walker->position += at.delta_from_zero ();
    BoardingMotion take;
    take.update (actors, play_time (0));
    actors.active_mode = Doing::driving (machine);
    actors.walker.reset ();
    boarding_checks::Casters r;
    std::vector<render::MeshTransform> before;
    for (int tick = 1; tick < 360; ++tick) {
      take.update (actors, play_time (tick * .01));
      if (!take.figure)
        break;
      r.limbs.clear ();
      cast_rider_shadow (
        r, .01f * tick * u::s, actors.fleet, machine, &*take.figure);
      before = r.limbs;
    }
    MOPPE_CHECK (!take.figure && !before.empty ());
    r.limbs.clear ();
    cast_rider_shadow (r, 2.f * u::s, actors.fleet, machine);
    MOPPE_CHECK (r.limbs.size () == before.size ());
    for (std::size_t n = 0; n < before.size (); ++n) {
      const auto& part = r.limbs[n];
      MOPPE_CHECK ((part.origin - at).magnitude () < .00001f * u::m);
      const auto centre = part.local.transform_point (Vec3 ());
      const auto old = before[n].local.transform_point (Vec3 ());
      MOPPE_CHECK (length (centre - old) < .02f);
    }
  }
}

MOPPE_TEST (pedal_bike_parts_stay_local_like_the_rider) {
  using namespace game;
  for (auto draw : { render_mountain_bike, render_long_john }) {
    boarding_checks::Casters r;
    VehiclePose bike;
    bike.position = position (Vec3 (71000, 640, 30200));
    bike.crank = .31f * u::rad;
    bike.fork = .24f * u::rad;
    render::DrawList dl;
    dl.clear (bike.position);
    draw (r, dl, bike, Outfit::blue_jacket, 0);
    MOPPE_CHECK (!r.limbs.empty ());
    for (const auto& part : r.limbs) {
      MOPPE_CHECK ((part.origin - bike.position).magnitude () < .00001f * u::m);
      MOPPE_CHECK (length (part.local.transform_point (Vec3 ())) < 2.f);
    }
  }
}

MOPPE_TEST (boarding_reaches_the_moving_caddy_handles_from_either_side) {
  using namespace game;
  for (int side : { -1, 1 }) {
    FrameActors actors;
    actors.active_mode = Doing::on_foot ();
    actors.walker = boarding_checks::beside (side, true);
    auto& car = actors.fleet.caddy;
    car.body.active = true;
    car.body.breath = car.body.depth = .72f * blend_weight[one];
    car.body.tension = .84f * blend_weight[one];
    actors.walker->body = car.body;
    BoardingMotion take;
    take.update (actors, play_time (0));
    actors.active_mode = Doing::driving (Machine::caddy);
    actors.walker.reset ();
    for (int n = 0; n <= 156; ++n) {
      take.update (actors, play_time (.01 + n / 120.));
      MOPPE_CHECK (take.figure.has_value ());
      const auto& k = take.figure->local;
      const int i = side > 0 ? 1 : 0;
      // The other hand has slipped the pack off the shoulder. It
      // takes the weight on the leather loop until inside the cab.
      if (n >= 94 && n <= 132) {
        MOPPE_CHECK (k.loose_pack.has_value ());
        const auto& bag = *k.loose_pack;
        MOPPE_CHECK ((hand_grip (k, 1 - i) - bag.handle ()).magnitude () <
                     .001f * u::m);
        const auto loop =
          cross (direction_value (bag.up), direction_value (bag.forward));
        const auto& hand = k.hand[1 - i];
        MOPPE_CHECK (hand.has_value ());
        MOPPE_CHECK (std::abs (dot (loop, direction_value (hand->fingers))) <
                     .01f);
      }
      if (n >= 39) {
        MOPPE_CHECK (k.hand[i].has_value ());
        const auto arm = direction_of (k.wrist[i] - k.elbow[i]);
        MOPPE_CHECK (dot (direction_value (k.hand[i]->fingers),
                          direction_value (arm)) > 0.f);
      }
      if (n != 42 && n != 143)
        continue;
      const auto& hinge =
        side > 0 ? caddy_model::hinge_left : caddy_model::hinge_right;
      const auto panel =
        Mat4::translation (hinge) * Mat4::rotation (-car.door, Vec3 (0, 1, 0));
      const auto grip = n == 42 ? Vec3 (.024f * side, .512f, -.782f)
                                : Vec3 (-.165f * side, .378f, -.535f);
      const auto pull = position (panel.transform_point (grip));
      const auto hand = hand_grip (k, i);
      MOPPE_CHECK ((hand - pull).magnitude () < .008f * u::m);
    }
  }
}

MOPPE_TEST (boarding_replants_a_wide_boot_before_crossing_the_sill) {
  using namespace game;
  const auto driver = caddy_driver (CarPose {});
  for (int side : { -1, 1 }) {
    auto walker = boarding_checks::beside (side, true);
    walker.position = position (Vec3 (side * 1.68f, -.29f, -.15f));
    walker.heading = driver.forward;
    const auto feet = pose_avatar (walker, {});
    const int outer = side > 0;
    const auto at = [&] (auto t) {
      const auto phase = t * (side > 0 ? 1.f : 2.06f / 3.f);
      return pose_boarding (feet, driver, side, phase * proportion[one], true);
    };
    const auto step = at (.12f);
    const auto plant = at (.26f);
    const auto crouch = at (.46f);
    MOPPE_CHECK (y_of (step.ankle[outer]) >
                 y_of (feet.ankle[outer]) + .06f * u::m);
    MOPPE_CHECK ((plant.ankle[outer] - crouch.ankle[outer]).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK ((crouch.hip[outer] - crouch.ankle[outer]).magnitude () <
                 .80f * u::m);
  }
}

MOPPE_TEST (boarding_crosses_the_cab_with_a_second_step) {
  using namespace game;
  CarPose car;
  car.body.active = true;
  car.body.breath = car.body.depth = .82f * blend_weight[one];
  car.body.tension = .96f * blend_weight[one];
  car.body.fatigue = .75f * blend_weight[one];
  car.steer = -.54f * u::rad;
  const auto driver = caddy_driver (car);
  const auto walker = boarding_checks::beside (-1, true);
  const auto feet = pose_avatar (walker, {});
  const auto at = [&] (auto t) {
    return pose_boarding (feet, driver, -1, t * proportion[one], true);
  };
  // Land on the passenger cushion and use the rim to pull across.
  // The leading boot reaches the pedals while the other still pushes
  // from the passenger footwell. The hips clear both seat edges.
  const auto sit = at (.60f);
  MOPPE_CHECK (x_of (sit.pelvis) < -.33f * u::m);
  const auto press = at (.663f);
  const auto on_pad = hand_grip (press, 0);
  MOPPE_CHECK (x_of (on_pad) < -.51f * u::m && y_of (on_pad) < .205f * u::m);
  const auto over = at (.785f);
  MOPPE_CHECK (y_of (over.pelvis) > y_of (sit.pelvis) + .043f * u::m);
  MOPPE_CHECK (x_of (over.ankle[0]) < -.3f * u::m);
  MOPPE_CHECK (x_of (over.ankle[1]) > .39f * u::m);
  const auto hub = position (caddy_model::steering_hub);
  const auto radius = (position (caddy_model::grip_left) - hub).magnitude ();
  auto last = feet;
  for (int n = 1; n <= 320; ++n) {
    const auto sample = at (n / 320.f);
    boarding_checks::limbs (sample);
    if (n > 185)
      MOPPE_CHECK (abs ((hand_grip (sample, 1) - hub).magnitude () - radius) <
                   .003f * u::m);
    for (int i = 0; i < 2; ++i) {
      MOPPE_CHECK ((sample.elbow[i] - last.elbow[i]).magnitude () <
                   .10f * u::m);
      MOPPE_CHECK ((sample.knee[i] - last.knee[i]).magnitude () < .09f * u::m);
    }
    last = sample;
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
    for (int tick = 0; tick < 275; ++tick) {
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
        MOPPE_CHECK (tick < 258 || !change);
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

MOPPE_TEST (bike_wheels_stay_on_the_axles_at_both_distances) {
  using namespace game;
  // A baked-in axle offset makes the tyre orbit the hub as it turns.
  for (const auto& wheel : { bike_model::front_wheel,
                             bike_model::rear_wheel,
                             bike_model::front_wheel_far,
                             bike_model::rear_wheel_far }) {
    const auto mesh = model_mesh::prepare (wheel);
    for (auto axis : { &render::Vertex::py, &render::Vertex::pz }) {
      const auto [lo, hi] = std::ranges::minmax (mesh.vertices, {}, axis);
      MOPPE_CHECK_NEAR (lo.*axis, -.29f, .005f);
      MOPPE_CHECK_NEAR (hi.*axis, .29f, .005f);
    }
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

MOPPE_TEST (gait_road_starts_on_the_tread_without_an_initial_step) {
  using namespace game;
  terrain::RoadNetwork roads;
  const auto top = terrain::surface_elevation_point (80.18f * u::m);
  roads.roads.push_back ({ .points = { plan_position (100.f, 160.f),
                                       plan_position (180.f, 160.f),
                                       plan_position (260.f, 160.f) },
                           .heights = { top, top, top },
                           .tier = terrain::WayTier::Highway });
  test::RoadFixture flat ([] (float, float) { return 80.f * u::m; },
                          640.f * u::m,
                          64,
                          50.f * u::m,
                          100.f * u::m,
                          std::move (roads));
  const auto& surface = flat.generated.surface ();
  flat.trunks.set_trunks ({}, flat.ground ().period ());
  GameSession session (flat.params, surface);
  session.set_mode (Doing::on_foot ());
  WorldPlaces places;
  MushroomPatch mushrooms;
  CaptureCameras cameras;
  WalkScripts scripts;
  const auto spawn = position (Vec3 (180, 80, 70));
  struct Restore {
    const map::SurfaceGeometry& ground;
    std::optional<std::string> previous, approach;
    ~Restore () {
      mov::attach_roads (ground, nullptr);
      set_environment ("MOPPE_WALK", previous ? previous->c_str () : nullptr);
      set_environment ("MOPPE_WALK_APPROACH",
                       approach ? approach->c_str () : nullptr);
    }
  } restore { surface, {}, {} };
  if (const auto* previous = environment ("MOPPE_WALK"))
    restore.previous = previous;
  if (const auto* previous = environment ("MOPPE_WALK_APPROACH"))
    restore.approach = previous;
  set_environment ("MOPPE_WALK", "gait:road");
  set_environment ("MOPPE_WALK_APPROACH", nullptr);
  mov::attach_roads (surface, &flat.generated.road_surface ());
  const auto stage = [&] {
    scripts.stage ({ session,
                     flat.ground (),
                     {},
                     places,
                     mushrooms,
                     spawn,
                     cameras,
                     nullptr });
  };
  stage ();
  auto& walker = session.walker ();
  const auto first = walker.position ();
  walker.update (seconds (1.f / 120.f), surface, flat.params);
  MOPPE_CHECK (y_of (first) > 80.1f * u::m);
  MOPPE_CHECK ((walker.position () - first).magnitude () < .0001f * u::m);
  MOPPE_CHECK (abs (walker.state ().body.step_offset) < .0001f * u::m);

  // The approach exercises the wearer without advancing the shot.
  const auto& logic = session.logic ();
  const auto clock = logic.m_total_time;
  MOPPE_CHECK (logic.m_fabric.saturation == blend_weight_t {});
  set_environment ("MOPPE_WALK_APPROACH", "rain");
  stage ();
  MOPPE_CHECK (logic.m_total_time == clock);
  MOPPE_CHECK ((walker.position () - first).magnitude () < .0001f * u::m);
  MOPPE_CHECK (logic.m_fabric.saturation > .82f * blend_weight[one]);
  const auto pose = logic.m_body.pose ();
  MOPPE_CHECK (pose.tension > .31f * blend_weight[one]);
  MOPPE_CHECK (pose.fatigue > .31f * blend_weight[one]);
  MOPPE_CHECK (pose.sauna_need > .73f * blend_weight[one]);
}

MOPPE_TEST (rest_camera_leaves_both_neighbours_in_view_across_the_seat) {
  using namespace game;
  test::RoadFixture flat ([] (float, float) { return 80.f * u::m; },
                          640.f * u::m,
                          64,
                          50.f * u::m,
                          100.f * u::m);
  GameSession session (flat.params, flat.generated.surface ());
  session.set_mode (Doing::on_foot ());
  auto& logic = session.logic ();
  const auto pivot = position (Vec3 (128, 80, 192));
  auto& camp = logic.m_camp;
  camp.place_rest = { .kind = PlaceRest::Kind::bench, .seat = pivot };
  camp.gaze_pitch = -.19f * inclination[u::rad];
  camp.resting = true;
  camp.rest_time = play_time (0);
  logic.m_total_time = play_time (4);
  session.walker ().spawn (pivot, camp.place_rest.forward);
  MarketDay day;
  auto& pair = day.neighbours.emplace_back ();
  pair.bench = SiteFrame { .at = pivot };
  const auto view = [&] (const MarketDay* visits, CamMode mode) {
    CaptureCameras shots;
    logic.m_cam_mode = mode;
    auto& camera = session.camera ();
    camera.place_about (pivot, displacement (Vec3 (0, 1.8f, -3)), {});
    shots.override_camera (
      session, flat.ground (), seconds (1.f / 60.f), visits);
    return std::pair { (camera.position () - pivot) + camera.view_remainder (),
                       camera.forward () };
  };
  const auto [eye, gaze] = view (&day, CAM_CHASE);
  // Two faces and two grips on the lower side of the Sörtäppan seat.
  // Leave them inside a 25 degree cone and clear of the guest's head.
  for (const int side : { -1, 1 }) {
    for (auto target :
         { displacement (side * market::Neighbours::reach,
                         1.16f * u::m,
                         market::SeatRoof::row),
           displacement (
             side * .302f * u::m, .738f * u::m, market::SeatRoof::row) }) {
      const auto ray = direction_of (target - eye);
      MOPPE_CHECK (dot (direction_value (ray), direction_value (gaze)) >
                   .9064f);
      const auto head = displacement ({}, 1.29f * u::m, .13f * u::m);
      const auto d = quantity_cast<isq::length> (dot (head - eye, ray));
      MOPPE_CHECK ((head - eye - along (ray, d)).magnitude () > .19f * u::m);
    }
  }
  MOPPE_CHECK (view (&day, CAM_HELMET) == view (nullptr, CAM_HELMET));
  pair.bench.reset ();
  MOPPE_CHECK (view (&day, CAM_CHASE) == view (nullptr, CAM_CHASE));
}

MOPPE_TEST (rest_camera_keeps_its_submillimetre_approach_at_71km) {
  using namespace game;
  test::RoadFixture flat ([] (float, float) { return 80.f * u::m; },
                          640.f * u::m,
                          64,
                          50.f * u::m,
                          100.f * u::m);
  GameSession session (flat.params, flat.generated.surface ());
  session.set_mode (Doing::on_foot ());
  auto& logic = session.logic ();
  auto& camp = logic.m_camp;
  camp.resting = true;
  camp.rest_time = play_time (0);
  const auto view = [&] (position_t pivot,
                         PlaceRest::Kind kind,
                         bool first,
                         float second) {
    CaptureCameras cameras;
    logic.m_cam_mode = first ? CAM_HELMET : CAM_CHASE;
    logic.m_total_time = play_time (second);
    session.walker ().spawn (pivot, unit_direction (Vec3 (0, 0, 1)));
    camp.hung = kind == PlaceRest::Kind::none;
    camp.hammock.strap[0] =
      pivot + position (Vec3 (-1.5f, 0, -.5f)).delta_from_zero ();
    camp.hammock.strap[1] =
      pivot + position (Vec3 (1.5f, 0, .5f)).delta_from_zero ();
    camp.place_rest = { .kind = kind, .seat = pivot };
    auto& camera = session.camera ();
    camera.place_about (pivot, displacement (Vec3 (2.357f, 1.81f, 2.025f)), {});
    cameras.override_camera (session, flat.ground (), seconds (1.f / 60.f));
    return std::pair { (camera.position () - pivot) + camera.view_remainder (),
                       camera.forward () };
  };
  using enum PlaceRest::Kind;
  for (auto kind : { none, bench, shelter })
    for (bool first : { false, true })
      for (float t : { .75f, 1.68f, 4.f }) {
        const auto [near, look] =
          view (position (Vec3 (128, 82, 192)), kind, first, t);
        const auto [far, distant] =
          view (position (Vec3 (71000, 82, 70000)), kind, first, t);
        MOPPE_CHECK ((far - near).magnitude () < .00001f * u::m);
        MOPPE_CHECK (length (direction_value (look - distant)) < .00001f);
      }
}
