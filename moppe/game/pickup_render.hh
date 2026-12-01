#ifndef MOPPE_GAME_PICKUP_RENDER_HH
#define MOPPE_GAME_PICKUP_RENDER_HH

#include <moppe/game/car_render.hh>

namespace moppe::game {
  // The 4x4 open-bed pickup truck (models/pickup.blend): two-tone steel-blue
  // & cream body, timber-railed cargo bed, roll bar with roof spot lamps,
  // 31" all-terrain wheels, tinted glass, and seated riders.
  void render_pickup (render::Renderer& r,
                      render::DrawList& dl,
                      const CarPose& pickup,
                      JeepRiders riders,
                      uint64_t motion_base);
}

#endif
