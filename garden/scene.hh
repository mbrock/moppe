#pragma once

#include "planting.hh"
#include "study_layer.hh"
#include "tree_mesh.hh"
#include "turf.hh"
#include "view.hh"

#include <moppe/shared/building_materials.hh>

namespace moppe::garden {
  struct YardPart;
  struct Christmas;
  class Digger;
  class Gardener;

  class Scene {
  public:
    void
    load (render::Renderer&, const Survey&, const Shade&, std::span<YardPart>);
    void heat (render::Renderer&, const Survey&, const SunMap&);
    void clear_heat () {
      m_hours = {};
    }
    void access (render::Renderer&,
                 const Survey&,
                 const Access&,
                 std::optional<meters_t> reach = {});
    void levels (render::Renderer&, const Survey&);
    void update (render::Renderer&, const Survey&, const Plan&);
    void vegetation (render::Renderer&,
                     const Survey&,
                     const Plan&,
                     const View&,
                     const Gardener* live = nullptr);
    void draw (render::Renderer&,
               const Survey&,
               const Frame&,
               const View&,
               const game::SkyReading&,
               const Plan&,
               const Inspect&,
               const Gardener&,
               const Digger&,
               Christmas* = nullptr);

  private:
    // Destruction order keeps textures alive through the meshes using them.
    Turf m_turf;
    game::BuildingMaterials m_materials;
    std::vector<render::TexturePtr> m_images;
    std::weak_ptr<const platform::Picture> m_last_picture;
    render::TexturePtr m_reference;
    render::MeshPtr m_drape;
    std::optional<spatial::Footprint> m_registration;
    opacity_t m_ink_level {};
    void draw_reference (render::Renderer&, const Survey&, const Reference&);
    std::array<render::MeshPtr, 4> m_land, m_snow;
    render::MeshPtr m_winter;
    std::array<render::MeshPtr, 2> m_levels;
    bool m_levels_ready = false;
    std::array<render::MeshPtr, 3> m_city;
    render::MeshPtr m_fixed;
    std::vector<render::MeshPtr> m_parts, m_roofs;
    std::array<render::MeshPtr, 2> m_door;
    render::MeshPtr m_inside, m_loft, m_loft_inside;
    std::vector<render::MeshPtr> m_leaves;
    render::MeshPtr m_drone, m_aerial, m_scan, m_grass;
    StudyLayer m_hours, m_routes;
    render::MeshPtr m_summer;
    TreeMeshes m_trees;
    struct Soil {
      Bed bed;
      render::MeshPtr mesh;
      bool replaced = false;
    };
    std::vector<Soil> m_beds;
    struct Item {
      Proposal model;
      render::MeshPtr solid, sown, flowers, crops;
      std::optional<Soil> soil;
      std::optional<Canopy> canopy;
      std::optional<Stage> stage;
    };
    void build (Item&, render::Renderer&, const Survey&);
    std::vector<Item> m_items;
    render::MeshPtr m_facade;
    unsigned m_crop_month = 0;
    render::MeshPtr m_herbs, m_blossom;
    render::MeshPtr m_bank_leaves, m_bank_flowers;
    render::MeshPtr m_litter;
    render::DrawList m_ink, m_actor, m_water;
  };
}
