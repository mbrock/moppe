#include <atelier/flight/reactor.hh>
#include <atelier/flight/trail.hh>

#include <nxtrt/bell.hpp>
#include <nxtrt/game.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace moppe::flight {
  namespace {
    constexpr seconds_t step = (1.f / Trail::frequency) * u::s;
    enum class Action { tick, move, jump, swim, posed };
    using Rule = nxtrt::bthread<Action>;
    using Point = nxtrt::sync_spec<Action>;

    bool is_tick (Action e) {
      return e == Action::tick;
    }

    bool motion (Action e) {
      return e == Action::move || e == Action::jump || e == Action::swim;
    }

    direction_t ahead (heading_t heading) {
      const auto a = heading.numerical_value_in (u::rad);
      return unit_direction (Vec3 (std::sin (a), 0, std::cos (a)));
    }

    Controls demonstration (std::uint64_t tick) {
      Controls input;
      if (tick >= 36 && tick < 790)
        input.forward = 1.f * control_signal[one];
      input.run = tick >= 125 && tick < 630;
      input.jump = tick == 270;
      if (tick >= 385 && tick < 590)
        input.turn = .37f * u::rad / u::s * step;
      return input;
    }
  }

  struct Trail::Run {
    mov::WalkingGround ground;
    meters_t sea;
    seconds_t start;
    heading_t yaw;
    inclination_t pitch = -.22f * inclination[u::rad];
    game::Walker player;
    std::array<game::WalkerPose, 2> poses {};
    Steps counts;
    Controls keys;
    double remainder = 0;
    bool pending_jump = false;

    nxtrt::bell ready;
    Reactor reactor;
    nxtrt::deck deck;
    nxtrt::root_task<void> root;

    Run (mov::WalkingGround field, plan_position_t at, const View& view)
        : ground (std::move (field)), sea (view.sea), start (view.time),
          yaw (view.yaw), deck (&reactor),
          root (deck, [this] { return play (); }) {
      const auto height = std::max (ground.height (at), sea - 1.28f * u::m);
      player.spawn (at_height (at, height), ahead (yaw));
      poses[0] = game::walker_pose (player, pitch);
      root.start ();
      deck.run_until_idle ();
      check ();
    }

    ~Run () {
      if (!root.inner ().done ())
        reactor.stop (deck, root.inner ());
    }

    void check () {
      if (root.inner ().done ()) {
        root.inner ().result ();
        throw std::logic_error ("The trail stopped before its host");
      }
    }

    nxtrt::task<Action> input () {
      co_await ready;
      ready.reset ();
      co_return Action::tick;
    }

    Rule clock () {
      for (;;) {
        co_yield Point { .exec = input () };
        co_yield Point { .wait = [] (Action e) { return e == Action::posed; } };
      }
    }

    Rule jump () {
      for (;;) {
        co_yield Point { .wait = is_tick };
        if (keys.jump)
          co_yield Point { .post = { Action::jump }, .wait = motion };
      }
    }

    Rule water () {
      for (;;) {
        co_yield Point { .wait = is_tick };
        if (player.swimming ())
          co_yield Point { .post = { Action::swim }, .halt = [] (Action e) {
                            return e == Action::jump;
                          } };
      }
    }

    Rule walk () {
      for (;;) {
        co_yield Point { .wait = is_tick };
        // One and only one action spends a tick. The mover owns grace
        // periods, landing and stance. A blocked jump cannot leak into
        // the next tick as a fresh input.
        const auto choice =
          co_yield Point { .post = { Action::move }, .wait = motion };
        const auto state = player.state ();
        player.turn_by (game::yaw_between (ahead (yaw), player.heading ()));
        player.set_walk (keys.forward);
        player.set_strafe (-keys.right);
        player.set_run (keys.run);
        if (choice == Action::jump)
          player.jump ();
        if (choice == Action::swim)
          ++counts.strokes;
        const auto depth = sea - y_of (player.position ());
        player.advance (step, ground, depth, nullptr, nullptr, keys.lift);
        if (state.body.grounded && !player.grounded () &&
            y_of (player.velocity ()) > speed_t {} && !player.swimming ())
          ++counts.jumps;
        if (!state.body.grounded && player.grounded ())
          ++counts.landings;
        poses[0] = game::walker_pose (player, pitch);
        ++counts.ticks;
        co_yield Action::posed;
      }
    }

    nxtrt::task<void> play () {
      nxtrt::game<Action> game;
      game.add (clock ());
      game.add (jump (), 2);
      game.add (water (), 1);
      game.add (walk ());
      return game.run ();
    }

    void look (const Controls& c) {
      yaw += radians_value (c.turn) * heading[u::rad];
      pitch = std::clamp (pitch + radians_value (c.tilt) * inclination[u::rad],
                          -1.20f * inclination[u::rad],
                          .34f * inclination[u::rad]);
    }

    void advance (seconds_t dt, Controls controls, bool scripted) {
      if (dt < seconds_t {} || !std::isfinite (seconds_value (dt)))
        throw std::invalid_argument ("Expected a finite trail interval");
      look (controls);
      pending_jump |= controls.jump;
      remainder += static_cast<double> (seconds_value (dt)) * frequency;
      while (remainder >= 1.0) {
        remainder -= 1.0;
        keys = controls;
        keys.jump = std::exchange (pending_jump, false);
        if (scripted) {
          keys = demonstration (counts.ticks);
          look (keys);
        }
        const auto before = counts.ticks;
        ready.ring ();
        reactor.poll (deck);
        deck.run_until_idle ();
        check ();
        if (counts.ticks != before + 1)
          throw std::logic_error ("Expected one movement per tick");
      }
    }

    View camera () const {
      const auto p = poses[0].position;
      const auto target = at_height (plan (p), y_of (p) + 1.04f * u::m);
      const auto tilt = pitch.numerical_value_in (u::rad);
      const auto way = direction_value (ahead (yaw));
      constexpr meters_t arm = 4.1f * u::m;
      const auto delta =
        plan_displacement (way[0] * arm, way[2] * arm) * -std::cos (tilt);
      const auto at = plan (target) + delta;
      auto h = y_of (target) - arm * std::sin (tilt);
      // The line back to the shoulder must clear the bank too.
      for (int i = 1; i <= 5; ++i) {
        const auto t = .2f * i;
        const auto floor = ground.height (plan (target) + delta * t);
        h = std::max (
          h, y_of (target) + (floor + .53f * u::m - y_of (target)) / t);
      }
      h = std::max (h, sea + .62f * u::m);
      const auto angle = std::atan2 (meters_value (y_of (target) - h),
                                     meters_value (length (delta)));
      return { at_height (at, h),
               yaw,
               angle * inclination[u::rad],
               start + static_cast<float> (counts.ticks) * step,
               sea };
    }
  };

  Trail::Trail (mov::WalkingGround ground, plan_position_t at, const View& view)
      : m_run (std::make_unique<Run> (std::move (ground), at, view)) {}

  Trail::~Trail () = default;

  void Trail::advance (seconds_t elapsed, Controls controls) {
    m_run->advance (elapsed, controls, false);
  }

  void Trail::tour (seconds_t elapsed) {
    m_run->advance (elapsed, {}, true);
  }

  View Trail::camera () const {
    return m_run->camera ();
  }

  const mov::WalkingGround& Trail::ground () const {
    return m_run->ground;
  }

  std::span<const game::WalkerPose> Trail::walkers () const {
    return std::span (m_run->poses).first (1);
  }

  Steps Trail::steps () const {
    return m_run->counts;
  }
}
