#include <atelier/flight/radio.hh>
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
    enum class Action { tick, move, jump, swim, posed, packet };

    struct Decision {
      Action action;
      Radio::Packet bytes;
      Decision (Action kind) : action (kind) {}
      Decision (Radio::Packet packet)
          : action (Action::packet), bytes (std::move (packet)) {}
      bool operator== (const Decision&) const = default;
    };

    using Rule = nxtrt::bthread<Decision>;
    using Point = nxtrt::sync_spec<Decision>;

    bool is_tick (const Decision& e) {
      return e == Action::tick;
    }

    bool motion (const Decision& e) {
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
    bool pending_jump = false, companion = false, second = false;
    bool shared_clock;
    meters_t follow {};
    std::unique_ptr<Radio> radio;

    nxtrt::bell ready;
    Reactor reactor;
    nxtrt::deck deck;
    nxtrt::root_task<void> root;

    Run (mov::WalkingGround field,
         plan_position_t at,
         const View& view,
         std::optional<Peer> peer)
        : ground (std::move (field)), sea (view.sea), start (view.time),
          yaw (view.yaw), shared_clock (peer && peer->shared_clock),
          radio (peer ? std::make_unique<Radio> (*peer) : nullptr),
          deck (&reactor), root (deck, [this] { return play (); }) {
      const auto height = std::max (ground.height (at), sea - 1.28f * u::m);
      second = peer && peer->second;
      follow = height;
      player.spawn (at_height (at, height), ahead (yaw));
      poses[0] = game::walker_pose (player, pitch);
      introduce ();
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

    nxtrt::task<Decision> input () {
      co_await ready;
      ready.reset ();
      co_return Action::tick;
    }

    // Two hosts starting together can publish their initial stance at
    // tick zero. No speculative pose or extra physics step on frame one.
    bool arriving () const {
      return shared_clock && !counts.ticks && !companion;
    }

    void introduce () {
      if (arriving () && radio->send (0, poses[0]))
        ++counts.sent;
    }

    void play_back () {
      const auto other = radio->other (counts.ticks);
      companion = other.has_value ();
      if (other)
        poses[1] = *other;
    }

    Rule clock () {
      for (;;) {
        // An early datagram waits here, with its receive range. Never
        // change a visible companion between two simulation decisions.
        co_yield Point { .halt =
                           [this] (const Decision& e) {
                             return e.action == Action::packet && !arriving ();
                           },
                         .exec = input () };
        co_yield Point { .wait = [] (const Decision& e) {
          return e == Action::posed;
        } };
      }
    }

    nxtrt::task<Decision> listen () {
      co_return co_await radio->receive ();
    }

    Rule collect () {
      for (;;) {
        const auto packet = co_yield Point { .exec = listen () };
        if (radio->accept (packet.bytes, counts.ticks)) {
          ++counts.received;
          if (arriving ())
            play_back ();
        } else
          ++counts.rejected;
      }
    }

    Rule exchange () {
      for (;;) {
        co_yield Point { .wait = [] (const Decision& e) {
          return e == Action::posed;
        } };
        if (counts.ticks % (frequency / 30) == 0 &&
            radio->send (counts.ticks, poses[0]))
          ++counts.sent;
        play_back ();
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
          co_yield Point { .post = { Action::swim },
                           .halt = [] (const Decision& e) {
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
        // Follow changes of grade. Keep most of a jump in the picture
        // instead of moving the camera with the soles of the boots.
        const auto feet = poses[0].position;
        const auto lift =
          player.grounded () || player.swimming ()
            ? meters_t {}
            : std::clamp (y_of (feet) - ground.height (plan (feet)),
                          meters_t {},
                          .94f * u::m);
        const auto target = y_of (feet) - .61f * lift;
        follow +=
          (target - follow) * (1.f - std::exp (-seconds_value (step) * 13.f));
        follow = std::clamp (
          follow, y_of (feet) - .79f * u::m, y_of (feet) + .42f * u::m);
        ++counts.ticks;
        co_yield Action::posed;
      }
    }

    nxtrt::task<void> play () {
      nxtrt::game<Decision> game;
      if (radio) {
        game.add (collect (), 3);
        game.add (exchange ());
      }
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
      if (radio && remainder < 1.0) {
        reactor.poll (deck);
        deck.run_until_idle ();
        check ();
      }
      while (remainder >= 1.0) {
        remainder -= 1.0;
        keys = controls;
        keys.jump = std::exchange (pending_jump, false);
        if (scripted) {
          keys = demonstration (counts.ticks + (second ? 18 : 0));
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
      const auto target = at_height (plan (p), follow + 1.04f * u::m);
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

  Trail::Trail (mov::WalkingGround ground,
                plan_position_t at,
                const View& view,
                std::optional<Peer> peer)
      : m_run (std::make_unique<Run> (std::move (ground), at, view, peer)) {}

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
    return std::span (m_run->poses).first (m_run->companion ? 2 : 1);
  }

  Steps Trail::steps () const {
    auto counts = m_run->counts;
    if (m_run->radio)
      counts.held = m_run->radio->held ();
    return counts;
  }

  bool Trail::second () const {
    return m_run->second;
  }

  std::uint16_t Trail::port () const {
    return m_run->radio ? m_run->radio->port () : 0;
  }

  void Trail::join (std::uint16_t port) {
    if (!m_run->radio)
      throw std::logic_error ("Cannot join from an offline trail");
    m_run->radio->join (port);
    m_run->introduce ();
  }
}
