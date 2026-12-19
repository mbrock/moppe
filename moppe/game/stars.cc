#include <moppe/game/stars.hh>

#include <moppe/profile.hh>

#include <cmath>
#include <random>
#include <stdexcept>

namespace moppe {
  namespace game {
    void Stars::restore (const State& state) {
      if (state.count != m_state.count)
        throw std::invalid_argument (
          "star state does not match the generated star set");
      m_state = state;
    }

    void Stars::generate (const map::SurfaceGeometry& surface,
                          const WorldParams& params,
                          int count) {
      MOPPE_PROFILE_ZONE ("Stars::generate");
      if (count < 0 || count > static_cast<int> (MAX_STARS))
        throw std::invalid_argument ("star count exceeds supported maximum");
      std::mt19937 rng (555);
      std::uniform_real_distribution<float> u (0.0f, 1.0f);
      m_period = plan_extent (surface.domain ().period_x (),
                              surface.domain ().period_z ());
      const meters_t period_x = x_of (m_period);
      const meters_t period_z = z_of (m_period);
      m_state = {};
      const int max_attempts = std::max (count * 256, 4096);
      for (int attempts = 0;
           static_cast<int> (m_state.count) < count && attempts < max_attempts;
           ++attempts) {
        const plan_position_t spot =
          plan_position (period_x * u (rng), period_z * u (rng));

        const meters_t ground =
          terrain::surface_elevation_value (
            spatial::sample<terrain::surface_elevation> (
              surface, at_height (spot, 0.0f * moppe::u::m))) *
          moppe::u::m;
        if (ground < params.water_level + 2.0f * moppe::u::m)
          continue; // land only

        // Every fourth star hangs high up: jump-jet territory
        const bool high = (m_state.count % 4 == 0);
        const meters_t lift =
          high ? (14.0f + 8.0f * u (rng)) * moppe::u::m : 2.5f * moppe::u::m;
        const position_t at = at_height (spot, ground + lift);
        m_homes[m_state.count] = at;
        m_state.stars[m_state.count++] = { .position = at,
                                           .phase =
                                             360.0f * u (rng) * moppe::u::deg };
      }
    }

    int Stars::update (const position_t& vehicle_at,
                       play_time_t,
                       seconds_t interval) {
      if (!std::isfinite (seconds_value (interval)) || interval < 0.0f * u::s ||
          !std::isfinite (position_value (vehicle_at)[0]) ||
          !std::isfinite (position_value (vehicle_at)[1]) ||
          !std::isfinite (position_value (vehicle_at)[2]))
        return 0;
      const meters_t period_x = x_of (m_period);
      const meters_t period_z = z_of (m_period);
      const auto wrapped_delta = [&] (const position_t& star_at) {
        const displacement_t raw =
          quantity_cast<isq::displacement> (star_at - vehicle_at);
        return displacement (
          terrain::minimum_image_delta (x_of (raw), period_x),
          y_of (raw),
          terrain::minimum_image_delta (z_of (raw), period_z));
      };
      int picked = 0;
      for (size_t i = 0; i < m_state.count; ++i) {
        auto& s = m_state.stars[i];
        if (s.respawn > 0.0f * u::s) {
          s.respawn -= interval;
          if (s.respawn <= 0.0f * u::s)
            s.position = m_homes[i];
          continue;
        }
        displacement_t delta = wrapped_delta (s.position);
        const meters_t distance = magnitude (delta);
        if (distance < 22.0f * u::m && distance > 0.001f * u::m) {
          // Once noticed, a star spirals into the rider. Attraction ramps up
          // smoothly at the edge and wins over the orbit near collection.
          const proportion_t pull =
            (1.0f - (distance / (22.0f * u::m)).numerical_value_in (one)) *
            proportion[one];
          const proportion_t one_p = 1.0f * proportion[one];
          const blend_weight_t alpha = smoothing_alpha (
            (1.2f + 7.0f * (pull * pull).numerical_value_in (one)) / u::s,
            interval);
          const displacement_t tangent_raw =
            displacement (-z_of (delta), 0.0f * u::m, x_of (delta));
          const meters_t tangent_len = magnitude (tangent_raw);
          const displacement_t tangent_step =
            tangent_len > 0.01f * u::m
              ? along (direction_of (tangent_raw),
                       4.5f * (pull * (one_p - pull)).numerical_value_in (one) *
                         (u::m / u::s) * interval)
              : displacement (Vec3 ());
          s.position = s.position -
                       as_move (delta * alpha.numerical_value_in (one)) +
                       as_move (tangent_step);
          s.phase +=
            interval *
            ((180.0f + 540.0f * pull.numerical_value_in (one)) * u::deg / u::s);
          delta = wrapped_delta (s.position);
        }
        if (magnitude (delta) < 3.0f * u::m) {
          s.respawn = 60.0f * u::s; // comes back later
          ++m_state.collected;
          ++picked;
          m_state.last_position = vehicle_at + as_move (delta);
        }
      }
      return picked;
    }
  }
}
