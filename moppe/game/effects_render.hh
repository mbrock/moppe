#ifndef MOPPE_GAME_EFFECTS_RENDER_HH
#define MOPPE_GAME_EFFECTS_RENDER_HH

#include <moppe/shared/game_clock.hh>

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::game {
  class Dust;
  class IceTrail;
  class Stars;
  struct FrameEnv;
  struct WalkerPose;

  void draw_stars (render::Renderer&, const Stars&, const FrameEnv&);
  void draw_dust (render::Renderer&,
                  render::DrawList& scratch,
                  const Dust&,
                  const FrameEnv&,
                  plan_extent_t period);
  void draw_ice_trail (render::DrawList&, const IceTrail&, play_time_t);
  void draw_skate_shadow (render::DrawList&, const WalkerPose&, meters_t level);
}

#endif
