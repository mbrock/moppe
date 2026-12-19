#include <moppe/game/dust.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    constexpr int particle_limit = 500;
  }

  Dust::Dust () {
    // At worst every live particle came from a separate emission.
    m_emissions.reserve (particle_limit);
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
