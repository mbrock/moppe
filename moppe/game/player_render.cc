#include <moppe/game/player_render.hh>

#include <moppe/game/caddy_render.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/garments.hh>
#include <moppe/game/glider_render.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/parachute_render.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/mov/ground_contact.hh>

namespace moppe::game {
  namespace {
    namespace player_drawing {
      std::uint64_t glider_motion_base (std::uint32_t owner_slot) {
        if (owner_slot == 0)
          return 0x2000ULL;
        return 0x4000ULL +
               static_cast<std::uint64_t> (owner_slot - 1) * 0x100ULL;
      }

      std::uint64_t flame_motion_base (std::uint32_t owner_slot) {
        if (owner_slot == 0)
          return 0x1000ULL;
        return 0x3000ULL +
               static_cast<std::uint64_t> (owner_slot - 1) * 0x100ULL;
      }
    }
  }

  std::optional<position_t>
  pick_origin (const MushroomPatch& mushrooms,
               const WalkerPose& walker,
               std::span<const std::uint32_t> picked) {
    if (walker.pick_age >= WalkerPose::pick_time || picked.empty () ||
        !mushrooms.has_site (picked.back ()))
      return std::nullopt;
    const auto at = mushrooms.base_near (picked.back (), walker.position);
    // A pick can be followed by a teleport in the same gesture.
    if ((at - walker.position).magnitude () > 4.f * u::m)
      return std::nullopt;
    return at;
  }

  Footing walker_footing (const WorldGround& ground, const WalkerPose& pose) {
    // Foot IK and the contact shadow need the visible surface even
    // without skis. Ice also has traction cover but no powder mantle.
    const auto at = plan (pose.position);
    if (pose.swimming)
      return { .immersion =
                 terrain::surface_elevation_value (ground.still_water (at)) *
                   u::m -
                 y_of (pose.position) };
    proportion_t snow {};
    if (!pose.runners.skating () &&
        y_of (pose.position) >
          ground.world.water_level + .44f * ground.land_relief &&
        !(ground.water_depth (at) > terrain::ElevationChange {}))
      snow = ground.snow_cover (at);
    return { .surface = &ground.surface (),
             .obstacles = &ground.trunks,
             .snow = snow };
  }

