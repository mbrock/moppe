#ifndef MOPPE_GAME_WALKER_RENDER_HH
#define MOPPE_GAME_WALKER_RENDER_HH

#include <moppe/game/avatar.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/outfit.hh>
#include <moppe/render/draw.hh>

#include <span>

namespace moppe::game {
  class BlobShadow;

  // The walking figure reads the frozen presentation pose rather than the
  // mutable walker simulation object. When there are mushrooms to
  // carry, the left hand steadies a wicker basket.
  void render_walker (render::DrawList& draw,
                      const WalkerPose& walker,
                      seconds_t time,
                      std::span<const MushroomSite> basket = {},
                      Outfit outfit = Outfit::blue_jacket,
                      Footing footing = {},
                      BlobShadow* shadow = nullptr);

  // Destination of a mushroom rising into the moving basket.
  position_t
  basket_rim (const WalkerPose& walker, seconds_t time, Footing footing = {});

  // The basket alone, where the walker's hand holds it: what a walker
  // seeing through their own eyes finds when looking down.
  void render_basket (render::DrawList& draw,
                      const WalkerPose& walker,
                      seconds_t time,
                      std::span<const MushroomSite> basket);

  // World-space right-hand grip position when the walker holds the fire hose.
  position_t walker_hose_grip (const WalkerPose& walker,
                               seconds_t time,
                               Footing footing = {});

  // The basket set down on the ground at `floor`, its length along
  // `forward`, while its owner rests.
  void render_basket_set_down (render::DrawList& draw,
                               const position_t& floor,
                               const direction_t& forward,
                               std::span<const MushroomSite> basket);
}

#endif
