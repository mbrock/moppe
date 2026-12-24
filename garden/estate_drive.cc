#include "estate_drive.hh"
#include "survey.hh"

#include <moppe/mov/ground_patch.hh>

namespace moppe::garden {
  namespace {
    // Keep the road estate's suspension and running gear, with the silver
    // car's footprint and a less powerful civilian engine.
    mov::CarRig estate_rig () {
      auto rig = mov::police_car_rig;
      rig.wheel_radius = EstateDrive::wheel_radius;
      rig.axle = EstateDrive::wheelbase / 2;
      rig.front_track = rig.rear_track = .8f * u::m;
      rig.boxes[0] = { spatial_extent_in_metres (Vec3 (.93f, .335f, 2.45f)),
                       displacement (Vec3 (0, .19f, 0)) };
      rig.engine_force = 8000.f * u::N;
      rig.engine_power = 140.f * u::kW;
      return rig;
    }

    constexpr meters_t dry = -10000.f * u::m;
  }

  EstateDrive::EstateDrive (const Survey& site,
                            const mov::TrunkField& field,
                            game::SiteFrame start)
      : m_car (mov::SampledGround { .25f * u::m,
                                    [&site] (plan_position_t at) {
                                      return site.walking_level (at);
                                    } },
               estate_rig (),
               field,
               start.at,
               start.forward) {
    // Car::place starts level above the highest wheel. Seat the springs
    // on the slope before the first frame with the driver inside.
    m_car.update (.5f * u::s, dry);
    m_car.set_parked (false);
  }

  void EstateDrive::advance (seconds_t dt,
                             control_signal_t throttle,
                             control_signal_t steer,
                             bool brake) {
    m_car.set_drive (throttle);
    m_car.set_turn (steer);
    m_car.set_brake (brake);
    m_car.update (dt, dry);
  }

  game::SiteFrame EstateDrive::ground () const {
    return { m_car.point (displacement (0.f * u::m, -wheel_radius, 0.f * u::m)),
             m_car.forward () };
  }

  speed_t EstateDrive::speed () const {
    return dot (velocity_value (m_car.velocity ()),
                direction_value (m_car.forward ())) *
           u::m / u::s;
  }

  direction_t EstateDrive::up () const {
    return m_car.up ();
  }

  radians_t EstateDrive::steer () const {
    return m_car.steer ();
  }
}