  void draw_player (render::Renderer& r,
                    render::DrawList& dl,
                    seconds_t time,
                    BlobShadow& blob,
                    const map::SurfaceGeometry& surface,
                    const WorldGround& ground,
                    const PlayerRenderState& player) {
    const figure::ScopedStream stream (r, player.owner_slot, time);
    const figure::ScopedAvatar avatar_guard (player.avatar_style);
    const figure::ScopedHeadless headless_guard (player.headless);
    std::optional<position_t> wearer;
    bool indoors = false, seated = false;
    if (player.walker) {
      wearer = player.walker->position;
    } else if (player.fleet) {
      for (std::size_t i = 0; i < player.riders.size (); ++i) {
        if (!player.riders[i].driver)
          continue;
        const auto m = static_cast<Machine> (i);
        wearer = visit (*player.fleet, m, [] (Machine, const auto& pose) {
          return pose.position;
        });
        seated = !player.riders[i].boarding;
        indoors = seated && m != Machine::bike && m != Machine::long_john &&
                  m != Machine::mountain_bike && m != Machine::snowmobile &&
                  m != Machine::jet_ski && m != Machine::boat;
        break;
      }
    }
    const figure::ScopedGarments clothing (player.owner_slot,
                                           time,
                                           wearer,
                                           player.walker &&
                                             player.walker->swimming,
                                           indoors,
                                           seated);

    if (player.fleet) {
      draw_fleet ({ .r = r,
                    .dl = dl,
                    .time = time,
                    .rod = player.helm_rod,
                    .blob = &blob,
                    .surface = &surface,
                    .equip = player.equip,
                    .vehicle_style = player.vehicle_style },
                  *player.fleet,
                  player.riders,
                  player.owner_slot);
    }

    if (player.sling)
      render_sling (dl, *player.sling);
    if (player.heli_bucket && player.heli_bucket->active ())
      player.heli_bucket->draw_solid (dl, &blob, &surface);
    if (player.timber)
      render_harvester_timber (dl, *player.timber);
    if (player.fire_hose && player.fire_hose->active ())
      player.fire_hose->draw (dl, player.fire_hose_spraying);

    if (player.hung &&
        (hammock_middle (player.hammock) - dl.origin ()).magnitude () <
          185.f * u::m)
      draw_hammock (dl, player.hammock, player.hammock_load, player.swing);
    // Only build the tiny hardware and oil bubbles near the camera.
    // The light and flame remain visible from across the lake.
    if (player.hearth_laid &&
        (player.hearth - dl.origin ()).magnitude () < 110.f * u::m)
      draw_hearth (dl, player.hearth, player.fire_burn);
    if (player.pan_on &&
        (player.pan_place - dl.origin ()).magnitude () < 58.f * u::m) {
      // Walking away leaves a pan frying quietly on the stones.
      const bool attended =
        player.walker &&
        (player.walker->position - player.pan_place).magnitude () < pan_reach;
      draw_pan (dl,
                player.pan_place,
                player.pan_yaw.numerical_value_in (u::rad) * u::rad,
                player.pan_mushrooms,
                player.pan_cooked,
                player.pan_fish,
                player.pan_eggs,
                attended ? player.pan_motion : PanMotion {},
                time);
    }

    if (player.walker &&
        show_place_rest (player.place_rest, player.place_rest_load)) {
      // Use a nearby origin throughout contact, including the first step.
      auto seat = player.place_rest;
      auto walker = *player.walker;
      const auto origin = seat.seat;
      walker.position -= origin.delta_from_zero ();
      seat.seat = {};
      dl.push ();
      dl.translate (origin);
      figure::draw (dl,
                    pose_place_visit (seat,
                                      walker,
                                      player.place_rest_load,
                                      player.gaze_yaw,
                                      player.gaze_pitch,
                                      time,
                                      player.performance),
                    player.outfit);
      dl.pop ();
      const auto& f = direction_value (player.place_rest.forward);
      const direction_t right = unit_direction (Vec3 (-f[2], 0.0f, f[0]));
      const position_t beside =
        player.place_rest.seat +
        quantity_cast<isq::position_vector> (
          along (right, 0.72f * u::m) +
          along (player.place_rest.forward, 0.22f * u::m));
      const position_t floor =
        player.place_rest.kind == PlaceRest::Kind::shelter
          ? beside
          : at_height (plan (beside),
                       terrain::surface_elevation_value (
                         ground.elevation (plan (beside))) *
                         u::m);
      render_basket_set_down (
        dl, floor, player.place_rest.forward, player.basket);
    } else if (player.walker && player.hung &&
               player.hammock_load > .001f * proportion[one]) {
      // The canvas and sleeper share a nearby origin. At the far end of
      // a large map a single float step can swallow a whole breath.
      auto site = player.hammock;
      const auto mid = hammock_middle (site);
      for (auto& end : site.strap)
        end -= mid.delta_from_zero ();
      auto walker = *player.walker;
      walker.position -= mid.delta_from_zero ();
      if (walker.rod)
        walker.rod->water -= mid.delta_from_zero ();
      if (walker.rope_end)
        *walker.rope_end -= mid.delta_from_zero ();
      const auto pose =
        pose_settling (site,
                       player.swing,
                       resting_gaze (site, player.gaze_yaw, player.gaze_pitch),
                       time,
                       walker,
                       player.hammock_load,
                       { &surface, &ground.trunks, mid });
      blob.under_walker (dl, surface, pose, mid);
      dl.push ();
      dl.translate (mid);
      figure::draw (dl, pose, player.outfit);
      dl.pop ();
      if (!player.basket.empty ()) {
        const direction_t across = hammock_across (player.hammock);
        const direction_t way = hammock_along (player.hammock);
        const position_t beside =
          hammock_middle (player.hammock) +
          quantity_cast<isq::position_vector> (along (across, .75f * u::m) -
                                               along (way, .5f * u::m));
        const position_t floor = at_height (
          plan (beside), mov::mesh_contact (surface, plan (beside)).height);
        render_basket_set_down (dl, floor, way, player.basket);
      }
    } else if (player.walker && !player.hide_walker && player.performance &&
               player.performance->handling ()) {
      auto local = *player.walker;
      local.position = {};
      const auto pose =
        pose_sauna_performance (local, time, *player.performance);
      blob.under_walker (dl, surface, pose, player.walker->position);
      dl.push ();
      dl.translate (player.walker->position);
      figure::draw (dl, pose, player.outfit);
      dl.pop ();
    } else if (player.walker && !player.hide_walker) {
      render_walker (dl,
                     *player.walker,
                     time,
                     player.basket,
                     player.outfit,
                     walker_footing (ground, *player.walker),
                     &blob,
                     sauna_hook ({}, player.performance));
    }

    if (player.pick_base && player.walker && !player.basket.empty ())
      render_pick (dl,
                   *player.walker,
                   time,
                   player.basket.back (),
                   *player.pick_base,
                   { &surface, &ground.trunks });

    if (player.glider) {
      blob.draw (dl, surface, player.glider->position, 3.4f * u::m);
      render_glider (r,
                     dl,
                     *player.glider,
                     player.fleet ? &player.fleet->bike : nullptr,
                     time,
                     player_drawing::glider_motion_base (player.owner_slot),
                     player.outfit);
    }
    if (player.pogo) {
      blob.draw (dl,
                 surface,
                 player.pogo->position + quantity_cast<isq::position_vector> (
                                           displacement (Vec3 (0, 0.5f, 0))),
                 0.85f * u::m);
      render_pogo (dl, *player.pogo, time, player.outfit, true);
    }
    if (player.parachute) {
      blob.draw (dl,
                 surface,
                 player.parachute->position +
                   quantity_cast<isq::position_vector> (
                     displacement (Vec3 (0, 1.5f, 0))),
                 2.8f * u::m);
      render_parachute (dl, *player.parachute, time, player.outfit, true);
    }
  }

