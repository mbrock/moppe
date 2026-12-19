#ifndef MOPPE_GAME_STARS_HH
#define MOPPE_GAME_STARS_HH

#include <moppe/map/surface.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/shared/world.hh>

#include <array>
#include <cstddef>
#include <span>

namespace moppe {
  namespace game {
    // Spinning golden pickup stars scattered over the terrain; some
    // hover high enough that only the jump jets reach them.
    class Stars {
    public:
      static constexpr std::size_t MAX_STARS = 250;

      struct StarState {
        position_t position = moppe::position (Vec3 ());
        // How far it has turned, and how long until it comes back.
        degrees_t phase = 0.0f * u::deg;
        seconds_t respawn = 0.0f * u::s;
      };

      struct State {
        std::array<StarState, MAX_STARS> stars {};
        std::size_t count = 0;
        int collected = 0;
        position_t last_position = position (Vec3 ());
      };

      void generate (const map::SurfaceGeometry& surface,
                     const WorldParams& params,
                     int count);

      // Checks pickups; returns how many were grabbed this tick
      int update (const position_t& vehicle_pos,
                  play_time_t now,
                  seconds_t interval);

      // Drawing borrows the live range. A checkpoint takes a full copy.
      std::span<const StarState> stars () const {
        return { m_state.stars.data (), m_state.count };
      }
      plan_extent_t period () const {
        return m_period;
      }
      State state () const {
        return m_state;
      }
      void restore (const State& state);

      int collected () const {
        return m_state.collected;
      }
      const position_t& last_pos () const {
        return m_state.last_position;
      }

    private:
      State m_state;
      std::array<position_t, MAX_STARS> m_homes {};
      plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
    };
  }
}

#endif
