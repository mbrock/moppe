#include <moppe/game/bus.hh>
#include <moppe/game/demo_staging.hh>
#include <moppe/game/opening.hh>
#include <moppe/game/sling.hh>
#include <moppe/game/staging_lane.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/way_back.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <iostream>

namespace moppe::game {
  namespace {
    using spatial::moved;

    // Pick the vehicle's position before placing anything attached to
    // it. The hose pays out behind the reel, facing back along the road.
    void stage_on_road (const DemoStage& stage,
                        const DemoOptions& options,
                        bool rear = false) {
      auto& session = stage.session;
      const auto& ground = stage.ground;
      const auto& world = ground.generated;
      if (options.automatic_road) {
        const auto place = [&] (meters_t length) {
          const auto lane =
            staging_lane (world.roads (),
                          world.road_surface (),
                          ground.period (),
                          plan (stage.spawn_position),
                          { .length = length, .half_width = 1.4f * u::m });
          if (!lane)
            return false;
          const auto heading =
            unit_direction (lift (plan_value (lane->heading)));
          set_down (
            session,
            { .machine = ground.on_ground (rear ? lane->end : lane->start),
              .heading = heading });
          return true;
        };
        if (options.name == "fire_truck" || rear) {
          if (!place (52.f * u::m) && !place (36.f * u::m)) {
            const auto open = ground.open_near (
              plan (stage.spawn_position), 7.f * u::m, 1.f * u::m, 85.f * u::m);
            if (ground.open (open, 7.f * u::m, 1.f * u::m))
              set_down (session,
                        { .machine = ground.on_ground (open),
                          .heading = spatial::level_dir (
                            session.fire_truck ().forward ()) });
          }
        } else {
          for (auto distance : { 192.f * u::m, 84.f * u::m, 36.f * u::m })
            if (place (distance))
              break;
        }
      } else if (const auto& start = options.start) {
        set_down (session,
                  { .machine = ground.on_ground (start->at),
                    .heading = forward_from (start->heading, 0.f * u::deg) });
      } else if (const auto mark = options.road_mark;
                 mark && stage.road && stage.road->length () > meters_t {}) {
        const auto at = fmod (*mark, stage.road->length ());
        set_down (session,
                  { .machine = stage.road->point (at),
                    .heading = stage.road->direction (at) });
      } else {
        return;
      }
      session.settle_camera (ground.surface ());
    }

    void stage_fire_truck (const DemoStage& stage) {
      auto& session = stage.session;
      auto& wildfire = session.firefighting ().wildfire;
      const auto truck = poses (session.fleet ()).fire_truck;
      const auto ahead = moved (truck.position, truck.forward, 26.f * u::m);
      const auto verge =
        moved (ahead, spatial::left_of (truck.forward), 8.f * u::m);
      wildfire.clear ();
      wildfire.ignite_near (stage.ground, stage.trunks, verge, 10.f * u::m, 6);
      auto& ft = session.logic ().m_equip.fire_truck;
      ft.lights_on = true;
      ft.spraying = true;
      if (const auto hit = WaterCannon::sight (truck,
                                               ft,
                                               wildfire,
                                               stage.ground.period (),
                                               truck.forward,
                                               .55f * one)) {
        ft.cannon_yaw = hit->yaw;
        ft.cannon_pitch = hit->pitch;
      }
      session.logic ().m_cam_mode = CAM_CHASE;
      session.settle_camera (stage.ground.surface ());
    }

    void stage_fire_hose (const DemoStage& stage, bool on_pogo) {
      GameSession& session = stage.session;
      auto& wildfire = session.firefighting ().wildfire;
      GameLogicState& logic = session.logic ();
      const mov::Car& truck = session.fire_truck ();
      const position_t reel = session.fire_hose_reel ();
      const direction_t back = -truck.forward ();
      const direction_t left = truck.left ();
      const auto stand_raw =
        moved (reel, along (back, 8.f * u::m) + along (left, 1.7f * u::m));
      const auto stand = stage.ground.on_ground (plan (stand_raw), .08f * u::m);
      const auto fire_spot =
        moved (stand, along (back, 16.f * u::m) + along (left, 4.f * u::m));
      wildfire.clear ();
      wildfire.ignite_near (
        stage.ground, stage.trunks, fire_spot, 9.0f * u::m, 6);
      direction_t face = back;
      if (!wildfire.trees ().empty ()) {
        const auto root = terrain::nearest_image (
          wildfire.trees ().front ().root, stand, stage.ground.period ());
        face = spatial::level_dir (displacement_t (root - stand));
      }
      session.set_mode (Doing::on_foot ());
      session.walker ().spawn (stand, face);
      if (on_pogo) {
        mount_pogo (session);
        session.pogo ().add_velocity (velocity (Vec3 (0.0f, 8.5f, 0.0f)));
      }
      logic.m_fire_hose = true;
      logic.m_fire_hose_spraying = true;
      logic.m_fire_hose_aim = face;
      logic.m_equip.fire_truck.lights_on = true;
      logic.m_cam_mode = CAM_CHASE;
      session.settle_camera (stage.ground.surface ());
    }

