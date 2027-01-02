#include <moppe/mov/box3d_vec.hh>
#include <moppe/runtime/decision.hh>
#include <moppe/shared/walker.hh>

#include <algorithm>
#include <cmath>

namespace moppe {
  namespace game {
    namespace {
      // Travel and the delayed turn of the torso both stay in the
      // horizontal plane, even when mounting from a steep slope.
      direction_t walking_heading (const Vec3& axis) {
        const auto level = Vec3 (axis[0], 0.f, axis[2]);
        return unit_direction (length2 (level) < .01f ? Vec3 (0, 0, 1)
                                                      : normalized (level));
      }

      namespace stride {
        // The shorter of two strides wins. Above the trot, extend the second
        // one until the legs run out of reach, then raise cadence instead.
        constexpr speed_t trot_speed = 2.6f * u::m / u::s;
        constexpr meters_t shuffle_base = .15f * u::m;
        constexpr seconds_t shuffle_period = 1.05f * u::s;
        constexpr meters_t walk_base = 1.12f * u::m;
        constexpr seconds_t walk_period = .23f * u::s;
        constexpr seconds_t run_extension = .27f * u::s;
        constexpr meters_t max_length = 3.10f * u::m;
        constexpr magnitude_t half_hill_rise_squared = .09f * one;
        constexpr seconds_t min_period = .385f * u::s;
        constexpr proportion_t side_share = .78f * proportion[one];
        constexpr proportion_t forward_bonus = .22f * proportion[one];
        constexpr proportion_t hill_loss = .45f * proportion[one];
        constexpr radians_t pivot_cycle = 1.6f * u::rad;
        constexpr auto turn_extension = .8f * u::rad * u::s / u::m;
        constexpr radians_t max_turn_cycle = 2.65f * u::rad;

        // Filter the visible stride separately from distance travelled.
        constexpr per_second_t speed_response = 23.0f / u::s;
        constexpr seconds_t push_duration = .08f * u::s;
        constexpr per_second_t push_decay = 32.f / u::s;
        constexpr seconds_t tuck_duration = .16f * u::s;
        constexpr per_second_t strike_response = 10.f / u::s;
      }

      constexpr scale_factor_t ice_pace = 1.05f * scale_factor[one];

      namespace skate {
        // Blade friction along the runner is tiny. Across it, the edge
        // can carry a little over one g before the skater skids outward.
        constexpr auto acceleration = u::m / pow<2> (u::s);
        constexpr metres_per_second_squared_t friction = .17f * acceleration;
        constexpr auto drag = .0095f / u::m;
        constexpr metres_per_second_squared_t bite = 10.4f * acceleration;
        constexpr metres_per_second_squared_t carve_loss = .86f * acceleration;
        constexpr metres_per_second_squared_t stop = 9.6f * acceleration;
        constexpr metres_per_second_squared_t power = 3.8f * acceleration;
        constexpr metres_per_second_squared_t sprint = 5.6f * acceleration;
        constexpr speed_t cruise = 8.6f * u::m / u::s;
        constexpr speed_t race = 13.5f * u::m / u::s;
        constexpr speed_t steer_floor = 3.8f * u::m / u::s;
        constexpr auto edge_response = 9.f / u::s;
        constexpr auto stride_response = 12.f / u::s;
        constexpr auto low_cadence = .76f / u::s;
        constexpr auto high_cadence = 1.24f / u::s;

        // Cross the flats before loading the other edge. A quick
        // correction costs less speed than holding a deep carve.
        radians_t carve (control_signal_t& edge,
                         radians_t demand,
                         radians_t limit,
                         per_second_t response,
                         seconds_t dt) {
          constexpr per_second_t transfer = 13.f / u::s;
          constexpr control_signal_t full = 1.f * control_signal[one];
          const auto target = std::clamp (
            quantity_cast<control_signal> (
              demand * (1.f - std::exp (-scalar_value (response * dt))) /
              limit),
            -full,
            full);
          const auto step = quantity_cast<control_signal> (transfer * dt);
          edge += std::clamp (target - edge, -step, step);
          return limit * edge.numerical_value_in (one);
        }

        speed_t pace (const velocity_t& v) {
          return libm::hypot (x_of (v), z_of (v));
        }

        direction_t travel (const velocity_t& v, direction_t fallback) {
          if (pace (v) < .10f * u::m / u::s)
            return fallback;
          const Vec3& a = velocity_value (v);
          return unit_direction (normalized (Vec3 (a[0], 0.f, a[2])));
        }
      }

      namespace ski {
        constexpr proportion_t cover = .38f * proportion[one];
        constexpr proportion_t bare = .16f * proportion[one];
        constexpr seconds_t gap = .58f * u::s;
        constexpr meters_t slush = .08f * u::m;
      }

      namespace swim {
        // Enter deeper than we leave so a wave cannot toggle the gait.
        constexpr meters_t enter_depth = 1.38f * u::m;
        constexpr meters_t waterline = 1.28f * u::m;
        constexpr meters_t leave_depth = 1.16f * u::m;
        constexpr speed_t speed = 1.85f * u::m / u::s;
        constexpr meters_t current_depth = 0.15f * u::m;
        constexpr meters_t current_span = 1.0f * u::m;
        constexpr proportion_t wade_drift = 0.6f * proportion[one];
        constexpr control_signal_t dive_input = -0.1f * control_signal[one];
        constexpr meters_t surface_margin = 0.08f * u::m;
        constexpr per_second_t surface_response = 7.0f / u::s;
        constexpr speed_t max_lift = 2.0f * u::m / u::s;
        constexpr speed_t dive_speed = 1.4f * u::m / u::s;
        constexpr metres_per_second_squared_t stroke_acceleration =
          5.0f * u::m / pow<2> (u::s);
        constexpr per_second_t tread_rate = 0.46f / u::s;
      }

