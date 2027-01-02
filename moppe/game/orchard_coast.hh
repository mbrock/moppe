#pragma once

#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>

namespace moppe::game {
  class GeneratedWorld;
  struct PlacesPlan;

  struct OrchardCoast {
    struct Bank {
      render::MeshPtr mesh;
      position_t origin;
    };
    struct Visit {
      const char* name;
      plan_position_t at;
    };
    std::vector<Visit> visits;
    std::vector<Bank> banks;
    render::MeshPtr grove;
    position_t origin {};
    std::vector<mov::SolidBox> terraces;
    std::vector<mov::Trunk> trees;

    void build (render::Renderer& renderer,
                GeneratedWorld& world,
                PlacesPlan& places);
    void draw (render::Renderer& renderer, position_t eye) const;
    static plan_position_t lane (radians_t angle);
    static plan_position_t ahead (position_t feet);
  };
}
