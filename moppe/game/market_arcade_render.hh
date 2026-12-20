#pragma once

#include <moppe/game/brygga_render.hh>
#include <moppe/game/market_arcade.hh>

namespace moppe::game::market {
  // Vertex positions are relative to the first rib. The same section
  // survey supplies the bases, the contact marks and the obstacle boxes.
  void draw_arcade (render::DrawList&,
                    const Arcade&,
                    BryggaMaterials,
                    std::vector<render::GroundContact>&,
                    std::vector<mov::SolidBox>&,
                    std::vector<position_t>& lights);
}
