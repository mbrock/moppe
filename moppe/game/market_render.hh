#pragma once

#include <moppe/game/hospitality.hh>
#include <moppe/game/market.hh>

#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/shared/supper.hh>

#include <span>

namespace moppe::game {
  class BlobShadow;
  struct BusRider;
  struct FrameActors;
  struct WorldGround;
}

namespace moppe::game::market {
  void draw_visits (render::Renderer&,
                    render::DrawList&,
                    const MarketDay&,
                    const Hospitality&,
                    const FrameActors&,
                    const WorldGround&,
                    play_time_t,
                    position_t camera,
                    BlobShadow*,
                    bool casting,
                    std::span<const BusRider> passengers = {});
  void serve (render::DrawList&, const AvatarSkeleton&, Spoonful);
  void crate (render::DrawList&, Goods, bool filled);
  void draw_cupboard (render::DrawList&);
  void furnish (render::DrawList&,
                const Hall&,
                const MarketDay&,
                const render::Font*,
                render::TextList&);
}
