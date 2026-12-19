#ifndef MOPPE_GAME_FIELD_GUIDE_HH
#define MOPPE_GAME_FIELD_GUIDE_HH

#include <moppe/game/basket.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/fishing_state.hh>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  // All twelve illustrations share a single sheet, made once from the
  // same meshes that grow in the woods and hang from the line.
  struct FieldGuide {
    static constexpr int cols = 4;
    static constexpr int rows =
      (fish_kind_count + mushroom_kind_count + cols - 1) / cols;
    static constexpr int width = 336, height = 184;

    static constexpr int plate (FishKind kind) {
      return static_cast<int> (kind);
    }
    static constexpr int plate (MushroomKind kind) {
      return fish_kind_count + static_cast<int> (kind);
    }

    static render::TexturePtr print (render::Renderer& renderer);
    static void draw (render::DrawList& dl,
                      const render::Texture& sheet,
                      int index,
                      points_t cx,
                      points_t cy,
                      points_t span,
                      opacity_t alpha);
  };
}
#endif