      namespace pivot {
        // Turn the view immediately. The feet follow at a bounded rate,
        // with a separate start and stop angle when standing still.
        constexpr control_signal_t dead_zone = 0.01f * control_signal[one];
        constexpr radians_per_second_t view_rate = 2.4f * u::rad / u::s;
        constexpr radians_t max_lag = 1.1f * PI * u::rad;
        constexpr speed_t moving_speed = 0.5f * u::m / u::s;
        constexpr proportion_t moving_input = 0.05f * proportion[one];
        constexpr radians_per_second_t run_rate = 4.5f * u::rad / u::s;
        constexpr radians_per_second_t walk_rate = 6.0f * u::rad / u::s;
        constexpr per_second_t follow = 9.0f / u::s;
        constexpr radians_t start = 1.25f * u::rad;
        constexpr per_second_t gain = 4.0f / u::s;
        constexpr radians_per_second_t min_rate = 1.4f * u::rad / u::s;
        constexpr radians_per_second_t max_rate = 3.4f * u::rad / u::s;
        constexpr radians_t stop = 0.03f * u::rad;
        constexpr per_second_t body_response = 16.0f / u::s;
        constexpr radians_per_second_t glance_rate = 8.5f * u::rad / u::s;
        constexpr radians_t max_glance = 2.1f * u::rad;
        constexpr per_second_t glance_response = 19.0f / u::s;
      }

      namespace pack {
        constexpr speed_t idle_speed = .08f * u::m / u::s;
        constexpr radians_per_second_t idle_turn = .3f * u::rad / u::s;
        constexpr seconds_t period = 24.7f * u::s;
        constexpr seconds_t tighten_at = 6.28f * u::s;
        constexpr seconds_t hold = .14f * u::s;
        constexpr per_second_t reach = 1.f / u::s;
        constexpr per_second_t lower = .905f / u::s;
        constexpr per_second_t interrupt = 3.f / u::s;
      }

      namespace foot_view {
        // Knee compression peaks at peak_time. Running adds to the walk bob.
        constexpr meters_t max_dip = 0.32f * u::m;
        constexpr seconds_t dip_per_speed = 0.026f * u::s;
        constexpr seconds_t peak_time = 0.11f * u::s;
        constexpr magnitude_t cutoff = 8.0f * one;
        constexpr meters_t swim_forward = 0.45f * u::m;
        constexpr meters_t swim_height = 1.46f * u::m;
        constexpr meters_t walk_bob = 0.013f * u::m;
        constexpr meters_t run_bob = 0.017f * u::m;
        constexpr meters_t walk_sway = 0.007f * u::m;
        constexpr meters_t run_sway = 0.010f * u::m;
      }
    }

    speed_t wading_speed (meters_t depth) {
      // Through the ankles, the shins, the knees, the waist, and the chest.
      constexpr int stages = 5;
      constexpr meters_t depths[stages] = {
        0.1f * u::m, 0.3f * u::m, 0.5f * u::m, 1.0f * u::m, 1.5f * u::m
      };
      constexpr speed_t speeds[stages] = { Walker::run_speed,
                                           2.2f * u::m / u::s,
                                           Walker::wade_speed,
                                           1.0f * u::m / u::s,
                                           0.7f * u::m / u::s };
      if (depth <= depths[0])
        return speeds[0];
      for (int k = 1; k < stages; ++k)
        if (depth < depths[k])
          return std::lerp (
                   speed_value (speeds[k - 1]),
                   speed_value (speeds[k]),
                   ((depth - depths[k - 1]) / (depths[k] - depths[k - 1]))
                     .numerical_value_in (one)) *
                 u::m / u::s;
      return speeds[stages - 1];
    }

    GaitTiming gait_timing (speed_t speed,
                            radians_per_second_t turn,
                            const direction_t& facing,
                            const velocity_t& velocity,
                            const direction_t& ground_normal) {
      const Vec3& v = velocity_value (velocity);
      const Vec3 level (v[0], 0.0f, v[2]);
      const direction_t travel =
        length2 (level) > 1e-6f ? unit_direction (normalized (level)) : facing;
      const proportion_t drive =
        std::clamp (dot (direction_value (travel), direction_value (facing)),
                    0.0f,
                    1.0f) *
        proportion[one];
      const speed_t running = std::max (speed_t {}, speed - stride::trot_speed);
      // At walking-stick speeds shorten the stride itself rather than
      // scaling a long travel arc after measuring the phase. Otherwise
      // the standing foot is dragged forward under the walker.
      // At a sprint take quicker steps once the legs reach their
      // comfortable span, especially while shuffling sideways.
      const meters_t length =
        std::min ({ stride::shuffle_base + stride::shuffle_period * speed,
                    stride::walk_base + stride::walk_period * speed +
                      stride::run_extension * running,
                    stride::max_length });
      // The component of the grade in the direction of travel matters:
      // crossing a hillside need not shorten the stride like climbing it.
      const magnitude_t rise =
        -dot (direction_value (travel), direction_value (ground_normal)) * one;
      const magnitude_t incline =
        rise / sqrt (stride::half_hill_rise_squared + rise * rise);
      const blend_weight_t hill =
        scalar_value (incline * incline) * blend_weight[one];
      const proportion_t reach =
        stride::side_share +
        quantity_cast<proportion> (stride::forward_bonus * drive);
      const proportion_t climb_loss =
        quantity_cast<proportion> (stride::hill_loss * hill);
      const meters_t distance = std::max (
        stride::min_period * speed,
        meters_t (length * reach * (1.f * proportion[one] - climb_loss)));
      // Turning in place, each step covers about 45 degrees. Phase
      // transfers to distance as soon as the feet are under way.
      const radians_t turn_cycle =
        std::min (stride::pivot_cycle + speed * stride::turn_extension,
                  stride::max_turn_cycle);
      return { travel,
               distance,
               std::max (speed / distance, abs (turn) / turn_cycle),
               incline,
               hill };
    }

