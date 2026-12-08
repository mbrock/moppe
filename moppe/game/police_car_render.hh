#ifndef MOPPE_GAME_POLICE_CAR_RENDER_HH
#define MOPPE_GAME_POLICE_CAR_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe::game {
  void render_police_car (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          std::uint64_t base);

  // Additive glows: headlights and tail lamps, and, with the blue lights
  // on, the roof bar flashing side to side and the grille strobes.
  void render_police_car_lights (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const PoliceCarEquip& equip,
                                 const position_t& camera,
                                 seconds_t time);
}

#endif
