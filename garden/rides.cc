#include "garden.hh"
#include "house.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  using u::m;
  using u::s;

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
    if (kind == Ride::car)
      m_car = std::make_unique<EstateDrive> (
        m_site, m_person.obstacles (), frames[0]);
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
    m_view.pitch = -14.f * u::deg;
    m_inside = {};
  }

  void Garden::dismount () {
    auto& ride = m_christmas->rides[int (*m_view.riding)];
    if (abs (ride.speed) > 1.f * m / s)
      return say ("Bromsa först!");
    m_person.parked (parking ());
    for (int angle : { 90, -90, 180, 0 }) {
      auto dir = spatial::bearing (ride.heading + angle * u::deg);
      auto at =
        ride.at + plan (along (dir, abs (angle) == 90 ? 1.8f * m : 3.f * m));
      if (m_person.step_off (at, ride.heading)) {
        m_car.reset ();
        m_christmas->chassis.reset ();
        m_christmas->roof = unit_direction ({ 0, 1, 0 });
        m_christmas->steer = {};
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

  void Garden::drive (seconds_t dt, int throttle, int steering) {
    const auto kind = *m_view.riding;
    auto& ride = m_christmas->rides[int (kind)];
    auto gas =
      throttle ? float (throttle) * control_signal[one] : m_stick.drive;
    auto steer =
      steering ? float (steering) * control_signal[one] : m_stick.steer;
    const bool brake = m_held.contains (Key::Space);
    if (m_car) {
      m_car->advance (dt, gas, steer, brake);
      const auto frame = m_car->ground ();
      m_christmas->chassis = frame;
      m_christmas->roof = m_car->up ();
      m_christmas->steer = m_car->steer ();
      const auto d = direction_value (frame.forward);
      ride.heading = degrees_t (std::atan2 (d[0], -d[2]) * u::rad);
      ride.at = plan (frame.at);
      ride.speed = m_car->speed ();
      ride.travel += ride.speed * dt;
      return;
    }
    const auto limit = (kind == Ride::horse ? 7.f : 14.f) * m / s;
    const auto amount = brake ? 0.f : gas.numerical_value_in (one);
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