    proportion_t pack_adjustment (seconds_t idle) {
      // The end of the reach tightens the strap. Pause there, then
      // let the arm take a little longer on the way down.
      const auto t = fmod (idle, pack::period) - pack::tighten_at;
      const auto away = std::max (seconds_t {}, abs (t) - .5f * pack::hold);
      const auto rate = t < seconds_t {} ? pack::reach : pack::lower;
      return std::clamp (1.f - scalar_value (away * rate), 0.f, 1.f) *
             proportion[one];
    }

    // Each turn uses the current contact, including on the very first
    // step into water. The checkpoint holds the swimming and snow history.
    // These rules remember no outcome from the preceding turn.
    struct Walker::Locomotion {
      // Waves, slopes and stick travel vary continuously. For the
      // election two readings differ only when they cross a threshold.
      // Keep entry, exit and resurfacing independent of one another.
      struct WaterLevel {
        bool dry, wets_skis, below_exit, below_entry, holds_dive;

        explicit WaterLevel (meters_t depth)
            : dry (depth <= meters_t {}), wets_skis (depth > ski::slush),
              below_exit (depth < swim::leave_depth),
              below_entry (depth < swim::enter_depth),
              holds_dive (depth > swim::waterline + swim::surface_margin) {}

        bool operator== (const WaterLevel&) const = default;
      };

      struct Contact {
        Swim swim;
        Runners::Kind gear;
        bool jump, tethered, grounded, ice;
        bool bare_too_long;
        WaterLevel water;
        bool dive;
        bool operator== (const Contact&) const = default;
      };

      struct Move {
        Swim swim = Swim::none;
        Runners::Kind gear = Runners::boots;
        bool jump = false;
        bool operator== (const Move&) const = default;
      };

      using Step = runtime::Decision<Contact, Move>;

      static Step::Rule stride (bool jump) {
        for (;;) {
          const auto c = std::get<Contact> (co_yield Step::begin ());
          if (jump && !c.jump)
            continue;
          // Leaving the ice can take the blades off on the very step
          // of a jump. The same push in boots is still eligible.
          auto bid = Step::offer ({ .gear = c.gear, .jump = jump });
          if (c.gear != Runners::boots)
            bid.post.push_back (Move { .jump = jump });
          co_yield std::move (bid);
        }
      }

      static Step::Rule runners () {
        for (;;) {
          const auto c = std::get<Contact> (co_yield Step::begin ());
          if (c.gear == Runners::boots)
            continue;
          const bool unsuitable =
            (c.gear == Runners::skates && !c.ice) ||
            (c.gear == Runners::board && (c.ice || !c.water.dry)) ||
            (c.gear == Runners::skis &&
             (c.ice || c.water.wets_skis || c.bare_too_long));
          if (c.tethered || (c.grounded && unsuitable))
            co_yield Step::veto (
              [] (const Move& m) { return m.gear != Runners::boots; });
        }
      }

      static Step::Rule water () {
        for (;;) {
          const auto c = std::get<Contact> (co_yield Step::begin ());
          // Enter deeper than we leave. A passing trough is not a shore.
          if (c.swim == Swim::none
                ? c.water.below_entry
                : c.water.dry || (c.grounded && c.water.below_exit))
            continue;
          const bool dive =
            c.dive || (c.swim == Swim::submerged && c.water.holds_dive);
          auto stroke =
            Step::veto ([] (const Move& m) { return m.swim == Swim::none; });
          stroke.post.push_back (
            Move { dive ? Swim::submerged : Swim::surface });
          co_yield std::move (stroke);
        }
      }

      static Step::Game rules () {
        Step::Game game;
        game.add (stride (true), 1);
        game.add (stride (false));
        game.add (runners ());
        game.add (water ());
        return game;
      }

      runtime::CachedDecision<Contact, Move> step { rules () };
    };

    Walker::~Walker () = default;
    Walker::Walker (Walker&&) noexcept = default;
    Walker& Walker::operator= (Walker&&) noexcept = default;

    Walker::Walker ()
        : m_heading (unit_direction (Vec3 (0, 0, 1))), m_turn {}, m_walk {},
          m_strafe {}, m_run (false), m_jump_request (false), m_phase {},
          m_stride_speed (0 * u::m / u::s),
          m_facing (unit_direction (Vec3 (0, 0, 1))) {}

    Walker::State Walker::state () const {
      return { m_body.state (), m_heading,  m_turn,           m_walk,
               m_strafe,        m_run,      m_jump_request,   m_phase,
               m_stride_speed,  m_facing,   m_turn_speed,     m_turning,
               m_lag,           m_glance,   m_swim,           m_cloth_pitch,
               m_cloth_sway,    m_idle,     m_adjusting_pack, m_tension,
               m_runners,       m_crouching };
    }

    void Walker::restore (const State& state) {
      m_body.restore (state.body);
      m_heading = state.heading;
      m_turn = state.turn;
      m_walk = state.walk;
      m_strafe = state.strafe;
      m_run = state.run;
      m_jump_request = state.jump_request;
      m_phase = state.stride_phase;
      m_stride_speed = state.stride_speed;
      m_facing = state.facing;
      m_turn_speed = state.turn_speed;
      m_turning = state.turning;
      m_lag = state.lag;
      m_glance = state.glance;
      m_swim = state.swim;
      m_cloth_pitch = state.cloth_pitch;
      m_cloth_sway = state.cloth_sway;
      m_idle = state.idle;
      m_adjusting_pack = state.adjusting_pack;
      m_tension = state.tension;
      m_runners = state.runners;
      m_crouching = state.crouching;
    }

    bool Walker::can_skate (const mov::WalkingGround& ground) const {
      if (!ground.ice || !grounded ())
        return false;
      const auto ice = ground.ice (position ());
      return ice && abs (y_of (position ()) - *ice) < .085f * u::m;
    }

