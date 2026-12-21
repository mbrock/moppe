#pragma once

#include <moppe/game/neighbours.hh>
#include <moppe/render/draw.hh>

namespace moppe::game::market {
  void draw_footboard (render::DrawList&);
  void draw_seat_roof (render::DrawList&, const SeatRoof&);
  void draw_gifts (render::DrawList&,
                   const Exchange&,
                   position_t eye,
                   plan_extent_t period,
                   bool casting);
}
