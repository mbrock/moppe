#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/shared/avatar.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (ladder_contacts_land_once_per_boot_in_both_directions) {
  namespace ld = sauna_ladder;
  for (const bool up : { true, false }) {
    for (const int hz : { 24, 60, 120 }) {
      int contacts = 0;
      auto last = -1.f * u::s;
      for (int i = 0; i * u::s < hz * ld::duration; ++i) {
        const auto age = ld::contact_age ((float (i) / hz) * u::s, up);
        if (age >= seconds_t {} && (last < seconds_t {} || age < last)) {
          MOPPE_CHECK (age <= 1.01f * u::s / hz);
          ++contacts;
        }
        last = age;
      }
      MOPPE_CHECK (contacts == ld::count + 3);
    }
  }
}

MOPPE_TEST (sauna_ladder_matches_the_hiker_at_both_landings) {
  namespace ld = sauna_ladder;
  const auto at_floor = ld::at (proportion_t {});
  const auto at_loft = ld::at (1.f * proportion[one]);
  MOPPE_CHECK ((at_floor - ld::bottom).magnitude () == meters_t {});
  MOPPE_CHECK ((at_loft - ld::top).magnitude () == meters_t {});
  const SaunaSite hut { .at = position (Vec3 (201, 60, -125)),
                        .forward = unit_direction (Vec3 (.6f, 0, .8f)) };
  WalkerPose w;
  w.heading = unit_direction (Vec3 (-.8f, 0, .6f));
  for (const auto p : { proportion_t {}, 1.f * proportion[one] }) {
    w.position = hut.world (ld::at (p));
    const auto now = 4.7f * u::s;
    const auto idle = pose_on_ground (w, now, false, nullptr);
    const auto pose = ld::pose (w, hut.forward, p, now);
    MOPPE_CHECK ((pose.head - idle.head).magnitude () < .001f * u::m);
    MOPPE_CHECK ((pose.wrist[1] - idle.wrist[1]).magnitude () < .001f * u::m);
    MOPPE_CHECK ((pose.toe[0] - idle.toe[0]).magnitude () < .001f * u::m);
  }
}

MOPPE_TEST (sauna_ladder_plants_each_arch_and_holds_a_rail) {
  namespace ld = sauna_ladder;
  const SaunaSite hut { .forward = unit_direction (Vec3 (0, 0, 1)) };
  WalkerPose w;
  w.body.active = true;
  w.body.depth = .72f * blend_weight[one];
  w.body.breath = .61f * blend_weight[one];
  w.heading = unit_direction (Vec3 (-1, 0, 0));
  const auto pose_at = [&] (seconds_t t) {
    const auto progress = scalar_value (t / ld::duration) * proportion[one];
    w.position = hut.world (ld::at (progress));
    return ld::pose (w, hut.forward, progress, t);
  };
  auto previous = pose_at (seconds_t {});
  unsigned visited = 0;
  for (int n = 1; n <= 292; ++n) {
    const auto t = n * .02f * u::s;
    const auto pose = pose_at (t);
    MOPPE_CHECK (pose.body.active && pose.body.breath == w.body.breath);
    const auto roof = 4.02f * u::m + .70f * (2.40f * u::m - x_of (pose.head));
    MOPPE_CHECK (y_of (pose.head) + .17f * u::m < roof);
    bool supported = false;
    for (int side = 0; side < 2; ++side) {
      MOPPE_CHECK ((pose.elbow[side] - previous.elbow[side]).magnitude () <
                   .09f * u::m);
      const auto palm = hand_grip (pose, side);
      const auto y = y_of (palm);
      const auto x = x_of (palm);
      if (t > .54f * u::s && t < 4.17f * u::s) {
        const auto front =
          3.24f * u::m - .785f * u::m * scalar_value (y / ld::loft);
        const auto edge = abs (z_of (palm) - ld::line);
        MOPPE_CHECK (edge > .34f * u::m && edge < .40f * u::m);
        MOPPE_CHECK (abs (x - front) < .14f * u::m ||
                     abs (x - 2.342f * u::m) < .14f * u::m);
      }
      const auto arch =
        pose.heel[side] + (pose.toe[side] - pose.heel[side]) * .72f;
      // The walking rig rolls the heel and toe markers up a centimetre
      // on level ground. While perched on a tread both lie on the wood.
      if (abs (y_of (arch)) < .011f * u::m ||
          (abs (y_of (arch) - ld::loft) < .011f * u::m &&
           x_of (arch) < 2.36f * u::m))
        supported = true;
      for (int j = 1; j <= ld::count; ++j) {
        const auto tread = ld::tread (j);
        if (abs (x_of (arch) - x_of (tread)) < .058f * u::m &&
            abs (y_of (arch) - y_of (tread)) < .003f * u::m) {
          MOPPE_CHECK (side == (j - 1) % 2);
          visited |= 1U << (j - 1);
          supported = true;
        }
      }
    }
    MOPPE_CHECK (supported);
    previous = pose;
  }
  MOPPE_CHECK (visited == (1U << ld::count) - 1);
}