    void Walker::equip_runners (Runners::Kind kind) {
      m_runners = { .kind = kind };
      m_phase = {};
      m_idle = {};
      m_adjusting_pack = {};
    }

    bool Walker::put_on_board () {
      if (swimming ())
        return false;
      equip_runners (Runners::board);
      return true;
    }

    bool Walker::put_on_skates (const mov::WalkingGround& ground) {
      if (!can_skate (ground))
        return false;
      equip_runners (Runners::skates);
      return true;
    }

    bool Walker::can_ski (const mov::WalkingGround& ground,
                          proportion_t snow) const {
      return grounded () && snow >= ski::cover &&
             (!ground.ice || !ground.ice (position ()));
    }

    bool Walker::put_on_skis (const mov::WalkingGround& ground,
                              proportion_t snow) {
      if (!can_ski (ground, snow))
        return false;
      equip_runners (Runners::skis);
      return true;
    }

    control_signal_t skate_edge (speed_t speed, radians_per_second_t turn) {
      // Bank with lateral acceleration. Derive this identically for the
      // local skater and a remote interpolated pose.
      return std::clamp (scalar_value (speed * turn / (skate::bite * u::rad)),
                         -1.f,
                         1.f) *
             control_signal[one];
    }

    velocity_t Walker::skate_velocity (seconds_t dt) {
      const auto v = velocity ();
      const speed_t speed = skate::pace (v);
      if (!grounded ())
        return {}; // No blade purchase. The mover keeps the launch velocity.
      const radians_per_second_t limit =
        (skate::bite / std::max (speed, skate::steer_floor)) * u::rad;
      // The steering stick carves even while gliding without a push.
      turn_by (m_strafe.numerical_value_in (one) * .90f * limit * dt);
      const auto travel = skate::travel (v, m_heading);
      const auto demand = yaw_between (travel, m_heading);
      const radians_t bent = skate::carve (
        m_runners.edge, demand, limit * dt, skate::edge_response, dt);
      const auto next = unit_direction (yawed (direction_value (travel), bent));
      const auto gas = std::clamp (m_walk.numerical_value_in (one), 0.f, 1.f);
      const auto brake =
        std::clamp (-m_walk.numerical_value_in (one), 0.f, 1.f);
      const auto follow =
        1.f - std::exp (-scalar_value (skate::stride_response * dt));
      // Finish the turn on the edge already under load. Latch it as
      // the blades rotate together, even if the player countersteers
      // or turns the camera to look back during the skid.
      if (brake > 0.f && m_runners.brake < .02f * proportion[one]) {
        const auto turn = m_turn_speed;
        m_runners.stop_left = abs (turn) > .12f * u::rad / u::s
                                ? turn < radians_per_second_t {}
                                : demand < radians_t {};
      }
      m_runners.brake += (brake * proportion[one] - m_runners.brake) * follow;
      m_runners.push += (gas * proportion[one] - m_runners.push) * follow;

      // Two pulses per stride, strongest as the leg extends outwards.
      // Let the glide run out naturally after releasing the fast stride.
      const auto pressure =
        1.f +
        .38f * std::cos (2.f * PI2 * (m_phase.numerical_value_in (one) - .38f));
      // Raise the push speed and effort together. Never multiply carried
      // momentum on each tick, including while coasting or braking.
      const auto boost = ice_pace.numerical_value_in (one);
      const auto fraction =
        speed / ((m_run ? skate::race : skate::cruise) * boost);
      const auto thrust =
        (m_run ? skate::sprint : skate::power) *
        (gas * pressure * boost *
         std::max (0.f, 1.f - scalar_value (fraction * fraction)));
      const auto edge = m_runners.edge.numerical_value_in (one);
      const auto resistance =
        skate::friction + speed * speed * skate::drag +
        skate::carve_loss * edge * edge +
        skate::stop * m_runners.brake.numerical_value_in (one);
      const auto glide =
        std::max (speed_t {}, speed + (thrust - resistance) * dt);
      return moppe::velocity (direction_value (next) * speed_value (glide));
    }

    velocity_t Walker::ski_velocity (seconds_t dt, proportion_t snow) {
      if (!grounded ())
        return {};
      const auto speed = skate::pace (velocity ());
      constexpr auto accel = u::m / pow<2> (u::s);
      constexpr metres_per_second_squared_t gravity = 9.81f * accel;
      constexpr metres_per_second_squared_t grip = 11.6f * accel;
      constexpr speed_t slow = 5.85f * u::m / u::s;
      constexpr speed_t top = 26.f * u::m / u::s;
      const auto pole_speed = (m_run ? 8.3f : 6.7f) * u::m / u::s;
      const auto pace =
        std::clamp (scalar_value (speed / pole_speed), 0.f, 1.f);
      const auto lever =
        std::clamp (m_walk.numerical_value_in (one), -1.f, 1.f);
      const auto push = std::max (lever, 0.f);
      const auto brake = std::max (-lever, 0.f);
      const auto tuck = (m_run ? 1.f : .32f * push) * (1.f - brake) *
                        std::clamp ((pace - .55f) * 2.2f, 0.f, 1.f);
      const auto response =
        1.f - std::exp (-scalar_value (skate::stride_response * dt));
      m_runners.brake += (brake * proportion[one] - m_runners.brake) * response;
      m_runners.push += (push * proportion[one] - m_runners.push) * response;
      m_runners.tuck += (tuck * proportion[one] - m_runners.tuck) *
                        (1.f - std::exp (-scalar_value (5.5f / u::s * dt)));

      // Spend the available edge grip on changing direction. The camera
      // can lead the skis but the turns get wider with speed.
      const radians_per_second_t limit = grip / std::max (slow, speed) * u::rad;
      turn_by (m_strafe.numerical_value_in (one) * .93f * limit * dt);
      const auto travel = skate::travel (velocity (), m_heading);
      const auto angle = skate::carve (m_runners.edge,
                                       yaw_between (travel, m_heading),
                                       limit * dt,
                                       7.4f / u::s,
                                       dt);
      const auto way = yawed (direction_value (travel), angle);
      const auto edge = m_runners.edge.numerical_value_in (one);

      // The mover stores horizontal velocity. Project gravity onto
      // the supporting plane, then along the skis. A traverse can hold
      // its line, a descent accelerates with no input, and climbing
      // burns off momentum before the poles have to take over.
      const auto normal = m_body.state ().ground_normal;
      const auto& n = direction_value (normal);
      const auto grade = n[1] * (n[0] * way[0] + n[2] * way[2]);
      const auto pulse =
        1.f +
        .34f * std::cos (2.f * PI2 * (m_phase.numerical_value_in (one) - .22f));
      const auto thrust =
        (m_run ? 5.9f : 4.7f) * accel * (pulse * push * (1.f - pace * pace));
      const auto soft =
        std::clamp (snow.numerical_value_in (one) * 3.f, 0.f, 1.f);
      const auto drag =
        (.0098f - .0052f * m_runners.tuck.numerical_value_in (one)) / u::m;
      const auto friction = (.30f + 6.f * (1.f - soft) + 1.12f * edge * edge +
                             9.4f * m_runners.brake.numerical_value_in (one)) *
                            accel;
      const auto along =
        gravity * grade + thrust - friction - speed * speed * drag;
      const auto next = std::clamp (speed + along * dt, speed_t {}, top);
      return moppe::velocity (way * speed_value (next));
    }

