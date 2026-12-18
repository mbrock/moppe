#include <moppe/game/dust.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    constexpr int particle_limit = 500;
  }

  Dust::Dust () {
    // At worst every live particle came from a separate emission.
    m_emissions.reserve (particle_limit);
  }

  void Dust::draw_powder (render::DrawList& dl, const FrameEnv& env) const {
    // A cloudlet is a lit dome in the camera plane. Its optical depth
    // falls to zero at the rim. The chips are smaller, sharp facets and
    // fall much faster. Both move in world space, not with the camera.
    render::DrawState draw;
    draw.blend = true;
    draw.depth_write = false;
    draw.cull = false;
    dl.state (draw);
    dl.begin (render::Prim::Triangles);
    for (const Emission& e : m_emissions) {
      if (!e.style.powder || !(e.style.lifetime > 0.0f * u::s) ||
          !std::isfinite (seconds_value (e.style.lifetime)) ||
          !(e.style.size > 0.0f * u::m) ||
          !std::isfinite (meters_value (e.style.size)))
        continue;
      const seconds_t age = m_logical_time - e.birth_time;
      if (!std::isfinite (seconds_value (age)))
        continue;
      const auto phase = std::clamp (
        (age / (0.9f * e.style.lifetime)).numerical_value_in (one), 0.0f, 1.0f);
      const bool chip = e.style.flake;
      for (unsigned i = 0; i < e.particle_count; ++i) {
        const auto n = std::uint32_t (e.id * 67 + i);
        const velocity_t scatter =
          velocity (Vec3 (hash_lane (n, 0) - 0.5f,
                          hash_lane (n, 1) - 0.35f,
                          hash_lane (n, 2) - 0.5f) *
                    (3.0f * e.style.spread.numerical_value_in (one)));
        // Chips follow a ballistic arc. The cloud entrains still air,
        // losing most of its horizontal motion as it opens out.
        const auto drift = chip ? age : age * (1.f - .39f * phase);
        const displacement_t travel =
          quantity_cast<isq::displacement> ((e.velocity + scatter) * drift);
        const meters_t fall = 0.5f * e.style.downward_acceleration * age * age;
        const position_t centre =
          e.position +
          quantity_cast<isq::position_vector> (
            travel - along (unit_direction (Vec3 (0, 1, 0)), fall));
        const auto camera = centre - env.camera_pos;
        const meters_t size = e.style.size * (.72f + .56f * hash_lane (n, 3)) *
                              (chip ? 1.f : .53f + phase * 1.21f);
        const auto depth =
          dot (direction_value (env.cam_forward), displacement_value (camera)) *
          u::m;
        // A chase camera can overtake its own plume. Stop drawing
        // those puffs before they cover half the screen.
        if (depth <= .12f * u::m || depth <= 2.25f * size)
          continue;
        const meters_t radius = std::min (size, .17f * depth);
        const auto clear =
          smoothstep (.12f, .40f, meters_value (depth)) *
          smoothstep (2.25f, 5.85f, scalar_value (depth / size));
        const auto spin = hash_lane (n, 4);
        const radians_t angle =
          (spin * 6.28f + phase * (chip ? 5.2f : .45f)) * u::rad;
        const auto up = Vec3 (0, 1, 0);
        const auto sun = direction_value (env.sun_dir);
        if (chip) {
          // A tumbling shard catches the sun with its broad face. One
          // scalene triangle per chip keeps large landings inexpensive.
          const auto axis =
            env.cam_right * libm::cos (angle) + env.cam_up * libm::sin (angle);
          const auto cross =
            env.cam_up * libm::cos (angle) - env.cam_right * libm::sin (angle);
          const auto width = .20f + .65f * std::abs (libm::cos (2.f * angle));
          dl.normal (unit_direction (normalized (
            .58f * up + .16f * sun + .78f * direction_value (axis))));
          dl.color (e.color, clear * (1.f - phase * phase) * proportion[one]);
          const auto point = [&] (meters_t x, meters_t y) {
            dl.vertex (centre + quantity_cast<isq::position_vector> (
                                  along (axis, x) + along (cross, width * y)));
          };
          point (1.2f * radius, {});
          point (-.44f * radius, .72f * radius);
          point (-.82f * radius, -.62f * radius);
          continue;
        }
        // Keep a cool, dense core in the lee of each puff, and grade
        // towards a sunlit rim. Break up the outline as it expands.
        const auto lit = normalized (up + .47f * sun);
        const auto inner = unit_direction (normalized (
          .74f * up - .45f * sun +
          .34f * direction_value (env.cam_right) * (2.f * spin - 1.f)));
        const auto alpha =
          (.49f + .20f * spin) * clear * (1.f - phase) * proportion[one];
        struct Edge {
          position_t at;
          direction_t normal;
        };
        std::array<Edge, 7> rim;
        for (size_t j = 0; j < rim.size (); ++j) {
          const auto a = angle + (2.f * PI * j / rim.size ()) * u::rad;
          const auto ray =
            env.cam_right * libm::cos (a) + env.cam_up * libm::sin (a);
          const auto reach = radius * (.86f + .35f * hash_lane (n, j + 5));
          rim[j] = {
            centre + quantity_cast<isq::position_vector> (along (ray, reach)),
            unit_direction (normalized (lit + .62f * direction_value (ray)))
          };
        }
        for (size_t j = 0; j < rim.size (); ++j) {
          dl.normal (inner);
          dl.color (e.color, alpha);
          dl.vertex (centre);
          dl.color (DisplayColor (1.f, 1.f, 1.f), proportion_t {});
          for (auto k : { j, (j + 1) % rim.size () }) {
            dl.normal (rim[k].normal);
            dl.vertex (rim[k].at);
          }
        }
      }
    }
    dl.end ();
  }

  Dust::State Dust::state () const {
    return { m_emissions, m_next_id, m_logical_time };
  }

  void Dust::restore (const State& state) {
    m_emissions = state.emissions;
    m_next_id = state.next_id;
    m_logical_time = state.logical_time;
  }

  void
  Dust::emit (position_t pos, velocity_t vel, int count, DisplayColor color) {
    emit (pos, vel, count, color, Style ());
  }

  void Dust::emit (position_t pos,
                   velocity_t vel,
                   int count,
                   DisplayColor color,
                   const Style& style) {
    if (!std::isfinite (position_value (pos)[0]) ||
        !std::isfinite (position_value (pos)[1]) ||
        !std::isfinite (position_value (pos)[2]) ||
        !std::isfinite (velocity_value (vel)[0]) ||
        !std::isfinite (velocity_value (vel)[1]) ||
        !std::isfinite (velocity_value (vel)[2]) ||
        !(style.lifetime > 0.0f * u::s) ||
        !std::isfinite (seconds_value (style.lifetime)) ||
        !(style.size > 0.0f * u::m) ||
        !std::isfinite (meters_value (style.size)) ||
        !std::isfinite (style.spread.numerical_value_in (one)) ||
        !std::isfinite (style.downward_acceleration.numerical_value_in (
          u::m / pow<2> (u::s))))
      return;
    std::size_t live_particles = 0;
    for (const Emission& emission : m_emissions)
      live_particles += emission.particle_count;
    const int available =
      std::max (0, particle_limit - static_cast<int> (live_particles));
    const int accepted = std::clamp (count, 0, available);
    if (accepted == 0)
      return;
    for (int remaining = accepted; remaining > 0;) {
      Emission emission;
      emission.id = m_next_id++;
      emission.birth_time = m_logical_time;
      emission.position = pos;
      emission.velocity = vel;
      emission.color = color;
      emission.style = style;
      emission.particle_count =
        static_cast<uint32_t> (std::min (remaining, 64));
      m_emissions.push_back (emission);
      remaining -= emission.particle_count;
    }
  }

  void Dust::update (seconds_t dt) {
    if (!std::isfinite (seconds_value (dt)) || dt < 0.0f * u::s)
      return;
    m_logical_time += dt;
    std::erase_if (m_emissions, [this] (const Emission& emission) {
      return !(emission.style.lifetime > 0.0f * u::s) ||
             !(m_logical_time - emission.birth_time <=
               emission.style.lifetime * 0.9f);
    });
  }
}
