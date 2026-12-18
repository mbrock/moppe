#pragma once

#include <moppe/game/riga_sites.hh>

#include <nxt/function-ref.hpp>

namespace moppe::render {
  class DrawList;
  class Texture;
}

namespace moppe::game {
  using WaterGround = nxt::function_ref<meters_t (plan_position_t)>;
  Waterworks waterworks (const KalnaSite&, WaterGround);
  // The main and two takeoffs. Use the same centre lines in plan view.
  using SupplyLines = std::array<std::vector<position_t>, 3>;
  SupplyLines supply_lines (const KalnaSite&, WaterGround);
  // Plumbing remains attached and usable when a survey supplies the
  // surrounding carpentry and the separate rainwater tank.
  struct WaterFurniture {
    bool workbench = true;
  };

  // Baked once relative to plot.at, in world axes. The moving
  // lid, levers, water, hose and nozzle belong to the irrigation pass.
  void draw_waterworks (render::DrawList&,
                        const KalnaSite&,
                        WaterGround,
                        const render::Texture* materials,
                        WaterFurniture furniture = {});
}
