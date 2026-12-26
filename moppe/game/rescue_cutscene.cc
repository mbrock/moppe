#include <moppe/game/rescue_cutscene.hh>

#include <moppe/game/fire_truck.hh>
#include <moppe/game/game_session_internal.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/platform/input.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace moppe::game {
  namespace {
    namespace rescue_cutscene_parts {
      constexpr seconds_t t_rollout = 5.2f * u::s;
      constexpr seconds_t t_drive_fall = 10.4f * u::s;
      constexpr seconds_t t_tree_crack = 11.3f * u::s;
      constexpr seconds_t t_harvester = 16.4f * u::s;
      constexpr seconds_t t_grab_tree = 21.8f * u::s;
      constexpr seconds_t t_load_tree = 23.2f * u::s;
      constexpr seconds_t t_extinguish = 24.6f * u::s;
      constexpr seconds_t t_end = 33.8f * u::s;

      using spatial::level_dir;

      using spatial::left_of;

      using spatial::moved;

      position_t grounded (const WorldGround& g,
                           const position_t& p,
                           meters_t lift = 0.0f * u::m) {
        const plan_position_t pp = plan (p);
        return terrain::at_elevation (pp, g.elevation (pp) + lift);
      }

      meters_t flat_dist (const position_t& a, const position_t& b) {
        const plan_displacement_t d = plan (a) - plan (b);
        return hypot (x_of (d), z_of (d));
      }

      FrameCameraReading make_cam (const WorldGround& ground,
                                   const position_t& raw_eye,
                                   const position_t& target,
                                   degrees_t fov) {
        const plan_position_t ep = plan (raw_eye);
        const meters_t min_y =
          terrain::surface_elevation_value (ground.elevation (ep)) * u::m +
          0.65f * u::m;
        const position_t eye = at_height (ep, std::max (y_of (raw_eye), min_y));
        const displacement_t look =
          quantity_cast<isq::displacement> (target - eye);
        const direction_t fwd = magnitude (look) > 1e-3f * u::m
                                  ? direction_of (look)
                                  : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
        return {
          .position = eye,
          .forward = fwd,
          .view = Mat4::look_at (
            position_value (eye), position_value (target), Vec3 (0, 1, 0)),
          .field_of_view = fov,
        };
      }
    }
  }

  void RescueCutscene::advance_act (Act next) {
    if (m_act == next)
      return;
    m_act = next;
    m_cut = true;
  }

  void RescueCutscene::start (GameSession& session,
                              const TrailheadBasePlan& base,
                              const WorldGround& ground,
                              mov::TrunkField& trunks) {
    auto& wildfire = session.firefighting ().wildfire;
    using namespace rescue_cutscene_parts;
    m_active = true;
    m_cut = true;
    m_act = Act::FireSpreads;
    m_elapsed = 0.0f * u::s;
    m_door_open = 0.0f * proportion[one];
    m_spread_stage = 0;
    m_tree_spawned = false;
    m_tree_grabbed = false;
    m_tree_loaded = false;
    m_fire_out = false;
    m_caption = "A fire breaks out in the woods!";

    if (base.garage.valid) {
      m_garage_at = base.garage.at;
      m_dir = level_dir (base.garage.forward);
    } else {
      m_garage_at = session.fire_truck ().position ();
      m_dir = level_dir (session.fire_truck ().forward ());
    }
    m_left = left_of (m_dir);

    // When the station has a road, stage the blaze beyond its far
    // shoulder. Leave the engine and fallen tree on the forecourt.
    const auto fire =
      base.garage.driveway.empty ()
        ? 49.f * u::m
        : length (base.garage.driveway.front () - plan (m_garage_at)) +
            18.f * u::m;
    m_fire_origin = grounded (ground, moved (m_garage_at, m_dir, fire));
    m_fall_center = grounded (ground, moved (m_garage_at, m_dir, 29.0f * u::m));
    m_fall_root = grounded (ground, moved (m_fall_center, m_left, 5.6f * u::m));
    m_truck_stop = grounded (ground, moved (m_garage_at, m_dir, 21.0f * u::m));
    const auto stop =
      base.garage.driveway.empty () ? 34.5f * u::m : 32.f * u::m;
    m_truck_fight = grounded (ground, moved (m_garage_at, m_dir, stop));

    if (base.has_harvester_spot)
      m_harvester_start = grounded (ground, base.harvester_spot);
    else
      m_harvester_start = grounded (
        ground,
        moved (
          moved (m_garage_at, -m_left, 13.0f * u::m), m_dir, 14.0f * u::m));

    // Harvester pulls up beside the fallen trunk facing diagonally toward it.
    m_harvester_work = grounded (
      ground,
      moved (moved (m_fall_center, -m_left, 3.8f * u::m), -m_dir, 3.6f * u::m));
    m_harvester_aside = grounded (
      ground,
      moved (
        moved (m_fall_center, -m_left, 10.5f * u::m), -m_dir, 5.5f * u::m));

    // Ensure no parked bystander vehicle ever blocks the garage driveway lane!
    {
      const position_t lane_end = moved (m_garage_at, m_dir, 46.0f * u::m);
      const auto nudge_clear = [&] (mov::Car& car, meters_t lateral_slot) {
        const plan_displacement_t ab = plan (lane_end) - plan (m_garage_at);
        const plan_displacement_t ap =
          plan (car.position ()) - plan (m_garage_at);
        const square_meters_t ab2 = dot (ab, ab);
        if (ab2 < 1e-4f * u::m * u::m)
          return;
        const proportion_t t = std::clamp (proportion_t (dot (ap, ab) / ab2),
                                           0.0f * proportion[one],
                                           1.0f * proportion[one]);
        const meters_t dist = length (ap - ab * t.numerical_value_in (one));
        if (dist < 8.5f * u::m) {
          const position_t safe = grounded (
            ground,
            moved (
              moved (m_garage_at, -m_left, lateral_slot), -m_dir, 8.0f * u::m));
          car.place (safe, m_dir);
          car.set_parked (true);
        }
      };
      nudge_clear (session.jeep (), 16.0f * u::m);
      nudge_clear (session.pickup (), 22.0f * u::m);
      nudge_clear (session.rally_car (), 28.0f * u::m);
      nudge_clear (session.garbage_truck (), 34.0f * u::m);
      nudge_clear (session.timber_truck (), 40.0f * u::m);
      nudge_clear (session.monster_truck (), 46.0f * u::m);
      nudge_clear (session.ice_cream_truck (), 52.0f * u::m);
      nudge_clear (session.caddy (), 58.0f * u::m);
      nudge_clear (session.police_car (), 64.0f * u::m);
    }

    // Place the fire truck neatly inside the garage bay (facing out), with the
    // player seated at the wheel!
    const position_t bay_spot =
      base.garage.valid
        ? base.garage.bay_spot
        : grounded (ground, moved (m_garage_at, -m_dir, 0.4f * u::m));
    session.fire_truck ().set_trunks (&trunks);
    session.fire_truck ().place (bay_spot, m_dir);
    session.fire_truck ().set_parked (true);
    session.set_mode (Doing::driving (Machine::fire_truck));
    session.clear_controls ();

    // Stage the forest machine (harvester) beside the yard facing the lane.
    const direction_t hv_face =
      level_dir (displacement_t (m_harvester_work - m_harvester_start));
    session.harvester ().set_trunks (&trunks);
    session.harvester ().place (m_harvester_start, hv_face);
    session.harvester ().set_parked (true);

    // Reset firefighting and forestry state for a crisp, dramatic sequence.
    GameLogicState& logic = session.logic ();
    logic.m_fire_hose = false;
    logic.m_fire_hose_spraying = false;
    logic.m_equip.fire_truck.lights_on = false;
    logic.m_equip.fire_truck.spraying = false;
    logic.m_equip.fire_truck.cannon_yaw = 0.0f * u::rad;
    logic.m_equip.fire_truck.cannon_pitch = 0.14f * inclination[u::rad];

    HarvesterEquip& hv = logic.m_equip.harvester;
    hv.lights_on = true;
    hv.cutting = false;
    hv.held_tree.reset ();
    hv.fallen_trees.clear ();
    hv.crane_yaw = 0.0f * u::rad;
    hv.boom_pitch = 0.06f * u::rad;
    hv.stick_pitch = 0.04f * u::rad;

    session.firefighting ().water_cannon.clear ();
    wildfire.clear ();
    wildfire.ignite_near (ground, trunks, m_fire_origin, 14.0f * u::m, 1);
    std::cerr << "moppe: cutscene: fire rescue started\n";
  }

  void RescueCutscene::finish (GameSession& session,
                               const WorldGround& ground,
                               mov::TrunkField& trunks) {
    auto& wildfire = session.firefighting ().wildfire;
    using namespace rescue_cutscene_parts;
    if (!m_active)
      return;
    m_active = false;
    m_act = Act::Idle;
    m_door_open = 1.0f * proportion[one];

    // Park the harvester cleanly off to the side and leave the player in the
    // fire truck with lights on and water cannon ready!
    // A skip during the lift, or a harvester caught in a rut while
    // backing out, must not leave the engine hemmed in.
    const auto across =
      plan (session.harvester ().position ()) - plan (m_garage_at);
    if (abs (dot (across,
                  direction_of (plan (m_fall_root) - plan (m_fall_center)))) <
        8.f * u::m)
      session.harvester ().place (
        m_harvester_start,
        level_dir (displacement_t (m_harvester_work - m_harvester_start)));
    session.harvester ().set_drive (0.0f * control_signal[one]);
    session.harvester ().set_turn (0.0f * control_signal[one]);
    session.harvester ().set_brake (true);
    session.harvester ().set_parked (true);

    session.fire_truck ().set_drive (0.0f * control_signal[one]);
    session.fire_truck ().set_turn (0.0f * control_signal[one]);
    session.fire_truck ().set_brake (true);
    session.fire_truck ().set_parked (false);
    session.logic ().m_equip.harvester.fallen_trees.clear ();
    session.logic ().m_equip.fire_truck.spraying = false;
    session.logic ().m_equip.fire_truck.lights_on = true;
    session.set_mode (Doing::driving (Machine::fire_truck));
    session.logic ().m_cam_mode = CAM_CHASE;
    session.clear_controls ();
    session.settle_camera (ground.surface ());

    // Seed fresh woodland fires further out so the player can immediately keep
    // driving the fire truck (or flying the helicopter!) to put out more fires!
    if (wildfire.active_count () == 0) {
      const position_t next_fire =
        grounded (ground, moved (m_garage_at, m_dir, 145.0f * u::m));
      wildfire.ignite_near (ground, trunks, next_fire, 35.0f * u::m, 5);
    }
    std::cerr << "moppe: cutscene: fire rescue finished\n";
  }

  void RescueCutscene::drive_car_toward (mov::Car& car,
                                         const position_t& target,
                                         speed_t max_speed,
                                         bool reverse) const {
    using namespace rescue_cutscene_parts;
    const displacement_t delta =
      quantity_cast<isq::displacement> (target - car.position ());
    const meters_t dist = flat_dist (car.position (), target);
    const direction_t fwd = level_dir (car.forward ());
    const direction_t left = left_of (fwd);
    const meters_t along_f = x_of (delta) * direction_value (fwd)[0] +
                             z_of (delta) * direction_value (fwd)[2];
    const meters_t along_l = x_of (delta) * direction_value (left)[0] +
                             z_of (delta) * direction_value (left)[2];

    const speed_t spd = magnitude (car.velocity ());

    if (dist < 1.35f * u::m) {
      car.set_drive (0.0f * control_signal[one]);
      car.set_turn (0.0f * control_signal[one]);
      car.set_brake (true);
      return;
    }

    const radians_t desired_angle =
      reverse ? libm::atan2 (along_l, std::max (0.5f * u::m, -along_f))
              : libm::atan2 (-along_l, std::max (0.5f * u::m, along_f));
    const control_signal_t turn =
      std::clamp (radians_value (desired_angle) * 1.45f, -1.0f, 1.0f) *
      (reverse ? -1.0f : 1.0f) * control_signal[one];
    const speed_t speed_lim =
      dist < 6.0f * u::m
        ? max_speed *
            std::max (0.28f, (dist / (6.0f * u::m)).numerical_value_in (one))
        : max_speed;
    const bool too_fast = spd > speed_lim;
    const control_signal_t throttle =
      (too_fast ? 0.0f : (reverse ? -0.58f : 0.78f)) * control_signal[one];

    car.set_parked (false);
    car.set_turn (turn);
    car.set_drive (throttle);
    car.set_brake (too_fast && spd > speed_lim + 1.5f * (u::m / u::s));
  }

  bool RescueCutscene::step (seconds_t dt,
                             GameSession& session,
                             const WorldGround& ground,
                             mov::TrunkField& trunks) {
    auto& systems = session.firefighting ();
    using namespace rescue_cutscene_parts;
    if (!m_active)
      return false;

    m_elapsed += dt;
    const seconds_t total_time = seconds (
      static_cast<float> (seconds_into_play (session.logic ().m_total_time)));
    GameLogicState& logic = session.logic ();
    FireTruckEquip& ft = logic.m_equip.fire_truck;
    HarvesterEquip& hv = logic.m_equip.harvester;
    mov::Car& truck = session.fire_truck ();
    mov::Car& harvester = session.harvester ();

    // 1. Determine current act & trigger key choreography beats!
    if (m_elapsed < t_rollout) {
      advance_act (Act::FireSpreads);
      m_caption = "A fire spreads in the woods!";
      // Spread the fire across nearby trees every ~1 second so the blaze grows
      // visibly on screen!
      const int stage = static_cast<int> (seconds_value (m_elapsed) / 1.0f);
      if (stage > m_spread_stage && stage <= 4) {
        m_spread_stage = stage;
        const meters_t rad = (8.0f + static_cast<float> (stage) * 4.5f) * u::m;
        systems.wildfire.ignite_near (ground, trunks, m_fire_origin, rad, 2);
      }
      truck.set_parked (true);
      harvester.set_parked (true);
    } else if (m_elapsed < t_drive_fall) {
      advance_act (Act::GarageRollout);
      m_caption = "The fire truck rolls out of the garage!";
      ft.lights_on = true;
      const seconds_t local_t = m_elapsed - t_rollout;
      // Roll up the garage door smoothly over 1.25 seconds!
      m_door_open = std::clamp (proportion_t (local_t / (1.25f * u::s)),
                                0.0f * proportion[one],
                                1.0f * proportion[one]);
      if (local_t > 0.75f * u::s) {
        drive_car_toward (truck, m_truck_stop, 6.2f * (u::m / u::s));
      } else {
        truck.set_parked (true);
      }
      harvester.set_parked (true);
    } else if (m_elapsed < t_harvester) {
      advance_act (Act::DriveAndTreeFall);
      m_door_open = 1.0f * proportion[one];
      ft.lights_on = true;
      if (m_elapsed >= t_tree_crack && !m_tree_spawned) {
        m_tree_spawned = true;
        spawn_falling_tree (
          hv, ground, m_fall_root, -m_left, 11.6f * u::m, 0.26f * u::m, 0);
        m_caption = "Watch out — a tree falls across the road!";
      } else if (!m_tree_spawned) {
        m_caption = "Driving to the fire...";
      }
      if (m_elapsed < t_tree_crack + 1.3f * u::s) {
        drive_car_toward (truck, m_truck_stop, 7.4f * (u::m / u::s));
      } else {
        // Emergency stop right in front of the fallen trunk!
        truck.set_drive (0.0f * control_signal[one]);
        truck.set_turn (0.0f * control_signal[one]);
        truck.set_brake (true);
        const speed_t spd =
          length (velocity_value (truck.velocity ())) * (u::m / u::s);
        if (spd > 1.2f * (u::m / u::s)) {
          session.dust ().emit (
            truck.point (displacement (Vec3 (0.0f, -0.35f, -1.85f))),
            velocity (Vec3 (0.0f, 0.8f, 0.0f)),
            2,
            DisplayColor (0.56f, 0.50f, 0.40f));
        }
      }
      harvester.set_parked (true);
    } else if (m_elapsed < t_extinguish) {
      advance_act (Act::HarvesterClears);
      m_caption = "The forest machine takes the fallen tree!";
      truck.set_drive (0.0f * control_signal[one]);
      truck.set_turn (0.0f * control_signal[one]);
      truck.set_brake (true);
      hv.lights_on = true;

      const blend_weight_t ease = smoothing_alpha (5.0f / u::s, dt);

      if (m_elapsed < t_grab_tree) {
        drive_car_toward (harvester, m_harvester_work, 6.0f * (u::m / u::s));
        // Reach crane arm down toward the fallen tree as we arrive!
        const bool reaching = m_elapsed > t_grab_tree - 1.6f * u::s;
        const radians_t target_yaw = reaching ? 0.42f * u::rad : 0.0f * u::rad;
        const radians_t target_boom =
          reaching ? -0.22f * u::rad : 0.08f * u::rad;
        const radians_t target_stick =
          reaching ? -0.26f * u::rad : 0.05f * u::rad;
        hv.crane_yaw +=
          (target_yaw - hv.crane_yaw) * ease.numerical_value_in (one);
        hv.boom_pitch +=
          (target_boom - hv.boom_pitch) * ease.numerical_value_in (one);
        hv.stick_pitch +=
          (target_stick - hv.stick_pitch) * ease.numerical_value_in (one);
      } else {
        if (!m_tree_grabbed) {
          m_tree_grabbed = true;
          for (FallenTree& tree : hv.fallen_trees)
            tree.picked_up = true;
          hv.held_tree = CarriedTree {
            .length = 5.4f * u::m,
            .radius = 0.25f * u::m,
            .species = 0,
          };
          session.dust ().emit (m_fall_center,
                                velocity (Vec3 (0.0f, 3.0f, 0.0f)),
                                12,
                                DisplayColor (0.90f, 0.75f, 0.42f));
        }
        if (m_elapsed >= t_load_tree && !m_tree_loaded) {
          m_tree_loaded = true;
          if (hv.held_tree) {
            if (hv.bunk_logs.size () < HarvesterEquip::max_bunk_logs)
              hv.bunk_logs.push_back (*hv.held_tree);
            hv.held_tree.reset ();
          }
        }
        // Lift crane proudly & pull clear off the road!
        hv.crane_yaw +=
          (0.0f * u::rad - hv.crane_yaw) * ease.numerical_value_in (one);
        hv.boom_pitch +=
          (0.20f * u::rad - hv.boom_pitch) * ease.numerical_value_in (one);
        hv.stick_pitch +=
          (0.10f * u::rad - hv.stick_pitch) * ease.numerical_value_in (one);
        drive_car_toward (
          harvester, m_harvester_aside, 4.6f * (u::m / u::s), true);
      }
    } else if (m_elapsed < t_end) {
      advance_act (Act::ExtinguishFire);
      // Park harvester cleanly out of the way.
      harvester.set_drive (0.0f * control_signal[one]);
      harvester.set_turn (0.0f * control_signal[one]);
      harvester.set_brake (true);
      harvester.set_parked (true);

      // Drive fire truck forward into firefighting range, then spray!
      if (m_elapsed < t_extinguish + 2.4f * u::s &&
          flat_dist (truck.position (), m_truck_fight) > 1.8f * u::m) {
        drive_car_toward (truck, m_truck_fight, 6.8f * (u::m / u::s));
      } else {
        truck.set_drive (0.0f * control_signal[one]);
        truck.set_turn (0.0f * control_signal[one]);
        truck.set_brake (true);
      }

      // Aim roof water cannon at the fiercest still-burning tree & spray!
      const BurningTree* target_tree = nullptr;
      for (const BurningTree& bt : systems.wildfire.trees ()) {
        if (bt.intensity > 0.06f * proportion[one]) {
          target_tree = &bt;
          break;
        }
      }
      if (target_tree && m_elapsed >= t_extinguish + 1.5f * u::s) {
        m_caption = "The fire truck puts out the fire!";
        ft.spraying = true;
        const position_t near_tree = terrain::nearest_image (
          target_tree->root, truck.position (), ground.period ());
        const displacement_t to =
          quantity_cast<isq::displacement> (near_tree - truck.position ());
        const direction_t fwd = truck.forward ();
        const direction_t left = truck.left ();
        const meters_t along_f =
          (displacement_value (to)[0] * direction_value (fwd)[0] +
           displacement_value (to)[2] * direction_value (fwd)[2]) *
          u::m;
        const meters_t along_l =
          (displacement_value (to)[0] * direction_value (left)[0] +
           displacement_value (to)[2] * direction_value (left)[2]) *
          u::m;
        const meters_t horiz =
          std::max (4.0f * u::m, libm::hypot (along_f, along_l));
        const meters_t dy = (displacement_value (to)[1] + 2.4f - 2.95f) * u::m;
        const seconds_t flight = horiz / (33.0f * (u::m / u::s));
        const meters_t drop =
          0.5f * 9.81f * seconds_value (flight) * seconds_value (flight) * u::m;
        const radians_t yaw =
          -libm::atan2 (along_l, std::max (1.0f * u::m, along_f));
        const inclination_t pitch =
          radians_value (libm::atan2 (dy + drop, horiz)) * inclination[u::rad];
        WaterCannon::aim (ft, yaw, pitch, dt);
        // Ensure a satisfying, visible extinguishment sweep with billowing
        // steam before the cutscene concludes.
        if (m_elapsed >= t_extinguish + 2.6f * u::s) {
          systems.wildfire.douse (target_tree->root,
                                  5.5f * u::m,
                                  (0.45f * seconds_value (dt)) *
                                    proportion[one],
                                  ground.period ());
        }
      } else if (m_elapsed >= t_extinguish + 2.0f * u::s) {
        ft.spraying = false;
        m_fire_out = true;
        m_caption = "Fire extinguished! Ready to play!";
      } else {
        m_caption = "The fire truck rolls up to the blaze!";
      }
    } else {
      finish (session, ground, trunks);
      return true;
    }

    // Step physics for the fire truck, harvester, dust, falling tree, wildfire,
    // and water cannon!
    truck.set_trunks (&trunks);
    harvester.set_trunks (&trunks);
    session.sync_traffic ({});
    session_detail::solve_fleet (ground.world,
                                 ground.surface (),
                                 session,
                                 &trunks,
                                 dt,
                                 {},
                                 ground.generated.water_view ());
    session.dust ().update (dt);
    step_fallen_trees (session, dt, ground);
    systems.wildfire.step (dt, total_time, ground, trunks);

    WaterSource ws;
    ws.spraying = ft.spraying;
    if (ws.spraying)
      ws.nozzle =
        fire_truck_nozzle_pose (poses (session.fleet ()).fire_truck, ft);
    ws.carrier_velocity = truck.velocity ();
    ws.muzzle_speed = WaterCannon::muzzle_speed;
    ws.stream_scale = 1.0f * scale_factor[one];
    systems.water_cannon.step (dt, total_time, ws, ground, systems.wildfire);

    return false;
  }

  std::optional<FrameCameraReading>
  RescueCutscene::camera (const GameSession& session,
                          const WorldGround& ground) const {
    using namespace rescue_cutscene_parts;
    if (!m_active)
      return std::nullopt;

    const mov::Car& truck = session.fire_truck ();
    const mov::Car& harvester = session.harvester ();

    switch (m_act) {
    case Act::FireSpreads: {
      const proportion_t p = std::clamp (proportion_t (m_elapsed / t_rollout),
                                         0.0f * proportion[one],
                                         1.0f * proportion[one]);
      // Unobstructed establishing shot from inside the cleared drive corridor
      // pushing smoothly toward the spreading woodland blaze!
      const position_t eye = grounded (
        ground,
        moved (moved (m_garage_at,
                      m_dir,
                      26.0f * u::m + 4.5f * u::m * p.numerical_value_in (one)),
               m_left,
               1.8f * u::m - 1.1f * u::m * p.numerical_value_in (one)),
        3.8f * u::m + 1.4f * u::m * p.numerical_value_in (one));
      const position_t target = moved (
        m_fire_origin, displacement (0.0f * u::m, 3.6f * u::m, 0.0f * u::m));
      return make_cam (ground, eye, target, 52.0f * u::deg);
    }

    case Act::GarageRollout: {
      const proportion_t p = std::clamp (
        proportion_t ((m_elapsed - t_rollout) / (t_drive_fall - t_rollout)),
        0.0f * proportion[one],
        1.0f * proportion[one]);
      // Heroic 3/4 shot facing the garage bay as the door rises and the fire
      // truck rolls straight out!
      const position_t eye = grounded (
        ground,
        moved (moved (m_garage_at,
                      m_dir,
                      17.5f * u::m + 2.5f * u::m * p.numerical_value_in (one)),
               -m_left,
               9.5f * u::m - 1.5f * u::m * p.numerical_value_in (one)),
        3.0f * u::m + 0.5f * u::m * p.numerical_value_in (one));
      const position_t target = position (
        position_value (truck.position ()) * 0.65f +
        position_value (m_garage_at) * 0.35f + Vec3 (0.0f, 1.8f, 0.0f));
      return make_cam (ground, eye, target, 50.0f * u::deg);
    }

    case Act::DriveAndTreeFall: {
      // Dynamic chase camera right behind the driving fire truck looking down
      // the path toward the falling tree and the blazing smoke ahead!
      const direction_t tfwd = level_dir (truck.forward ());
      const direction_t tleft = left_of (tfwd);
      const position_t eye = grounded (
        ground,
        moved (
          moved (truck.position (), -tfwd, 10.8f * u::m), tleft, 2.4f * u::m),
        4.4f * u::m);
      const position_t target =
        moved (moved (truck.position (), tfwd, 11.0f * u::m),
               displacement (0.0f * u::m, 2.2f * u::m, 0.0f * u::m));
      return make_cam (ground, eye, target, 56.0f * u::deg);
    }

    case Act::HarvesterClears: {
      const proportion_t p = std::clamp (
        proportion_t ((m_elapsed - t_harvester) / (t_extinguish - t_harvester)),
        0.0f * proportion[one],
        1.0f * proportion[one]);
      // Clear corridor shot looking across the fallen trunk at the arriving
      // forest machine swinging its crane, with the fire truck behind it!
      const position_t focus = position (
        position_value (harvester.position ()) * 0.55f +
        position_value (m_fall_center) * 0.45f + Vec3 (0.0f, 1.7f, 0.0f));
      const position_t eye = grounded (
        ground,
        moved (moved (m_fall_center,
                      m_dir,
                      7.0f * u::m - 1.2f * u::m * p.numerical_value_in (one)),
               m_left,
               2.6f * u::m - 0.5f * u::m * p.numerical_value_in (one)),
        4.3f * u::m + 0.5f * u::m * p.numerical_value_in (one));
      return make_cam (ground, eye, focus, 50.0f * u::deg);
    }

    case Act::ExtinguishFire: {
      const proportion_t p = std::clamp (
        proportion_t ((m_elapsed - t_extinguish) / (t_end - t_extinguish)),
        0.0f * proportion[one],
        1.0f * proportion[one]);
      // Sweeping heroic action shot framing the red fire truck, arcing water
      // cannon jet, and billowing steam over the flames!
      const position_t mid = position (
        position_value (truck.position ()) * 0.48f +
        position_value (m_fire_origin) * 0.52f + Vec3 (0.0f, 2.4f, 0.0f));
      const position_t eye = grounded (
        ground,
        moved (moved (truck.position (),
                      -m_dir,
                      7.0f * u::m - 4.0f * u::m * p.numerical_value_in (one)),
               -m_left,
               14.5f * u::m - 3.0f * u::m * p.numerical_value_in (one)),
        4.6f * u::m + 1.4f * u::m * p.numerical_value_in (one));
      return make_cam (ground, eye, mid, 50.0f * u::deg);
    }

    case Act::Idle:
      return std::nullopt;
    }
    return std::nullopt;
  }

  void RescueCutscene::draw_overlay (const Hud& hud,
                                     render::DrawList& dl,
                                     render::TextList& text,
                                     points_t width,
                                     points_t height) const {
    if (!m_active)
      return;
    const points_t bar =
      std::clamp (height * 0.09f, 36.0f * u::pt, 68.0f * u::pt);
    const auto pt = [] (points_t q) { return q.numerical_value_in (u::pt); };

    render::DrawState st;
    st.blend = true;
    st.depth_test = false;
    st.depth_write = false;
    st.cull = false;
    dl.state (st);
    dl.lit (false);
    dl.fogged (false);
    dl.color (0.02f, 0.03f, 0.04f, 0.78f);
    dl.begin (render::Prim::Quads);
    // Top cinema bar
    dl.vertex (0.0f, 0.0f);
    dl.vertex (pt (width), 0.0f);
    dl.vertex (pt (width), pt (bar));
    dl.vertex (0.0f, pt (bar));
    // Bottom cinema bar
    dl.vertex (0.0f, pt (height - bar));
    dl.vertex (pt (width), pt (height - bar));
    dl.vertex (pt (width), pt (height));
    dl.vertex (0.0f, pt (height));
    dl.end ();
    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);

    if (hud.font () && !m_caption.empty ()) {
      render::TextStyle style;
      style.size = 18.0f;
      style.red = 0.97f;
      style.green = 0.96f;
      style.blue = 0.92f;
      style.alpha = 0.96f;
      style.tracking = 0.02f;
      hud.draw_shaded (text,
                       width * 0.5f,
                       height - bar * 0.36f,
                       m_caption,
                       style,
                       render::TextAlign::Center);

      if (platform::touch_controls ())
        return;
      render::TextStyle hint;
      hint.size = 11.0f;
      hint.red = 0.86f;
      hint.green = 0.86f;
      hint.blue = 0.84f;
      hint.alpha = 0.65f;
      hint.tracking = 0.05f;
      hud.draw_shaded (text,
                       width - 22.0f * u::pt,
                       height - bar * 0.38f,
                       "SPACE  SKIP",
                       hint,
                       render::TextAlign::Right);
    }
  }
}
