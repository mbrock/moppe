#include <moppe/game/trail_drive.hh>

#include <moppe/game/machine.hh>
#include <moppe/shared/walker.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace parking {
    // All drive through mov::Car. Leave the long wheelbases, skis and
    // trailers to the driver. They have very different swept paths.
    bool car (Machine machine) {
      switch (machine) {
      case Machine::jeep:
      case Machine::caddy:
      case Machine::rally_car:
      case Machine::pickup:
      case Machine::police_car:
      case Machine::ice_cream_truck:
        return true;
      default:
        return false;
      }
    }

    constexpr auto rest = .16f * u::m / u::s;
    constexpr auto forward = 3.f * u::m / u::s;
    constexpr auto backward = 2.65f * u::m / u::s;
  }

  plan_position_t ParkingMove::sweep (position_t here,
                                      direction_t heading,
                                      speed_t speed) const {
    // Allow room for the axle, then the braking distance. The sweep
    // itself covers another tyre width beyond this segment.
    const auto travel =
      1.65f * u::m + speed * speed / (2.f * 6.5f * u::m / u::s / u::s);
    return plan (here) + plan (along (heading, reverse ? -travel : travel));
  }

  void ParkingMove::drive (InputFrame& input, speed_t speed) const {
    input.following_path = true;
    input.turn = turn;
    if (pace < .1f * u::m / u::s) {
      input.boost = 1.f * proportion[one];
      return;
    }
    const auto throttle = std::clamp (speed_value (pace - speed) * .87f,
                                      speed > 1.5f * u::m / u::s ? -1.f : 0.f,
                                      1.f);
    input.drive = (reverse ? -throttle : throttle) * control_signal[one];
  }

  std::optional<ParkingMove> ThreePointTurn::advance (Machine machine,
                                                      const RoadLead& lane,
                                                      direction_t heading,
                                                      speed_t speed) {
    using namespace parking;
    if (m_phase == Phase::done)
      return {};
    const auto& d = plan_value (lane.way);
    const auto yaw =
      -yaw_between (heading, unit_direction (Vec3 (d.x (), 0, d.z ())));
    const auto error = abs (yaw);
    if (m_phase == Phase::enter) {
      // Only consider a manoeuvre on joining. A later bend or junction
      // must never suddenly ask a moving driver to reverse.
      if (!car (machine) || lane.across > 4.2f * u::m ||
          lane.end < 3.f * u::m) {
        m_phase = Phase::done;
        return {};
      }
      // A parked car can face across a bridge. A forward arc would
      // carry its centre R (1 - cos yaw) towards the opposite rail.
      // Reserve room for the wheels, using the full-lock turning radius
      // of these short cars (about 1.6 times the wheelbase).
      const auto direct = std::copysign (1.f, radians_value (yaw));
      const auto& tyres = machine_kind (machine).tyres;
      const auto radius = 1.6f * (z_of (tyres.front) - z_of (tyres.rear));
      const auto travel = radius * (1.f - std::cos (radians_value (error)));
      const auto room = 1.65f * u::m + direct * lane.lateral;
      const bool tight = speed < 1.5f * u::m / u::s &&
                         lane.across < 2.2f * u::m && travel > room &&
                         error > .68f * u::rad;
      if (!tight && error < 2.14f * u::rad) {
        m_phase = Phase::done;
        return {};
      }
      // Use the short way round. Only when pointed almost straight
      // back does the driver's side of the road decide which way.
      const auto inward = lane.lateral > .15f * u::m ? 1.f : -1.f;
      m_lock = (error > 2.76f * u::rad ? inward : direct) * control_signal[one];
      m_phase = Phase::across;
    }
    // Make room behind us even if we started right against the verge.
    // Wait for the tyres before selecting reverse and again before drive.
    const auto across = -input_value (m_lock) * lane.lateral;
    if (m_phase == Phase::across &&
        ((error < 2.14f * u::rad && across >= .35f * u::m) ||
         across > 1.36f * u::m))
      m_phase = Phase::brake;
    if (m_phase == Phase::brake && speed < rest)
      m_phase = Phase::reverse;
    if (m_phase == Phase::reverse &&
        (error < .77f * u::rad || across < -1.4f * u::m))
      m_phase = Phase::stop;
    if (m_phase == Phase::stop && speed < rest) {
      m_phase = Phase::done;
      return {};
    }
    const bool back = m_phase == Phase::reverse || m_phase == Phase::stop;
    const auto pace = back ? backward : forward;
    const auto ratio = scalar_value (pace / std::max (speed, pace));
    const auto turn = (back ? -m_lock : m_lock) * (ratio * ratio);
    const bool brake = m_phase == Phase::brake || m_phase == Phase::stop;
    return ParkingMove { turn, brake ? speed_t {} : pace, back };
  }

  std::optional<ParkingMove> ParkAtPin::advance (Machine machine,
                                                 const RideAim& aim,
                                                 speed_t speed,
                                                 bool joining) {
    using namespace parking;
    if ((!aim.stopping && !joining) || aim.road || aim.arrived (speed)) {
      m_phase = Phase::enter;
      return {};
    }
    if (m_phase == Phase::done || !car (machine))
      return {};
    const auto error = abs (aim.angle);
    const auto sine = std::sin (radians_value (error));
    // For a constant-radius turn the chord to a pin at angle a is
    // 2 R sin(a). Inside that circle the pin will pass us on the side.
    if (m_phase == Phase::enter) {
      // The entry is a little way up the road. When parked facing
      // away, line up first to avoid a large loop across the verge.
      const auto limit = (joining ? 16.f : 11.f) * u::m;
      const bool behind = error > 1.85f * u::rad && aim.range < limit;
      if (joining && (!behind || speed > 1.5f * u::m / u::s))
        return {};
      if (!behind && (error < .45f * u::rad || aim.range >= 7.5f * u::m * sine))
        return {};
      m_phase = Phase::brake;
    }
    if (m_phase == Phase::brake) {
      if (speed >= rest)
        return ParkingMove {};
      m_lock = (aim.angle > radians_t {} ? 1.f : -1.f) * control_signal[one];
      // Allow for the longer swept arc of the rear bumper. At full
      // lock these cars turn on roughly twice their wheelbase.
      const auto& tyres = machine_kind (machine).tyres;
      const auto wheelbase = z_of (tyres.front) - z_of (tyres.rear);
      // Only a parking place can be approached tail first.
      const bool back_in = !joining && error > 2.36f * u::rad &&
                           aim.range > 4.2f * wheelbase * sine;
      m_phase = back_in ? Phase::reverse : Phase::line_up;
    }
    if (m_phase == Phase::reverse && error >= 1.3f * u::rad) {
      const auto lock = std::min (1.f, 2.f * (PI - radians_value (error)));
      const auto turn = std::copysign (lock, radians_value (aim.angle));
      return ParkingMove { turn * control_signal[one],
                           std::min (forward, aim.stopping_speed ()),
                           true };
    }
    const auto aligned = (joining ? .75f : .43f) * u::rad;
    if (m_phase == Phase::line_up && error > aligned &&
        input_value (m_lock) * aim.angle > radians_t {})
      return ParkingMove { -m_lock, backward, true };
    m_phase = Phase::stop;
    if (speed >= rest)
      return ParkingMove { -m_lock, {}, true };
    // Finish with the normal forward controller. One attempt per pin.
    m_phase = Phase::done;
    return {};
  }
}
