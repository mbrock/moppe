#include <moppe/game/fleet_scale.hh>
#include <moppe/game/player_render.hh>

#include <moppe/game/caddy_render.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/glider_render.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/market_render.hh>
#include <moppe/game/parachute_render.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/rescue_equipment_render.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/water_spray_render.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/garments.hh>

namespace moppe::game {
  namespace {
    namespace player_drawing {
      struct RestingFigure {
        position_t origin;
        AvatarSkeleton pose;
      };

      RestingFigure resting_figure (const WorldGround& ground,
                                    const PlayerRest& rest,
                                    const WalkerPose& walker,
                                    seconds_t time,
                                    bool basket,
                                    const SaunaPerformance* performance) {
        if (rest.on_seat ()) {
          auto seat = rest.place_rest;
          const auto origin = seat.seat;
          seat.seat = {};
          if (seat.animated ())
            return { origin,
                     pose_place_visit (seat,
                                       local_walker (walker, origin),
                                       rest.place_rest_load,
                                       rest.gaze_yaw,
                                       rest.gaze_pitch,
                                       time,
                                       performance) };
          auto body =
            pose_sitting (seat,
                          rest.gaze_yaw,
                          rest.gaze_pitch,
                          time,
                          local_walker (walker, origin),
                          rest.place_rest_load,
                          { &ground.surface (), &ground.trunks, origin },
                          rest.pour_age,
                          basket);
          if (rest.place_rest_load >= .97f * proportion[one])
            eat_from_bowl (body, rest.meal);
          return { origin, body };
        }
        auto site = rest.hammock;
        const auto mid = hammock_middle (site);
        for (auto& end : site.strap)
          end -= mid.delta_from_zero ();
        const auto gaze = resting_gaze (site, rest.gaze_yaw, rest.gaze_pitch);
        return { mid,
                 pose_settling (site,
                                rest.swing,
                                gaze,
                                time,
                                local_walker (walker, mid),
                                rest.hammock_load,
                                { &ground.surface (), &ground.trunks, mid }) };
      }

      // Start at the actual spout and hit the simulated stones at 1s,
      // just as their steam rises. Gravity bends the path downward.
      void pour (render::DrawList& dl,
                 const CanteenFrame& bottle,
                 position_t target,
                 seconds_t age) {
        constexpr auto duration = .36f * u::s;
        const auto impact = age - pour_release - pour_flight;
        if (age < pour_release || impact > duration + .22f * u::s)
          return;
        const auto start =
          bottle.base + quantity_cast<isq::position_vector> (
                          along (bottle.axis, CanteenFrame::spout));
        dl.lit (true);
        dl.fogged (true);
        dl.color (.55f, .82f, .96f);
        dl.material (.06f * proportion[one],
                     .085f * proportion[one],
                     .92f * proportion[one],
                     .03f * proportion[one],
                     .08f * proportion[one]);
        for (int i = 0; i <= 54; ++i) {
          const auto elapsed = age - pour_release - duration * (i / 54.f);
          if (elapsed < seconds_t {} || elapsed > pour_flight)
            continue;
          const auto t = (elapsed / pour_flight).numerical_value_in (one);
          const auto rise =
            4.905f * u::m / u::s / u::s * elapsed * (pour_flight - elapsed);
          const auto bead =
            start + quantity_cast<isq::position_vector> (
                      (target - start) * t +
                      displacement (meters_t {}, rise, meters_t {}));
          dl.push ();
          dl.translate (bead);
          dl.sphere ((i % 3 ? .014f : .019f) * u::m, 6, 4);
          dl.pop ();
        }
        // Little fans off the near rock. Give the drops different
        // arcs so the last glints hang as the steam starts to rise.
        dl.color (.80f, .92f, 1.f);
        for (int i = 0; i < 17; ++i) {
          const auto t = impact - duration * (i / 16.f);
          const auto flight = (.141f + .026f * (i % 4)) * u::s;
          if (t <= seconds_t {} || t > flight)
            continue;
          const auto angle = i * 2.40f * u::rad;
          const auto reach = (.48f + .15f * (i % 3)) * u::m / u::s * t;
          const auto rise = 4.905f * u::m / u::s / u::s * t * (flight - t);
          dl.push ();
          dl.translate (
            target +
            quantity_cast<isq::position_vector> (displacement (
              reach * libm::cos (angle), rise, reach * libm::sin (angle))));
          dl.sphere ((i % 2 ? .009f : .012f) * u::m, 5, 4);
          dl.pop ();
        }
        dl.plain ();
      }

      std::uint64_t glider_motion_base (std::uint32_t owner_slot) {
        if (owner_slot == 0)
          return 0x2000ULL;
        return 0x4000ULL +
               static_cast<std::uint64_t> (owner_slot - 1) * 0x100ULL;
      }

