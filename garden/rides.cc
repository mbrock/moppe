#include "garden.hh"
#include "house.hh"

#include <moppe/game/machine.hh>
#include <moppe/game/ride_view.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  using u::m;
  using u::s;

  static game::SeatView ride_view (Ride kind) {
    if (kind == Ride::horse)
      return { .pivot_height = 1.65f * m,
               .distance = 6.f * m,
               .nearest = 1.8f * m,
               .elevation = 15.f * u::deg };
    return game::machine_kind (kind == Ride::car ? game::Machine::police_car
                                                 : game::Machine::bike)
      .view;
  }

  std::array<game::SiteFrame, 3> Garden::parking () const {
    std::array<game::SiteFrame, 3> frames;
    for (int i = 0; i < 3; ++i) {
      const auto& ride = m_christmas->rides[i];
      frames[i] = { m_site.on_ground (ride.at),
                    spatial::bearing (ride.heading) };
    }
    return frames;
  }

  std::optional<Ride> Garden::ride_hit () const {
    if (!m_view.outings || !m_view.on_foot () || riding () ||
        m_person.indoors ())
      return {};
    const auto frame = camera ();
    const auto ray = frame.ray (m_x, m_y);
    const auto frames = parking ();
    auto nearest = 32.f * m;
    std::optional<Ride> found;
    auto test = [&] (Ride kind,
                     meters_t width,
                     meters_t back,
                     meters_t front,
                     meters_t height) {
      auto hit = hit_box (
        frames[int (kind)], frame.eye, ray, width / 2, back, front, height);
      if (hit && *hit < nearest) {
        found = kind;
        nearest = *hit;
      }
    };
    // A tap above the low bonnet can belong to the bike behind it.
    test (Ride::car, 1.86f * m, -2.45f * m, 2.45f * m, .9f * m);
    test (Ride::car, 1.68f * m, -2.2f * m, 1.04f * m, 1.51f * m);
    test (Ride::bike, .96f * m, -1.15f * m, 1.15f * m, 1.3f * m);
    test (Ride::horse, .96f * m, -1.15f * m, 1.15f * m, 2.f * m);
    if (found) {
      auto wall = m_world.pick (frame.eye, ray, camera_visibility ());
      if (wall.kind != Block::clear && wall.distance < nearest)
        return {};
      if (auto ground = m_site.pick (frame.eye, ray);
          ground && (*ground - frame.eye).magnitude () < nearest)
        return {};
    }
    return found;
  }

  void Garden::approach (Ride kind, bool mount) {
    if (m_person.water ().carrying () || m_person.water ().gesture)
      return say ("Lägg undan redskapen först.");
    cancel ();
    const auto frame = parking ()[int (kind)];
    const auto side = (kind == Ride::car ? 1.55f : 1.05f) * m;
    const auto near =
      x_of (frame.local (m_person.feet (), {})) < meters_t {} ? -side : side;
    for (auto dx : { near, -near }) {
      auto at =
        frame.ground ().world (dx, kind == Ride::car ? .305f * m : meters_t {});
      if (m_person.walk (at)) {
        if (mount)
          m_boarding = kind;
        return;
      }
    }
    say ("Ingen fri väg fram. Prova från andra sidan.");
  }

  void Garden::board (Ride kind) {
    m_boarding.reset ();
    const auto frames = parking ();
    if (length (plan (m_person.feet ()) - plan (frames[int (kind)].at)) >
        2.f * m)
      return;
    m_person.parked (frames, kind);
    if (kind != Ride::horse) {
      if (!m_fleet)
        m_fleet = std::make_unique<SurveyFleet> (
          m_site, m_person.obstacles (), frames[0], frames[1]);
      m_fleet->mount (kind);
      read_fleet ();
    }
    m_driver.clear ();
    m_held.clear ();
    m_down = false;
    m_trigger.reset ();
    m_inspect = {};
    m_view.mode = Mode::garden;
    m_view.hud = true;
    m_view.help = false;
    m_view.water = false;
    m_view.layer = Layer::terrain;
    m_reset = true;
    m_view.riding = kind;
    m_orbit = {};
    const auto view = ride_view (kind);
    m_view.pitch = -view.elevation;
    m_inside = {};
    m_chase = game::ChaseCamera (view.elevation, view.distance);
    m_widening = game::ride_widening ({});
    follow_ride ({});
  }

  void Garden::dismount () {
    auto& ride = m_christmas->rides[int (*m_view.riding)];
    const auto moving = [] (const auto& body) {
      return !body.grounded () || magnitude (body.velocity ()) > 1.f * m / s;
    };
    if (m_view.riding == Ride::car ? moving (m_fleet->car ())
        : on_bike ()               ? moving (m_fleet->bike ())
                                   : abs (ride.speed) > 1.f * m / s)
      return say ("Bromsa först!");
    m_person.parked (parking ());
    for (int angle : { 90, -90, 180, 0 }) {
      auto dir = spatial::bearing (ride.heading + angle * u::deg);
      auto at =
        ride.at + plan (along (dir, abs (angle) == 90 ? 1.8f * m : 3.f * m));
      if (m_person.step_off (at, ride.heading)) {
        if (m_fleet)
          m_fleet->mount ({});
        m_driver.clear ();
        ride.speed = {};
        m_held.clear ();
        m_down = false;
        m_reset = true;
        m_view.riding.reset ();
        m_view.target = at;
        m_view.heading = ride.heading;
        m_view.pitch = -23.f * u::deg;
        m_view.distance = 7.4f * m;
        return;
      }
    }
    m_person.parked (parking (), m_view.riding);
    say ("Stanna på en öppnare plats.");
  }

  void Garden::follow_ride (seconds_t dt) {
    const auto& ride = m_christmas->rides[int (*m_view.riding)];
    const auto frame = ride.chassis.value_or (game::SiteFrame {
      m_site.on_ground (ride.at), spatial::bearing (ride.heading) });
    const auto view = ride_view (*m_view.riding);
    auto at = frame.at;
    auto motion =
      velocity (direction_value (frame.forward) * speed_value (ride.speed));
    if (m_view.riding == Ride::car) {
      at = m_fleet->car ().position ();
      motion = m_fleet->car ().velocity ();
    } else if (on_bike ()) {
      at = m_fleet->bike ().position ();
      motion = m_fleet->bike ().velocity ();
    }
    const auto base = view.elevation;
    m_look_idle = m_down ? seconds_t {} : m_look_idle + dt;
    const auto aside = std::max (abs (m_orbit), abs (m_view.pitch + base));
    const auto speed = magnitude (motion);
    const auto settle = game::settle_glance (aside, m_look_idle, speed, dt)
                          .numerical_value_in (one);
    m_orbit -= m_orbit * settle;
    m_view.pitch -= (m_view.pitch + base) * settle;
    m_widening += (game::ride_widening (speed) - m_widening) *
                  smoothing_alpha (4.5f / s, dt).numerical_value_in (one);
    m_chase.frame (base, view.distance, view.nearest);
    m_chase.aim (m_orbit, -m_view.pitch - base);
    m_chase.update (at_height (plan (at), y_of (at) + view.pivot_height),
                    frame.forward,
                    motion,
                    dt);
    m_chase.limit (m_person.ground (), dt);
    m_chase.keep_clear (m_person.obstacles ());
  }

  void Garden::read_fleet () {
    const auto read =
      [&] (Ride kind, const auto& body, meters_t radius) -> RunningGear& {
      auto& ride = m_christmas->rides[int (kind)];
      ride.chassis =
        game::SiteFrame { body.point (displacement ({}, -radius, {})),
                          body.forward () };
      ride.roof = body.up ();
      const auto d = direction_value (body.forward ());
      ride.heading = degrees_t (std::atan2 (d[0], -d[2]) * u::rad);
      ride.at = plan (ride.chassis->at);
      ride.speed = dot (velocity_value (body.velocity ()), d) * m / s;
      ride.gear.spin = body.wheel_spin ();
      return ride.gear;
    };
    const auto& car = m_fleet->car ();
    auto& wheels = read (Ride::car, car, car.rig ().wheel_radius);
    wheels.steer = car.steer ();
    for (int i = 0; i < 4; ++i)
      wheels.drop[i] = car.wheel_drop (i);
    const auto& bike = m_fleet->bike ();
    auto& fork = read (Ride::bike, bike, mov::RigidBike::ride_height);
    fork.steer = bike.fork_angle ();
    fork.drop = { bike.front_wheel_drop (), bike.rear_wheel_drop () };
  }

  void Garden::drive (seconds_t dt) {
    const auto input = m_driver.take_frame (dt);
    if (input.look_yaw != radians_t {} || input.look_pitch != radians_t {}) {
      m_look_idle = {};
      m_orbit += degrees_t (input.look_yaw);
      m_view.pitch = std::clamp (degrees_t (m_view.pitch + input.look_pitch),
                                 -77.f * u::deg,
                                 12.f * u::deg);
    }
    if (m_view.riding != Ride::horse) {
      m_fleet->advance (dt, input);
      return read_fleet ();
    }
    auto& ride = m_christmas->rides[int (Ride::horse)];
    const auto steer = input.turn;
    const auto limit = 7.f * m / s;
    const auto amount = game::input_value (input.boost) > .1f
                          ? 0.f
                          : game::input_value (input.drive);
    const auto target = (amount < 0 ? 3.f * m / s : limit) * amount;
    const auto step = (amount == 0 ? 10.f : 6.f) * m / s / s * dt;
    ride.speed += std::clamp (target - ride.speed, -step, step);
    if (ride.speed == speed_t {})
      return;
    auto turn =
      std::clamp (scalar_value (ride.speed / (3.f * m / s)), -1.f, 1.f);
    ride.heading +=
      steer.numerical_value_in (one) * turn * 78.f * u::deg / s * dt;
    const auto forward = spatial::bearing (ride.heading);
    const auto distance = ride.speed * dt;
    const int n =
      std::max (1, int (std::ceil (meters_value (abs (distance)) / .32f)));
    const auto radius = .42f * m;
    for (int i = 0; i < n; ++i) {
      auto next = ride.at + plan (along (forward, distance / n));
      if (!m_site.clear (next, radius) ||
          abs (m_site.level (next) - m_site.level (ride.at)) > .24f * m ||
          std::ranges::any_of (m_christmas->rides, [&] (const auto& other) {
            return &other != &ride && length (next - other.at) < 1.7f * m;
          })) {
        ride.speed = {};
        break;
      }
      ride.travel += distance / n;
      ride.at = next;
    }
  }
}
