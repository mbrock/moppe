#include <moppe/game/boat_render.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/helicopter_render.hh>
#include <moppe/game/jeep_render.hh>
#include <moppe/game/jet_ski_render.hh>
#include <moppe/game/long_john_render.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/mountain_bike_render.hh>
#include <moppe/game/pickup_render.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/spaceship_model.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/tractor_render.hh>
#include <moppe/game/vehicle_render.hh>

namespace moppe::game {
  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace fleet_drawing {
      // Each machine's motion is told apart from every other's by Machine
      // and owner slot (0 = local, 1..N = companions).
      constexpr std::uint64_t local_motion_bases[machine_count] = {
        0x1000, 0x5000, 0xA000, 0xC000, 0x8000, 0xD000, 0xF000, 0xD100,
        0xD200, 0xD300, 0xD400, 0xD500, 0xD600, 0xD700, 0xD800, 0xD900,
        0xDA00, 0xDB00, 0xDC00, 0xDD00, 0xDE00, 0xDF00, 0xE000, 0xE100,
      };

      std::uint64_t motion_base_for (std::uint32_t owner_slot, std::size_t i) {
        if (owner_slot == 0)
          return local_motion_bases[i];
        return 0x10000ULL +
               static_cast<std::uint64_t> (owner_slot) * 0x2000ULL +
               static_cast<std::uint64_t> (i) * 0x100ULL;
      }

      // The trailer's shadow, behind the tractor's own.
      constexpr meters_t trailer_shadow_radius = 2.4f * u::m;

      void draw (const FleetScene& s,
                 Machine machine,
                 const VehiclePose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        switch (machine) {
        case Machine::bike:
          render_vehicle (s.r,
                          s.dl,
                          pose,
                          who.driver.has_value (),
                          base,
                          who.driver.value_or (Outfit::blue_jacket));
          return;
        case Machine::mountain_bike:
          render_mountain_bike (s.r, s.dl, pose, who.driver, base);
          return;
        case Machine::long_john:
          render_long_john (s.r, s.dl, pose, who.driver, base);
          return;
        default:
          return;
        }
      }

      void draw (const FleetScene& s,
                 Machine machine,
                 const CarPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        const JeepRiders riders {
          .driver = who.driver.has_value (),
          .passenger = who.passenger.has_value (),
          .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
          .passenger_outfit = who.passenger.value_or (Outfit::blue_jacket),
          .passenger_avatar = who.passenger_avatar,
          .passenger_headless = who.passenger_headless,
        };
        if (machine == Machine::snowmobile)
          render_snowmobile (s, pose, who, base);
        else if (machine == Machine::fire_truck) {
          static const FireTruckEquip parked_equip { .lights_on = false };
          render_fire_truck (
            s, pose, who, s.fire_truck ? *s.fire_truck : parked_equip, base);
        } else if (machine == Machine::harvester) {
          static const HarvesterEquip parked_equip { .lights_on = false };
          render_harvester (
            s, pose, who, s.harvester ? *s.harvester : parked_equip, base);
        } else if (machine == Machine::caddy)
          render_caddy (s.r, s.dl, pose, riders, base);
        else if (machine == Machine::pickup)
          render_pickup (s.r, s.dl, pose, riders, base);
        else if (machine == Machine::rally_car)
          render_rally_car (s, pose, who, base);
        else if (machine == Machine::police_car)
          render_police_car (s, pose, who, base);
        else if (machine == Machine::garbage_truck) {
          static const GarbageTruckEquip parked_equip { .lights_on = false };
          render_garbage_truck (s,
                                pose,
                                who,
                                s.garbage_truck ? *s.garbage_truck
                                                : parked_equip,
                                base);
        } else if (machine == Machine::timber_truck) {
          static const TimberTruckEquip parked_equip { .lights_on = false };
          render_timber_truck (s,
                               pose,
                               who,
                               s.timber_truck ? *s.timber_truck : parked_equip,
                               base);
        } else if (machine == Machine::monster_truck) {
          static const MonsterTruckEquip parked_equip { .lights_on = false };
          render_monster_truck (s,
                                pose,
                                who,
                                s.monster_truck ? *s.monster_truck
                                                : parked_equip,
                                base);
        } else if (machine == Machine::ice_cream_truck) {
          static const IceCreamTruckEquip parked_equip { .lights_on = false };
          render_ice_cream_truck (s,
                                  pose,
                                  who,
                                  s.ice_cream_truck ? *s.ice_cream_truck
                                                    : parked_equip,
                                  base);
        } else
          render_jeep (s.r, s.dl, pose, riders, base);
      }

      // Its pilot and passenger sit behind tinted glass, not drawn.
      void draw (const FleetScene& s,
                 Machine machine,
                 const HelicopterPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        if (machine == Machine::nasa_shuttle) {
          static const NasaShuttleEquip parked_equip {};
          render_nasa_shuttle (s,
                               pose,
                               who,
                               s.nasa_shuttle ? *s.nasa_shuttle : parked_equip,
                               base);
          return;
        }
        if (machine == Machine::spaceship) {
          const auto& hull = model_mesh::styled_cache<render::MeshPtr> (
            model_mesh::active_vehicle_style (), [&] (const VehiclePaint* p) {
              return model_mesh::bake_body (s.r, spaceship_model::body, p);
            });
          s.r.draw_mesh (
            *hull,
            model_mesh::body_frame (pose.position, pose.forward, pose.up),
            base + 1);
          return;
        }
        if (machine == Machine::x_wing) {
          static const XWingEquip parked_equip {};
          render_x_wing (
            s, pose, who, s.x_wing ? *s.x_wing : parked_equip, base);
          return;
        }
        if (machine == Machine::plane) {
          static const PlaneEquip parked_equip {};
          render_plane (s, pose, who, s.plane ? *s.plane : parked_equip, base);
          return;
        }
        if (machine == Machine::ufo) {
          static const UfoEquip parked_equip {};
          render_ufo (s, pose, who, s.ufo ? *s.ufo : parked_equip, base);
          return;
        }
        render_helicopter (s.r, pose, base);
      }

      void draw (const FleetScene& s,
                 Machine,
                 const TractorPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        render_tractor (s.r, s.dl, pose, who.driver, base);
      }

      void draw (const FleetScene& s,
                 Machine,
                 const BoatPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        render_boat (s.r,
                     s.dl,
                     pose,
                     who.driver,
                     base,
                     s.rod,
                     s.time,
                     who.passenger,
                     who.passenger_avatar,
                     who.passenger_headless);
      }

      void draw (const FleetScene& s,
                 Machine,
                 const JetSkiPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        render_jet_ski (s.r,
                        s.dl,
                        pose,
                        who.driver,
                        base,
                        who.passenger,
                        who.passenger_avatar,
                        who.passenger_headless);
      }
    }
  }

  using namespace fleet_drawing;

  void draw_fleet (const FleetScene& scene,
                   const FleetPoses& fleet,
                   const FleetRiders& riders,
                   std::uint32_t owner_slot) {
    for_each_machine (fleet, [&] (Machine m, const auto& pose) {
      // Include the rotor, riders and the blob projected up to 30 m below.
      // A detached trailer can be visible independently of the tractor.
      constexpr meters_t reach = 40.0f * u::m;
      bool seen = scene.r.in_scene (pose.position, reach);
      if constexpr (requires { pose.trailer_position; })
        seen |= scene.r.in_scene (pose.trailer_position, reach);
      if (!seen && !(m == Machine::boat && scene.rod))
        return;
      const std::size_t i = static_cast<std::size_t> (m);
      if (scene.blob) {
        const meters_t radius = machine_kind (m).shadow_radius;
        if (radius > 0.0f * u::m)
          scene.blob->draw (scene.dl, *scene.surface, pose.position, radius);
        if constexpr (requires { pose.trailer_position; })
          scene.blob->draw (scene.dl,
                            *scene.surface,
                            pose.trailer_position,
                            trailer_shadow_radius);
      }
      const model_mesh::ScopedVehicleStyle vehicle_guard (
        scene.vehicle_style ? &scene.vehicle_style->of (m) : nullptr);
      draw (scene, m, pose, riders[i], motion_base_for (owner_slot, i));
    });
  }

  void cast_fleet (render::Renderer& r,
                   render::DrawList& dl,
                   const FleetPoses& fleet,
                   const FireTruckEquip* fire_truck,
                   const HarvesterEquip* harvester) {
    const FleetScene scene {
      .r = r, .dl = dl, .fire_truck = fire_truck, .harvester = harvester
    };
    for_each_machine (fleet, [&] (Machine m, const auto& pose) {
      draw (scene, m, pose, Riders {}, 0);
    });
  }
}