      // Stream history is per player as well as per effect. The
      // previous frame of a remote beacon must never become the
      // previous vertices of a local jet or another driver's lights.
      enum class Effect : std::uint8_t {
        jets,
        fire_truck,
        harvester,
        rally,
        police,
        cannon,
        bucket
      };

      constexpr std::uint64_t stream (std::uint32_t slot, Effect effect) {
        return 0x10000000000ULL | (std::uint64_t (slot) << 8) |
               std::uint8_t (effect);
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
                 y_of (pose.position),
               .scale = figure::ScopedAvatar::wearer ().scale () };
    proportion_t snow {};
    if (!pose.runners.skating () &&
        y_of (pose.position) >
          ground.world.water_level + .44f * ground.land_relief &&
        !(ground.water_depth (at) > terrain::ElevationChange {}))
      snow = ground.snow_cover (at);
    return { .surface = &ground.surface (),
             .obstacles = &ground.trunks,
             .snow = snow,
             .scale = figure::ScopedAvatar::wearer ().scale () };
  }

  void cast_player_shadow (render::Renderer& r,
                           seconds_t time,
                           const WorldGround& ground,
                           const WalkerPose& walker,
                           bool basket,
                           const PlayerRest& rest,
                           const SaunaPerformance* performance,
                           const AvatarSkeleton* posed) {
    if (rest.on_seat () || rest.on_hammock ()) {
      const auto [origin, pose] = player_drawing::resting_figure (
        ground, rest, walker, time, basket, performance);
      figure::cast_shadow (r, pose, origin, time);
    } else if (!walker.swimming) {
      auto footing = walker_footing (ground, walker);
      footing.origin = walker.position;
      const auto local = local_walker (walker, walker.position);
      const bool handling = performance && performance->handling ();
      auto pose = handling ? pose_sauna_performance (local, time, *performance)
                  : posed  ? *posed
                           : pose_avatar (local, time, basket, footing);
      // The visible free walker leaves the bag on its peg. Cast it at
      // that same position even between two gestures.
      if (!handling)
        if (const auto hook = sauna_hook ({}, performance)) {
          pose.wearing_pack = false;
          pose.loose_pack = hook;
        }
      const auto size = figure::ScopedAvatar::wearer ().scale ();
      figure::cast_shadow (
        r,
        pose,
        walker.position,
        time,
        Mat4::scaling (Vec3 (1, 1, 1) * size.numerical_value_in (one)));
    }
  }

  void draw_player (render::Renderer& r,
                    render::DrawList& dl,
                    seconds_t time,
                    BlobShadow& blob,
                    const map::SurfaceGeometry& surface,
                    const WorldGround& ground,
                    const PlayerRenderState& player) {
    const render::DrawList::Object actor (dl);
    const figure::ScopedStream stream (r, player.owner_slot, time);
    const figure::ScopedAvatar avatar_guard (player.avatar_style);
    const figure::ScopedHeadless headless_guard (player.headless);
    std::optional<position_t> wearer;
    bool indoors = false, seated = false;
    if (player.walker) {
      wearer = player.walker->position;
      indoors = player.indoors;
    } else if (player.fleet) {
      for (std::size_t i = 0; i < player.riders.size (); ++i) {
        if (!player.riders[i].driver)
          continue;
        const auto m = static_cast<Machine> (i);
        wearer = visit (*player.fleet, m, [] (Machine, const auto& pose) {
          return pose.position;
        });
        seated = !player.riders[i].boarding;
        indoors = seated && enclosed_cab (m);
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
                    .vehicle_style = player.vehicle_style,
                    .sling = player.sling ? &*player.sling : nullptr },
                  *player.fleet,
                  player.riders,
                  player.owner_slot);
    }

    if (player.sling)
      render_sling (dl, *player.sling);
    if (player.heli_bucket && player.heli_bucket->active ()) {
      const auto bucket = player.heli_bucket->pose ();
      blob.draw (dl, surface, bucket.centre, 1.35f * u::m);
      draw_heli_bucket (dl, bucket);
    }
    if (player.timber)
      render_harvester_timber (dl, *player.timber);
    if (player.fire_hose && player.fire_hose->active ())
      draw_fire_hose (dl, *player.fire_hose, player.fire_hose_spraying);

    const auto& rest = player.rest;
    if (rest.hung &&
        (hammock_middle (rest.hammock) - dl.origin ()).magnitude () <
          185.f * u::m)
      draw_hammock (dl, rest.hammock, rest.hammock_load, rest.swing);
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

