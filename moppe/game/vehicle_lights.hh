#pragma once

#include <moppe/game/bus.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/render/renderer.hh>

namespace moppe::game {
  void light_traffic (FrameView& frame,
                      const GameSession& session,
                      std::span<const CompanionSnapshot> peers,
                      const BusLine& line,
                      plan_extent_t period,
                      const WorldGround& ground,
                      bool rescue);
  void draw_vehicle_lamps (render::Renderer& renderer, const FrameView& frame);
}