    void Walker::turn_by (radians_t angle) {
      m_heading = walking_heading (Quaternion::rotate (
        direction_value (m_heading), Vec3 (0, 1, 0), -angle));
    }

    void Walker::spawn (position_t pos, const direction_t& heading) {
      m_body.spawn (pos);
      m_heading = walking_heading (direction_value (heading));
      m_facing = m_heading;
      m_turn_speed = {};
      m_turning = false;
      m_lag = {};
      m_glance = {};
      m_cloth_pitch = {};
      m_cloth_sway = {};
      m_tension = {};
      m_idle = {};
      m_adjusting_pack = {};
      m_turn = {};
      m_walk = {};
      m_strafe = {};
      m_crouching = false;
      m_jump_request = false;
      m_swim = Swim::none;
      stow_runners ();
      m_phase = {};
      m_stride_speed = 0 * u::m / u::s;
    }

    void Walker::spawn (position_t pos,
                        const direction_t& heading,
                        velocity_t velocity) {
      spawn (pos, heading);
      m_body.spawn (pos, velocity);
    }

    void Walker::swing_cloth (seconds_t dt,
                              const velocity_t& delta,
                              radians_per_second_t turn_change) {
      // The loose ends of the pack straps and neckerchief lag behind
      // changes in velocity. Solve a damped pendulum on each axis in
      // the chest frame. The closed form stays stable on long frames.
      constexpr per_second_t decay = 4.8f / u::s;
      constexpr per_second_t frequency = 10.4f / u::s;
      constexpr radians_t limit = .62f * u::rad;
      constexpr meters_t arm = .34f * u::m;
      constexpr proportion_t vertical_share = .28f * proportion[one];
      constexpr proportion_t turn_share = .42f * proportion[one];
      const radians_t phase = frequency * dt * u::rad;
      const magnitude_t damp =
        std::exp (-(decay * dt).numerical_value_in (one)) * one;
      const magnitude_t c = damp * libm::cos (phase);
      const seconds_t s = damp * libm::sin (phase) / frequency;
      const auto swing = [&] (Swing& cloth, radians_per_second_t kick) {
        const auto v = cloth.rate + .5f * kick;
        const auto next = cloth.angle * c + (v + decay * cloth.angle) * s;
        cloth.rate =
          v * c -
          (decay * v + (decay * decay + frequency * frequency) * cloth.angle) *
            s +
          .5f * kick;
        cloth.angle = std::clamp (next, -limit, limit);
        if (cloth.angle != next)
          cloth.rate = {};
      };
      const auto change = velocity_value (delta);
      const auto& facing = direction_value (m_facing);
      const auto impulse = [&] (const Vec3& axis) -> radians_per_second_t {
        return -dot (change, axis) * u::m / u::s / arm * u::rad;
      };
      swing (m_cloth_pitch,
             impulse (facing +
                      Vec3 (0, vertical_share.numerical_value_in (one), 0)));
      swing (m_cloth_sway,
             impulse (Vec3 (facing[2], 0, -facing[0])) -
               radians_per_second_t (turn_share * turn_change));
    }

