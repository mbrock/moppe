#include <moppe/game/walker.hh>

#include <algorithm>
#include <cmath>

namespace moppe {
  namespace game {
    meters_t still_water_at (const WorldParams& world,
                             const map::SurfaceGeometry& surface,
                             terrain::WaterView water,
                             const position_t& at) {
      if (!water)
        return world.water_level;
      const position_t where = at_height (plan (at), 0.0f * u::m);
      const meters_t level =
        terrain::surface_elevation_value (
          water.sample<terrain::surface_elevation> (where)) *
        u::m;
      const meters_t ground =
        terrain::surface_elevation_value (
          spatial::sample<terrain::surface_elevation> (surface, where)) *
        u::m;
      return level > ground ? std::max (level, world.water_level)
                            : world.water_level;
    }

    terrain::SeaWaves water_waves_at (const map::SurfaceGeometry& surface,
                                      terrain::WaterView water,
                                      const position_t& at,
                                      double time) {
      if (!water)
        return {};
      const position_t where = at_height (plan (at), 0.0f * u::m);
      const terrain::ElevationChange standing =
        water.sample<terrain::surface_elevation> (where) -
        spatial::sample<terrain::surface_elevation> (surface, where);
      return terrain::sea_waves_at (
        plan (at),
        time,
        terrain::sea_wave_scale (water.sample<terrain::wave_amplitude> (where),
                                 standing.numerical_value_in (u::m) * u::m));
    }

    meters_t water_surface_at (const WorldParams& world,
                               const map::SurfaceGeometry& surface,
                               terrain::WaterView water,
                               const position_t& at,
                               double time) {
      return still_water_at (world, surface, water, at) +
             water_waves_at (surface, water, at, time).height;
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
      const speed_t running = std::max (speed_t {}, speed - 2.6f * u::m / u::s);
      // At walking-stick speeds shorten the stride itself rather than
      // scaling a long travel arc after measuring the phase. Otherwise
      // the standing foot is dragged forward under the walker.
      // At a sprint take quicker steps once the legs reach their
      // comfortable span, especially while shuffling sideways.
      const meters_t length =
        std::min ({ .15f * u::m + 1.05f * u::s * speed,
                    1.12f * u::m + .23f * u::s * speed + .27f * u::s * running,
                    3.10f * u::m });
      // The component of the grade in the direction of travel matters:
      // crossing a hillside need not shorten the stride like climbing it.
      const magnitude_t rise =
        -dot (direction_value (travel), direction_value (ground_normal)) * one;
      const magnitude_t incline = rise / sqrt (.09f * one + rise * rise);
      const blend_weight_t hill =
        scalar_value (incline * incline) * blend_weight[one];
      const meters_t distance =
        std::max (.385f * u::s * speed,
                  length * (.78f + .22f * drive.numerical_value_in (one)) *
                    (1.f - .45f * hill.numerical_value_in (one)));
      // Turning in place, each step covers about 45 degrees. Phase
      // transfers to distance as soon as the feet are under way.
      const radians_t turn_cycle = std::min (
        1.6f * u::rad + speed_value (speed) * .8f * u::rad, 2.65f * u::rad);
      return { travel,
               distance,
               std::max (speed / distance, abs (turn) / turn_cycle),
               incline,
               hill };
    }

    proportion_t pack_adjustment (seconds_t idle) {
      // The end of the reach tightens the strap. Pause there, then
      // let the arm take a little longer on the way down.
      const auto t = fmod (idle, 24.7f * u::s) - 6.4f * u::s;
      return std::clamp (1.f + seconds_value (t) *
                                 (t < seconds_t {} ? 1.18f : -1.f),
                         0.f,
                         1.f) *
             proportion[one];
    }

    Walker::Walker ()
        : m_heading (unit_direction (Vec3 (0, 0, 1))), m_turn {}, m_walk {},
          m_strafe {}, m_run (false), m_jump_request (false), m_phase {},
          m_stride_speed (0 * u::m / u::s),
          m_facing (unit_direction (Vec3 (0, 0, 1))) {}

