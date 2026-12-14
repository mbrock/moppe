#ifndef MOPPE_GAME_ALPINE_CITY_HH
#define MOPPE_GAME_ALPINE_CITY_HH

#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <vector>

namespace moppe::game {
  class BusLine;
  struct PlacesPlan;
  struct WorldGround;

  class AlpineCity {
  public:
    void
    plan (const WorldGround& ground, const BusLine& rail, PlacesPlan& layout);
    void rebuild (render::Renderer& renderer);
    void draw (render::Renderer& renderer, const position_t& camera) const;

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }

  private:
    struct Plot {
      position_t at;
      direction_t front;
      std::size_t design;
      // Street levels at metre intervals, from the shop to mid-street.
      std::array<std::array<meters_t, 15>, 6> grades;
      render::MeshPtr paving;
    };
    struct Facade {
      render::MeshPtr near, far;
    };
    plan_extent_t m_period {};
    std::vector<Plot> m_plots;
    std::vector<mov::Trunk> m_colliders;
    std::vector<Facade> m_designs;
    render::MeshPtr m_lamp;
  };
}

#endif
