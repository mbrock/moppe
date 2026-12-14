#ifndef MOPPE_GAME_LIFT_BRIDGE_HH
#define MOPPE_GAME_LIFT_BRIDGE_HH

#include <moppe/game/bus.hh>
#include <moppe/render/renderer.hh>

#include <array>

namespace moppe::game {
  struct WorldGround;

  class LiftBridge {
  public:
    void plan (const WorldGround&, const BusLine& rail);
    void rebuild (render::Renderer&);
    void draw (render::Renderer&,
               const BusLine& rail,
               play_time_t now,
               const position_t& camera) const;
    bool active () const {
      return m_run > meters_t::zero ();
    }
    meters_t centre () const {
      return m_centre;
    }
    meters_t half_span () const {
      return 16.0f * u::m;
    }
    position_t viewpoint () const {
      return m_eye;
    }
    play_time_t passage () const {
      return m_passage;
    }
    const BusLine& ferry () const {
      return m_line;
    }

  private:
    BusLine m_line;
    meters_t m_centre {}, m_run {}, m_clearance {};
    position_t m_eye {};
    std::array<position_t, 9> m_track {};
    std::array<meters_t, 2> m_foundations {};
    direction_t m_course = unit_direction (Vec3 (1, 0, 0));
    play_time_t m_passage {};
    duration_t m_interval {};
    render::MeshPtr m_towers, m_deck, m_weights, m_ferry;
  };
}

#endif
