#ifndef MOPPE_GAME_SPECIAL_VEHICLES_RENDER_HH
#define MOPPE_GAME_SPECIAL_VEHICLES_RENDER_HH

// Procedural PBR renderers for the Garbage Truck (sopbil), Swedish Timber Truck
// (timmerbil), and brick-built LEGO X-Wing Starfighter.

#include <moppe/game/fleet_render.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <cstdint>

namespace moppe::game {
  void render_garbage_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders& who,
                             const GarbageTruckEquip& equip,
                             std::uint64_t base);

  void render_garbage_truck_beacons (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const GarbageTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time);

  void render_timber_truck (const FleetScene& scene,
                            const CarPose& pose,
                            const Riders& who,
                            const TimberTruckEquip& equip,
                            std::uint64_t base);

  void render_timber_truck_beacons (render::Renderer& renderer,
                                    const CarPose& pose,
                                    const TimberTruckEquip& equip,
                                    const position_t& camera,
                                    seconds_t time);

  // Where the X-Wing's four cannons' muzzles are in its model space, with
  // its S-foils `wings_open` of the way to attack position.
  std::array<displacement_t, 4> x_wing_muzzles (proportion_t wings_open);

  void render_x_wing (const FleetScene& scene,
                      const HelicopterPose& pose,
                      const Riders& who,
                      const XWingEquip& equip,
                      std::uint64_t base);

  void render_x_wing_glows (render::Renderer& renderer,
                            const HelicopterPose& pose,
                            const XWingEquip& equip,
                            const position_t& camera,
                            seconds_t time);

  void render_plane (const FleetScene& scene,
                     const HelicopterPose& pose,
                     const Riders& who,
                     const PlaneEquip& equip,
                     std::uint64_t base);

  void render_plane_glows (render::Renderer& renderer,
                           const HelicopterPose& pose,
                           const PlaneEquip& equip,
                           const position_t& camera,
                           seconds_t time);

  void render_monster_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders& who,
                             const MonsterTruckEquip& equip,
                             std::uint64_t base);

  void render_monster_truck_glows (render::Renderer& renderer,
                                   const CarPose& pose,
                                   const MonsterTruckEquip& equip,
                                   const position_t& camera,
                                   seconds_t time);

  void render_ice_cream_truck (const FleetScene& scene,
                               const CarPose& pose,
                               const Riders& who,
                               const IceCreamTruckEquip& equip,
                               std::uint64_t base);

  void render_ice_cream_truck_glows (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const IceCreamTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time);

  void render_ufo (const FleetScene& scene,
                   const HelicopterPose& pose,
                   const Riders& who,
                   const UfoEquip& equip,
                   std::uint64_t base);

  void render_ufo_glows (render::Renderer& renderer,
                         const HelicopterPose& pose,
                         const UfoEquip& equip,
                         const position_t& camera,
                         seconds_t time);

  void render_nasa_shuttle (const FleetScene& scene,
                            const HelicopterPose& pose,
                            const Riders& who,
                            const NasaShuttleEquip& equip,
                            std::uint64_t base);

  void render_nasa_shuttle_glows (render::Renderer& renderer,
                                  const HelicopterPose& pose,
                                  const NasaShuttleEquip& equip,
                                  const position_t& camera,
                                  seconds_t time);
}

#endif
