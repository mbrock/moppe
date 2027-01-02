#ifndef MOPPE_GAME_RAILWAY_HH
#define MOPPE_GAME_RAILWAY_HH

#include <moppe/game/build_steps.hh>
#include <moppe/game/bus.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>

#include <array>

namespace moppe::game {
  class LiftBridge;
  class SceneLights;
  struct WorldGround;
  class Railway {
  public:
    static void plan (const BusLine&, PlacesPlan&);
    BuildSteps begin_rebuild (render::Renderer&,
                              const WorldGround&,
                              const BusLine&,
                              const LiftBridge&);
    void rebuild (render::Renderer&,
                  const WorldGround&,
                  const BusLine&,
                  const LiftBridge&);
    void draw (render::Renderer&,
               const BusLine&,
               const LiftBridge&,
               play_time_t,
               hours_t,
               const position_t&,
               bool shadow = false) const;
    void draw_glows (render::Renderer&,
                     const position_t& camera,
                     plan_extent_t period,
                     proportion_t daylight,
                     seconds_t time) const;
    void illuminate (SceneLights&,
                     const position_t& camera,
                     plan_extent_t period) const;
    const auto& piers () const {
      return m_piers;
    }
    const auto& platforms () const {
      return m_platforms;
    }

  private:
    // Reuse a single four-metre mesh at each aperture. The final slot
    // uses the ordinary outdoor shader along the open line.
    static constexpr unsigned open_line = 16;
    struct Panel {
      Mat4 model;
      unsigned aperture;
      bool platform = false;
    };
    struct Section {
      position_t origin;
      render::MeshPtr mesh;
      std::vector<Panel> panels {};
      bool interior = false;
    };
    struct TunnelLamp {
      position_t at {};
      bool portal = false;
      direction_t across {};
    };
    render::TexturePtr m_rock, m_shuttering, m_ballast;
    std::vector<Section> m_track;
    std::vector<TunnelLamp> m_tunnel_lamps;
    std::vector<mov::Trunk> m_piers;
    std::vector<mov::SolidBox> m_platforms;
    struct Consist {
      render::MeshPtr engine, coach, tail;
    };
    Consist m_express, m_distant;
    std::array<render::MeshPtr, open_line + 1> m_panels;
    render::MeshPtr m_deck, m_clock, m_hour, m_minute;
    std::unique_ptr<render::Font> m_font;
    render::WorldTextPtr m_names;
  };
}
#endif
