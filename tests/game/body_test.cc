#include <moppe/game/figure.hh>
#include <moppe/game/game_session_internal.hh>
#include <moppe/game/hiker_model.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace moppe::game::body_tests {
  constexpr seconds_t dt = (1.f / 60.f) * u::s;
  constexpr auto full = 1.f * blend_weight[one];

  struct Walk {
    test::RoadFixture flat { [] (float, float) { return 80.f * u::m; },
                             320.f * u::m,
                             32,
                             50.f * u::m,
                             100.f * u::m };
    GameSession s { flat.params, flat.generated.surface () };
    GameLogicState& state = s.logic ();

    Walk () {
      s.set_mode (Doing::on_foot ());
      s.walker ().spawn (position (Vec3 (160, 80, 160)),
                         unit_direction (Vec3 (0, 0, 1)));
    }
    void advance (int count, bool run) {
      InputFrame input;
      input.drive = (run ? 1.f : 0.f) * control_signal[one];
      input.run = run;
      for (int i = 0; i < count; ++i)
        advance_game_session (
          flat.params, flat.generated.surface (), s, input, dt);
    }
  };

  MOPPE_TEST (the_walkers_breath_survives_a_sprint_and_a_change_of_seat) {
    Walk w;
    w.advance (60, false);
    const auto rest = w.state.m_body.pose ();
    MOPPE_CHECK_NEAR (
      rest.breath_phase.numerical_value_in (one), 14.f / 60.f, .008f);
    w.advance (300, true);
    const auto effort = w.state.m_body.pose ();
    MOPPE_CHECK (effort.depth > .45f * full);
    MOPPE_CHECK (effort.heart_rate > rest.heart_rate * 1.4f);
    MOPPE_CHECK (effort.tension > .18f * full);
    w.advance (100, false);
    const auto coast = w.state.m_body.pose ();
    MOPPE_CHECK (coast.heart_rate > rest.heart_rate * 1.4f);
    MOPPE_CHECK (coast.tension < effort.tension * .7f);
    w.s.set_mode (Doing::driving (Machine::caddy));
    MOPPE_CHECK (w.state.m_body.pose ().heart_phase == coast.heart_phase);
    session_detail::advance_body (w.s, dt, {}, {});
    const auto seated = w.state.m_body.pose ();
    MOPPE_CHECK (seated.heart_phase != coast.heart_phase);
    MOPPE_CHECK (abs (seated.breath - coast.breath) < .04f * full);
    MOPPE_CHECK (seated.depth > rest.depth);
  }

  MOPPE_TEST (rain_cools_the_walker_and_the_cab_shields_the_same_shirt) {
    Walk w;
    w.state.m_weather.rain = 1.f * scale_factor[one];
    const auto wait = [&] {
      for (int i = 0; i < 600; ++i)
        session_detail::advance_body (w.s, dt, {}, {});
    };
    wait ();
    const auto damp = w.state.m_fabric.saturation;
    const auto chilly = w.state.m_body.pose ();
    MOPPE_CHECK (damp > .55f * full);
    MOPPE_CHECK (chilly.sauna_need > .015f * full);
    const auto checkpoint = w.s.state ();
    w.s.set_mode (Doing::driving (Machine::caddy));
    wait ();
    MOPPE_CHECK (w.state.m_fabric.saturation < damp);
    const auto recovered = w.state.m_body.pose ();
    w.s.restore (checkpoint);
    MOPPE_CHECK (w.state.m_body.pose ().heart_phase == chilly.heart_phase);
    MOPPE_CHECK (w.state.m_fabric.saturation == damp);
    w.s.set_mode (Doing::driving (Machine::caddy));
    wait ();
    const auto replay = w.state.m_body.pose ();
    MOPPE_CHECK (replay.breath == recovered.breath);
    MOPPE_CHECK (replay.pulse == recovered.pulse);
  }

  MOPPE_TEST (the_body_braces_for_a_near_pass_but_not_a_departure) {
    Walk w;
    const auto alarm = [&] (speed_t rate, meters_t elevation, int side = 1) {
      w.state.m_body = {};
      const MachineBody car { .position = position (Vec3 (
                                160 + side, meters_value (elevation), 164)),
                              .velocity = velocity ({}, {}, rate) };
      for (int i = 0; i < 12; ++i)
        session_detail::advance_body (w.s, dt, {}, { &car, 1 });
      return w.state.m_body.pose ().tension;
    };
    constexpr auto pass = 15.f * u::m / u::s;
    MOPPE_CHECK (alarm (-pass, 80.f * u::m) > .54f * full);
    MOPPE_CHECK (w.state.m_body.pose ().posture.head_turn > .06f * u::rad);
    MOPPE_CHECK (alarm (-pass, 80.f * u::m, -1) > .54f * full);
    MOPPE_CHECK (w.state.m_body.pose ().posture.head_turn < -.06f * u::rad);
    MOPPE_CHECK (alarm (pass, 80.f * u::m) < .01f * full);
    MOPPE_CHECK (w.state.m_body.pose ().posture.attention == radians_t {});
    MOPPE_CHECK (alarm (-pass, 88.f * u::m) < .01f * full);
    MOPPE_CHECK (alarm ({}, 80.f * u::m) < .01f * full);
  }

  namespace model = hiker_model;
  using Points = std::vector<Vec3>;
  meters_t
  moved (const model_mesh::Mesh& part, const Points& a, const Points& b) {
    meters_t most {};
    for (auto i = part.first_vertex; i < part.first_vertex + part.vertex_count;
         ++i)
      most = std::max (most, length (a[i] - b[i]) * u::m);
    return most;
  }

  MOPPE_TEST (the_rib_cage_expands_beneath_the_straps_without_moving_boots) {
    WalkerPose w;
    w.body.active = true;
    w.body.depth = .75f * full;
    const auto out = pose_avatar (w, 0.f * u::s);
    w.body.breath = w.body.depth;
    w.body.inhale = full;
    const auto in = pose_avatar (w, 0.f * u::s);
    for (int i = 0; i < 2; ++i)
      MOPPE_CHECK (out.ankle[i] == in.ankle[i]);
    MOPPE_CHECK (y_of (in.shoulder[0]) > y_of (out.shoulder[0]));
    // Freeze the skeleton to isolate the skin from the shoulder lift.
    auto fixed = out;
    fixed.body = w.body;
    Points a, b, n;
    figure::skin (out, a, n);
    figure::skin (fixed, b, n);
    MOPPE_CHECK (moved (model::boots, a, b) == meters_t {});
    MOPPE_CHECK (moved (model::pack, a, b) == meters_t {});
    MOPPE_CHECK (moved (model::clothes, a, b) > .010f * u::m);
    MOPPE_CHECK (moved (model::clothes, a, b) < .030f * u::m);
    MOPPE_CHECK (moved (model::harness, a, b) > .006f * u::m);
    for (const auto& normal : n)
      MOPPE_CHECK (std::isfinite (length (normal)));
    fixed = out;
    fixed.body.pulse = full;
    figure::skin (fixed, b, n);
    MOPPE_CHECK (moved (model::clothes, a, b) > .00010f * u::m);
    MOPPE_CHECK (moved (model::clothes, a, b) < .001f * u::m);
  }

  MOPPE_TEST (relief_reaches_the_lips_and_cheeks_without_moving_the_eyes) {
    auto k = pose_avatar (WalkerPose {}, 0.f * u::s);
    k.body.active = true;
    Points a, b, n;
    figure::skin (k, a, n);
    k.body.ease = full;
    figure::skin (k, b, n);
    MOPPE_CHECK (moved (model::jaw, a, b) > .002f * u::m);
    MOPPE_CHECK (moved (model::face, a, b) > .0007f * u::m);
    MOPPE_CHECK (moved (model::beard, a, b) > .0008f * u::m);
    MOPPE_CHECK (moved (model::eyes, a, b) == meters_t {});
    MOPPE_CHECK (moved (model::cap, a, b) == meters_t {});
  }
}
