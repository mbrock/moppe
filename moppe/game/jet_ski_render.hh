#ifndef MOPPE_GAME_JET_SKI_RENDER_HH
#define MOPPE_GAME_JET_SKI_RENDER_HH

#include <moppe/game/frame_view.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/outfit.hh>

#include <optional>

namespace moppe::game {
  struct AvatarCustomization;

  // The jet ski (models/jet_ski.blend) as baked meshes drawn through the
  // renderer: the hull, the bars turned about the steering column, and
  // the nozzle swung on the transom. A rider, given their outfit, sits
  // astride the saddle with both hands on the grips and their feet in
  // the wells, leaning into the turn, skinned into the frame's draw
  // list; and one riding pillion behind them.
  void render_jet_ski (render::Renderer& r,
                       render::DrawList& dl,
                       const JetSkiPose& ski,
                       std::optional<Outfit> rider,
                       uint64_t motion_base,
                       std::optional<Outfit> pillion = std::nullopt,
                       const AvatarCustomization* pillion_avatar = nullptr,
                       bool pillion_headless = false,
                       const BodyPose& vitals = {});
}

#endif
