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
    struct Flag {
      int x, z;
      std::array<meters_t, 4> levels;
    };
    enum Item { lamp, linden, maple, bench, fountain, items };
    struct Fixture {
      Item item;
      Mat4 pose;
    };
    struct Plot {
      position_t at;
      direction_t front;
      std::size_t design;
      bool alstad;
      std::vector<Flag> flags;
      std::vector<Fixture> fixtures;
      render::MeshPtr paving;
    };
    struct Facade {
      render::MeshPtr near, far;
    };
    plan_extent_t m_period {};
    std::vector<Plot> m_plots;
    std::vector<mov::Trunk> m_colliders;
    std::vector<Facade> m_designs;
    std::array<render::MeshPtr, items> m_items;
  };
}

#endif
