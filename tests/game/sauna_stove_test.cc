#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_stove.hh>
#include <moppe/shared/avatar.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (stove_gestures_propose_exactly_one_action_at_contact) {
  Sauna heat;
  StoveGesture g;
  MOPPE_CHECK (!g.start (heat, SaunaAction::pour));
  for (auto action :
       { SaunaAction::light, SaunaAction::feed, SaunaAction::toggle_draft }) {
    MOPPE_CHECK (g.start (heat, action));
    MOPPE_CHECK (!g.start (heat, SaunaAction::feed));
    MOPPE_CHECK (!g.step (g.contact () - .001f * u::s));
    MOPPE_CHECK (g.step (.002f * u::s) == action);
    MOPPE_CHECK (!g.step (4.f * u::s));
    MOPPE_CHECK (!g.active ());
    MOPPE_CHECK (stove_motion (g).hatch == radians_t {});
    MOPPE_CHECK (g.start (heat, action));
    MOPPE_CHECK (g.step (4.f * u::s) == action);
    MOPPE_CHECK (!g.step (4.f * u::s));
  }
  MOPPE_CHECK (heat.splits == 2 && !heat.burning ());
}

MOPPE_TEST (firebox_opens_before_a_split_moves_and_closes_after) {
  StoveGesture g;
  MOPPE_CHECK (g.start (Sauna {}, SaunaAction::feed));
  MOPPE_CHECK (!stove_motion (g).split);
  MOPPE_CHECK (!g.step (1.22f * u::s));
  auto carrying = stove_motion (g);
  MOPPE_CHECK (carrying.split && carrying.hatch > 70.f * u::deg);
  MOPPE_CHECK (g.step (.85f * u::s) == SaunaAction::feed);
  auto loaded = stove_motion (g);
  MOPPE_CHECK (!loaded.split && loaded.hatch == carrying.hatch);
  MOPPE_CHECK (!g.step (1.f * u::s));
  MOPPE_CHECK (stove_motion (g).hatch == radians_t {});
}

MOPPE_TEST (stove_actions_keep_contact_without_sinking_through_the_floor) {
  namespace at = sauna_layout;
  SaunaPerformance a { .feet = at::hearth_stance,
                       .lake = unit_direction (Vec3 (0, 0, 1)),
                       .dip = {},
                       .water = {} };
  WalkerPose w;
  w.body.active = true;
  w.body.depth = .72f * blend_weight[one];
  w.body.breath = .61f * blend_weight[one];
  w.position = position (displacement_value (a.feet));
  w.heading = direction_of (at::hearth_aim - a.feet);
  for (auto choice :
       { SaunaAction::light, SaunaAction::feed, SaunaAction::toggle_draft }) {
    a.stove = {};
    MOPPE_CHECK (a.stove.start (Sauna {}, choice));
    for (auto t = .42f * u::s; t <= a.stove.duration () - .42f * u::s;
         t += .04f * u::s) {
      a.stove.age = t;
      const auto pose = pose_sauna_performance (w, t, a);
      MOPPE_CHECK (pose.body.active && pose.body.breath == w.body.breath);
      const auto base = pose_on_ground (w, t, false, nullptr);
      const auto palm =
        position (displacement_value (stove_motion (a.stove).grip));
      MOPPE_CHECK ((hand_grip (pose, 0) - palm).magnitude () < .001f * u::m);
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK ((pose.toe[i] - base.toe[i]).magnitude () < .001f * u::m);
        MOPPE_CHECK (y_of (pose.knee[i]) > .12f * u::m);
      }
    }
  }
}
