#ifndef MOPPE_GAME_FIRE_HOSE_HH
#define MOPPE_GAME_FIRE_HOSE_HH

#include <moppe/game/nozzle.hh>

#include <array>
#include <cstddef>

namespace moppe::game {
  struct WorldGround;

  // Flexible forestry fire hose unwound from the fire truck's rear booster
  // reel to a handheld pistol-grip branchpipe nozzle. Simulates a ground-
  // resting Verlet chain that spools out as the firefighter walks or bounces
  // on the pogo stick, stiffens slightly under water pressure, and drapes
  // smoothly over terrain.
  class FireHose {
  public:
    static constexpr std::size_t node_count = 36;
    static constexpr meters_t radius = 0.036f * u::m;
    static constexpr meters_t max_length = 65.0f * u::m;
    static constexpr meters_t break_length = 78.0f * u::m;
    static constexpr meters_t reach_distance = 5.2f * u::m;

    void clear () noexcept {
      m_active = false;
      m_paid_out = 4.0f * u::m;
    }

    bool active () const noexcept {
      return m_active;
    }

    meters_t paid_out () const noexcept {
      return m_paid_out;
    }

    // Initializes or advances the hose chain between `reel_anchor` on the
    // truck and `nozzle_tail` behind the firefighter's hand.
    void step (seconds_t dt,
               const position_t& reel_anchor,
               const position_t& nozzle_tail,
               const direction_t& aim,
               bool spraying,
               const WorldGround& ground);

    const std::array<position_t, node_count>& nodes () const noexcept {
      return m_nodes;
    }

  private:
    void reset_chain (const position_t& reel_anchor,
                      const position_t& nozzle_tail,
                      const WorldGround& ground);

    bool m_active = false;
    meters_t m_paid_out = 4.0f * u::m;
    std::array<position_t, node_count> m_nodes {};
    std::array<position_t, node_count> m_prev {};
  };

  // One rigid assembly. The hose follows the tail and water leaves the
  // tip, including when a peer points their nozzle straight up.
  struct HandNozzle {
    position_t axis, tail;
    direction_t right, up;
    NozzlePose tip;
  };
  HandNozzle hand_nozzle (const position_t& grip, const direction_t& aim);
}

#endif
