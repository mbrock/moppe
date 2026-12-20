#pragma once

#include <moppe/game/market.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

namespace moppe::game::market {
  // A returnable box. The origin is at the centre of its bottom,
  // the long axis across the carrier's body.
  inline constexpr meters_t crate_width = .57f * u::m;
  inline constexpr meters_t crate_height = .243f * u::m;
  inline constexpr meters_t crate_depth = .37f * u::m;

  void crate (render::DrawList&, Goods, bool filled);
  void furnish (render::DrawList&,
                const Hall&,
                const MarketDay&,
                const render::Font*,
                render::TextList&);
}
