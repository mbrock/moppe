#ifndef MOPPE_GAME_ALPINE_CITY_HH
#define MOPPE_GAME_ALPINE_CITY_HH

#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/site_earthworks.hh>

#include <array>
#include <vector>

namespace moppe::game {
  class BusLine;
  struct PlacesPlan;
  struct WorldGround;

  class AlpineCity {
  public:
    // Lay out both towns on the ground as `graded` leaves it: the pads
    // planned before the city, which the world applies before its own.
    void plan (const WorldGround& ground,
               const BusLine& rail,
               PlacesPlan& layout,
               const terrain::SiteEarthworks& graded);
    void rebuild (render::Renderer& renderer);
    void draw (render::Renderer& renderer, const position_t& camera) const;
    void draw_water (render::Renderer& renderer,
                     const position_t& camera) const;

    // Physical lots in drawing order, with the stone under the roofs.
    struct Footprint {
      plan_position_t center;
      direction_t front;
      plan_extent_t half_size;
      DisplayColor material;
      bool paving;
    };
    std::vector<Footprint> footprints () const;

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }
    // A level pad under each plot and its half of the streets, for the
    // world's earthworks: the paving is laid on the graded ground.
    const terrain::SiteEarthworks& earthworks () const noexcept {
      return m_earthworks;
    }

  private:
    struct Flag {
      int x, z;
      std::array<meters_t, 4> levels;
    };
    enum Item {
      lamp,
      linden,
      maple,
      linden_far,
      maple_far,
      bench,
      fountain,
      cafe,
      planter,
      kiosk,
      bicycle,
      folk_coat,
      folk_dress,
      folk_jacket,
      folk_mac,
      folk_seated,
      folk_reader,
      items
    };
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
    terrain::SiteEarthworks m_earthworks;
    std::vector<Facade> m_designs;
    std::array<render::MeshPtr, items> m_items;
    render::MeshPtr m_water;
  };
}

#endif
