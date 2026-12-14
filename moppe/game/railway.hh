#ifndef MOPPE_GAME_RAILWAY_HH
#define MOPPE_GAME_RAILWAY_HH

#include <moppe/game/bus.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>

namespace moppe::game {
  class LiftBridge;
  struct WorldGround;
  class Railway {
  public:
    void plan (const BusLine&, PlacesPlan&);
    void rebuild (render::Renderer&,
                  const WorldGround&,
                  const BusLine&,
                  const LiftBridge&);
    void draw (render::Renderer&,
               const BusLine&,
               const LiftBridge&,
               play_time_t,
               const position_t&) const;
    const auto& piers () const {
      return m_piers;
    }

  private:
    struct Section {
      position_t origin;
      render::MeshPtr mesh;
    };
    std::vector<Section> m_track;
    std::vector<mov::Trunk> m_piers;
    render::MeshPtr m_engine, m_coach;
  };
}
#endif