    void stage_pickup (const DemoStage& stage, bool with_jeep) {
      GameSession& session = stage.session;
      session.set_mode (Doing::driving (Machine::pickup));
      if (with_jeep) {
        const position_t behind =
          session.pickup ().point (displacement (Vec3 (0.0f, 0.0f, -4.5f)));
        session.jeep ().place (behind, session.pickup ().forward ());
        load_jeep_in_pickup (session);
      }
      session.logic ().m_cam_mode = CAM_CHASE;
    }

    void stage_harvester (const DemoStage& stage) {
      GameSession& session = stage.session;
      GameLogicState& logic = session.logic ();
      session.set_mode (Doing::driving (Machine::harvester));
      const mov::Car& h = session.harvester ();
      HarvesterEquip& hv = logic.m_equip.harvester;
      hv.lights_on = true;
      hv.cutting = false;
      hv.crane_yaw = 0.22f * u::rad;
      hv.boom_pitch = 0.16f * u::rad;
      hv.stick_pitch = 0.10f * u::rad;
      // Stage a freshly felled tree held in the grapple claws, 3 stacked cut
      // logs cradled on the rear timber bunk, and a fresh cut stump ahead.
      hv.held_tree = CarriedTree {
        .length = 5.2f * u::m,
        .radius = 0.22f * u::m,
        .species = 2,
      };
      hv.bunk_logs = {
        { .length = 4.6f * u::m, .radius = 0.18f * u::m, .species = 2 },
        { .length = 4.6f * u::m, .radius = 0.18f * u::m, .species = 1 },
        { .length = 4.6f * u::m, .radius = 0.17f * u::m, .species = 0 },
      };
      const position_t stump_spot =
        h.point (displacement (Vec3 (1.2f, 0.0f, 5.4f)));
      const plan_position_t sp = plan (stump_spot);
      hv.stumps.push_back (CutStump {
        .root = at_height (
          sp,
          terrain::surface_elevation_value (stage.ground.elevation (sp)) *
            u::m),
        .radius = 0.24f * u::m,
        .species = 2,
      });
      logic.m_cam_mode = CAM_CHASE;
    }

    void stage_water_filter (const DemoStage& stage) {
      GameSession& session = stage.session;
      GameLogicState& logic = session.logic ();
      session.start_on_foot ();
      const position_t ahead =
        stage.spawn_position + quantity_cast<isq::position_vector> (along (
                                 stage.ground.trail_heading (), 3.f * u::m));
      const plan_position_t spot = stage.ground.open_near (
        plan (ahead), 2.0f * u::m, 1.0f * u::m, 12.0f * u::m);
      const meters_t gy =
        terrain::surface_elevation_value (stage.ground.elevation (spot)) * u::m;
      session.walker ().spawn (at_height (spot, gy),
                               stage.ground.trail_heading ());
      Canteen& c = logic.m_canteen;
      c.state = Canteen::State::filtering;
      c.filter_started = logic.m_total_time - 1.6 * si::second;
      c.filter_progress = 0.58f * proportion[one];
      logic.m_cam_mode = CAM_FRONT;
      session.settle_camera (stage.ground.surface ());
    }

    void stage_helicopter (const DemoStage& stage) {
      GameSession& session = stage.session;
      const mov::Helicopter& heli = session.helicopter ();
      session.jeep ().place (
        heli.point (displacement (Vec3 (6.0f, 0.0f, 0.0f))), heli.forward ());
      session.set_mode (Doing::driving (Machine::helicopter));
      session.logic ().m_cam_mode = CAM_CHASE;
    }

