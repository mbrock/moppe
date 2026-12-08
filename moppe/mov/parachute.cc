#include <moppe/mov/parachute.hh>

#include <moppe/mov/box3d_vec.hh>

#include <algorithm>
#include <cmath>

namespace moppe::mov {
  namespace {
    namespace parachute_parts {
      // Parachute flight envelope: gentle, steerable, unmistakably floatier
      // and slower than the hang glider.
      constexpr speed_t cruise_forward = 6.2f * u::m / u::s;
      constexpr speed_t fast_forward = 10.5f * u::m / u::s;
      constexpr speed_t brake_forward = 1.6f * u::m / u::s;
      constexpr speed_t flare_forward = 1.0f * u::m / u::s;

      constexpr speed_t cruise_sink = 3.2f * u::m / u::s;
      constexpr speed_t fast_sink = 4.5f * u::m / u::s;
      constexpr speed_t flare_sink = 1.7f * u::m / u::s;

      constexpr radians_per_second_t turn_rate = 1.85f * u::rad / u::s;
      constexpr seconds_t bloom_time = 0.45f * u::s;

      // Shares the glider's prevailing wind so ridge soaring under canopy
      // matches the world's air.
      const velocity_t wind_velocity = velocity (Vec3 (3.2f, 0.0f, 1.4f));
      const direction_t wind_direction =
        unit_direction (normalized (velocity_value (wind_velocity)));
      constexpr meters_t wind_gradient_height = 25.0f * u::m;
      constexpr rate_of_climb_t ridge_lift_peak =
        4.5f * rate_of_climb_speed[u::m / u::s];
      constexpr meters_t ridge_band = 100.0f * u::m;
      constexpr proportion_t surface_wind_share = 0.3f * proportion[one];
    }
  }

  Parachute::Parachute (const map::SurfaceGeometry& surface)
      : m_surface (surface) {}

  void Parachute::deploy (position_t feet,
                          velocity_t inherited_velocity,
                          const direction_t& heading) {
    m_state = State {};
    if (std::isfinite (position_value (feet)[0]) &&
        std::isfinite (position_value (feet)[1]) &&
        std::isfinite (position_value (feet)[2]))
      m_state.position = feet;
    if (std::isfinite (velocity_value (inherited_velocity)[0]) &&
        std::isfinite (velocity_value (inherited_velocity)[1]) &&
        std::isfinite (velocity_value (inherited_velocity)[2]))
      m_state.velocity = inherited_velocity;
    const auto horizontal = [] (const Vec3& raw) {
      return Vec3 (raw[0], 0.0f, raw[2]);
    };
    const Vec3 h_raw = horizontal (direction_value (heading));
    const Vec3 chosen = std::isfinite (h_raw[0]) && std::isfinite (h_raw[2]) &&
                            length2 (h_raw) >= 1e-4f
                          ? h_raw
                          : horizontal (velocity_value (m_state.velocity));
    m_state.heading =
      unit_direction (std::isfinite (chosen[0]) && std::isfinite (chosen[2]) &&
                          length2 (chosen) > 1e-4f
                        ? normalized (chosen)
                        : Vec3 (0, 0, 1));
    m_state.opening = 0.05f * proportion[one];
    m_state.airspeed =
      length (velocity_value (m_state.velocity)) * moppe::airspeed[u::m / u::s];
    m_state.vertical_speed =
      speed_value (y_of (m_state.velocity)) * rate_of_climb_speed[u::m / u::s];
    m_state.landed = false;
  }

  meters_t Parachute::height_above_ground () const {
    return y_of (m_state.position) -
           ground_height (m_surface,
                          meters_value (x_of (m_state.position)),
                          meters_value (z_of (m_state.position))) *
             u::m;
  }

  rate_of_climb_t Parachute::ridge_lift (meters_t agl) const {
    namespace pp = parachute_parts;
    const direction_t n = unit_direction (
      normalized (map::ground_normal_at (m_surface, m_state.position)
                    .numerical_value_in (one)));
    const proportion_t upslope =
      std::max (
        0.0f,
        -(direction_value (n)[0] * direction_value (pp::wind_direction)[0] +
          direction_value (n)[2] * direction_value (pp::wind_direction)[2])) *
      proportion[one];
    const proportion_t height_fade =
      std::clamp (1.0f - (std::max (0.0f * u::m, agl) / pp::ridge_band)
                           .numerical_value_in (one),
                  0.0f,
                  1.0f) *
      proportion[one];
    return pp::ridge_lift_peak * upslope.numerical_value_in (one) *
           height_fade.numerical_value_in (one);
  }

  velocity_t Parachute::air_velocity () const {
    namespace pp = parachute_parts;
    const proportion_t share =
      std::clamp (quantity_cast<proportion> (height_above_ground () /
                                             pp::wind_gradient_height),
                  pp::surface_wind_share,
                  1.0f * proportion[one]);
    velocity_t air = pp::wind_velocity * share.numerical_value_in (one);
    velocity_value (air)[1] =
      m_state.air_mass_lift.numerical_value_in (u::m / u::s);
    return air;
  }

