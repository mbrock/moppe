#ifndef MOPPE_GAME_FIRE_HOSE_HH
#define MOPPE_GAME_FIRE_HOSE_HH

#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>

#include <array>
#include <cstddef>

namespace moppe::game {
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

    // Draws the hi-vis yellow forestry hose and its brass Storz couplings.
    void draw (render::DrawList& dl, bool spraying) const;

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

  // World-space nozzle tip and hose-tail attachment points for a nozzle held
  // at `grip` pointing along `aim`.
  NozzlePose fire_nozzle_tip (const position_t& grip, const direction_t& aim);
  position_t fire_nozzle_tail (const position_t& grip, const direction_t& aim);

  // Draws the handheld pistol-grip fire nozzle held at `grip`, pointing along
  // `aim` (with its shut-off bail handle lifted open when `spraying`).
  void draw_fire_nozzle (render::DrawList& dl,
                         const position_t& grip,
                         const direction_t& aim,
                         bool spraying);
}

#endif
