#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/live_rules.hh>
#include <moppe/mov/vehicle.hh>

#include <algorithm>
#include <cmath>

namespace moppe {
  namespace mov {
    namespace {
      namespace vehicle_rig {
        // How deep the wheels of a bike whose reference point stands
        // `ride_height` over the ground at `height` run in water standing
        // at `level`: 0 dry, 1 a little over the axles.
        proportion_t wading_depth (meters_t height,
                                   meters_t level,
                                   meters_t ride_height,
                                   scale_factor_t size) {
          constexpr meters_t full_drag_depth = 0.6f * u::m;
          return clamp_proportion (quantity_cast<proportion> (
            (level - height + ride_height) /
            (full_drag_depth * size.numerical_value_in (one))));
        }

        constexpr acceleration_component_t boost_acceleration =
          26.0f * isq::acceleration[u::m / pow<2> (u::s)];
        constexpr radians_t boost_max_tilt = 60.0f * u::deg;
        constexpr proportion_t full_charge = 1.f * proportion[one];
        constexpr seconds_t boost_full_burn_time = 3.0f * u::s;
        constexpr seconds_t boost_recharge_time = 5.0f * u::s;
        constexpr seconds_t boost_recharge_pause = 0.65f * u::s;
        constexpr proportion_t boost_reserve_charge = 0.06f * proportion[one];
        constexpr proportion_t boost_emergency_level = 0.18f * proportion[one];
        constexpr proportion_t boost_dead_zone = 0.001f * proportion[one];
        constexpr proportion_t air_recharge_share = 0.35f * proportion[one];
        constexpr seconds_t hop_buffer = .14f * u::s;
        constexpr seconds_t crest_grace = .12f * u::s;

        // Only a sustained flight counts as a landing for impact feedback.
        constexpr seconds_t landing_airtime = 0.25f * u::s;
        constexpr proportion_t boost_impact_share = 0.75f * proportion[one];
        constexpr proportion_t trunk_impact_share = 0.4f * proportion[one];

        // The crank follows the driven wheel within the available gearing.
        constexpr control_signal_t pedal_dead_zone =
          0.02f * control_signal[one];
        constexpr radians_per_second_t freewheel_threshold =
          1.0f * u::rad / u::s;
        constexpr scale_factor_t low_gear = 0.75f * scale_factor[one];
        constexpr scale_factor_t high_gear = 3.0f * scale_factor[one];

        constexpr per_second_t steering_smoothing = 18.0f / u::s;
        constexpr radians_t full_turn = PI2 * u::rad;

        // Keeps an angle in [0, 2pi).
        radians_t wrapped (radians_t angle) {
          radians_t a = fmod (angle, full_turn);
          if (a < 0.0f * u::rad)
            a += full_turn;
          return a;
        }
      }
    }

    Vehicle::Vehicle (position_t position,
                      degrees_t orientation,
                      const SurfaceGeometry& surface,
                      newtons_t max_thrust,
                      watts_t power,
                      kilograms_t mass,
                      const BikeRig& rig,
                      JetSupply jets)
        : m_mass (mass), m_jets (jets) {
      RigidBike::Params params;
      params.max_drive_force = max_thrust;
      params.power = power;
      params.mass = mass;
      params.rig = rig;
      const position_t at =
        at_height (plan (position),
                   ground_height (surface,
                                  meters_value (x_of (position)),
                                  meters_value (z_of (position))) *
                       u::m +
                     rig.ride_height ());
      m_rigid = std::make_unique<RigidBike> (
        surface,
        params,
        position_value (at),
        Vec3 (sin (orientation), 0.0f, cos (orientation)));
      m_fall_top = y_of (at);
    }

    Vehicle::Vehicle (const SampledGround& ground,
                      const TrunkField& trunks,
                      position_t reference,
                      direction_t forward)
        : m_mass (RigidBike::Params {}.mass), m_fall_top (y_of (reference)),
          m_rigid (std::make_unique<RigidBike> (
            ground, RigidBike::Params {}, trunks, reference, forward)) {}

    Vehicle::~Vehicle () = default;

