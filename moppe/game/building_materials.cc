#include <moppe/game/building_materials.hh>
#include <moppe/game/farm_model.hh>
#include <moppe/game/tiled_texture.hh>

namespace moppe::game {
  void BuildingMaterials::load (render::Renderer& renderer, bool metal) {
    boards = load_tiled_tga (renderer, "textures/sawn-boards.tga");
    slate = load_tiled_tga (renderer, "textures/roof-slate.tga");
    shingle = load_tiled_tga (renderer, "textures/roof-shingle.tga");
    aggregate = load_tiled_tga (renderer, "textures/aggregate.tga");
    if (metal)
      folded_sheet = load_tiled_tga (renderer, "textures/folded-sheet.tga");
  }

  void BuildingMaterials::record_farm (render::DrawList& dl,
                                       const model_mesh::Mesh& mesh) const {
    using namespace farm_model;
    const model_mesh::ReliefPaint surfaces[] {
      { paint_falu, boards.get () },
      { paint_grey_timber, boards.get () },
      { paint_old_boards, boards.get () },
      { paint_stone, aggregate.get () },
      { paint_stone_dark, aggregate.get () },
      { paint_slate, slate.get () },
      { paint_shingle, shingle.get () },
    };
    model_mesh::record (dl, mesh, false, nullptr, surfaces);
  }
}
