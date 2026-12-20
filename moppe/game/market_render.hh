#pragma once

#include <moppe/game/market.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/game_clock.hh>

namespace moppe::game {
  class BlobShadow;
  struct WorldGround;
}

namespace moppe::game::market {
  // A returnable box. The origin is at the centre of its bottom,
  // the long axis across the carrier's body.
  inline constexpr meters_t crate_width = .57f * u::m;
  inline constexpr meters_t crate_height = .243f * u::m;
  inline constexpr meters_t crate_depth = .37f * u::m;

  void draw_visits (render::Renderer&,
                    render::DrawList&,
                    const MarketDay&,
                    const WorldGround&,
                    play_time_t,
                    position_t camera,
                    BlobShadow*,
                    bool casting);
  void crate (render::DrawList&, Goods, bool filled);
  void furnish (render::DrawList&,
                const Hall&,
                const MarketDay&,
                const render::Font*,
                render::TextList&);
}
