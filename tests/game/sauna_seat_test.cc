#include <moppe/game/player_render.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/shared/avatar.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (sauna_bench_is_recognised_across_a_seam) {
  const SaunaSite hut { .at = position (Vec3 (499.f, 3.f, -499.f)),
                        .forward = unit_direction (Vec3 (1, 0, 0)) };
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  PlaceRest visit {
    .kind = PlaceRest::Kind::bench,
    .seat = hut.world (displacement (
      .0f * u::m, sauna_layout::step_height, z_of (sauna_layout::bench))),
    .forward = hut.forward
  };
  visit.seat += position (Vec3 (-1000, 0, 1000)).delta_from_zero ();
  MOPPE_CHECK (on_sauna_bench (visit, hut, period));
  visit.seat += position (Vec3 (0, 0, 10)).delta_from_zero ();
  MOPPE_CHECK (!on_sauna_bench (visit, hut, period));
  PlayerRest actor { .place_rest = visit,
                     .place_rest_load = .12f * proportion[one] };
  MOPPE_CHECK (actor.on_seat ());
  actor.place_rest.transfer = PlaceRest::Transfer::ledge;
  MOPPE_CHECK (actor.on_seat ());
  actor.place_rest_load = {};
  MOPPE_CHECK (!actor.on_seat ());
}

MOPPE_TEST (sauna_bench_can_reverse_midway_down) {
  Camp camp;
  camp.place_rest.kind = PlaceRest::Kind::bench;
  camp.place_rest.transfer = PlaceRest::Transfer::ledge;
  camp.resting = true;
  camp.rest_time = play_time (10.);
  const auto now = play_time (10.91);
  const auto load = place_rest_load (camp, now);
  MOPPE_CHECK (load > .50f * proportion[one] && load < .60f * proportion[one]);
  camp.rest_progress = 1.f * proportion[one] - load;
  camp.resting = false;
  camp.rest_time = now;
  MOPPE_CHECK (place_rest_load (camp, now) == load);
  const auto rising = place_rest_load (camp, play_time (11.4));
  MOPPE_CHECK (rising > proportion_t {} && rising < load);
  MOPPE_CHECK (place_rest_load (camp, play_time (11.7)) == proportion_t {});
}

MOPPE_TEST (sauna_step_clears_the_ledge_and_transfers_weight_between_boots) {
  namespace at = sauna_layout;
  const auto seat = position (Vec3 (0, .455f, -1.34f));
  const PlaceRest rest { .kind = PlaceRest::Kind::bench,
                         .seat = seat,
                         .transfer = PlaceRest::Transfer::ledge };
  for (const auto miss : { -.06f, .06f }) {
    WalkerPose walker;
    walker.position = position (Vec3 (miss, 0, .105f + miss));
    walker.heading = rest.forward;
    const auto at_phase = [&] (int n) {
      return pose_place_visit (
        rest, walker, (n * .01f) * proportion[one], {}, {}, (n * .017f) * u::s);
    };
    auto prev = at_phase (0);
    for (int n = 1; n <= 100; ++n) {
      const auto pose = at_phase (n);
      auto support = 1.f * u::m;
      for (int i = 0; i < 2; ++i) {
        const auto leg = (pose.hip[i] - pose.ankle[i]).magnitude ();
        MOPPE_CHECK (leg <=
                     avatar_size::thigh + avatar_size::shin + .001f * u::m);
        MOPPE_CHECK ((pose.knee[i] - prev.knee[i]).magnitude () < .07f * u::m);
        MOPPE_CHECK ((pose.elbow[i] - prev.elbow[i]).magnitude () <
                     .07f * u::m);
        for (auto sole : { pose.heel[i], pose.toe[i] }) {
          const auto deck =
            z_of (sole) < -.385f * u::m ? at::step_height : meters_t {};
          const auto gap = y_of (sole) - deck;
          MOPPE_CHECK (gap > -.005f * u::m);
          support = std::min (support, gap);
        }
      }
      MOPPE_CHECK (support < .02f * u::m);
      prev = pose;
    }
    MOPPE_CHECK (y_of (prev.pelvis) > at::seat_height);
    MOPPE_CHECK (x_of (prev.wrist[0]) < x_of (prev.wrist[1]));
    for (auto foot : prev.toe)
      MOPPE_CHECK (abs (y_of (foot) - at::step_height) < .02f * u::m);
  }
}

