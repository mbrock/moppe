#ifndef MOPPE_GAME_TUNNEL_RENDER_HH
#define MOPPE_GAME_TUNNEL_RENDER_HH

#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>
#include <moppe/terrain/roads.hh>

#include <cstddef>
#include <vector>

namespace moppe::game {
  class SceneLights;

  // Blasted Nordic granite road tunnels (terrain::RoadTunnel): vaulted angular
  // rock bores, crowned asphalt roadways with drainage curbs, chamfered portal
  // headwalls and stepped granite wing-walls, Swedish blue BERGTUNNEL portal
  // signs (Slug world text), and rhythmic warm sodium ceiling lamps.
  class TunnelSurface {
  public:
    void rebuild (render::Renderer& renderer,
                  const map::SurfaceGeometry& surface,
                  const terrain::RoadNetwork& roads,
                  const render::Font* sign_font = nullptr);
    void clear ();

    void draw (render::Renderer& renderer,
               const position_t& camera,
               bool shadow = false) const;
    void draw_glows (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time) const;
    void illuminate (SceneLights& lights,
                     const position_t& camera,
                     plan_extent_t period) const;

    std::size_t tunnel_count () const noexcept {
      return m_tunnels.size ();
    }

  private:
    struct Lamp {
      position_t at {};
      bool portal = false;
    };

    struct Bore {
      render::MeshPtr shell;
      render::MeshPtr mesh;
      render::WorldTextPtr signs;
      plan_position_t centre {};
      direction_t across {};
      meters_t reach = 2500.0f * u::m;
      std::vector<Lamp> lamps;
    };

    plan_extent_t m_period {};
    render::TexturePtr m_rock;
    render::TexturePtr m_shuttering;
    render::TexturePtr m_asphalt;
    std::vector<Bore> m_tunnels;
  };
}

#endif
