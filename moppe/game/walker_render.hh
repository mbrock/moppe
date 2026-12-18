#ifndef MOPPE_GAME_WALKER_RENDER_HH
#define MOPPE_GAME_WALKER_RENDER_HH

#include <moppe/game/avatar.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/outfit.hh>
#include <moppe/render/draw.hh>

#include <optional>
#include <span>

namespace moppe::game {
  class BlobShadow;

  // Localise the body and reach targets together before solving the
  // skeleton, in both the visible and sun-shadow passes.
  WalkerPose local_walker (WalkerPose walker, position_t origin);

  // The walking figure reads the frozen presentation pose rather than the
  // mutable walker simulation object. When there are mushrooms to
  // carry, the left hand steadies a wicker basket.
  void render_walker (render::DrawList& draw,
                      const WalkerPose& walker,
                      seconds_t time,
                      std::span<const MushroomSite> basket = {},
                      Outfit outfit = Outfit::blue_jacket,
                      Footing footing = {},
                      BlobShadow* shadow = nullptr,
                      std::optional<AvatarSkeleton::Pack> hanging = {},
                      const AvatarSkeleton* posed = nullptr);

  // Shared between the walking hands and the fireside bench.
  void render_canteen (render::DrawList& dl,
                       const CanteenFrame& frame,
                       bool filtered,
                       seconds_t time);

  // One cap leaving the moss and dropping into the basket.
  void render_pick (render::DrawList& draw,
                    const WalkerPose& walker,
                    seconds_t time,
                    MushroomSite cap,
                    const position_t& base,
                    Footing footing);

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

  inline constexpr meters_t basket_handle_height = .33f * u::m;

  // The basket set down on the ground at `floor`, its length along
  // `forward`, while its owner rests.
  void render_basket_set_down (render::DrawList& draw,
                               const position_t& floor,
                               const direction_t& forward,
                               std::span<const MushroomSite> basket);
}

#endif
