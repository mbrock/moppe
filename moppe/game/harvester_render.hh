#ifndef MOPPE_GAME_HARVESTER_RENDER_HH
#define MOPPE_GAME_HARVESTER_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe::game {
  // World-space position of the harvester head's chainsaw bar / grapple throat,
  // for tree targeting and sawdust emission.
  position_t harvester_head_position (const CarPose& pose,
                                      const HarvesterEquip& equip);

  void render_harvester (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         const HarvesterEquip& equip,
                         std::uint64_t base);

  // Draws persistent cut wood stumps and dropped timber logs in the world.
  void render_harvester_timber (render::DrawList& dl,
                                const HarvesterEquip& equip);

  // Additive twin amber rotating roof beacons and LED work-light halos.
  void render_harvester_beacons (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const HarvesterEquip& equip,
                                 const position_t& camera,
                                 seconds_t time,
                                 std::uint64_t motion_id = 0);
}

#endif