    void stage_heli_water (const DemoStage& stage, bool scooping) {
      GameSession& session = stage.session;
      auto& wildfire = session.firefighting ().wildfire;
      auto& bucket = session.firefighting ().heli_bucket;
      GameLogicState& logic = session.logic ();
      mov::Helicopter& heli = session.helicopter ();
      const WorldGround& wg = stage.ground;
      position_t hover_at = heli.position ();
      direction_t heading = heli.forward ();
      if (scooping) {
        // Find deep open water near the boat's mooring so the slung Bambi
        // bucket dips directly into the lake/fjord and kicks up spray.
        const mov::Boat& boat = session.boat ();
        plan_position_t best_wp = plan (boat.position ());
        meters_t best_depth =
          wg.water_depth (best_wp).numerical_value_in (u::m) * u::m;
        for (int k = 0; k < 16; ++k) {
          const radians_t ang = (static_cast<float> (k) / 16.0f * PI2) * u::rad;
          const plan_position_t cand =
            plan_position (meters_value (x_of (plan (boat.position ()))) +
                             35.0f * libm::cos (ang),
                           meters_value (z_of (plan (boat.position ()))) +
                             35.0f * libm::sin (ang));
          const meters_t d =
            wg.water_depth (cand).numerical_value_in (u::m) * u::m;
          if (d > best_depth && !wg.frozen_water (cand)) {
            best_depth = d;
            best_wp = cand;
          }
        }
        const meters_t water_y =
          terrain::surface_elevation_value (wg.still_water (best_wp)) * u::m;
        hover_at = position (Vec3 (meters_value (x_of (best_wp)),
                                   meters_value (water_y + 7.45f * u::m),
                                   meters_value (z_of (best_wp))));
        heading = boat.forward ();
      } else {
        // Fly straight over the blazing forest stand near the trailhead,
        // dropping a torrential curtain of water directly onto the flames.
        position_t fire_center =
          moved (heli.position (), heli.forward (), 34.f * u::m);
        if (!wildfire.trees ().empty ()) {
          fire_center = wildfire.trees ().front ().root;
        } else {
          wildfire.ignite_near (wg, stage.trunks, fire_center, 40.0f * u::m, 8);
          if (!wildfire.trees ().empty ())
            fire_center = wildfire.trees ().front ().root;
        }
        const meters_t canopy = wildfire.trees ().empty ()
                                  ? 18.f * u::m
                                  : wildfire.trees ().front ().height;
        const auto height = std::max (32.f * u::m, canopy + 13.f * u::m);
        hover_at =
          moved (fire_center,
                 displacement ({}, height, {}) - along (heading, 8.f * u::m));
      }
      heli.place (hover_at, heading);
      mov::Helicopter::State hs = heli.state ();
      hs.body.position = position_value (hover_at);
      hs.body.linear_velocity = scooping ? direction_value (heading) * 3.5f
                                         : direction_value (heading) * 6.0f;
      hs.rotor = 1.0f * proportion[one];
      hs.parked = false;
      hs.grounded = false;
      hs.asleep = false;
      heli.restore (hs);
      const position_t hook = heli.point (sling_hook ());
      const proportion_t init_fill =
        (scooping ? 0.35f : 1.0f) * proportion[one];
      bucket.place (hook, heli.velocity (), init_fill, !scooping);
      logic.m_heli_bucket = true;
      logic.m_heli_bucket_fill = init_fill;
      logic.m_heli_bucket_dumping = !scooping;
      logic.m_heli_bucket_scooping = scooping;
      logic.m_heli_bucket_pos = bucket.position_of_bucket ();
      session.set_mode (Doing::driving (Machine::helicopter));
      logic.m_cam_mode = CAM_CHASE;
      session.settle_camera (wg.surface ());
    }
  }