  void draw_player_glows (render::Renderer& r,
                          const FrameView& frame,
                          const PlayerGlowState& player) {
    if (player.fleet) {
      if (player.show_bike_flames) {
        render_vehicle_flames (
          r,
          player.fleet->bike,
          frame.camera.position,
          frame.lighting.time,
          player_drawing::flame_motion_base (player.owner_slot));
      }
      if (player.equip) {
        render_fire_truck_beacons (r,
                                   player.fleet->fire_truck,
                                   player.equip->fire_truck,
                                   frame.camera.position,
                                   frame.lighting.time);
        render_harvester_beacons (r,
                                  player.fleet->harvester,
                                  player.equip->harvester,
                                  frame.camera.position,
                                  frame.lighting.time);
        // The switch remembers its setting while parked. Like the
        // headlight beams, the rally pods need a driver in this car.
        if (player.driven == Machine::rally_car)
          render_rally_car_lights (r,
                                   player.fleet->rally_car,
                                   player.equip->rally_car,
                                   frame.camera.position,
                                   frame.lighting.time);
        render_police_car_lights (r,
                                  player.fleet->police_car,
                                  player.equip->police_car,
                                  frame.camera.position,
                                  frame.lighting.time);
        render_garbage_truck_beacons (r,
                                      player.fleet->garbage_truck,
                                      player.equip->garbage_truck,
                                      frame.camera.position,
                                      frame.lighting.time);
        render_timber_truck_beacons (r,
                                     player.fleet->timber_truck,
                                     player.equip->timber_truck,
                                     frame.camera.position,
                                     frame.lighting.time);
        render_plane_glows (r,
                            player.fleet->plane,
                            player.equip->plane,
                            frame.camera.position,
                            frame.lighting.time);
        render_monster_truck_glows (r,
                                    player.fleet->monster_truck,
                                    player.equip->monster_truck,
                                    frame.camera.position,
                                    frame.lighting.time);
        render_ice_cream_truck_glows (r,
                                      player.fleet->ice_cream_truck,
                                      player.equip->ice_cream_truck,
                                      frame.camera.position,
                                      frame.lighting.time);
        render_nasa_shuttle_glows (r,
                                   player.fleet->nasa_shuttle,
                                   player.equip->nasa_shuttle,
                                   frame.camera.position,
                                   frame.lighting.time);
      }
    }
    if (player.water_cannon) {
      player.water_cannon->draw (
        r, frame.camera.position, frame.lighting.daylight, frame.lighting.time);
    }
    if (player.heli_bucket) {
      player.heli_bucket->draw_water (
        r, frame.camera.position, frame.lighting.daylight, frame.lighting.time);
    }
    if (player.hearth_laid) {
      draw_fire (r,
                 player.hearth,
                 frame.camera.position,
                 player.fire_burn,
                 frame.lighting.time);
    }
  }
}
