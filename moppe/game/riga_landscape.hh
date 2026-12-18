#pragma once

#include <moppe/game/riga_sites.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <vector>

namespace moppe::game {
  struct FrameView;
  struct RigaWalkways;
  class SceneLights;

  // Rigid parts stay in their own local coordinate systems. A part can
  // be turned, refitted to its footing or lifted out of the way without
  // editing the other structures on that site.
  class RigaLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const RigaSites& sites,
                  const RigaWalkways& walk,
                  const PlaceGround& ground);
    void draw (render::Renderer& renderer,
               const FrameView& view,
               bool shadows) const;
    void illuminate (SceneLights& lights, const FrameView& view) const;
    void glow (render::Renderer& renderer, const FrameView& view) const;

  private:
    enum class Layer { ordinary, sauna_roof, tree_roof, canopy, follow_ground };
    struct Part {
      RigaFrame frame;
      std::array<render::MeshPtr, 3> shape;
      meters_t reach {};
      Layer layer = Layer::ordinary;
    };
    plan_extent_t m_period {};
    std::vector<Part> m_parts;
    struct Lamp {
      position_t at;
      DisplayColor glass;
      meters_t spill;
    };
    std::vector<Lamp> m_lamps;
    void festoons (render::Renderer& renderer, const FukusimaSite& site);
  };
}
