#include <moppe/game/boarding.hh>
#include <moppe/game/boat_render.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/fleet_scale.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/helicopter_render.hh>
#include <moppe/game/jeep_render.hh>
#include <moppe/game/jet_ski_render.hh>
#include <moppe/game/long_john_render.hh>
#include <moppe/game/mountain_bike_render.hh>
#include <moppe/game/pickup_render.hh>
#include <moppe/game/places.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/showroom.hh>
#include <moppe/game/spaceship_model.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/tractor_render.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/game/vehicle_missions.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/mov/tractor.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>

namespace moppe::game {
  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace fleet_drawing {
      // Each machine's motion is told apart from every other's by Machine
      // and owner slot (0 = local, 1..N = companions).
      std::uint64_t motion_base_for (std::uint32_t owner_slot, std::size_t i) {
        const auto base =
          owner_slot == 0 ? 0xD000ULL : 0x10000ULL + owner_slot * 0x2000ULL;
        return base + i * 0x100ULL;
      }

      // Use the spring travel in the snapshot for local and companion
      // vehicles alike. These quads batch with the existing body shadow.
      proportion_t contact_weight (const FleetScene& s, position_t at) {
        const auto distance = (at - s.dl.origin ()).magnitude ();
        const auto fade = (42.f * u::m - distance) / (16.f * u::m);
        return std::clamp (scalar_value (fade), 0.f, 1.f) * proportion[one];
      }

      void tyre (const FleetScene& s,
                 const Mat4& frame,
                 displacement_t hub,
                 meters_t drop,
                 meters_t radius,
                 proportion_t weight) {
        const auto centre = hub - displacement (0.f * u::m, drop, 0.f * u::m);
        s.blob->under_tyre (
          s.dl,
          *s.surface,
          position (frame.transform_point (displacement_value (centre))),
          radius,
          weight);
      }

      template <class Pose>
      void contacts (const FleetScene& s, const Tyres& wheels, const Pose& p) {
        if (wheels.front_radius <= meters_t {})
          return;
        const auto weight = contact_weight (s, p.position);
        if (weight <= 0.f)
          return;
        if constexpr (requires { p.scale; })
          if (p.scale != 1.f * scale_factor[one])
            return; // A miniature on another vehicle's bed.
        if constexpr (requires { p.front_wheel_drop; }) {
          const auto frame = model_mesh::body_frame (p.position,
                                                     p.render_orientation,
                                                     p.render_normal) *
                             Mat4::rotation (p.lean, Vec3 (0, 0, 1));
          tyre (s,
                frame,
                wheels.front,
                p.front_wheel_drop,
                wheels.front_radius,
                weight);
          tyre (s,
                frame,
                wheels.rear,
                p.rear_wheel_drop,
                wheels.rear_radius,
                weight);
        } else if constexpr (requires { p.wheel_drop; }) {
          const auto frame =
            model_mesh::body_frame (p.position, p.forward, p.up);
          for (int i = 0; i < 4; ++i) {
            const auto hub = i < 2 ? wheels.front : wheels.rear;
            const auto x = (i % 2 ? -1.f : 1.f) * x_of (hub);
            tyre (s,
                  frame,
                  displacement (x, y_of (hub), z_of (hub)),
                  p.wheel_drop[i],
                  i < 2 ? wheels.front_radius : wheels.rear_radius,
                  weight);
          }
        }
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
                          who.driver.value_or (Outfit::blue_jacket),
                          who.from_the_seat,
                          s.time);
          if (!who.driver && !who.boarding && s.blob &&
              pose.scale == 1.f * scale_factor[one])
            render_bike_helmet (
              s.r, helmet_on_saddle (pose), pose.position, base);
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
          e.school_bus_lights = false;
          e.crane_truck.lights_on = false;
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
          .passenger_body = who.passenger_body,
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
        else if (machine == Machine::school_bus)
          render_school_bus (s, pose, who, base);
        else if (machine == Machine::crane_truck)
          render_crane_truck (s, pose, who, equip.crane_truck, base);
        else if (machine == Machine::timber_truck)
          render_timber_truck (s, pose, who, equip.timber_truck, base);
        else if (machine == Machine::monster_truck)
          render_monster_truck (s, pose, who, equip.monster_truck, base);
        else if (machine == Machine::ice_cream_truck)
          render_ice_cream_truck (s, pose, who, equip.ice_cream_truck, base);
        else
          render_jeep (s.r, s.dl, pose, riders, base);
      }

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
        if (machine == Machine::plane) {
          render_plane (s, pose, who, equip.plane, base);
          return;
        }
        render_helicopter (s, pose, who, base);
      }

      void draw (const FleetScene& s,
                 Machine m,
                 TractorPose pose,
                 const Riders& who,
                 std::uint64_t base) {
        // The hitch separation already includes the physics scale.
        const auto k =
          figure::ScopedAvatar::wearer ().vehicle_scale (m).numerical_value_in (
            one);
        if (k != 1.f)
          pose.trailer_position =
            pose.position + (pose.trailer_position - pose.position) / k;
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
                     who.passenger_headless,
                     who.passenger_body);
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
                        who.passenger_headless,
                        who.passenger_body);
      }
    }
  }

  using namespace fleet_drawing;

  namespace collection_shelf {
    constexpr auto bottom = 1.18f * u::m, top = 1.28f * u::m;
    constexpr auto back = -4.48f * u::m, front = -3.54f * u::m;
    constexpr auto half = .498f * u::m;
    constexpr meters_t centre (int index) {
      return (index - 9.5f) * u::m;
    }
  }

  void
  building_solids::add_collection_shelves (const Mat4& frame,
                                           std::vector<mov::SolidBox>& out) {
    // Only 4 mm between displays: one continuous board, not a wall
    // down to the floor or twenty separate miniature vehicles.
    int count = 0;
    for_each_machine_across (
      [&] (Machine m) { count += !retired_vehicle (m); });
    using namespace collection_shelf;
    if (count)
      add_local_box (frame,
                     centre (0) - half,
                     bottom,
                     back,
                     centre (count - 1) + half,
                     top,
                     front,
                     false,
                     out);
  }

  void draw_collection (const FleetScene& s,
                        position_t at,
                        direction_t heading,
                        int badges) {
    FleetPoses display {};
    const auto frame =
      model_mesh::body_frame (at, heading, mesh_primitives::world_up);
    auto& dl = s.dl;
    const auto mm = .001f * u::m;
    auto box =
      [&] (meters_t x, int y, int z, int w, int h, int d, DisplayColor c) {
        mesh_primitives::emit_box (dl,
                                   x - (w / 2) * mm,
                                   y * mm,
                                   (z - d / 2) * mm,
                                   x + (w / 2) * mm,
                                   (y + h) * mm,
                                   (z + d / 2) * mm,
                                   c);
      };
    int index = 0;
    for_each_machine (display, [&] (Machine m, auto& pose) {
      if (retired_vehicle (m))
        return;
      const auto centre = collection_shelf::centre (index++);
      {
        render::DrawList::Object shelf (dl);
        dl.mult (frame);
        dl.lit (true);
        mesh_primitives::emit_box (dl,
                                   centre - collection_shelf::half,
                                   collection_shelf::bottom,
                                   collection_shelf::back,
                                   centre + collection_shelf::half,
                                   collection_shelf::top,
                                   collection_shelf::front,
                                   { .08f, .13f, .19f });
        dl.lit (false);
        const int n = unlock_badges (m);
        box (centre,
             1200,
             -3530,
             820,
             38,
             26,
             n <= badges ? DisplayColor { .04f, 1.8f, 1.2f }
                         : DisplayColor { .44f, .14f, .06f });
        for (int j = 0; j < n; j++)
          box (centre + (100 * j - 150) * mm,
               1110,
               -3540,
               60,
               55,
               26,
               { 1, .62f, .1f });
      }
      const scale_factor_t k =
        (unlock_badges (m) == 4 ? .023f
         : m == Machine::school_bus || m == Machine::tractor ||
             m == Machine::fire_truck || m == Machine::crane_truck
           ? .073f
         : m == Machine::bike || m == Machine::mountain_bike ||
             m == Machine::long_john
           ? .27f
           : .14f) *
        scale_factor[one];
      pose.position = position (
        frame.transform_point (Vec3 (meters_value (centre), 1.30f, -4.f)));
      const auto sideways = spatial::left_of (heading);
      if constexpr (requires { pose.render_orientation; }) {
        pose.render_orientation = sideways;
        pose.position =
          pose.position + as_move (along (mesh_primitives::world_up,
                                          (m == Machine::bike ? .265f : 1.f) *
                                            k.numerical_value_in (one) * u::m));
      } else
        pose.forward = sideways;
      if constexpr (requires { pose.trailer_position; }) {
        pose.trailer_position =
          pose.position - as_move (along (sideways, 4.f * u::m));
        pose.trailer_forward = sideways;
      }
      render::DrawList::Object model (dl);
      const render::ModelScale small (pose.position, k);
      small.apply (dl);
      draw (s, m, pose, Riders {}, 0);
    });
  }

  static void
  tow_rig (const FleetScene& s, const CarPose& pickup, std::uint64_t id) {
    const auto frame =
      model_mesh::body_frame (pickup.position, pickup.forward, pickup.up);
    const auto rack = s.equip ? s.equip->water_cargo : WaterCargo {};
    auto& dl = s.dl;
    {
      render::DrawList::Object trailer (dl);
      dl.mult (frame);
      dl.lit (true);
      const auto mm = .001f * u::m;
      auto box =
        [&] (int x, int y, int z, int w, int h, int d, DisplayColor c) {
          mesh_primitives::emit_box (dl,
                                     (x - w / 2) * mm,
                                     y * mm,
                                     (z - d / 2) * mm,
                                     (x + w / 2) * mm,
                                     (y + h) * mm,
                                     (z + d / 2) * mm,
                                     c);
        };
      constexpr DisplayColor metal { .37f, .48f, .57f },
        rubber { .03f, .04f, .05f };
      constexpr int z = -5100, y = 320, w = 860, r = 320, len = 2960;
      constexpr int hitch = -2500;
      box (0, y + 90, (hitch + z) / 2, 86, 86, hitch - z, metal);
      box (0, y + 100, z, w * 2, 88, len, metal);
      for (int a : { -1, 1 }) {
        box (a * (w - 70), y + 196, z, 64, 76, len, rubber);
        box (a * (w + 85), y + r + 28, z, 208, 42, r * 3, metal);
        dl.push ();
        dl.rotate (90.f * u::deg, 0, 1, 0);
        for (int hub : { 0, 1 }) {
          auto radius = (hub ? r / 2 : r) * mm;
          mesh_primitives::emit_cyl_z (dl,
                                       -z * mm,
                                       y * mm,
                                       (a * (w + 94) - 85 - hub * 10) * mm,
                                       (a * (w + 94) + 85 + hub * 10) * mm,
                                       radius,
                                       radius,
                                       18,
                                       rubber,
                                       hub ? metal : rubber);
        }
        dl.pop ();
        dl.lit (false);
        box (
          a * (w - 90), y + 104, z - len / 2, 125, 68, 44, { 2, .03f, .01f });
        dl.lit (true);
      }
    }
    auto cargo =
      [&] (auto p, Machine m, scale_factor_t k, displacement_t offset) {
        p.position =
          position (frame.transform_point (displacement_value (offset)));
        p.forward = unit_direction (frame.transform_point (Vec3 (0, 0, 1)) -
                                    frame.transform_point (Vec3 {}));
        p.up = unit_direction (frame.transform_point (Vec3 (0, 1, 0)) -
                               frame.transform_point (Vec3 {}));
        render::DrawList::Object obj (dl);
        const render::ModelScale small (p.position, k);
        small.apply (dl);
        draw (s, m, p, Riders {}, id + (m == Machine::boat ? 0 : 32));
      };
    if (rack.boat)
      cargo (BoatPose {},
             Machine::boat,
             .37f * scale_factor[one],
             displacement ({}, .96f * u::m, -1.52f * u::m));
    if (rack.ski)
      cargo (JetSkiPose {},
             Machine::jet_ski,
             .8f * scale_factor[one],
             displacement ({}, .61f * u::m, -5.1f * u::m));
  }

  void draw_fleet (const FleetScene& scene,
                   const FleetPoses& fleet,
                   const FleetRiders& riders,
                   std::uint32_t owner_slot) {
    for_each_machine (fleet, [&] (Machine m, const auto& pose) {
      if (retired_vehicle (m) ||
          (scene.equip && scene.equip->water_cargo.carries (m)))
        return;
      // Include the rotor, riders and the blob projected up to 30 m below.
      // A detached trailer can be visible independently of the tractor.
      constexpr meters_t reach = 40.0f * u::m;
      bool seen = scene.r.in_scene (pose.position, reach);
      if constexpr (requires { pose.trailer_position; })
        seen |= scene.r.in_scene (pose.trailer_position, reach);
      if (!seen && !(m == Machine::boat && scene.rod))
        return;
      const render::DrawList::Object machine (scene.dl);
      const FleetScale scale (m, pose.position);
      scale.apply (scene.dl);
      const std::size_t i = static_cast<std::size_t> (m);
      if (scene.blob) {
        const auto& kind = machine_kind (m);
        const meters_t radius = kind.shadow_radius;
        if (radius > 0.0f * u::m)
          scene.blob->draw (scene.dl, *scene.surface, pose.position, radius);
        contacts (scene, kind.tyres, pose);
        if constexpr (requires { pose.trailer_position; }) {
          scene.blob->draw (scene.dl,
                            *scene.surface,
                            pose.trailer_position,
                            trailer_shadow_radius);
          const auto weight = contact_weight (scene, pose.trailer_position);
          if (weight > 0.f) {
            const auto frame = model_mesh::body_frame (
              pose.trailer_position, pose.trailer_forward, pose.trailer_up);
            for (int k = 0; k < 2; ++k) {
              const auto x = (k ? -1.f : 1.f) * mov::Tractor::trailer_track;
              constexpr auto tyre_radius = mov::Tractor::trailer_radius;
              tyre (scene,
                    frame,
                    displacement (x, tyre_radius, 0.f * u::m),
                    pose.trailer_wheel_drop[k],
                    tyre_radius,
                    weight);
            }
          }
        }
      }
      const model_mesh::ScopedVehicleStyle vehicle_guard (
        scene.vehicle_style ? &scene.vehicle_style->of (m) : nullptr);
      const auto motion = motion_base_for (owner_slot, i);
      if (m == Machine::pickup)
        tow_rig (scene, fleet.pickup, motion + 128);
      const auto& who = riders[i];
      if (who.boarding && who.driver) {
        // A single, continuous driver, including the frame when
        // controls pass to the vehicle. Keep any passenger seated.
        auto seated = who;
        seated.driver.reset ();
        draw (scene, m, pose, seated, motion);
        if (scene.blob && scene.surface)
          scene.blob->under_walker (
            scene.dl, *scene.surface, who.boarding->local, pose.position);
        scene.dl.push ();
        scene.dl.translate (pose.position);
        draw_boarding (scene.dl, fleet, *who.boarding, *who.driver);
        scene.dl.pop ();
        if (who.boarding->helmet)
          render_bike_helmet (
            scene.r, *who.boarding->helmet, pose.position, motion);
      } else {
        draw (scene, m, pose, who, motion);
      }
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
      if (retired_vehicle (m) || (equip && equip->water_cargo.carries (m)))
        return;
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
      if (seen) {
        const FleetScale scale (m, pose.position);
        draw (scene, m, pose, Riders {}, 0);
      }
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