    void Walker::advance (seconds_t dt,
                          const mov::WalkingGround& ground,
                          meters_t depth,
                          const mov::MoverScene* obstacles,
                          terrain::WaterView water,
                          control_signal_t swim_lift,
                          scale_factor_t gravity_scale,
                          proportion_t snow) {
      const auto scale = m_size.numerical_value_in (one);
      const auto cycle = std::sqrt (scale);
      depth /= scale;
      if (abs (m_turn) > pivot::dead_zone) {
        const radians_per_second_t rate =
          -m_turn.numerical_value_in (one) * pivot::view_rate;
        m_heading = unit_direction (Quaternion::rotate (
          direction_value (m_heading), Vec3 (0, 1, 0), rate * dt));
      }

      const position_t feet = position ();
      if (skiing () && grounded ())
        m_runners.bare = snow < ski::bare ? m_runners.bare + dt : seconds_t {};
      if (!m_locomotion)
        m_locomotion = std::make_unique<Locomotion> ();
      const bool ice = can_skate (ground);
      const auto move = m_locomotion->step.choose ({
        .swim = m_swim,
        .gear = m_runners.kind,
        .jump = m_jump_request,
        .tethered = m_tethered,
        .grounded = m_body.grounded (),
        .ice = ice,
        .bare_too_long = m_runners.bare > ski::gap,
        .water = Locomotion::WaterLevel (depth),
        .dive = swim_lift < swim::dive_input,
      });
      if (move.gear != m_runners.kind)
        stow_runners ();
      m_swim = move.swim;

      const bool crouching = m_crouching && !on_runners () && !swimming ();
      const auto pace_limit =
        crouching || m_body.state ().crouch_drop > meters_t {}
          ? .48f * walk_speed
        : m_run ? run_speed
                : walk_speed;
      const speed_t speed = swimming () ? swim::speed
                            : ice
                              ? pace_limit * ice_pace.numerical_value_in (one)
                              : std::min (pace_limit, wading_speed (depth));

      const Vec3& ahead = direction_value (m_heading);
      const direction_t right =
        unit_direction (Vec3 (ahead[2], 0.0f, -ahead[0]));
      // The sticks' way and how far over they are pushed.
      const Vec3 stick =
        ahead * m_walk.numerical_value_in (one) -
        direction_value (right) * m_strafe.numerical_value_in (one);
      const proportion_t amount =
        std::min (1.0f, length (stick)) * proportion[one];
      velocity_t wish = moppe::velocity (stick);
      if (amount > 0.0f * proportion[one])
        wish = moppe::velocity (
          normalized (stick) *
          (amount.numerical_value_in (one) * speed_value (speed)));
      // A current over the knees pushes the legs downstream, and more the
      // deeper they stand in it.
      if (water && depth > swim::current_depth) {
        const velocity_t current =
          moppe::velocity (water
                             .sample<terrain::water_velocity> (
                               at_height (plan (feet), 0.0f * u::m))
                             .numerical_value_in (u::m / u::s));
        const Vec3& flow = velocity_value (current);
        wish += moppe::velocity (
          Vec3 (flow[0], 0.0f, flow[2]) *
          (swimming ()
             ? 1.0f
             : swim::wade_drift.numerical_value_in (one) *
                 std::min (1.0f,
                           scalar_value ((depth - swim::current_depth) /
                                         swim::current_span))));
      }

      // Boots keep their momentum on lake ice. Stepping against the
      // slide bites harder than coasting. Work in ordinary hiker units
      // before the mover scales the request and resolves collisions.
      const bool slick = ice && !on_runners () && !swimming ();
      const bool gliding = slick && amount < .01f * proportion[one];
      if (slick) {
        constexpr auto acceleration = u::m / pow<2> (u::s);
        constexpr metres_per_second_squared_t drag = 1.25f * acceleration;
        constexpr metres_per_second_squared_t grip = 6.5f * acceleration;
        auto carry = velocity () / cycle;
        velocity_value (carry)[1] = 0.f;
        if (gliding)
          wish = {};
        const auto change = wish - carry;
        const auto limit = (gliding ? drag : grip) * dt;
        if (change.magnitude () > limit)
          wish = carry + change * scalar_value (limit / change.magnitude ());
      }

      // On the rope, what would take the walker further out, or in
      // nearer, only leans on it; beyond either, it sets them back.
      if (m_tethered) {
        constexpr speed_t max_return = 2.0f * u::m / u::s;
        constexpr per_second_t tension = 4.0f / u::s;
        Vec3 out = (feet - m_tether).numerical_value_in (si::metre);
        out[1] = 0.0f;
        const meters_t distance = length (out) * u::m;
        if (distance > 1e-4f * u::m) {
          out *= 1.0f / meters_value (distance);
          const speed_t away = dot (velocity_value (wish), out) * (u::m / u::s);
          constexpr speed_t still = 0.0f * (u::m / u::s);
          if (distance > m_tether_longest) {
            if (away > still)
              wish -= moppe::velocity (out * speed_value (away));
            wish -= moppe::velocity (
              out * speed_value (std::min (
                      max_return, tension * (distance - m_tether_longest))));
          } else if (distance < m_tether_shortest) {
            if (away < still)
              wish -= moppe::velocity (out * speed_value (away));
            wish += moppe::velocity (
              out * speed_value (std::min (
                      max_return, tension * (m_tether_shortest - distance))));
          }
        }
        m_tethered = false;
      }

      if (swimming ()) {
        // Tread at the moving waterline. Once deliberately submerged,
        // neutral holds depth and the rise control brings the head up.
        const speed_t lift =
          m_swim == Swim::surface
            ? std::clamp ((depth - swim::waterline) * swim::surface_response,
                          -swim::max_lift,
                          swim::max_lift)
            : swim_lift.numerical_value_in (one) * swim::dive_speed;
        velocity_value (wish)[1] = speed_value (lift);
      }
      if (skiing ())
        wish = ski_velocity (dt, snow);
      else if (skating () || boarding ())
        wish = skate_velocity (dt);
      const velocity_t before = m_body.velocity ();
      const auto remainder = m_body.state ().travel_remainder;
      m_body.step (dt,
                   { wish, move.jump, swimming (), skiing (), crouching },
                   ground,
                   obstacles,
                   gravity_scale);
      m_jump_request = false;

      if (skating () && grounded () && !can_skate (ground))
        stow_runners ();

      // The stride counts only ground the feet actually covered: pressed
      // against a trunk the legs stop rather than run on the spot.
      // Recover sub-millimetre travel before measuring its length. At
      // tiny scale a diagonal step can round to two alternating axis
      // steps, counting the long way round every corner of the grid.
      const auto travel =
        position () - feet + (m_body.state ().travel_remainder - remainder);
      const meters_t covered = length (plan (travel));
      // Keep pose and network gait speeds in ordinary hiker units.
      const speed_t step_speed = covered / dt / cycle;

      // The body comes round after the heading. Under way it turns
      // toward it briskly but no faster than a body can, so a quick
      // look round has it lean through the turn rather than snap; a
      // runner's momentum turns slower than a walker. Standing, the head
      // and chest look round first and the body stays, until the look
      // goes further aside than they can twist: then the feet step round
      // on the spot until it faces the look again.
      constexpr radians_t full_turn = PI2 * u::rad;
      // The look's way round from the body, counted on from the last
      // step's so that a look swung round faster than the body can
      // follow passes behind it and the body keeps turning the way the
      // look went, rather than turning back to meet it the short way.
      // Looking around can be quicker than the edges can turn. Follow
      // the actual curve with the body and let the eyes lead it.
      const auto goal =
        on_runners () ? skate::travel (velocity (), m_heading) : m_heading;
      radians_t aside = yaw_between (m_facing, goal);
      aside +=
        PI2 *
        std::round (((m_lag - aside) / full_turn).numerical_value_in (one)) *
        u::rad;
      aside = std::clamp (aside, -pivot::max_lag, pivot::max_lag);
      const bool under_way = !grounded () || step_speed > pivot::moving_speed ||
                             amount > pivot::moving_input;
      radians_t turned = 0.0f * u::rad;
      if (under_way) {
        m_turning = false;
        const radians_t most =
          (m_run ? pivot::run_rate : pivot::walk_rate) * dt;
        turned = std::clamp (
          aside * std::min (1.0f, scalar_value (pivot::follow * dt)),
          -most,
          most);
      } else {
        if (abs (aside) > pivot::start)
          m_turning = true;
        if (m_turning) {
          const radians_t pace = std::clamp (pivot::gain * abs (aside),
                                             pivot::min_rate,
                                             pivot::max_rate) *
                                 dt;
          turned = std::copysign (radians_value (std::min (abs (aside), pace)),
                                  radians_value (aside)) *
                   u::rad;
          if (abs (aside - turned) < pivot::stop)
            m_turning = false;
        }
      }
      // Keep the instantaneous control response out of the ankle
      // angles and the bank of the torso, especially at the first and
      // last frames of a pivot.
      const auto previous_turn = m_turn_speed;
      m_turn_speed +=
        (turned / dt - m_turn_speed) *
        (1.0f - std::exp (-scalar_value (pivot::body_response * dt)));
      // Let the shoulders gather speed as the head starts a turn.
      // Keep the camera and movement heading immediate. Coasting
      // through the target would make the neck check back the other way.
      if (!on_runners () && !swimming ())
        turned = std::clamp<radians_t> (m_turn_speed * dt,
                                        std::min (aside, radians_t {}),
                                        std::max (aside, radians_t {}));
      m_facing = walking_heading (yawed (direction_value (m_facing), turned));
      // Stop an idle gesture promptly but keep the wrist continuous
      // if the player starts running halfway through.
      const bool still = grounded () && !on_runners () && !under_way &&
                         step_speed < pack::idle_speed &&
                         abs (m_turn_speed) < pack::idle_turn;
      // Brace for a change in momentum or footing. Let exertion decay
      // after the feet stop. Derive this from the body, so running into
      // a wall cannot hold the shoulders up indefinitely.
      const auto impulse = (velocity () - before).magnitude ();
      const auto effort =
        std::clamp (
          std::max ({ scalar_value (step_speed / run_speed) * .81f,
                      scalar_value (impulse / (dt * standard_gravity * 1.65f)),
                      scalar_value (abs (m_turn_speed) / (7.f * u::rad / u::s)),
                      grounded () ? 0.f : .53f }),
          0.f,
          1.f) *
        proportion[one];
      const auto tau = effort > m_tension ? .105f * u::s : .79f * u::s;
      m_tension +=
        (effort - m_tension) * (1.f - std::exp (-scalar_value (dt / tau)));
      m_idle = still ? m_idle + dt : seconds_t {};
      m_adjusting_pack =
        std::max (pack_adjustment (m_idle),
                  m_adjusting_pack -
                    scalar_value (pack::interrupt * dt) * proportion[one]);
      swing_cloth (
        dt, m_body.velocity () - before, m_turn_speed - previous_turn);
      m_lag = aside - turned;
      // The instantaneous camera can turn all the way around in one
      // frame. The neck leads the torso into that turn without snapping.
      const radians_t glance_step = pivot::glance_rate * dt;
      const radians_t want =
        std::clamp (on_runners () ? yaw_between (m_facing, m_heading) : m_lag,
                    -pivot::max_glance,
                    pivot::max_glance);
      // Limit the gaze in world space. As the shoulders come round,
      // release the twist in the neck by the same angle. Otherwise a
      // turn adds its own speed to the gaze and the eyes overshoot.
      const radians_t carried = m_glance - turned;
      m_glance =
        carried +
        std::clamp ((want - carried) * (1.0f - std::exp (-scalar_value (
                                                 pivot::glance_response * dt))),
                    -glance_step,
                    glance_step);

      if (on_runners ()) {
        // A stopped foot and a slow glide have distinct poses. Do not
        // count steps while coasting, braking or both blades are aloft.
        const auto speed = skate::pace (velocity ());
        m_stride_speed +=
          (speed - m_stride_speed) *
          (1.f - std::exp (-scalar_value (stride::speed_response * dt)));
        if (grounded ()) {
          const auto pace = std::min (1.f, scalar_value (speed / skate::race));
          const auto cadence =
            skate::low_cadence +
            pace * (skate::high_cadence - skate::low_cadence);
          const auto push =
            std::min (1.f, 2.5f * m_runners.push.numerical_value_in (one));
          m_phase += scalar_value (dt * cadence) * push * proportion[one];
        }
      } else if (grounded () || swimming ()) {
        // Settle both boots onto the ice while the body slides on.
        const auto stepping = gliding ? speed_t {} : step_speed;
        if (swimming ()) {
          // Ease from sculling upright to a full stroke, independent of
          // the current: a drifting swimmer need not stroke at all.
          const speed_t change = swim::stroke_acceleration * dt;
          m_stride_speed += std::clamp (
            amount.numerical_value_in (one) * speed - m_stride_speed,
            -change,
            change);
        } else {
          // Near the far shore a few mm of position rounding can change
          // a single step by almost a metre per second. Filter the gait
          // shape, but keep counting actual distance under the sole.
          const blend_weight_t follow =
            (1.0f - std::exp (-scalar_value (stride::speed_response * dt))) *
            blend_weight[one];
          m_stride_speed +=
            (stepping - m_stride_speed) * follow.numerical_value_in (one);
        }
        const GaitTiming gait = gait_timing (m_stride_speed,
                                             m_turn_speed * cycle,
                                             m_facing,
                                             m_body.velocity (),
                                             m_body.state ().ground_normal);
        const per_second_t rate =
          swimming ()
            ? swim::tread_rate + per_second_t (swim::tread_rate * amount)
            : gait.rate + (stepping - m_stride_speed) / gait.distance;
        m_phase +=
          (dt * rate / cycle).numerical_value_in (one) * proportion[one];
      } else {
        const auto age = m_body.state ().airborne_time;
        if (age < stride::push_duration) {
          // Carry a little momentum through push-off.
          const auto gait = gait_timing (m_stride_speed,
                                         m_turn_speed,
                                         m_facing,
                                         m_body.velocity (),
                                         m_body.state ().ground_normal);
          m_phase += (dt * gait.rate / cycle).numerical_value_in (one) *
                     std::exp (-scalar_value (stride::push_decay * age)) *
                     proportion[one];
        } else {
          // Ease into the nearest strike while tucking the legs. Even a
          // takeoff with both feet level then has a clear leading knee
          // by the apex and can unfold directly into the next step.
          const auto strike =
            .5f * std::round (2.f * m_phase.numerical_value_in (one)) *
            proportion[one];
          const auto t = std::min (1.f,
                                   scalar_value ((age - stride::push_duration) /
                                                 stride::tuck_duration));
          m_phase +=
            (strike - m_phase) *
            (1.f -
             std::exp (-scalar_value (stride::strike_response * t * t * dt)));
        }
      }
      m_phase -=
        std::floor (m_phase.numerical_value_in (one)) * proportion[one];
    }

