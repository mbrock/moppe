#ifndef MOPPE_GAME_BUILDING_MATERIALS_HH
#define MOPPE_GAME_BUILDING_MATERIALS_HH

#include <moppe/render/types.hh>

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::game::model_mesh {
  struct Mesh;
}

namespace moppe::game {
  // Record the grain in model space before placing a wayside assembly.
  void record_wayside (render::DrawList& dl,
                       const model_mesh::Mesh& mesh,
                       const render::Texture* wood,
                       const render::Texture* stone);

  // Retained by the landscape for as long as its mesh runs borrow the tiles.
  struct BuildingMaterials {
    render::TexturePtr boards, slate, shingle, aggregate, folded_sheet;

    void load (render::Renderer& renderer, bool has_metal_roof);
    void record_farm (render::DrawList& dl, const model_mesh::Mesh& mesh) const;
  };
}

#endif
