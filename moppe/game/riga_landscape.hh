#pragma once

#include <moppe/game/build_steps.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/riga_sites.hh>

#include <array>
#include <vector>

namespace moppe::game {
  struct FrameView;
  struct RigaWalkways;
  struct YardPlay;
  class SceneLights;

  // Rigid parts stay in their own local coordinate systems. A part can
  // be turned, refitted to its footing or lifted out of the way without
  // editing the other structures on that site.
  class RigaLandscape {
  public:
    BuildSteps begin_rebuild (render::Renderer& renderer,
                              const RigaSites& sites,
                              const RigaWalkways& walk,
                              const PlaceGround& ground);
    void rebuild (render::Renderer& renderer,
                  const RigaSites& sites,
                  const RigaWalkways& walk,
                  const PlaceGround& ground);
    void draw (render::Renderer& renderer,
               const FrameView& view,
               bool shadows,
               const RigaSites&,
               const YardPlay&) const;
    void illuminate (SceneLights& lights, const FrameView& view) const;
    void glow (render::Renderer& renderer, const FrameView& view) const;

  private:
    enum class Layer {
      ordinary,
      sauna_roof,
      tree_roof,
      yurt_roof,
      canopy,
      follow_ground,
      store_roof,
      tunnel_roof,
      toilet_roof,
      left_door,
      right_door,
      tunnel_door,
      toilet_door,
      barrow,
      wheel
    };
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
