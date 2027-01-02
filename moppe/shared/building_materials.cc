#include <moppe/shared/building_materials.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/play_season.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/shared/wayside_model.hh>

namespace moppe::game {
  void record_wayside (render::DrawList& dl,
                       const model_mesh::Mesh& mesh,
                       const render::Texture* wood,
                       const render::Texture* stone) {
    using namespace wayside_model;
    using namespace mesh_primitives;
    const model_mesh::ReliefPaint materials[] {
      { paint_honey_x, wood, axis_x },
      { paint_silver_x, wood, axis_x },
      { paint_heart_x, wood, axis_x },
      { paint_tar_x, wood, axis_x },
      { paint_honey_y, wood, world_up },
      { paint_silver_y, wood, world_up },
      { paint_heart_y, wood, world_up },
      { paint_honey_z, wood, axis_z },
      { paint_silver_z, wood, axis_z },
      { paint_heart_z, wood, axis_z },
      { paint_tar_z, wood, axis_z },
      { paint_granite, stone },
      { paint_gneiss, stone },
      { paint_rose, stone },
      { paint_humus, stone },
    };
    model_mesh::record (dl, mesh, false, nullptr, materials);
  }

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
      { paint_falu_old, boards.get () },
      { paint_floor_a, boards.get (), mesh_primitives::axis_x },
      { paint_floor_b, boards.get (), mesh_primitives::axis_x },
      { paint_grey_timber, boards.get () },
      { paint_old_boards, boards.get () },
      { paint_stone, aggregate.get () },
      { paint_stone_dark, aggregate.get () },
      { paint_slate, slate.get () },
      { paint_shingle, shingle.get () },
    };
    model_mesh::record (dl, mesh, false, nullptr, surfaces);
    if (play_season () == Season::Winter) {
      if (mesh == house)
        model_mesh::record (dl, house_snow);
      else if (mesh == house_mid)
        model_mesh::record (dl, house_snow_mid);
      else if (mesh == house_far)
        model_mesh::record (dl, house_snow_far);
    }
  }
}
