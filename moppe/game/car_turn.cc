#include <moppe/game/trail_drive.hh>

#include <moppe/game/machine.hh>
#include <moppe/game/walker.hh>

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
    const auto error =
      abs (yaw_between (heading, unit_direction (Vec3 (d.x (), 0, d.z ()))));
    if (m_phase == Phase::enter) {
      // Only a new road choice can request an about-turn. Don't try
      // to reverse through an ordinary bend or a junction later on.
      if (!car (machine) || error < 2.35f * u::rad ||
          lane.across > 4.2f * u::m || lane.end < 3.f * u::m) {
        m_phase = Phase::done;
        return {};
      }
      m_lock = (lane.lateral > .15f * u::m ? 1.f : -1.f) * control_signal[one];
      m_phase = Phase::across;
    }
    // Turn roughly a third of the way on each lock. Stop sooner when
    // starting off centre. Wait for the tyres before selecting reverse.
    const auto across = -input_value (m_lock) * lane.lateral;
    if (m_phase == Phase::across &&
        (error < 2.14f * u::rad || across > 1.36f * u::m))
      m_phase = Phase::brake;
    if (m_phase == Phase::brake && speed < rest)
      m_phase = Phase::reverse;
    if (m_phase == Phase::reverse &&
        (error < 1.32f * u::rad || across < -1.4f * u::m))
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

  std::optional<ParkingMove>
  ParkAtPin::advance (Machine machine, const RideAim& aim, speed_t speed) {
    using namespace parking;
    if (!aim.stopping || aim.road || aim.arrived (speed)) {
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
      const bool behind = error > 1.85f * u::rad && aim.range < 11.f * u::m;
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
      m_phase = error > 2.36f * u::rad && aim.range > 4.2f * wheelbase * sine
                  ? Phase::reverse
                  : Phase::line_up;
    }
    if (m_phase == Phase::reverse && error >= 1.3f * u::rad) {
      const auto lock = std::min (1.f, 2.f * (PI - radians_value (error)));
      const auto turn = std::copysign (lock, radians_value (aim.angle));
      return ParkingMove { turn * control_signal[one],
                           std::min (forward, aim.stopping_speed ()),
                           true };
    }
    if (m_phase == Phase::line_up && error > .43f * u::rad &&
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
