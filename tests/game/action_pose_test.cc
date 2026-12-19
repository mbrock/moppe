#include <moppe/shared/avatar.hh>
#include <moppe/shared/walker.hh>

#include <tests/test.hh>

using namespace moppe;

MOPPE_TEST (the_crawl_recovers_elbow_first_and_breathes_only_at_the_surface) {
  using namespace game;
  WalkerPose w { .stride_speed = 1.8f * u::m / u::s,
                 .grounded = false,
                 .swimming = true };
  // Half a stroke apart the palms exchange jobs. During a breath the
  // right elbow clears the water and the left hand is still pulling.
  w.stride_phase = .25f * proportion[one];
  const auto surface = pose_avatar (w, {});
  const auto deep = pose_avatar (w, {}, false, { .immersion = 3.f * u::m });
  MOPPE_CHECK (y_of (surface.elbow[1] - surface.wrist[1]) > .12f * u::m);
  MOPPE_CHECK (y_of (surface.wrist[0] - surface.shoulder[0]) < -.32f * u::m);
  MOPPE_CHECK (direction_value (surface.head_forward)[0] > .58f);
  MOPPE_CHECK (direction_value (deep.head_forward)[0] < .1f);
  MOPPE_CHECK (y_of (deep.wrist[1] - deep.shoulder[1]) < -.10f * u::m);
  w.stride_phase = .75f * proportion[one];
  const auto other = pose_avatar (w, {});
  MOPPE_CHECK (y_of (other.elbow[0] - other.wrist[0]) > .12f * u::m);
  MOPPE_CHECK (y_of (other.wrist[1] - other.shoulder[1]) < -.32f * u::m);
}

MOPPE_TEST (swimming_limbs_keep_their_length_through_the_cycle_and_dive) {
  using namespace game;
  WalkerPose w { .grounded = false, .swimming = true };
  for (const int depth : { 0, 1, 2 }) {
    const Footing footing { .immersion = (1.3f + .36f * depth) * u::m };
    for (const int pace : { 0, 1, 2 }) {
      w.stride_speed = .84f * pace * u::m / u::s;
      std::optional<AvatarSkeleton> previous;
      for (int step = 0; step <= 240; ++step) {
        w.stride_phase = (step % 240) / 240.f * proportion[one];
        const auto k = pose_avatar (w, {}, false, footing);
        for (int i = 0; i != 2; ++i) {
          using namespace avatar_size;
          const auto check = [] (position_t a, position_t b, meters_t span) {
            MOPPE_CHECK (abs ((a - b).magnitude () - span) < .0002f * u::m);
          };
          check (k.shoulder[i], k.elbow[i], upper_arm);
          check (k.elbow[i], k.wrist[i], forearm);
          check (k.hip[i], k.knee[i], thigh);
          check (k.knee[i], k.ankle[i], shin);
          if (previous) {
            MOPPE_CHECK ((k.elbow[i] - previous->elbow[i]).magnitude () <
                         .035f * u::m);
            MOPPE_CHECK ((k.ankle[i] - previous->ankle[i]).magnitude () <
                         .025f * u::m);
          }
        }
        previous = k;
      }
    }
  }
}

MOPPE_TEST (the_spoon_and_bottle_reach_parted_lips_then_the_mouth_relaxes) {
  using namespace game;
  WalkerPose w;
  constexpr auto open = 1.f * blend_weight[one];
  MOPPE_CHECK (pose_avatar (w, {}).mouth_open == blend_weight_t {});
  w.bite = .5f * proportion[one];
  MOPPE_CHECK (pose_avatar (w, {}).mouth_open == blend_weight_t {});
  w.bite = 1.f * proportion[one];
  MOPPE_CHECK (pose_avatar (w, {}).mouth_open == open);
  w.bite = {};
  w.canteen = CanteenPose { .mode = CanteenPose::Mode::drinking,
                            .progress = .5f * proportion[one] };
  const auto sip = pose_avatar (w, {}).mouth_open;
  MOPPE_CHECK (sip > .3f * open && sip < .6f * open);
  w.canteen->progress = 1.f * proportion[one];
  MOPPE_CHECK (pose_avatar (w, {}).mouth_open == blend_weight_t {});
}

MOPPE_TEST (the_skater_finishes_the_push_before_folding_the_free_leg) {
  using namespace game;
  WalkerPose w { .stride_speed = 10.f * u::m / u::s };
  w.runners = { .kind = Walker::Runners::skates,
                .push = 1.f * proportion[one] };
  w.stride_phase = .54f * proportion[one];
  const auto push = pose_avatar (w, {});
  MOPPE_CHECK (skate_blades (w)[0].down);
  MOPPE_CHECK (x_of (push.pelvis) > .08f * u::m);
  MOPPE_CHECK ((push.hip[0] - push.ankle[0]).magnitude () > .83f * u::m);
  w.stride_phase = .74f * proportion[one];
  const auto free = pose_avatar (w, {});
  MOPPE_CHECK (!skate_blades (w)[0].down && skate_blades (w)[1].down);
  MOPPE_CHECK (z_of (free.ankle[0]) < -.19f * u::m);
  MOPPE_CHECK ((free.hip[0] - free.ankle[0]).magnitude () < .63f * u::m);
}

MOPPE_TEST (the_skier_counters_a_carve_and_looks_through_the_turn) {
  using namespace game;
  WalkerPose w { .stride_speed = 14.f * u::m / u::s };
  w.runners.kind = Walker::Runners::skis;
  for (int sign : { -1, 1 }) {
    w.turn_speed = sign * 1.2f * u::rad / u::s;
    const auto k = pose_avatar (w, {});
    MOPPE_CHECK (sign * x_of (k.pelvis) > .1f * u::m);
    MOPPE_CHECK (sign * direction_value (k.head_forward)[0] > .09f);
    MOPPE_CHECK (sign * z_of (k.shoulder[1] - k.shoulder[0]) > .02f * u::m);
    MOPPE_CHECK (k.ski_pole[0] && k.ski_pole[1]);
  }
}
