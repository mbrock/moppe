#ifndef MOPPE_GAME_SAUNA_FX_HH
#define MOPPE_GAME_SAUNA_FX_HH

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::game {
  struct FrameView;
  struct SaunaRoom;
  struct SaunaSite;

  // Effects pass, after solid geometry. Pass the periodic image nearest
  // the camera. The renderer owns the shared textures, created on demand.
  void draw_sauna_effects (render::DrawList& dl,
                           const SaunaSite& site,
                           const SaunaRoom& room,
                           const FrameView& frame,
                           bool cutaway,
                           render::Renderer& renderer);
}

#endif
