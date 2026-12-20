#pragma once

#include <moppe/game/market.hh>

#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/game_clock.hh>

#include <span>

namespace moppe::game {
  class BlobShadow;
  struct BusRider;
  struct WorldGround;
}

namespace moppe::game::market {
  void draw_visits (render::Renderer&,
                    render::DrawList&,
                    const MarketDay&,
                    const WorldGround&,
                    play_time_t,
                    position_t camera,
                    BlobShadow*,
                    bool casting,
                    std::span<const BusRider> passengers = {});
  void crate (render::DrawList&, Goods, bool filled);
  void furnish (render::DrawList&,
                const Hall&,
                const MarketDay&,
                const render::Font*,
                render::TextList&);
}
