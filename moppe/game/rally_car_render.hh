#ifndef MOPPE_GAME_RALLY_CAR_RENDER_HH
#define MOPPE_GAME_RALLY_CAR_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe::game {
  // Quad rally light-pod and turbo anti-lag state of the forest rally car.
  struct RallyCarEquip {
    bool lights_on = true;
    bool turbo = false;
  };

  void render_rally_car (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         std::uint64_t base);

  // Additive quad rally light-pod glows, headlights, taillights, and twin
  // exhaust turbo anti-lag flames.
  void render_rally_car_lights (render::Renderer& renderer,
                                const CarPose& pose,
                                const RallyCarEquip& equip,
                                const position_t& camera,
                                seconds_t time);
}

#endif