    Vehicle::State Vehicle::state () const {
      State state;
      state.rigid = m_rigid->state ();
      // The coarse pose is derived from the snapshot itself, so restoring
      // an unedited state finds them equal bit for bit.
      state.position = moppe::position (m_rigid->reference_of (state.rigid));
      state.velocity = moppe::velocity (state.rigid.chassis.linear_velocity);
      state.heading = unit_direction (RigidBike::forward_of (state.rigid));
      state.yaw = m_yaw;
      state.yaw_target = m_yaw_target;
      state.wheel_spin = m_wheel_spin;
      state.boost_flight = m_boost_flight;
      state.thrust = m_thrust;
      state.boost_input = m_boost_input;
      state.boost_drive = m_boost_drive;
      state.boost_level = m_boost_level;
      state.boost_charge = m_boost_charge;
      state.boost_recharge_delay = m_boost_recharge_delay;
      state.hop = m_hop;
      state.hop_buffer = m_hop_buffer;
      state.coyote = m_coyote;
      state.water_level = m_water_level;
      state.airborne_time = m_airborne_time;
      state.impact = m_impact;
      state.fall_top = m_fall_top;
      state.fall_drop = m_fall_drop;
      state.parked = m_parked;
      state.hill_hold = m_hill_hold;
      state.skid = m_skid;
      state.wheelie = m_wheelie;
      state.crank = m_crank;
      return state;
    }

    void Vehicle::restore (const State& state) {
      m_yaw = state.yaw;
      m_yaw_target = state.yaw_target;
      m_wheel_spin = state.wheel_spin;
      m_boost_flight = state.boost_flight;
      m_thrust = state.thrust;
      m_boost_input = state.boost_input;
      m_boost_drive = state.boost_drive;
      m_boost_level = state.boost_level;
      if (m_jets == JetSupply::finite) {
        m_boost_charge = state.boost_charge;
        m_boost_recharge_delay = state.boost_recharge_delay;
      }
      m_hop = state.hop;
      m_hop_buffer = state.hop_buffer;
      m_coyote = state.coyote;
      m_water_level = state.water_level;
      m_airborne_time = state.airborne_time;
      m_impact = state.impact;
      m_fall_top = state.fall_top;
      m_fall_drop = state.fall_drop;
      m_parked = state.parked;
      m_hill_hold = state.hill_hold;
      m_skid = state.skid;
      m_wheelie = state.wheelie;
      m_crank = state.crank;
      RigidBikeState rigid = state.rigid;
      const Vec3& position = position_value (state.position);
      const Vec3& velocity = velocity_value (state.velocity);
      if (!(position == m_rigid->reference_of (rigid) &&
            velocity == rigid.chassis.linear_velocity &&
            direction_value (state.heading) == RigidBike::forward_of (rigid)))
        rigid = m_rigid->repose (
          rigid, position, direction_value (state.heading), velocity);
      m_rigid->restore (rigid);
    }

    void Vehicle::shift (plan_displacement_t delta) {
      m_rigid->shift (delta);
    }

    void Vehicle::reset (const Vec3& position) {
      if (!std::isfinite (position[0]) || !std::isfinite (position[1]) ||
          !std::isfinite (position[2]))
        return;
      m_hill_hold = false;
      m_boost_input = {};
      m_boost_drive = {};
      m_boost_level = {};
      m_boost_charge = vehicle_rig::full_charge;
      m_boost_recharge_delay = {};
      m_hop = {};
      m_hop_buffer = m_coyote = {};
      m_boost_flight = false;
      m_impact = {};
      m_rigid->place (
        position, direction_value (forward ()), Vec3 (0, 1, 0), Vec3 ());
    }

    void Vehicle::set_heading (const Vec3& h) {
      Vec3 v (h[0], 0, h[2]);
      if (!std::isfinite (v[0]) || !std::isfinite (v[2]) ||
          length2 (v) <= 0.0001f)
        return;
      m_rigid->place (m_rigid->reference_position (),
                      normalized (v),
                      Vec3 (0, 1, 0),
                      m_rigid->velocity ());
    }

