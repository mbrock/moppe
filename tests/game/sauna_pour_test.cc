#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_room.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/avatar.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (sauna_ladle_starts_and_ends_on_the_bucket) {
  namespace at = sauna_layout;
  for (auto t : { seconds_t {}, SaunaRoom::stroke }) {
    const auto spoon = sauna_ladle (t, .5f * proportion[one]);
    const auto grip = displacement (spoon.grip.transform_point (Vec3 ()));
    const auto bowl =
      displacement (spoon.grip.transform_point (displacement_value (at::bowl)));
    MOPPE_CHECK (spoon.fill == proportion_t {});
    MOPPE_CHECK ((grip - at::dipper).magnitude () < .0001f * u::m);
    MOPPE_CHECK (abs (x_of (bowl - at::bucket)) < .0001f * u::m);
    MOPPE_CHECK (abs (z_of (bowl - at::bucket)) < .0001f * u::m);
  }
  const auto full = sauna_ladle (.89f * u::s, 1.f * proportion[one]);
  MOPPE_CHECK (full.fill == 1.f * proportion[one]);
  const auto thrown = sauna_ladle (SaunaRoom::contact, .5f * proportion[one]);
  MOPPE_CHECK (thrown.fill == proportion_t {});
}

MOPPE_TEST (sauna_throw_follows_the_handle_with_planted_boots) {
  namespace at = sauna_layout;
  // A quarter-turn of the hut and a small miss on the walking approach.
  const SaunaSite site { .forward = unit_direction (Vec3 (1, 0, 0)) };
  SaunaPerformance a {
    .feet = at::stance + displacement (.04f * u::m, 0 * u::m, -.03f * u::m),
    .lake = site.forward,
    .dip = {},
    .water = {}
  };
  WalkerPose w;
  w.body.active = true;
  w.body.depth = .72f * blend_weight[one];
  w.body.breath = .61f * blend_weight[one];
  w.position = site.world (a.feet);
  w.heading = direction_of (
    quantity_cast<isq::displacement> (site.world (at::aim) - w.position));
  for (auto fill : { .10f, 1.f }) {
    a.water = fill * proportion[one];
    for (int tick = 38; tick <= 231; tick += 4) {
      a.dip = (.01f * tick) * u::s;
      const auto pose = pose_sauna_performance (w, a.dip, a);
      MOPPE_CHECK (pose.body.active && pose.body.breath == w.body.breath);
      const auto base = pose_on_ground (w, a.dip, false, nullptr);
      const auto rigid = sauna_ladle (a.dip, a.water);
      const auto grip =
        site.world (displacement (rigid.grip.transform_point (Vec3 ())));
      MOPPE_CHECK ((hand_grip (pose, 1) - grip).magnitude () < .001f * u::m);
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK ((pose.toe[i] - base.toe[i]).magnitude () < .001f * u::m);
        MOPPE_CHECK (y_of (pose.knee[i]) > .12f * u::m);
      }
    }
  }
}

MOPPE_TEST (sauna_stream_lands_on_the_stones_at_contact) {
  const SaunaSite site { .forward = unit_direction (Vec3 (0, 0, 1)) };
  SaunaRoom room;
  render::DrawList dl;
  const FrameView frame {};
  room.dip = .8f * u::s;
  draw_sauna_water (dl, site, room, frame);
  MOPPE_CHECK (dl.empty ());
  room.dip = SaunaRoom::contact;
  draw_sauna_water (dl, site, room, frame);
  MOPPE_CHECK (!dl.empty () && dl.runs ().size () == 1);
  auto miss = 10.f * u::m;
  for (const auto& v : dl.vertices ()) {
    const auto point = displacement (Vec3 (v.px, v.py, v.pz));
    const auto d = (point - sauna_layout::water_strike).magnitude ();
    MOPPE_CHECK (d < 1.f * u::m);
    miss = std::min (miss, d);
  }
  MOPPE_CHECK (miss < .01f * u::m);
  room.dip = 2.f * u::s;
  render::DrawList dry;
  draw_sauna_water (dry, site, room, frame);
  MOPPE_CHECK (dry.empty ());
}