    if (player.walker && (rest.on_seat () || rest.on_hammock ())) {
      const auto& walker = *player.walker;
      const auto [origin, pose] =
        player_drawing::resting_figure (ground,
                                        rest,
                                        walker,
                                        time,
                                        !player.basket.empty (),
                                        player.performance);
      blob.under_walker (dl, surface, pose, origin);
      dl.push ();
      dl.translate (origin);
      figure::draw (dl, pose, player.outfit);
      if (pose.spoon) {
        render_spoon (dl, pose);
        market::serve (dl, pose, rest.meal);
      }
      if (rest.on_seat () && pose.canteen) {
        render_canteen (
          dl, *pose.canteen, walker.canteen && walker.canteen->filtered, time);
        player_drawing::pour (dl,
                              *pose.canteen,
                              player.hot_stones - origin.delta_from_zero (),
                              rest.pour_age);
      }
      if (rest.on_seat () && !player.basket.empty ()) {
        auto seat = rest.place_rest;
        seat.seat = {};
        render_basket_set_down (
          dl,
          rest_basket_floor (seat, pose, rest.place_rest_load),
          pose.forward,
          player.basket);
      }
      dl.pop ();
      if (!rest.on_seat () && !player.basket.empty ()) {
        const direction_t across = hammock_across (rest.hammock);
        const direction_t way = hammock_along (rest.hammock);
        const position_t beside =
          hammock_middle (rest.hammock) +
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
                     sauna_hook ({}, player.performance),
                     player.posed);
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
    using player_drawing::Effect;
    const auto motion = [&] (Effect effect) {
      return player_drawing::stream (player.owner_slot, effect);
    };
    if (player.fleet) {
      if (player.show_bike_flames) {
        render_vehicle_flames (r,
                               player.fleet->bike,
                               frame.camera.position,
                               frame.environment.time,
                               motion (Effect::jets));
      }
      if (player.equip) {
        render_fire_truck_beacons (r,
                                   player.fleet->fire_truck,
                                   player.equip->fire_truck,
                                   frame.camera.position,
                                   frame.environment.time,
                                   motion (Effect::fire_truck));
        render_harvester_beacons (r,
                                  player.fleet->harvester,
                                  player.equip->harvester,
                                  frame.camera.position,
                                  frame.environment.time,
                                  motion (Effect::harvester));
        // The switch remembers its setting while parked. Like the
        // headlight beams, the rally pods need a driver in this car.
        if (player.driven == Machine::rally_car)
          render_rally_car_lights (r,
                                   player.fleet->rally_car,
                                   player.equip->rally_car,
                                   frame.camera.position,
                                   frame.environment.time,
                                   motion (Effect::rally));
        render_police_car_lights (r,
                                  player.fleet->police_car,
                                  player.equip->police_car,
                                  frame.camera.position,
                                  frame.environment.time,
                                  motion (Effect::police));
        render_garbage_truck_beacons (r,
                                      player.fleet->garbage_truck,
                                      player.equip->garbage_truck,
                                      frame.camera.position,
                                      frame.environment.time);
        render_timber_truck_beacons (r,
                                     player.fleet->timber_truck,
                                     player.equip->timber_truck,
                                     frame.camera.position,
                                     frame.environment.time);
        render_crane_truck_beacons (r,
                                    player.fleet->crane_truck,
                                    player.equip->crane_truck,
                                    frame.camera.position,
                                    frame.environment.time);
        render_plane_glows (r,
                            player.fleet->plane,
                            player.equip->plane,
                            frame.camera.position,
                            frame.environment.time);
        render_monster_truck_glows (r,
                                    player.fleet->monster_truck,
                                    player.equip->monster_truck,
                                    frame.camera.position,
                                    frame.environment.time);
        render_ice_cream_truck_glows (r,
                                      player.fleet->ice_cream_truck,
                                      player.equip->ice_cream_truck,
                                      frame.camera.position,
                                      frame.environment.time);
        render_nasa_shuttle_glows (r,
                                   player.fleet->nasa_shuttle,
                                   player.equip->nasa_shuttle,
                                   frame.camera.position,
                                   frame.environment.time);
      }
    }
    if (player.water_cannon) {
      draw_water_spray (r,
                        frame,
                        player.water_cannon->packets (),
                        player.water_cannon->splashes (),
                        motion (Effect::cannon));
    }
    if (player.heli_bucket) {
      draw_water_spray (r,
                        frame,
                        player.heli_bucket->drops (),
                        player.heli_bucket->splashes (),
                        motion (Effect::bucket));
    }
    if (player.hearth_laid && player.fire_burn > .01f * proportion[one]) {
      draw_vapour (r,
                   Vapour::smoke,
                   player.hearth + quantity_cast<isq::position_vector> (
                                     displacement (Vec3 (0, .28f, 0))),
                   frame.camera.position,
                   WildfireSystem::wind_direction (frame.environment.time),
                   frame.lighting.daylight,
                   frame.environment.time,
                   player.fire_burn);
      draw_fire (r,
                 player.hearth,
                 frame.camera.position,
                 player.fire_burn,
                 frame.environment.time);
    }
  }
}
