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
#include <moppe/game/vehicle_equip.hh>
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

      // Default parked equipment when no live FleetEquip is provided.
      const FleetEquip& parked_equipment () {
        static const FleetEquip parked = [] {
          FleetEquip e {};
          e.fire_truck.lights_on = false;
          e.harvester.lights_on = false;
          e.garbage_truck.lights_on = false;
          e.timber_truck.lights_on = false;
          e.monster_truck.lights_on = false;
          e.ice_cream_truck.lights_on = false;
          return e;
        }();
        return parked;
      }

      void draw (const FleetScene& s,
                 Machine machine,
                 const CarPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        const FleetEquip& equip = s.equip ? *s.equip : parked_equipment ();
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
        else if (machine == Machine::fire_truck)
          render_fire_truck (s, pose, who, equip.fire_truck, base);
        else if (machine == Machine::harvester)
          render_harvester (s, pose, who, equip.harvester, base);
        else if (machine == Machine::caddy)
          render_caddy (s.r, s.dl, pose, riders, base);
        else if (machine == Machine::pickup)
          render_pickup (s.r, s.dl, pose, riders, base);
        else if (machine == Machine::rally_car)
          render_rally_car (s, pose, who, base);
        else if (machine == Machine::police_car)
          render_police_car (s, pose, who, base);
        else if (machine == Machine::garbage_truck)
          render_garbage_truck (s, pose, who, equip.garbage_truck, base);
        else if (machine == Machine::timber_truck)
          render_timber_truck (s, pose, who, equip.timber_truck, base);
        else if (machine == Machine::monster_truck)
          render_monster_truck (s, pose, who, equip.monster_truck, base);
        else if (machine == Machine::ice_cream_truck)
          render_ice_cream_truck (s, pose, who, equip.ice_cream_truck, base);
        else
          render_jeep (s.r, s.dl, pose, riders, base);
      }

      // Its pilot and passenger sit behind tinted glass, not drawn.
      void draw (const FleetScene& s,
                 Machine machine,
                 const HelicopterPose& pose,
                 const Riders& who,
                 std::uint64_t base) {
        const FleetEquip& equip = s.equip ? *s.equip : parked_equipment ();
        if (machine == Machine::nasa_shuttle) {
          render_nasa_shuttle (s, pose, who, equip.nasa_shuttle, base);
          return;
        }
        if (machine == Machine::spaceship) {
          const auto& hull = model_mesh::styled_cache<render::MeshPtr> (
            s.r,
            model_mesh::active_vehicle_style (),
            [&] (const VehiclePaint* p) {
              return model_mesh::bake_body (s.r, spaceship_model::body, p);
            });
          s.r.draw_mesh (
            *hull,
            model_mesh::body_frame (pose.position, pose.forward, pose.up),
            base + 1);
          return;
        }
        if (machine == Machine::x_wing) {
          render_x_wing (s, pose, who, equip.x_wing, base);
          return;
        }
        if (machine == Machine::plane) {
          render_plane (s, pose, who, equip.plane, base);
          return;
        }
        if (machine == Machine::ufo) {
          render_ufo (s, pose, who, equip.ufo, base);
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
                   const FleetEquip* equip,
                   const render::ShadowCascade* cascade,
                   bool warm_models) {
    const FleetScene scene { .r = r, .dl = dl, .equip = equip };
    // A cut can reveal several stock models at once. During customization
    // let one more machine reach the renderer each frame. Its normal mesh
    // bounds test rejects off-map parts after the cache has been filled.
    using Warmed = std::array<bool, machine_count>;
    static constexpr int warm_key = 0;
    Warmed* warmed =
      warm_models ? &r.cached_resource<Warmed> (
                      &warm_key, [] (render::Renderer&) { return Warmed {}; })
                  : nullptr;
    // Only the near cascade draws mesh casters. Test its light-space
    // footprint before requesting any model parts, even on first use.
    // Leave depth to the renderer so off-camera casters still contribute.
    const auto casts = [&] (position_t at) {
      if (!cascade)
        return true;
      const auto p = cascade->focus_light_view_proj.transform_point (
        position_value (at) - position_value (cascade->focus));
      constexpr meters_t reach = 40.0f * u::m;
      return std::max (std::abs (p[0]), std::abs (p[1])) * cascade->radius <=
             cascade->radius + reach;
    };
    for_each_machine (fleet, [&] (Machine m, const auto& pose) {
      bool seen = casts (pose.position);
      if constexpr (requires { pose.trailer_position; })
        seen |= casts (pose.trailer_position);
      if (warmed) {
        auto& ready = (*warmed)[static_cast<std::size_t> (m)];
        if (!seen && !ready && warm_models) {
          seen = true;
          warm_models = false;
        }
        ready |= seen;
      }
      if (seen)
        draw (scene, m, pose, Riders {}, 0);
    });
  }

  void draw_nasa_shuttle_only (const FleetScene& scene,
                               const FleetPoses& fleet,
                               const FleetRiders& riders,
                               std::uint32_t owner_slot) {
    constexpr std::size_t i = static_cast<std::size_t> (Machine::nasa_shuttle);
    const HelicopterPose& pose = fleet.nasa_shuttle;
    if (scene.blob && scene.surface) {
      const meters_t radius =
        machine_kind (Machine::nasa_shuttle).shadow_radius;
      if (radius > 0.0f * u::m)
        scene.blob->draw (scene.dl, *scene.surface, pose.position, radius);
    }
    const model_mesh::ScopedVehicleStyle vehicle_guard (
      scene.vehicle_style ? &scene.vehicle_style->of (Machine::nasa_shuttle)
                          : nullptr);
    draw (scene,
          Machine::nasa_shuttle,
          pose,
          riders[i],
          motion_base_for (owner_slot, i));
  }

  void cast_nasa_shuttle_only (render::Renderer& r,
                               render::DrawList& dl,
                               const FleetPoses& fleet,
                               const FleetEquip* equip) {
    const FleetScene scene { .r = r, .dl = dl, .equip = equip };
    draw (scene, Machine::nasa_shuttle, fleet.nasa_shuttle, Riders {}, 0);
  }
}