    void Vehicle::update_jets (seconds_t dt, bool grounded) {
      if (!(dt > 0.0f * u::s) || !std::isfinite (seconds_value (dt)))
        return;
      if (m_jets == JetSupply::unlimited) {
        const bool firing = m_boost_input > vehicle_rig::boost_dead_zone;
        m_boost_level = firing ? m_boost_input : proportion_t {};
        if (firing)
          m_boost_flight = true;
        return;
      }

      // The share of a full charge a full burn spends over the step.
      const proportion_t burn =
        quantity_cast<proportion> (dt / vehicle_rig::boost_full_burn_time);
      if (m_boost_input > vehicle_rig::boost_dead_zone) {
        if (m_boost_charge > vehicle_rig::boost_reserve_charge) {
          const proportion_t available = quantity_cast<proportion> (
            (m_boost_charge - vehicle_rig::boost_reserve_charge) / burn);
          m_boost_level = std::min (m_boost_input, available);
          m_boost_charge = std::max (
            vehicle_rig::boost_reserve_charge,
            m_boost_charge - quantity_cast<proportion> (m_boost_level * burn));
          m_boost_flight = true;
        } else
          // The reserve cannot sustain flight, but it always supplies enough
          // thrust to take the cruelty out of a long fall.
          m_boost_level = quantity_cast<proportion> (
            vehicle_rig::boost_emergency_level * m_boost_input);
        // The trigger must be released before recharge starts; this avoids
        // alternating reserve thrust and tiny rechargeable impulses.
        m_boost_recharge_delay = vehicle_rig::boost_recharge_pause;
      } else {
        m_boost_level = {};
        if (m_boost_recharge_delay > seconds_t {})
          m_boost_recharge_delay -= dt;
        else {
          // In the air the jets recharge at a share of the ground's rate.
          const proportion_t recharge_scale =
            grounded ? 1.0f * proportion[one] : vehicle_rig::air_recharge_share;
          m_boost_charge = std::min (
            vehicle_rig::full_charge,
            m_boost_charge +
              quantity_cast<proportion> (
                recharge_scale * (dt / vehicle_rig::boost_recharge_time)));
        }
      }
    }

    // A landing's impact is the speed into the ground just before the
    // wheels touched, and collisions of the chassis itself report their
    // approach speed: an obstacle (a trunk, a railing) glancingly, the
    // frame slamming the ground in full.
    void Vehicle::update (seconds_t dt) {
      in_substeps (dt, [&] (seconds_t h) {
        prepare (h);
        m_rigid->advance_world (h);
        finish (h);
      });
    }

    void Vehicle::hop (speed_t speed) {
      if (std::isfinite (speed_value (speed)) && speed > speed_t {}) {
        m_hop = speed;
        m_hop_buffer = vehicle_rig::hop_buffer;
      }
    }

    void Vehicle::prepare (seconds_t h, rolling_resistance_t soil) {
      m_yaw += radians_t ((m_yaw_target - m_yaw) *
                          smoothing_alpha (vehicle_rig::steering_smoothing, h));
      update_jets (h, m_rigid->grounded ());

      const direction_t ahead = [&] {
        Vec3 raw = m_rigid->forward ();
        raw[1] = 0.0f;
        return unit_direction (length2 (raw) > 1e-6f ? normalized (raw)
                                                     : Vec3 (0, 0, 1));
      }();
      const radians_t tilt = vehicle_rig::boost_max_tilt *
                             abs (m_boost_drive).numerical_value_in (one);
      const control_signal_t drive_sign =
        (m_boost_drive < control_signal_t {} ? -1.0f : 1.0f) *
        control_signal[one];
      const direction_t boost_direction =
        unit_direction (Vec3 (0, cos (tilt), 0) +
                        direction_value (ahead) *
                          (drive_sign * sin (tilt)).numerical_value_in (one));

      RigidBikeControls controls;
      controls.throttle = m_thrust;
      controls.steer = m_yaw;
      const auto boost =
        live::evaluate
          ? live::scale (live::boost,
                         m_rigid->grounded ()          ? live::grounded
                         : m_rigid->velocity ()[1] > 0 ? live::rising
                                                       : live::falling)
          : 1.f * scale_factor[one];
      controls.boost_acceleration = quantity_cast<isq::acceleration> (
        boost_direction * (vehicle_rig::boost_acceleration *
                           m_boost_level.numerical_value_in (one) *
                           boost.numerical_value_in (one)));
      controls.skid = m_skid;
      controls.wheelie = m_wheelie;
      controls.soil = soil;
      if (m_parked || m_hung) {
        m_hop_buffer = m_coyote = {};
      } else {
        if (grounded ())
          m_coyote = vehicle_rig::crest_grace;
        if (m_hop_buffer > seconds_t {} && m_coyote > seconds_t {}) {
          controls.hop = m_hop;
          m_hop_buffer = m_coyote = {};
        }
        m_hop_buffer = std::max (seconds_t {}, m_hop_buffer - h);
        m_coyote = std::max (seconds_t {}, m_coyote - h);
      }
      if (m_hung) {
        controls.throttle = {};
        controls.steer = radians_t {};
        controls.skid = {};
        controls.wheelie = {};
        controls.boost_acceleration = m_hang.acceleration;
        controls.hung = true;
        controls.hang_forward = m_hang.forward;
        controls.hang_up = m_hang.up;
      }
      controls.wading = vehicle_rig::wading_depth (
        static_cast<float> (m_rigid->reference_position ()[1]) * u::m,
        m_water_level,
        m_rigid->rig ().ride_height (),
        m_rigid->scale ());

      // Keep a foot down while the newly mounted rider reads the map.
      // Only a parked bike can arm this. Coasting through zero speed
      // on a climb must never apply the brake.
      m_before_step = velocity ();
      if (m_parked || m_hill_hold) {
        const auto speed =
          length (velocity_value (m_before_step)) * u::m / u::s;
        m_hill_hold =
          grounded () && speed < .25f * u::m / u::s && !m_hung &&
          m_thrust == control_signal_t {} && m_yaw_target == radians_t {} &&
          m_skid == control_signal_t {} && m_wheelie == control_signal_t {} &&
          controls.hop == speed_t {} && m_boost_level == proportion_t {};
      }
      controls.parked = m_parked || m_hill_hold;
      m_rigid->prepare (controls, h);
    }