MOPPE_TEST (sauna_futons_and_car_seats_accept_both_hikers) {
  const SaunaSite hut { .at = position (Vec3 (499.f, 3.f, -499.f)),
                        .forward = unit_direction (Vec3 (1, 0, 0)) };
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  using enum PlaceRest::Transfer;
  for (int spot = 0; spot < 4; ++spot) {
    const auto how = spot == 0 ? left_chair : spot == 1 ? right_chair : futon;
    const auto x = spot == 2 ? -1.43f : -.17f;
    const bool sleep = how == futon;
    const auto& chair = sauna_chairs ()[how == right_chair ? 1 : 0];
    const auto here = sleep ? displacement (Vec3 (x, 2.6f, -.34f))
                            : displacement (x_of (chair.cushion),
                                            meters_t {},
                                            z_of (chair.cushion));
    const auto foot =
      sleep ? displacement (Vec3 (x, 2.46f, 1.03f))
            : displacement (x_of (chair.cushion), meters_t {}, 3.76f * u::m);
    PlaceRest rest {
      .kind = sleep ? PlaceRest::Kind::shelter : PlaceRest::Kind::bench,
      .seat = hut.world (here),
      .forward = sleep ? unit_direction (Vec3 (0, 0, 1)) : chair.facing
    };
    rest.seat += position (Vec3 (-1000, 0, 1000)).delta_from_zero ();
    rest.transfer = sauna_transfer (rest, hut, period);
    MOPPE_CHECK (rest.transfer == how);
    rest.seat = {};
    for (const auto miss : { -.06f, .06f }) {
      WalkerPose walker;
      walker.position =
        position (displacement_value (foot - here) + Vec3 (miss, 0, miss));
      walker.heading = rest.forward;
      AvatarSkeleton before;
      for (int n = 0; n <= 200; ++n) {
        const auto pose = pose_place_visit (rest,
                                            walker,
                                            (n * .005f) * proportion[one],
                                            {},
                                            {},
                                            (n * .015f) * u::s);
        if (n > 0) {
          MOPPE_CHECK ((pose.head - before.head).magnitude () < .058f * u::m);
          for (int i = 0; i < 2; ++i) {
            MOPPE_CHECK ((pose.hip[i] - pose.ankle[i]).magnitude () <
                         .882f * u::m);
            MOPPE_CHECK ((pose.shoulder[i] - pose.wrist[i]).magnitude () <
                         .563f * u::m);
            MOPPE_CHECK ((pose.wrist[i] - before.wrist[i]).magnitude () <
                         .07f * u::m);
          }
        }
        before = pose;
      }
      const auto end = before;
      MOPPE_CHECK (!end.wearing_pack && end.loose_pack);
      if (sleep) {
        MOPPE_CHECK (end.eyes_closed == 1.f * blend_weight[one]);
        MOPPE_CHECK (abs (z_of (end.head) + .68f * u::m) < .02f * u::m);
        MOPPE_CHECK (abs (y_of (end.head) - .19f * u::m) < .025f * u::m);
        MOPPE_CHECK (y_of (end.toe[0]) > .23f * u::m);
      } else {
        MOPPE_CHECK (abs (y_of (end.pelvis) - .54f * u::m) < .02f * u::m);
        for (const auto& toe : end.toe)
          MOPPE_CHECK (abs (y_of (toe)) < .015f * u::m);
      }
    }
  }
}