    Walker::State Walker::state () const {
      return { m_body.state (), m_heading, m_turn,          m_walk,
               m_strafe,        m_run,     m_jump_request,  m_phase,
               m_stride_speed,  m_facing,  m_turn_speed,    m_turning,
               m_lag,           m_glance,  m_swim,          m_cloth_pitch,
               m_cloth_sway,    m_idle,    m_adjusting_pack };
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
    }

    void Walker::turn_by (radians_t angle) {
      Vec3 heading = Quaternion::rotate (
        direction_value (m_heading), Vec3 (0, 1, 0), -angle);
      heading[1] = 0.0f;
      m_heading = unit_direction (normalized (heading));
    }

    void Walker::spawn (position_t pos, const direction_t& heading) {
      m_body.spawn (pos);
      const Vec3& way = direction_value (heading);
      Vec3 level (way[0], 0, way[2]);
      if (length2 (level) < 0.01f)
        level = Vec3 (0, 0, 1);
      m_heading = unit_direction (normalized (level));
      m_facing = m_heading;
      m_turn_speed = {};
      m_turning = false;
      m_lag = {};
      m_glance = {};
      m_cloth_pitch = {};
      m_cloth_sway = {};
      m_idle = {};
      m_adjusting_pack = {};
      m_turn = {};
      m_walk = {};
      m_strafe = {};
      m_jump_request = false;
      m_swim = Swim::none;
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
        cloth.angle = std::clamp (next, -.62f * u::rad, .62f * u::rad);
        if (cloth.angle != next)
          cloth.rate = {};
      };
      const auto change = velocity_value (delta);
      const auto& facing = direction_value (m_facing);
      const auto impulse = [&] (const Vec3& axis) -> radians_per_second_t {
        return -dot (change, axis) * u::m / u::s / (.34f * u::m) * u::rad;
      };
      swing (m_cloth_pitch, impulse (facing + Vec3 (0, .28f, 0)));
      swing (m_cloth_sway,
             impulse (Vec3 (facing[2], 0, -facing[0])) - .42f * turn_change);
    }