  bool Parachute::update (seconds_t dt, meters_t water_level) {
    namespace pp = parachute_parts;
    State& s = m_state;
    if (s.landed || !std::isfinite (seconds_value (dt)) || dt <= 0.0f * u::s)
      return s.landed;

    // Bloom open smoothly over bloom_time.
    const proportion_t opened =
      std::min (1.0f * proportion[one],
                s.opening + (dt / pp::bloom_time).numerical_value_in (one) *
                              proportion[one]);
    s.opening = opened;

    // Steer heading smoothly with A/D (stronger once canopy is inflated).
    const control_signal_t turn = clamp_control (s.turn);
    const radians_t yaw_step = -turn.numerical_value_in (one) * pp::turn_rate *
                               opened.numerical_value_in (one) * dt;
    s.heading = [&] {
      Vec3 h = Quaternion::rotate (
        direction_value (s.heading), Vec3 (0, 1, 0), yaw_step);
      h[1] = 0.0f;
      return unit_direction (length2 (h) > 1e-6f ? normalized (h)
                                                 : Vec3 (0, 0, 1));
    }();

    const meters_t agl = height_above_ground ();
    s.air_mass_lift = ridge_lift (agl);
    const velocity_t air = air_velocity ();

    // Desired air-relative velocity under the inflated canopy.
    const control_signal_t go = clamp_control (s.speed_control);
    speed_t want_fwd = pp::cruise_forward;
    speed_t want_sink = pp::cruise_sink;
    if (s.flare) {
      want_fwd = pp::flare_forward;
      want_sink = pp::flare_sink;
    } else if (go >= 0.0f * control_signal[one]) {
      const proportion_t share = go.numerical_value_in (one) * proportion[one];
      want_fwd = pp::cruise_forward + (pp::fast_forward - pp::cruise_forward) *
                                        share.numerical_value_in (one);
      want_sink = pp::cruise_sink + (pp::fast_sink - pp::cruise_sink) *
                                      share.numerical_value_in (one);
    } else {
      const proportion_t share = -go.numerical_value_in (one) * proportion[one];
      want_fwd = pp::cruise_forward + (pp::brake_forward - pp::cruise_forward) *
                                        share.numerical_value_in (one);
      want_sink = pp::cruise_sink + (pp::flare_sink - pp::cruise_sink) *
                                      (0.65f * share.numerical_value_in (one));
    }

    const velocity_t desired_air_vel =
      moppe::velocity (direction_value (s.heading) * speed_value (want_fwd) -
                       Vec3 (0.0f, speed_value (want_sink), 0.0f));
    const velocity_t desired_world = desired_air_vel + air;

    // Aerodynamic canopy drag pulls inherited freefall velocity onto the
    // canopy's steady glide, ramping in rapidly as the chute inflates.
    const damping_t horiz_rate =
      (1.2f + 2.8f * opened.numerical_value_in (one)) / u::s;
    const damping_t vert_rate = (0.8f + 5.8f * opened.numerical_value_in (one) *
                                          opened.numerical_value_in (one)) /
                                u::s;
    const blend_weight_t horiz_drag = smoothing_alpha (horiz_rate, dt);
    const blend_weight_t vert_drag = smoothing_alpha (vert_rate, dt);
    const speed_t vx =
      x_of (s.velocity) + (x_of (desired_world) - x_of (s.velocity)) *
                            horiz_drag.numerical_value_in (one);
    const speed_t vz =
      z_of (s.velocity) + (z_of (desired_world) - z_of (s.velocity)) *
                            horiz_drag.numerical_value_in (one);
    speed_t vy =
      y_of (s.velocity) + (y_of (desired_world) - y_of (s.velocity)) *
                            vert_drag.numerical_value_in (one);
    // Before full inflation, gravity still pulls during the opening beat.
    if (opened < 1.0f * proportion[one])
      vy -= (1.0f - opened.numerical_value_in (one)) * standard_gravity * dt;
    s.velocity = moppe::velocity (vx, vy, vz);

    s.position += quantity_cast<isq::position_vector> (s.velocity * dt);

    const velocity_t through = s.velocity - air;
    s.airspeed =
      length (velocity_value (through)) * moppe::airspeed[u::m / u::s];
    s.vertical_speed =
      speed_value (y_of (s.velocity)) * rate_of_climb_speed[u::m / u::s];

    // Pendulum sway: turning swings the rider outward and tilts the canopy;
    // flaring pitches the canopy back as the pilot swings forward.
    const radians_t roll_target = (0.32f * turn.numerical_value_in (one) *
                                   opened.numerical_value_in (one)) *
                                  u::rad;
    const radians_t pitch_target =
      ((s.flare ? -0.22f : 0.14f * go.numerical_value_in (one)) *
       opened.numerical_value_in (one)) *
      u::rad;
    const blend_weight_t sway_ease = smoothing_alpha (4.2f / u::s, dt);
    s.sway_roll +=
      (roll_target - s.sway_roll) * sway_ease.numerical_value_in (one);
    s.sway_pitch +=
      (pitch_target - s.sway_pitch) * sway_ease.numerical_value_in (one);

    // Touchdown on ground or deep water.
    const meters_t ground = ground_height (m_surface,
                                           meters_value (x_of (s.position)),
                                           meters_value (z_of (s.position))) *
                            u::m;
    const meters_t floor = std::isfinite (meters_value (water_level))
                             ? std::max (ground, water_level - 1.25f * u::m)
                             : ground;
    if (y_of (s.position) <= floor) {
      s.position = at_height (plan (s.position), floor);
      s.landed = true;
    }
    return s.landed;
  }
}
