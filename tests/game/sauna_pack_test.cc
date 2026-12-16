#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_pack.hh>
#include <moppe/game/sauna_peers.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (sauna_pack_reserves_one_hook_and_returns_at_normal_speed) {
  SaunaRoom room;
  MOPPE_CHECK (!room.pack.hang (-1) && !room.pack.hang (SaunaPack::count));
  for (int i = 0; i < SaunaPack::count; ++i) {
    MOPPE_CHECK (room.pack.hang (i));
    MOPPE_CHECK (room.busy () && room.peg_taken (i));
    MOPPE_CHECK (!room.pack.hang (0) && !room.pack.take ());
    room.advance (.25f * u::s, 8.f * u::s, sauna_celsius (8.f), true, true);
    MOPPE_CHECK (room.pack.age == .25f * u::s);
    room.pack.advance (SaunaPack::duration);
    MOPPE_CHECK (!room.busy () && room.pack.hanging ());
    MOPPE_CHECK (room.pack.take () && !room.pack.take ());
    MOPPE_CHECK (room.busy () && room.peg_taken (i));
    room.pack.advance (SaunaPack::duration);
    MOPPE_CHECK (!room.busy () && !room.pack.assigned ());
    MOPPE_CHECK (!room.peg_taken (i));
  }
}

MOPPE_TEST (sauna_pack_keeps_boots_planted_and_stays_put_during_pour) {
  const SaunaSite hut { .forward = unit_direction (Vec3 (1, 0, 0)) };
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  for (int i = 0; i < SaunaPack::count; ++i) {
    const auto on_peg = hut.world (
      SaunaPack::hook (i) - displacement (.11f * u::m, .294f * u::m, {}));
    for (const auto miss : { -.06f * u::m, .06f * u::m }) {
      WalkerPose w;
      w.body.active = true;
      w.body.depth = .72f * blend_weight[one];
      w.body.breath = .61f * blend_weight[one];
      w.position =
        hut.world (SaunaPack::stance (i) + displacement (miss, {}, -miss));
      w.heading = unit_direction (Vec3 (0, 0, -1));
      SaunaRoom room;
      room.pack.hang (i);
      for (int frame = 0; frame <= 100; ++frame) {
        const auto time = SaunaPack::duration * (frame * .01f);
        room.pack.age = time;
        const auto action = sauna_performance (hut, room, w, period);
        MOPPE_CHECK (action.has_value ());
        const auto pose = pose_sauna_performance (w, time, *action);
        MOPPE_CHECK (pose.body.active && pose.body.breath == w.body.breath);
        const auto base = pose_on_ground (w, time, false, nullptr);
        for (int arm = 0; arm < 2; ++arm) {
          MOPPE_CHECK ((pose.toe[arm] - base.toe[arm]).magnitude () <
                       .001f * u::m);
          MOPPE_CHECK ((pose.wrist[arm] - pose.shoulder[arm]).magnitude () <
                       .56f * u::m);
        }
        if (frame == 50) {
          MOPPE_CHECK (pose.loose_pack && !pose.wearing_pack);
          MOPPE_CHECK (
            (hand_grip (pose, 0) - pose.loose_pack->centre).magnitude () <
            .35f * u::m);
        }
      }
      w.position = hut.world (sauna_layout::stance);
      room.dip = 1.1f * u::s;
      const auto action = sauna_performance (hut, room, w, period);
      MOPPE_CHECK (action && action->handling ());
      const auto pose = pose_sauna_performance (w, room.dip, *action);
      MOPPE_CHECK (pose.loose_pack && !pose.wearing_pack);
      MOPPE_CHECK ((pose.loose_pack->centre - on_peg).magnitude () <
                   .001f * u::m);
    }
  }
}

MOPPE_TEST (sauna_guest_uses_the_same_peg_across_the_seam) {
  const SaunaSite hut { .at = position (Vec3 (499, 2, -499)),
                        .forward = unit_direction (Vec3 (1, 0, 0)) };
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  SaunaRoom room;
  WalkerPose w;
  w.position = hut.world (SaunaPack::stance (0));
  w.position += position (Vec3 (-1000, 0, 1000)).delta_from_zero ();
  w.heading = unit_direction (Vec3 (0, 0, -1));
  MOPPE_CHECK (room.pack.hang (0));
  const auto hang = SaunaMotion::capture (room, link_time (1));
  SaunaRoom local, visitor;
  MOPPE_CHECK (!hang.sample (link_time (.9), visitor));
  MOPPE_CHECK (hang.sample (link_time (1.3), visitor));
  MOPPE_CHECK (visitor.pack.moving ());
  visitor = {};
  MOPPE_CHECK (hang.sample (link_time (4), visitor));
  MOPPE_CHECK (visitor.pack.hanging () && visitor.pack.peg == 0);
  const auto action = sauna_performance (hut, visitor, w, period);
  MOPPE_CHECK (action && !action->handling ());
  SaunaCast cast;
  cast.offer (7, *action, local, {});
  MOPPE_CHECK (cast.performing (7) && cast.free_peg () == 1);
  MOPPE_CHECK (cast.scene (local).peg_taken (0));
  MOPPE_CHECK (!cast.scene (local).pouring ());
  // Crossing the threshold without a release must not strand a pack.
  w.position = hut.world (displacement ({}, {}, 3.f * u::m));
  SaunaCast next;
  if (const auto away = sauna_performance (hut, visitor, w, period))
    next.offer (7, *away, local, cast);
  MOPPE_CHECK (!next.peg_taken (0));

  room.pack.advance (SaunaPack::duration);
  MOPPE_CHECK (room.pack.take ());
  room.pack.advance (.51f * u::s);
  const auto take = SaunaMotion::capture (room, link_time (9));
  visitor = {};
  MOPPE_CHECK (take.sample (link_time (9), visitor));
  MOPPE_CHECK (visitor.pack.returning);
  MOPPE_CHECK (abs (visitor.pack.age - room.pack.age) < .001f * u::s);
  visitor = {};
  MOPPE_CHECK (!take.sample (link_time (11), visitor));
}
