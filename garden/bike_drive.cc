#include "bike_drive.hh"
#include "survey.hh"

#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_patch.hh>

#include <algorithm>

namespace moppe::garden {
  namespace {
    position_t axle_midpoint (const Survey& site, game::SiteFrame start) {
      const auto at = plan (start.at);
      const auto offset =
        plan (along (start.forward, mov::trail90_rig.half_wheelbase));
      const auto high = std::max (site.walking_level (at + offset),
                                  site.walking_level (at - offset));
      return at_height (at, high + BikeDrive::wheel_radius);
    }
  }

  BikeDrive::BikeDrive (const Survey& site,
                        const mov::TrunkField& field,
                        game::SiteFrame start)
      : m_bike (mov::SampledGround { .25f * u::m,
                                     [&site] (plan_position_t at) {
                                       return site.walking_level (at);
                                     } },
                {},
                field,
                axle_midpoint (site, start),
                start.forward) {
    // Start level on the higher wheel and settle onto the slope.
    advance (.5f * u::s, {}, {}, true);
  }

  void BikeDrive::advance (seconds_t dt,
                           control_signal_t throttle,
                           control_signal_t steer,
                           bool brake) {
    mov::RigidBikeControls controls;
    controls.throttle = brake ? -1.f * control_signal[one] : throttle;
    controls.allow_reverse = !brake;
    // Match Vehicle's handlebar range and response, also on long frames.
    const radians_t target = 90.f * u::deg * steer.numerical_value_in (one);
    mov::in_substeps (dt, [&] (seconds_t h) {
      m_yaw += radians_t ((target - m_yaw) * smoothing_alpha (18.f / u::s, h));
      controls.steer = m_yaw;
      m_bike.step (controls, h);
      m_spin += m_bike.wheel_spin_rate () * h;
    });
  }

  game::SiteFrame BikeDrive::ground () const {
    const auto at =
      m_bike.reference_position () - m_bike.up () * meters_value (wheel_radius);
    return { position (at), unit_direction (m_bike.forward ()) };
  }

  speed_t BikeDrive::speed () const {
    return dot (m_bike.velocity (), m_bike.forward ()) * u::m / u::s;
  }

  direction_t BikeDrive::up () const {
    return unit_direction (m_bike.up ());
  }

  radians_t BikeDrive::steer () const {
    return m_bike.steer_angle ();
  }
}
