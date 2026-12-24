#pragma once

#include <moppe/mov/rigid_bike.hh>
#include <moppe/shared/site_frame.hh>

namespace moppe::garden {
  struct Survey;

  // One mount. The survey and the field (without this bike) must outlive it.
  class BikeDrive {
  public:
    static constexpr meters_t wheel_radius = mov::RigidBike::ride_height;

    BikeDrive (const Survey&, const mov::TrunkField&, game::SiteFrame start);
    void advance (seconds_t dt,
                  control_signal_t throttle,
                  control_signal_t steer,
                  bool brake);

    // One tyre radius below the chassis' nominal axle midpoint.
    game::SiteFrame ground () const;
    speed_t speed () const;
    direction_t up () const;
    radians_t steer () const;
    velocity_t velocity () const {
      return moppe::velocity (m_bike.velocity ());
    }
    radians_t spin () const {
      return m_spin;
    }

    // Travel from static sag, positive down along the chassis.
    meters_t front_extension () const {
      return m_bike.front_extension ();
    }
    meters_t rear_extension () const {
      return m_bike.rear_extension ();
    }

  private:
    mov::RigidBike m_bike;
    radians_t m_yaw {};
    radians_t m_spin {};
  };
}
