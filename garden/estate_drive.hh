#pragma once

#include <moppe/mov/car.hh>
#include <moppe/shared/site_frame.hh>

namespace moppe::garden {
  struct Survey;

  // One mount. The survey and the field (without this car) must outlive it.
  class EstateDrive {
  public:
    static constexpr meters_t wheel_radius = .345f * u::m;
    static constexpr meters_t wheelbase = 2.92f * u::m;

    EstateDrive (const Survey&, const mov::TrunkField&, game::SiteFrame start);
    void advance (seconds_t dt,
                  control_signal_t throttle,
                  control_signal_t steer,
                  bool brake);

    // Nominal tyre contact plane, including suspension and chassis motion.
    game::SiteFrame ground () const;
    speed_t speed () const;
    direction_t up () const;
    radians_t steer () const;
    const mov::Car& car () const {
      return m_car;
    }

  private:
    mov::Car m_car;
  };
}
