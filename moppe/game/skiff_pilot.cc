#include <moppe/game/skiff_pilot.hh>

#include <moppe/game/lake_route.hh>
#include <moppe/mov/boat.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace helmsman {
    constexpr auto m = u::m;
    constexpr auto mps = u::m / u::s;
    constexpr auto stick = control_signal[one];

    // Ease off for a turn or the berth. The long tail cannot steer
    // without thrust. To slow down use a short burst
    // astern, then restore steerage once the bow has settled.
    control_signal_t throttle (speed_t speed, speed_t limit) {
      const auto error = scalar_value ((limit - speed) / (1.f * mps));
      if (error < -.54f)
        return -std::min (1.f, -error) * stick;
      return std::clamp (.18f * scalar_value (limit / (1.f * mps)) +
                           .77f * error,
                         .12f,
                         1.f) *
             stick;
    }
  }

  HelmOrder steer_crossing (const LakeRoute& route,
                            const mov::Boat& boat,
                            plan_extent_t period,
                            bool homeward,
                            std::size_t& next) {
    using namespace helmsman;
    const auto& line = route.points;
    if (line.size () < 2 || next == 0 || next >= line.size ())
      return {};
    const auto last = line.size () - 1;
    const auto point = [&] (std::size_t i) {
      return line[homeward ? last - i : i];
    };
    const auto here =
      terrain::nearest_image (plan (boat.position ()), point (next), period);
    const auto ahead = plan_unit_direction (
      plan (direction_value (spatial::level_dir (boat.forward ()))));
    const auto speed = length (plan (velocity_value (boat.velocity ()))) * mps;
    const auto bearing = [&] (plan_direction_t heading) {
      return dot (heading, ahead).numerical_value_in (one);
    };
    // Back clear first on the return. The propeller must have room
    // to swing before we turn the fine end towards open water.
    if (next == 1 && last > 1) {
      const auto out = direction_of (point (1) - point (0));
      if (bearing (out) < -.72f) {
        if (dot (here - point (0), out) < 13.f * m)
          return { -.85f * stick, {} };
        ++next;
      }
    }
    for (;;) {
      const auto leg = point (next) - point (next - 1);
      const auto len = length (leg);
      if (len < .01f * m)
        return {};
      const auto heading = direction_of (leg);
      const auto to = point (next) - here;
      const auto left = meters_t (dot (to, heading));
      const auto lateral = to - along (heading, left);
      const bool final = next == last;
      const auto lead = std::clamp (1.4f * u::s * speed, 3.5f * m, 8.f * m);
      if (!final && left < std::min (lead, len * .45f)) {
        ++next;
        continue;
      }
      // Allow for the tail swinging back and for propeller spool-up.
      // Ease off reverse as way comes off. A fixed braking point can
      // run the bow past the bollard or drive the boat away again.
      const meters_t stopping = speed * speed / (1.38f * mps / u::s);
      if (final && left < stopping + .08f * m && length (lateral) < .82f * m) {
        if (speed > .065f * mps)
          return { -.85f * stick, {} };
        return { .arrived = true };
      }

      // Sight several seconds along this reach. A short lookahead
      // close to the slip brings the hull parallel to the planks.
      const auto sightline = final || next + 1 == last
                               ? speed * 1.25f * u::s + 2.55f * m
                               : speed * 2.8f * u::s + 3.65f * m;
      const auto sight = std::max (2.9f * m, std::min (left, sightline));
      const auto want = direction_of (along (heading, sight) + lateral);
      const auto across = -spatial::left_of (ahead);
      const auto angle = std::atan2 (
        dot (want, across).numerical_value_in (one), bearing (want));
      const auto yaw = boat.state ().body.angular_velocity[1];
      const auto turn = bearing (want) < -.84f
                          ? 1.f
                          : std::clamp (2.25f * angle + 1.04f * yaw, -1.f, 1.f);
      auto limit = 7.f * mps;
      if (final || next + 1 == last) {
        const auto room =
          left + (final ? meters_t {} : length (point (last) - point (next)));
        limit = std::min (
          limit,
          (.78f * std::sqrt (std::max (.25f, meters_value (room)))) * mps);
      } else if (left < 32.f * m) {
        const auto exit = direction_of (point (next + 1) - point (next));
        const auto bend = dot (heading, exit).numerical_value_in (one);
        if (bend < .9f)
          limit = (2.88f + .092f * meters_value (left)) * mps;
      }
      if (std::abs (angle) > .67f)
        limit = std::min (limit, 2.4f * mps);
      const auto drive = throttle (speed, limit);
      return { drive,
               drive < control_signal_t {} ? control_signal_t {}
                                           : turn * stick };
    }
  }
}