    void Vehicle::finish (seconds_t h) {
      m_rigid->finish (h);
      const position_t at = moppe::position (m_rigid->reference_position ());
      const meters_t height = y_of (at);

      if (m_rigid->grounded ()) {
        if (m_airborne_time > vehicle_rig::landing_airtime) {
          const direction_t n = m_rigid->ground_normal_at (plan (at));
          const speed_t approach =
            -dot (velocity_value (m_before_step), direction_value (n)) * u::m /
            u::s;
          m_impact = std::max (m_impact, std::max (speed_t {}, approach));
          // Boost-assisted landings are partly forgiven: the jets flare
          // on touchdown, or so the story goes.
          if (m_boost_flight)
            m_impact = speed_t (m_impact * vehicle_rig::boost_impact_share);
          m_fall_drop = m_fall_top - height;
        }
        if (m_boost_level <= 0)
          m_boost_flight = false;
        m_airborne_time = {};
        m_fall_top = height;
      } else {
        m_airborne_time += h;
        // A glide is no fall, however far down it ends.
        m_fall_top = m_hung ? height : std::max (m_fall_top, height);
      }
      m_impact = std::max (
        m_impact,
        speed_t (vehicle_rig::trunk_impact_share * m_rigid->trunk_hit ()));
      m_impact = std::max (m_impact, m_rigid->body_hit ());

      const radians_per_second_t wheel_rate = m_rigid->wheel_spin_rate ();
      m_wheel_spin = vehicle_rig::wrapped (m_wheel_spin + wheel_rate * h);

      // Pedalling, the rider keeps to a cadence of some eight radians a
      // second through the gears, from the lowest, which turns the wheel
      // a little slower than the crank, to the highest, three times as
      // fast; a wheel off the ground spins up to it. A single speed's
      // crank goes round with the wheel at its one gear.
      if (m_thrust > vehicle_rig::pedal_dead_zone && !m_hung && !m_parked) {
        constexpr radians_per_second_t pedalling = 8.0f * u::rad / u::s;
        const radians_per_second_t wheel = abs (wheel_rate);
        const scale_factor_t gear = m_rigid->rig ().gear_ratio;
        const radians_per_second_t cadence =
          gear > scale_factor_t {} && (m_rigid->rear_contact () ||
                                       wheel > vehicle_rig::freewheel_threshold)
            ? wheel / gear.numerical_value_in (one)
          : m_rigid->rear_contact ()
            ? radians_per_second_t (
                wheel /
                std::clamp (quantity_cast<scale_factor> (wheel / pedalling),
                            vehicle_rig::low_gear,
                            vehicle_rig::high_gear))
            : pedalling * m_thrust.numerical_value_in (one);
        m_crank = vehicle_rig::wrapped (m_crank + cadence * h);
      }
    }

    void Vehicle::set_boost (proportion_t boost, control_signal_t drive) {
      m_boost_input = clamp_proportion (boost);
      m_boost_drive = clamp_control (drive);
    }
  }
}
