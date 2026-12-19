#include <moppe/game/dust.hh>

#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace moppe::game {
  namespace {
    constexpr int particle_limit = 500;
    constexpr int per_emission = 64;

    bool
    valid_particle (position_t pos, velocity_t vel, const Dust::Style& style) {
      return spatial::finite (pos) && spatial::finite (vel) &&
             style.lifetime > 0.0f * u::s &&
             std::isfinite (seconds_value (style.lifetime)) &&
             style.size > 0.0f * u::m &&
             std::isfinite (meters_value (style.size)) &&
             std::isfinite (style.spread.numerical_value_in (one)) &&
             std::isfinite (style.downward_acceleration.numerical_value_in (
               u::m / pow<2> (u::s)));
    }
  }

  Dust::Dust () {
    // At worst every live particle came from a separate emission.
    m_emissions.reserve (particle_limit);
  }

  Dust::State Dust::state () const {
    return { m_emissions, m_next_id, m_logical_time };
  }

  void Dust::restore (const State& state) {
    // A replay carries just the events. Reconstruct the budget once,
    // before replacing a live trail with the checkpoint.
    if (!std::isfinite (seconds_value (state.logical_time)) ||
        state.logical_time < seconds_t {} || !state.next_id)
      throw std::invalid_argument ("invalid dust clock");
    int particles = 0;
    for (const auto& e : state.emissions) {
      if (!e.particle_count || e.particle_count > per_emission ||
          !valid_particle (e.position, e.velocity, e.style) ||
          !(e.birth_time >= seconds_t {} && e.birth_time <= state.logical_time))
        throw std::invalid_argument ("invalid dust emission");
      particles += e.particle_count;
      if (particles > particle_limit)
        throw std::invalid_argument ("dust budget exceeded");
    }
    m_emissions = state.emissions;
    m_particles = particles;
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
    const int accepted = std::clamp (count, 0, particle_limit - m_particles);
    if (!accepted || !valid_particle (pos, vel, style))
      return;
    m_particles += accepted;
    for (int remaining = accepted; remaining > 0;) {
      Emission emission;
      emission.id = m_next_id++;
      emission.birth_time = m_logical_time;
      emission.position = pos;
      emission.velocity = vel;
      emission.color = color;
      emission.style = style;
      emission.particle_count =
        static_cast<uint32_t> (std::min (remaining, per_emission));
      m_emissions.push_back (emission);
      remaining -= emission.particle_count;
    }
  }

  void Dust::update (seconds_t dt) {
    if (!std::isfinite (seconds_value (dt)) || dt < 0.0f * u::s)
      return;
    m_logical_time += dt;
    std::erase_if (m_emissions, [this] (const Emission& emission) {
      if (m_logical_time - emission.birth_time <= emission.style.lifetime * .9f)
        return false;
      m_particles -= emission.particle_count;
      return true;
    });
  }
}