    void Walker::update (seconds_t dt,
                         const map::SurfaceGeometry& surface,
                         const WorldParams& world,
                         const mov::TrunkField* trunks,
                         terrain::WaterView water,
                         double time,
                         control_signal_t swim_lift,
                         scale_factor_t gravity_scale) {
      if (abs (m_turn) > 0.01f * control_signal[one]) {
        const radians_per_second_t rate =
          -m_turn.numerical_value_in (one) * 2.4f * u::rad / u::s;
        m_heading = unit_direction (Quaternion::rotate (
          direction_value (m_heading), Vec3 (0, 1, 0), rate * dt));
      }

      // A brisk walk, or a run with Shift held; wading slows either.
      const position_t feet = position ();
      const bool dry_world = gravity_scale < 0.5f * scale_factor[one];
      const meters_t depth =
        dry_world ? -10.0f * u::m
                  : water_surface_at (world, surface, water, feet, time) -
                      position_value (feet)[1] * u::m;
      // Strike out at chest depth; stand again when the bed takes the
      // feet in shallower water. A passing trough is not a shore.
      constexpr meters_t waterline = 1.28f * u::m;
      if (!swimming () && depth >= 1.38f * u::m)
        m_swim = Swim::surface;
      else if (depth <= 0.0f * u::m ||
               (m_body.grounded () && depth < 1.16f * u::m))
        m_swim = Swim::none;
      const speed_t speed =
        swimming ()
          ? 1.85f * u::m / u::s
          : std::min (m_run ? run_speed : walk_speed, wading_speed (depth));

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
      if (water && depth > 0.15f * u::m) {
        const velocity_t current =
          moppe::velocity (water
                             .sample<terrain::water_velocity> (
                               at_height (plan (feet), 0.0f * u::m))
                             .numerical_value_in (u::m / u::s));
        const Vec3& flow = velocity_value (current);
        wish += moppe::velocity (
          Vec3 (flow[0], 0.0f, flow[2]) *
          (swimming () ? 1.0f
                       : 0.6f * std::min (1.0f, meters_value (depth) - 0.15f)));
      }

      // On the rope, what would take the walker further out, or in
      // nearer, only leans on it; beyond either, it sets them back.
      if (m_tethered) {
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
              out * std::min (
                      2.0f, 4.0f * meters_value (distance - m_tether_longest)));
          } else if (distance < m_tether_shortest) {
            if (away < still)
              wish -= moppe::velocity (out * speed_value (away));
            wish += moppe::velocity (
              out *
              std::min (2.0f,
                        4.0f * meters_value (m_tether_shortest - distance)));
          }
        }
        m_tethered = false;
      }

      if (swimming ()) {
        if (swim_lift < -0.1f * control_signal[one])
          m_swim = Swim::submerged;
        else if (depth <= waterline + 0.08f * u::m)
          m_swim = Swim::surface;
        // Tread at the moving waterline. Once deliberately submerged,
        // neutral holds depth and the rise control brings the head up.
        const speed_t lift =
          m_swim == Swim::surface
            ? std::clamp ((depth - waterline) * 7.0f / u::s,
                          -2.0f * u::m / u::s,
                          2.0f * u::m / u::s)
            : swim_lift.numerical_value_in (one) * 1.4f * u::m / u::s;
        velocity_value (wish)[1] = speed_value (lift);
      }
      const velocity_t before = m_body.velocity ();
      m_body.step (dt,
                   { wish, m_jump_request, swimming () },
                   surface,
                   trunks,
                   gravity_scale);
      m_jump_request = false;

      // The stride counts only ground the feet actually covered: pressed
      // against a trunk the legs stop rather than run on the spot.
      const meters_t covered = length (plan (position () - feet));
      const speed_t step_speed = covered / dt;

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
      radians_t aside = yaw_between (m_facing, m_heading);
      aside +=
        PI2 *
        std::round (((m_lag - aside) / full_turn).numerical_value_in (one)) *
        u::rad;
      aside = std::clamp (aside, -1.1f * PI * u::rad, 1.1f * PI * u::rad);
      const bool under_way = !grounded () ||
                             step_speed > 0.5f * (u::m / u::s) ||
                             amount > 0.05f * proportion[one];
      radians_t turned = 0.0f * u::rad;
      if (under_way) {
        m_turning = false;
        const radians_t most = (m_run ? 4.5f : 6.0f) * u::rad / u::s * dt;
        turned = std::clamp (
          aside * std::min (1.0f, 9.0f * seconds_value (dt)), -most, most);
      } else {
        if (abs (aside) > 1.25f * u::rad)
          m_turning = true;
        if (m_turning) {
          const radians_t pace =
            std::clamp (4.0f * abs (aside), 1.4f * u::rad, 3.4f * u::rad) /
            u::s * dt;
          turned = std::copysign (radians_value (std::min (abs (aside), pace)),
                                  radians_value (aside)) *
                   u::rad;
          if (abs (aside - turned) < 0.03f * u::rad)
            m_turning = false;
        }
      }
      Vec3 facing = yawed (direction_value (m_facing), turned);
      facing[1] = 0.0f;
      m_facing = unit_direction (normalized (facing));
      // Keep the instantaneous control response out of the ankle
      // angles and the bank of the torso, especially at the first and
      // last frames of a pivot.
      const auto previous_turn = m_turn_speed;
      m_turn_speed += (turned / dt - m_turn_speed) *
                      (1.0f - std::exp (-16.0f * seconds_value (dt)));
      // Stop an idle gesture promptly but keep the wrist continuous
      // if the player starts running halfway through.
      const bool still = grounded () && !under_way &&
                         step_speed < .08f * u::m / u::s &&
                         abs (m_turn_speed) < .3f * u::rad / u::s;
      m_idle = still ? m_idle + dt : seconds_t {};
      m_adjusting_pack = std::max (
        pack_adjustment (m_idle),
        m_adjusting_pack - (3.f * seconds_value (dt)) * proportion[one]);
      swing_cloth (
        dt, m_body.velocity () - before, m_turn_speed - previous_turn);
      m_lag = aside - turned;
      // The instantaneous camera can turn all the way around in one
      // frame. The neck leads the torso into that turn without snapping.
      const radians_t glance_step = 11.0f * u::rad / u::s * dt;
      const radians_t want = std::clamp (m_lag, -2.1f * u::rad, 2.1f * u::rad);
      m_glance += std::clamp ((want - m_glance) *
                                (1.0f - std::exp (-19.0f * seconds_value (dt))),
                              -glance_step,
                              glance_step);

      if (grounded () || swimming ()) {
        if (swimming ()) {
          // Ease from sculling upright to a full stroke, independent of
          // the current: a drifting swimmer need not stroke at all.
          const speed_t change = 5.0f * u::m / pow<2> (u::s) * dt;
          m_stride_speed += std::clamp (
            amount.numerical_value_in (one) * speed - m_stride_speed,
            -change,
            change);
        } else {
          // Near the far shore a few mm of position rounding can change
          // a single step by almost a metre per second. Filter the gait
          // shape, but keep counting actual distance under the sole.
          const blend_weight_t follow =
            (1.0f - std::exp (-23.0f * seconds_value (dt))) * blend_weight[one];
          m_stride_speed +=
            (step_speed - m_stride_speed) * follow.numerical_value_in (one);
        }
        const GaitTiming gait = gait_timing (m_stride_speed,
                                             m_turn_speed,
                                             m_facing,
                                             m_body.velocity (),
                                             m_body.state ().ground_normal);
        const per_second_t rate =
          swimming ()
            ? (0.46f + 0.46f * amount.numerical_value_in (one)) / u::s
            : gait.rate + (step_speed - m_stride_speed) / gait.distance;
        m_phase += (dt * rate).numerical_value_in (one) * proportion[one];
      } else {
        const auto age = m_body.state ().airborne_time;
        if (age < .08f * u::s) {
          // Carry a little momentum through push-off.
          const auto gait = gait_timing (m_stride_speed,
                                         m_turn_speed,
                                         m_facing,
                                         m_body.velocity (),
                                         m_body.state ().ground_normal);
          m_phase += (dt * gait.rate).numerical_value_in (one) *
                     std::exp (-32.f * seconds_value (age)) * proportion[one];
        } else {
          // Ease into the nearest strike while tucking the legs. Even a
          // takeoff with both feet level then has a clear leading knee
          // by the apex and can unfold directly into the next step.
          const auto strike =
            .5f * std::round (2.f * m_phase.numerical_value_in (one)) *
            proportion[one];
          const auto t =
            std::min (1.f, seconds_value (age - .08f * u::s) / .16f);
          m_phase += (strike - m_phase) *
                     (1.f - std::exp (-10.f * t * t * seconds_value (dt)));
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
      const meters_t depth =
        std::min (0.32f * u::m, 0.026f * u::s * body.landing_speed);
      const auto t = (body.since_landing / (0.11f * u::s)).in (one);
      return t > 8.0f * one ? 0.0f * u::m
                            : depth * t.numerical_value_in (one) *
                                std::exp (1.0f - t.numerical_value_in (one));
    }

    position_t Walker::eye_position () const {
      if (swimming ())
        return moppe::position (position_value (position ()) +
                                direction_value (m_facing) * 0.45f +
                                Vec3 (0, 1.46f, 0));
      const mov::Character::State body = m_body.state ();
      // A subtle grounded human figure-8 gait: cushioned vertical heel-strike
      // dip twice per cycle plus whisper-light lateral weight transfer between
      // left and right footsteps, zero when standing or airborne.
      meters_t bob = 0.0f * u::m;
      meters_t sway = 0.0f * u::m;
      if (body.grounded) {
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
        const meters_t v_amp =
          0.013f * u::m * walking.numerical_value_in (one) +
          0.017f * u::m * running.numerical_value_in (one);
        const meters_t h_amp =
          0.007f * u::m * walking.numerical_value_in (one) +
          0.010f * u::m * running.numerical_value_in (one);
        bob = -v_amp * std::cos (2.0f * radians_value (cycle));
        sway = h_amp * std::sin (radians_value (cycle));
      }
      const direction_t right = unit_direction (Vec3 (
        direction_value (m_heading)[2], 0.0f, -direction_value (m_heading)[0]));
      const meters_t lift =
        body.step_offset + eye_height + bob - landing_dip ();
      return position () +
             quantity_cast<isq::position_vector> (
               along (right, sway) +
               displacement (Vec3 (0.0f, meters_value (lift), 0.0f)));
    }
  }
}