    meters_t Walker::landing_dip () const {
      // Knees take the landing over a tenth of a second and give it back
      // over the next few: t e^(1 - t) peaks at one when t is one.
      const mov::Character::State body = m_body.state ();
      if (!body.grounded)
        return 0.0f * u::m;
      const meters_t depth = std::min (
        foot_view::max_dip, foot_view::dip_per_speed * body.landing_speed);
      const auto t = (body.since_landing / foot_view::peak_time).in (one);
      return t > foot_view::cutoff
               ? 0.0f * u::m
               : depth * t.numerical_value_in (one) *
                   std::exp (1.0f - t.numerical_value_in (one));
    }

    position_t Walker::eye_position () const {
      const auto size = m_size.numerical_value_in (one);
      if (swimming ())
        return moppe::position (
          position_value (position ()) +
          direction_value (m_facing) *
            meters_value (foot_view::swim_forward * size) +
          Vec3 (0, meters_value (foot_view::swim_height * size), 0));
      const mov::Character::State body = m_body.state ();
      // A subtle grounded human figure-8 gait: cushioned vertical heel-strike
      // dip twice per cycle plus whisper-light lateral weight transfer between
      // left and right footsteps, zero when standing or airborne.
      meters_t bob = 0.0f * u::m;
      meters_t sway = 0.0f * u::m;
      if (skiing ()) {
        const auto lean = skate_edge (m_stride_speed, m_turn_speed);
        const auto tuck = m_runners.tuck.numerical_value_in (one);
        const auto brake = m_runners.brake.numerical_value_in (one);
        bob = (-.075f - .24f * tuck - .12f * brake) * u::m;
        sway = .22f * lean.numerical_value_in (one) * u::m;
      } else if (skating () || boarding ()) {
        const auto lean = skate_edge (m_stride_speed, m_turn_speed);
        const auto cycle = PI2 * m_phase.numerical_value_in (one);
        const auto active = m_runners.push.numerical_value_in (one);
        const auto pace =
          std::min (1.f, scalar_value (m_stride_speed / skate::cruise));
        bob = (.048f - .16f * pace - .024f * active * std::cos (2.f * cycle) -
               .11f * m_runners.brake.numerical_value_in (one)) *
              u::m;
        sway = (.050f * active * std::sin (cycle) +
                .13f * lean.numerical_value_in (one)) *
               u::m;
      } else if (body.grounded) {
        const proportion_t walking =
          std::min (1.0f,
                    (m_stride_speed / walk_speed).numerical_value_in (one)) *
          proportion[one];
        const proportion_t running =
          std::clamp (((m_stride_speed - walk_speed) / (run_speed - walk_speed))
                        .numerical_value_in (one),
                      0.0f,
                      1.0f) *
          proportion[one];
        const radians_t cycle = PI2 * m_phase.numerical_value_in (one) * u::rad;
        const meters_t v_amp = meters_t (foot_view::walk_bob * walking +
                                         foot_view::run_bob * running);
        const meters_t h_amp = meters_t (foot_view::walk_sway * walking +
                                         foot_view::run_sway * running);
        bob = -v_amp * std::cos (2.0f * radians_value (cycle));
        sway = h_amp * std::sin (radians_value (cycle));
      }
      const direction_t right = unit_direction (Vec3 (
        direction_value (m_heading)[2], 0.0f, -direction_value (m_heading)[0]));
      // The step is already a world-space change in floor height.
      const meters_t lift =
        body.step_offset +
        (eye_height + bob - landing_dip () - body.crouch_drop) * size;
      return position () +
             quantity_cast<isq::position_vector> (
               along (right, sway * size) +
               displacement (Vec3 (0.0f, meters_value (lift), 0.0f)));
    }
  }
}
