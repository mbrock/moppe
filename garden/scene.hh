#pragma once

#include "turf.hh"
#include "view.hh"

#include <moppe/game/building_materials.hh>

namespace moppe::garden {
  class Digger;
  class Gardener;
  DisplayColor sun_colour (hours_t);
  DisplayColor change_colour (hours_t);
  DisplayColor route_colour (meters_t);

  class Scene {
  public:
    void load (render::Renderer&, Survey&, Shade&);
    void heat (render::Renderer&, const Survey&, const SunMap&);
    void clear_heat () {
      m_hours.reset ();
    }
    void access (render::Renderer&, const Survey&, const Access&);
    void levels (render::Renderer&, const Survey&);
    void update (render::Renderer&, const Survey&, const Plan&);
    void
    vegetation (render::Renderer&, const Survey&, const Plan&, const View&);
    void draw (render::Renderer&,
               const Survey&,
               const Frame&,
               const View&,
               const game::SkyReading&,
               const Plan&,
               const Inspect&,
               const Gardener&,
               const Digger&);

  private:
    // Destruction order keeps textures alive through the meshes using them.
    Turf m_turf;
    game::BuildingMaterials m_materials;
    std::vector<render::TexturePtr> m_images;
    render::TexturePtr m_leaf_atlas;
    std::array<render::MeshPtr, 4> m_land;
    std::array<render::MeshPtr, 2> m_levels;
    bool m_levels_ready = false;
    std::array<render::MeshPtr, 3> m_city;
    std::vector<render::MeshPtr> m_parts, m_roofs;
    std::array<render::MeshPtr, 2> m_door;
    render::MeshPtr m_drone, m_aerial, m_scan, m_hours, m_grass;
    render::MeshPtr m_summer;
    render::MeshPtr m_trunks, m_canopy, m_far_trunks, m_far_canopy;
    struct Canopy {
      Tree tree;
      render::MeshPtr leaves, blossom, fruit;
    };
    std::vector<Canopy> m_local, m_plants;
    struct Soil {
      Bed bed;
      render::MeshPtr mesh;
      bool replaced = false;
    };
    std::vector<Soil> m_beds, m_planned_beds;
    render::MeshPtr m_objects, m_facade, m_routes;
    render::MeshPtr m_crops;
    unsigned m_crop_month = 0;
    render::MeshPtr m_herbs, m_blossom, m_sown, m_sown_flowers;
    render::MeshPtr m_bank_leaves, m_bank_flowers;
    render::MeshPtr m_litter;
    render::DrawList m_ink, m_actor, m_water;
  };
}