  void stage_demo (const DemoStage& stage, const DemoOptions& options) {
    const std::string_view demo = options.name;
    GameSession& session = stage.session;
    GameLogicState& logic = session.logic ();
    if (demo == "fire_truck" || demo == "fire_hose" || demo == "pogo_hose") {
      session.set_mode (Doing::driving (Machine::fire_truck));
      const bool rear = demo != "fire_truck";
      stage_on_road (stage, options, rear);
      if (rear)
        stage_fire_hose (stage, demo == "pogo_hose");
      else
        stage_fire_truck (stage);
      return;
    }
    if (demo == "snowmobile") {
      session.set_mode (Doing::driving (Machine::snowmobile));
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "pickup" || demo == "pickup_jeep") {
      stage_pickup (stage, demo == "pickup_jeep");
    } else if (demo == "harvester") {
      stage_harvester (stage);
    } else if (demo == "tunnel" || demo == "tunnel_alpine") {
      const auto& roads = stage.ground.generated.roads ();
      const plan_extent_t period = stage.ground.period ();
      const bool alpine = demo == "tunnel_alpine";
      const terrain::Road* best_road = nullptr;
      terrain::RoadTunnel best_tunnel {};
      meters_t best_metric = -1e6f * u::m;
      meters_t best_length {};
      for (const terrain::Road& road : roads.roads) {
        if (road.tunnels.empty () ||
            road.heights.size () != road.points.size ())
          continue;
        for (const terrain::RoadTunnel& t : road.tunnels) {
          if (t.first < 2 || t.first >= t.last || t.last >= road.points.size ())
            continue;
          const meters_t elev =
            terrain::surface_elevation_value (road.heights[t.first]) * u::m;
          // Opposite ends of the altitude range, even when the pass
          // is also the longest bore in the world.
          const meters_t metric = alpine ? elev : -elev;
          const meters_t span =
            hypot (road.points[t.last] - road.points[t.first]);
          if (metric > best_metric ||
              (metric == best_metric && span > best_length)) {
            best_metric = metric;
            best_length = span;
            best_road = &road;
            best_tunnel = t;
          }
        }
      }
      session.set_mode (Doing::driving (Machine::rally_car));
      logic.m_equip.rally_car.lights_on = true;
      logic.m_equip.rally_car.turbo = false;
      logic.m_cam_mode = CAM_CHASE;
      if (best_road) {
        // Walk ~42 m back from the portal along the approach road so the car
        // accelerates cleanly into the BERGTUNNEL mouth.
        std::size_t idx = best_tunnel.first;
        meters_t backed = 0.0f * u::m;
        while (idx > 0 && backed < 42.0f * u::m) {
          backed += hypot (best_road->points[idx] - best_road->points[idx - 1]);
          --idx;
        }
        const plan_position_t portal = best_road->points[best_tunnel.first];
        const plan_position_t start_p = best_road->points[idx];
        const plan_position_t aim_p = best_road->points[idx + 1];
        const plan_displacement_t step = aim_p - start_p;
        const meters_t step_len = hypot (step);
        const direction_t heading =
          step_len > 1e-3f * u::m
            ? unit_direction (
                lift (plan_value (step) / meters_value (step_len)))
            : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        const plan_position_t wrapped =
          terrain::nearest_image (start_p, plan (stage.spawn_position), period);
        const meters_t deck_y =
          terrain::surface_elevation_value (best_road->heights[idx]) * u::m;
        const position_t place = at_height (wrapped, deck_y + 0.12f * u::m);
        set_down (session, { .machine = place, .heading = heading });
        session.settle_camera (stage.ground.surface ());
        std::cerr << "moppe: tunnel demo staged " << meters_value (backed)
                  << " m before portal at " << meters_value (x_of (portal))
                  << ' ' << meters_value (z_of (portal)) << '\n';
        return;
      }
    } else if (demo == "rally_car" || demo == "rally" ||
               demo == "rally-start") {
      session.set_mode (Doing::driving (Machine::rally_car));
      logic.m_equip.rally_car.lights_on = true;
      logic.m_equip.rally_car.turbo = demo == "rally_car";
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "police_car") {
      session.set_mode (Doing::driving (Machine::police_car));
      logic.m_equip.police_car.lights_on = true;
      logic.m_equip.police_car.beacons = true;
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "school_bus") {
      session.set_mode (Doing::driving (Machine::school_bus));
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "crane_truck" || demo == "crane" ||
               demo == "crane-start") {
      session.set_mode (Doing::driving (Machine::crane_truck));
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "garbage_truck") {
      session.set_mode (Doing::driving (Machine::garbage_truck));
      logic.m_equip.garbage_truck.lights_on = true;
      logic.m_equip.garbage_truck.compacting = true;
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "timber_truck") {
      session.set_mode (Doing::driving (Machine::timber_truck));
      logic.m_equip.timber_truck.lights_on = true;
      logic.m_equip.timber_truck.log_count = 7;
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "plane") {
      session.set_mode (Doing::driving (Machine::plane));
      logic.m_equip.plane.lights_on = true;
      logic.m_equip.plane.prop_blur = 0.7f * proportion[one];
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "ice_cream_truck") {
      session.set_mode (Doing::driving (Machine::ice_cream_truck));
      logic.m_equip.ice_cream_truck.lights_on = true;
      logic.m_equip.ice_cream_truck.party_on = true;
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "spaceship") {
      session.set_mode (Doing::driving (Machine::spaceship));
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "nasa_shuttle" || demo == "shuttle" ||
               demo == "nasa_shuttle_pad" || demo == "nasa_shuttle_bay") {
      session.set_mode (Doing::driving (Machine::nasa_shuttle));
      logic.m_equip.nasa_shuttle.lights_on = true;
      logic.m_cam_mode = CAM_CHASE;
    } else if (demo == "water_filter") {
      stage_water_filter (stage);
    } else if (demo == "phone") {
      session.start_on_foot ();
      logic.m_cam_mode = CAM_CHASE;
      logic.m_holding_phone = true;
      session.settle_camera (stage.ground.surface ());
    } else if (demo == "f5_foot") {
      session.start_on_foot ();
      logic.m_cam_mode = CAM_HELMET;
      logic.m_look_pitch = -0.95f * inclination[u::rad];
      session.settle_camera (stage.ground.surface ());
    } else if (demo == "f5_pickup") {
      session.set_mode (Doing::driving (Machine::pickup));
      logic.m_cam_mode = CAM_HELMET;
      logic.m_look_pitch = -0.55f * inclination[u::rad];
      session.settle_camera (stage.ground.surface ());
    }
    // A demo already at the wheel of a machine just parked follows it.
    if (logic.m_doing != Doing::on_foot () &&
        logic.m_doing != Doing::driving (Machine::bike))
      session.settle_camera (stage.ground.surface ());
    if (stage.boat_demo || stage.jet_ski_demo) {
      session.set_mode (stage.boat_demo ? Doing::driving (Machine::boat)
                                        : Doing::driving (Machine::jet_ski));
      if (const auto& start = options.start) {
        const auto heading = forward_from (start->heading, 0.f * u::deg);
        const auto& ground = stage.ground;
        const auto level =
          terrain::surface_elevation_value (ground.still_water (start->at)) *
          u::m;
        if (level > y_of (ground.on_ground (start->at)) &&
            !ground.frozen_water (start->at))
          set_down (session,
                    sandbox_arrival (session, ground, start->at, heading));
      }
      logic.m_cam_mode = CAM_CHASE;
      session.settle_camera (stage.ground.surface ());
    }
    // MOPPE_DEMO=helicopter: the autopilot takes it up instead, hooks
    // the jeep, parked beside it, on its line, and flies it off.
    if (demo == "helicopter")
      stage_helicopter (stage);
    else if (demo == "heli_scoop" || demo == "heli_water")
      stage_heli_water (stage, demo == "heli_scoop");

    if (demo == "downhill-approach")
      return; // The navigator stages the ride from the public road.
    if (demo == "downhill" || demo == "downhill-start" ||
        demo == "two-echoes") {
      const auto& runs = stage.ground.generated.trails ().downhills;
      if (options.downhill >= runs.size () ||
          (demo == "two-echoes" && runs[options.downhill].rally)) {
        std::cerr << "moppe: requested downhill unavailable here\n";
        return;
      }
      const auto& run = runs[options.downhill];
      session.set_mode (Doing::driving (Machine::bike));
      teleport_to (session, stage.ground, run.points[run.start]);
      logic.m_cam_mode = CAM_CHASE;
      session.settle_camera (stage.ground.surface ());
      return;
    }

    // Use the ordinary rescue placement so wheels and chase camera both
    // settle at the road. Explicit marks still follow the bus line.
    const auto machine = driven_machine (logic.m_doing);
    if (demo.empty () || !machine || *machine == Machine::snowmobile ||
        machine_kind (*machine).medium != Medium::land)
      return;
    stage_on_road (stage, options);
    // MOPPE_DEMO=crane: the jeep stands behind on the road to be lifted.
    if (demo == "crane" || demo == "crane-start")
      session.jeep ().place (
        session.crane_truck ().point (displacement (Vec3 (0.8f, 0.0f, -8.4f))),
        session.crane_truck ().forward ());
  }
}
