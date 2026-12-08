#include <moppe/game/equipment_step.hh>

#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/ice_cream_truck_model.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/sling.hh>
#include <moppe/game/walker_render.hh>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace moppe::game {
  namespace {
    void drop_log_at (HarvesterEquip& equip,
                      const WorldGround& ground,
                      const position_t& where,
                      const direction_t& axis,
                      const CarriedTree& tree) {
      const plan_position_t spot = plan (where);
      const meters_t gy =
        terrain::surface_elevation_value (ground.elevation (spot)) * u::m;
      const meters_t rad = std::clamp (tree.radius, 0.14f * u::m, 0.26f * u::m);
      const Vec3 flat (
        direction_value (axis)[0], 0.0f, direction_value (axis)[2]);
      const direction_t flat_axis =
        length2 (flat) > 1e-4f ? unit_direction (normalized (flat))
                               : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      equip.ground_logs.push_back (GroundLog {
        .centre = at_height (spot, gy + rad),
        .axis = flat_axis,
        .length = std::clamp (tree.length, 3.6f * u::m, 5.4f * u::m),
        .radius = rad,
        .species = tree.species,
      });
      if (equip.ground_logs.size () > 64)
        equip.ground_logs.erase (equip.ground_logs.begin ());
    }

    WaterSource step_firefighting_gear (GameSession& session,
                                        const InputFrame& input,
                                        bool was_holding_hose,
                                        seconds_t dt,
                                        seconds_t total_time,
                                        const WorldGround& ground,
                                        EquipmentSystems& systems,
                                        std::string_view demo_mode) {
      GameLogicState& state = session.logic ();
      FireTruckEquip& truck_equip = state.m_equip.fire_truck;

      if (!was_holding_hose && state.m_fire_hose)
        state.m_hose_spray_armed = false;
      if (!input.use_held)
        state.m_hose_spray_armed = true;

      const bool in_truck =
        state.m_doing == Doing::driving (Machine::fire_truck);
      const bool on_foot = state.m_doing == Doing::on_foot ();
      const bool on_pogo = state.m_doing == Doing::pogoing ();
      const bool truck_demo = demo_mode == "fire_truck";
      const bool hose_demo =
        demo_mode == "fire_hose" || demo_mode == "pogo_hose";

      if (state.m_fire_hose && ((on_foot && session.walker ().swimming ()) ||
                                (!on_foot && !on_pogo)))
        drop_fire_hose (session);

      const CarPose truck_pose = poses (session.fleet ()).fire_truck;
      const position_t reel_pos = fire_truck_hose_reel_position (truck_pose);
      WaterSource water_source;

      if (state.m_fire_hose) {
        const position_t subject = session.subject_position ();
        const displacement_t from_reel =
          quantity_cast<isq::displacement> (subject - reel_pos);
        const meters_t hose_dist = from_reel.magnitude ();
        if (hose_dist > FireHose::break_length) {
          drop_fire_hose (session);
          systems.fire_hose.clear ();
        } else {
          // Gently pull taut if stretching past max hose reach while airborne
          // on the pogo stick.
          if (hose_dist > FireHose::max_length && on_pogo) {
            const direction_t back = -direction_of (from_reel);
            const meters_t over = hose_dist - FireHose::max_length;
            session.pogo ().add_velocity (
              velocity (direction_value (back) *
                        (std::min (18.0f, 3.2f * meters_value (over)) *
                         seconds_value (dt))));
          }
          const direction_t flat_heading = session.subject_heading ();
          const radians_t aim_pitch = std::clamp (
            (0.16f - 0.82f * state.m_look_pitch.numerical_value_in (u::rad)) *
              u::rad,
            -0.45f * u::rad,
            0.92f * u::rad);
          Vec3 aim_vec =
            direction_value (flat_heading) * libm::cos (aim_pitch) +
            Vec3 (0.0f, libm::sin (aim_pitch), 0.0f);
          if (hose_demo && !systems.wildfire.trees ().empty ()) {
            const BurningTree* picked = &systems.wildfire.trees ().front ();
            for (const BurningTree& bt : systems.wildfire.trees ()) {
              const displacement_t d =
                quantity_cast<isq::displacement> (bt.root - subject);
              if (d.magnitude () >= 10.0f * u::m) {
                picked = &bt;
                break;
              }
            }
            const position_t target = position (position_value (picked->root) +
                                                Vec3 (0.0f, 3.2f, 0.0f));
            const displacement_t to_fire =
              quantity_cast<isq::displacement> (target - subject);
            const meters_t horiz = std::max (
              3.0f * u::m,
              libm::hypot (
                static_cast<float> (displacement_value (to_fire)[0]) * u::m,
                static_cast<float> (displacement_value (to_fire)[2]) * u::m));
            const seconds_t flight = horiz / (26.0f * (u::m / u::s));
            const meters_t drop = 0.5f * 9.81f * seconds_value (flight) *
                                  seconds_value (flight) * u::m;
            const Vec3 raw_to = displacement_value (to_fire) +
                                Vec3 (0.0f, meters_value (drop) - 1.15f, 0.0f);
            if (length2 (raw_to) > 1e-4f)
              aim_vec = normalized (raw_to);
          }
          const direction_t aim = unit_direction (
            length2 (aim_vec) > 1e-5f ? normalized (aim_vec)
                                      : direction_value (flat_heading));
          state.m_fire_hose_aim = aim;
          state.m_fire_hose_spraying =
            (state.m_hose_spray_armed && input.use_held) || hose_demo;

          position_t grip {};
          velocity_t carrier_vel {};
          if (on_pogo) {
            PogoPose pp = pogo_pose (session.pogo (), state.m_look_pitch);
            pp.hose =
              HosePose { .aim = aim, .spraying = state.m_fire_hose_spraying };
            grip = pogo_hose_grip (pp, total_time);
            carrier_vel = session.pogo ().velocity ();
          } else {
            WalkerPose wp = walker_pose (session.walker (), state.m_look_pitch);
            wp.hose =
              HosePose { .aim = aim, .spraying = state.m_fire_hose_spraying };
            grip = walker_hose_grip (wp, total_time);
            carrier_vel = session.walker ().velocity ();
          }
          const position_t tail = fire_nozzle_tail (grip, aim);
          systems.fire_hose.step (
            dt, reel_pos, tail, aim, state.m_fire_hose_spraying, ground);

          // Pressurized water-jet recoil while airborne on the pogo stick.
          if (on_pogo && state.m_fire_hose_spraying &&
              !session.pogo ().grounded ()) {
            session.pogo ().add_velocity (
              velocity (-direction_value (aim) * (2.6f * seconds_value (dt))));
          }

          water_source.spraying = state.m_fire_hose_spraying;
          water_source.nozzle = fire_nozzle_tip (grip, aim);
          water_source.carrier_velocity = carrier_vel;
          water_source.muzzle_speed = WaterCannon::hose_muzzle_speed;
          water_source.stream_scale = 0.72f * scale_factor[one];
        }
        truck_equip.spraying = false;
        return water_source;
      }

      systems.fire_hose.clear ();
      state.m_fire_hose_spraying = false;
      if (in_truck) {
        truck_equip.spraying = input.use_held || truck_demo;
        if (truck_equip.spraying)
          state.m_look_idle = 0.0f * u::s;
        // Aim the roof cannon with the camera look (looking slightly up by
        // default gives a natural 25-40 m parabolic fire-fighting arc).
        radians_t target_yaw = state.m_look_yaw;
        inclination_t target_pitch =
          (0.14f - 0.65f * state.m_look_pitch.numerical_value_in (u::rad)) *
          inclination[u::rad];
        if (truck_demo) {
          target_yaw = 0.0f * u::rad;
          target_pitch = 0.16f * inclination[u::rad];
          if (!systems.wildfire.trees ().empty ()) {
            const mov::Car& truck = session.fire_truck ();
            const displacement_t to = quantity_cast<isq::displacement> (
              systems.wildfire.trees ().front ().root - truck.position ());
            const direction_t fwd = truck.forward ();
            const direction_t left = truck.left ();
            const meters_t along_f =
              (static_cast<float> (displacement_value (to)[0]) *
                 static_cast<float> (direction_value (fwd)[0]) +
               static_cast<float> (displacement_value (to)[2]) *
                 static_cast<float> (direction_value (fwd)[2])) *
              u::m;
            const meters_t along_l =
              (static_cast<float> (displacement_value (to)[0]) *
                 static_cast<float> (direction_value (left)[0]) +
               static_cast<float> (displacement_value (to)[2]) *
                 static_cast<float> (direction_value (left)[2])) *
              u::m;
            const meters_t horiz =
              std::max (4.0f * u::m, libm::hypot (along_f, along_l));
            const meters_t dy =
              (static_cast<float> (displacement_value (to)[1]) + 2.8f - 2.95f) *
              u::m;
            const seconds_t flight = horiz / (33.0f * (u::m / u::s));
            const meters_t drop = 0.5f * 9.81f * seconds_value (flight) *
                                  seconds_value (flight) * u::m;
            target_yaw =
              -libm::atan2 (along_l, std::max (1.0f * u::m, along_f));
            target_pitch = radians_value (libm::atan2 (dy + drop, horiz)) *
                           inclination[u::rad];
          }
        }
        WaterCannon::aim (truck_equip, target_yaw, target_pitch, dt);
      } else {
        truck_equip.spraying = false;
      }
      water_source.spraying = truck_equip.spraying;
      if (water_source.spraying)
        water_source.nozzle = fire_truck_nozzle_pose (truck_pose, truck_equip);
      water_source.carrier_velocity = session.fire_truck ().velocity ();
      water_source.muzzle_speed = WaterCannon::muzzle_speed;
      water_source.stream_scale = 1.0f * scale_factor[one];
      return water_source;
    }

    void step_harvester (GameSession& session,
                         const InputFrame& input,
                         seconds_t dt,
                         seconds_t total_time,
                         const WorldGround& ground,
                         mov::TrunkField& trunk_field,
                         std::string_view demo_mode,
                         std::vector<std::uint32_t>& felled_trees) {
      GameLogicState& state = session.logic ();
      HarvesterEquip& equip = state.m_equip.harvester;
      const bool in_harvester =
        state.m_doing == Doing::driving (Machine::harvester);
      const bool harvester_demo = demo_mode == "harvester";
      const blend_weight_t ease = smoothing_alpha (4.8f / u::s, dt);
      const float alpha = ease.numerical_value_in (one);
      const mov::Car& harvester = session.harvester ();
      const CarPose hpose = poses (session.fleet ()).harvester;

      if (in_harvester) {
        // Search for the nearest standing harvestable tree in the crane's
        // forward work envelope.
        const position_t reach_origin =
          harvester.point (displacement (Vec3 (0.0f, 0.0f, 2.8f)));
        const std::vector<mov::Trunk> nearby =
          trunk_field.gather (reach_origin, 8.5f * u::m);
        std::optional<mov::Trunk> best_tree;
        meters_t best_dist = 8.5f * u::m;
        radians_t best_yaw = 0.0f * u::rad;
        const position_t crane_origin =
          harvester.point (displacement (Vec3 (0.0f, 0.94f, 1.62f)));
        const direction_t fwd = harvester.forward ();
        const direction_t left = harvester.left ();
        for (const mov::Trunk& tr : nearby) {
          if (tr.tree_index == mov::Trunk::no_tree || tr.height < 1.5f * u::m)
            continue;
          const displacement_t delta =
            quantity_cast<isq::displacement> (tr.root - crane_origin);
          const meters_t along_f =
            (static_cast<float> (displacement_value (delta)[0]) *
               static_cast<float> (direction_value (fwd)[0]) +
             static_cast<float> (displacement_value (delta)[2]) *
               static_cast<float> (direction_value (fwd)[2])) *
            u::m;
          const meters_t along_l =
            (static_cast<float> (displacement_value (delta)[0]) *
               static_cast<float> (direction_value (left)[0]) +
             static_cast<float> (displacement_value (delta)[2]) *
               static_cast<float> (direction_value (left)[2])) *
            u::m;
          if (along_f < 1.2f * u::m)
            continue;
          const meters_t dist = libm::hypot (along_f, along_l);
          if (dist > 8.2f * u::m)
            continue;
          const radians_t yaw = -libm::atan2 (along_l, along_f);
          if (abs (yaw) > 1.20f * u::rad)
            continue;
          if (dist < best_dist) {
            best_dist = dist;
            best_tree = tr;
            best_yaw = yaw;
          }
        }
        equip.tree_in_reach = best_tree.has_value () && !equip.held_tree;

        // Also check whether a freshly fallen tree lies within crane reach so
        // the forest machine can grapple and clear fallen trees too!
        std::optional<std::size_t> best_fallen;
        meters_t best_fallen_dist = 10.5f * u::m;
        radians_t best_fallen_yaw = 0.0f * u::rad;
        if (!equip.held_tree) {
          for (std::size_t i = 0; i < equip.fallen_trees.size (); ++i) {
            const FallenTree& ft = equip.fallen_trees[i];
            if (ft.picked_up || !ft.landed)
              continue;
            const position_t mid =
              ft.root + quantity_cast<isq::position_vector> (
                          along (ft.fall_dir, ft.length * 0.42f));
            const displacement_t delta =
              quantity_cast<isq::displacement> (mid - crane_origin);
            const meters_t along_f =
              (static_cast<float> (displacement_value (delta)[0]) *
                 static_cast<float> (direction_value (fwd)[0]) +
               static_cast<float> (displacement_value (delta)[2]) *
                 static_cast<float> (direction_value (fwd)[2])) *
              u::m;
            const meters_t along_l =
              (static_cast<float> (displacement_value (delta)[0]) *
                 static_cast<float> (direction_value (left)[0]) +
               static_cast<float> (displacement_value (delta)[2]) *
                 static_cast<float> (direction_value (left)[2])) *
              u::m;
            const meters_t dist = libm::hypot (along_f, along_l);
            if (dist < best_fallen_dist) {
              best_fallen_dist = dist;
              best_fallen = i;
              best_fallen_yaw =
                -libm::atan2 (along_l, std::max (0.8f * u::m, along_f));
            }
          }
        }
        equip.fallen_in_reach = best_fallen.has_value ();

        // Fresh E press while carrying a tree loads it onto the rear log bunk
        // (or drops it on the ground when the bunk is full). Also handled via
        // affordances.cc in live play; kept here for standalone callers.
        if (input.use && equip.held_tree) {
          if (equip.bunk_logs.size () < HarvesterEquip::max_bunk_logs) {
            equip.bunk_logs.push_back (*equip.held_tree);
            session.dust ().emit (
              harvester.point (displacement (Vec3 (0.0f, 1.85f, -1.48f))),
              velocity (Vec3 (0.0f, 1.8f, 0.0f)),
              6,
              DisplayColor (0.86f, 0.68f, 0.36f));
          } else {
            const position_t drop_pt = harvester_head_position (hpose, equip);
            drop_log_at (
              equip, ground, drop_pt, harvester.left (), *equip.held_tree);
          }
          equip.held_tree.reset ();
          equip.cutting = false;
          equip.cut_progress = 0.0f * proportion[one];
        } else if (!equip.held_tree && best_fallen &&
                   (input.use || input.use_held)) {
          FallenTree& ft = equip.fallen_trees[*best_fallen];
          ft.picked_up = true;
          equip.held_tree = CarriedTree {
            .length = std::clamp (ft.length * 0.45f, 4.4f * u::m, 6.0f * u::m),
            .radius = std::clamp (ft.radius, 0.16f * u::m, 0.28f * u::m),
            .species = ft.species,
          };
          equip.crane_yaw =
            std::clamp (best_fallen_yaw, -1.15f * u::rad, 1.15f * u::rad);
          const position_t mid =
            ft.root + quantity_cast<isq::position_vector> (
                        along (ft.fall_dir, ft.length * 0.42f));
          session.dust ().emit (mid,
                                velocity (Vec3 (0.0f, 2.8f, 0.0f)),
                                10,
                                DisplayColor (0.86f, 0.72f, 0.40f));
          equip.cutting = false;
          equip.fallen_in_reach = false;
        } else if (!equip.held_tree && !input.use &&
                   (input.use_held || harvester_demo)) {
          equip.cutting = true;
          state.m_look_idle = 0.0f * u::s;
          if (best_tree && !harvester_demo) {
            equip.target_tree = best_tree->tree_index;
            equip.cut_progress =
              std::min (1.0f * proportion[one],
                        equip.cut_progress +
                          (dt / (0.75f * u::s)).numerical_value_in (one) *
                            proportion[one]);
            const position_t saw_spot = position (
              position_value (best_tree->root) + Vec3 (0.0f, 0.65f, 0.0f));
            session.dust ().emit (saw_spot,
                                  velocity (Vec3 (0.0f, 2.2f, 0.0f)),
                                  4,
                                  DisplayColor (0.90f, 0.74f, 0.40f));
            if (equip.cut_progress >= 1.0f * proportion[one]) {
              const std::uint32_t tid = best_tree->tree_index;
              trunk_field.remove_tree (tid);
              felled_trees.push_back (tid);
              const CutStump stump {
                .root = best_tree->root,
                .radius = best_tree->radius,
                .species = best_tree->species,
              };
              state.m_felled_trees.push_back (
                FelledTree { .tree_index = tid, .stump = stump });
              equip.stumps.push_back (stump);
              if (equip.stumps.size () > 128)
                equip.stumps.erase (equip.stumps.begin ());
              equip.held_tree = CarriedTree {
                .length = std::clamp (
                  best_tree->height * 0.32f, 4.0f * u::m, 6.0f * u::m),
                .radius =
                  std::clamp (best_tree->radius, 0.16f * u::m, 0.28f * u::m),
                .species = best_tree->species,
              };
              session.dust ().emit (saw_spot,
                                    velocity (Vec3 (0.0f, 3.2f, 0.0f)),
                                    12,
                                    DisplayColor (0.92f, 0.76f, 0.42f));
              equip.cut_progress = 0.0f * proportion[one];
              equip.target_tree.reset ();
              equip.cutting = false;
            }
          } else {
            equip.target_tree.reset ();
            equip.cut_progress = 0.0f * proportion[one];
            const position_t saw_tip = harvester_head_position (hpose, equip);
            session.dust ().emit (
              saw_tip,
              velocity (velocity_value (harvester.velocity ()) * 0.25f +
                        Vec3 (0.0f, 1.4f, 0.0f)),
              2,
              DisplayColor (0.86f, 0.68f, 0.36f));
          }
        } else {
          equip.cutting = false;
          equip.target_tree.reset ();
          equip.cut_progress = 0.0f * proportion[one];
        }

        const radians_t target_yaw =
          harvester_demo ? 0.22f * u::rad
          : (equip.cutting && best_tree)
            ? best_yaw
            : std::clamp (state.m_look_yaw, -1.10f * u::rad, 1.10f * u::rad);
        const radians_t target_boom = equip.cutting     ? -0.20f * u::rad
                                      : equip.held_tree ? 0.18f * u::rad
                                                        : 0.08f * u::rad;
        const radians_t target_stick = equip.cutting     ? -0.24f * u::rad
                                       : equip.held_tree ? 0.10f * u::rad
                                                         : 0.05f * u::rad;
        equip.crane_yaw += (target_yaw - equip.crane_yaw) * alpha;
        equip.boom_pitch += (target_boom - equip.boom_pitch) * alpha;
        equip.stick_pitch += (target_stick - equip.stick_pitch) * alpha;
        if (equip.cutting) {
          const radians_t wobble =
            0.08f * std::sin (seconds_value (total_time) * 18.0f) * u::rad;
          equip.head_spin = wobble;
        } else {
          equip.head_spin *= (1.0f - alpha);
        }
      } else {
        equip.cutting = false;
        equip.tree_in_reach = false;
        equip.fallen_in_reach = false;
        equip.cut_progress = 0.0f * proportion[one];
        equip.target_tree.reset ();
        equip.boom_pitch +=
          ((equip.held_tree ? 0.16f : 0.06f) * u::rad - equip.boom_pitch) *
          alpha;
        equip.stick_pitch += (0.04f * u::rad - equip.stick_pitch) * alpha;
        equip.head_spin *= (1.0f - alpha);
      }
    }

    void step_rally_car (GameSession& session,
                         const InputFrame& input,
                         seconds_t dt,
                         std::string_view demo_mode) {
      GameLogicState& state = session.logic ();
      RallyCarEquip& equip = state.m_equip.rally_car;
      const bool in_rally =
        state.m_doing == Doing::driving (Machine::rally_car);
      const bool rally_demo = demo_mode == "rally_car";
      if (in_rally) {
        equip.turbo = input.use_held || rally_demo;
        if (equip.turbo) {
          mov::Car& car = session.rally_car ();
          const speed_t spd =
            length (velocity_value (car.velocity ())) * (u::m / u::s);
          if (car.grounded () && spd < 52.0f * (u::m / u::s)) {
            const force_t thrust =
              force (direction_value (car.forward ()) * 14500.0f);
            car.push (car.position (),
                      quantity_cast<isq::impulse> (thrust * dt));
          }
          if (car.grounded ())
            session.dust ().emit (
              car.point (displacement (Vec3 (0.0f, -0.22f, -1.65f))),
              velocity (velocity_value (car.velocity ()) * 0.15f -
                        direction_value (car.forward ()) * 3.5f),
              2,
              DisplayColor (0.64f, 0.56f, 0.44f));
        }
      } else {
        equip.turbo = false;
      }
    }

    void step_garbage_truck (GameSession& session,
                             const InputFrame& input,
                             seconds_t dt) {
      GameLogicState& state = session.logic ();
      GarbageTruckEquip& equip = state.m_equip.garbage_truck;
      const bool driving =
        state.m_doing == Doing::driving (Machine::garbage_truck);
      if (driving && input.use_held)
        equip.compacting = true;
      if (equip.compacting) {
        const float next = equip.compactor_phase.numerical_value_in (one) +
                           seconds_value (dt) * 0.65f;
        if (next >= 1.0f) {
          equip.compactor_phase = 0.0f * proportion[one];
          equip.compacting = driving && input.use_held;
          session.dust ().emit (session.garbage_truck ().point (
                                  displacement (Vec3 (0.0f, 1.55f, -3.1f))),
                                velocity (Vec3 (0.0f, 1.4f, 0.0f)),
                                5,
                                DisplayColor (0.62f, 0.60f, 0.54f));
        } else {
          equip.compactor_phase = next * proportion[one];
        }
      } else {
        const float cur = equip.compactor_phase.numerical_value_in (one);
        equip.compactor_phase =
          std::max (0.0f, cur - seconds_value (dt) * 1.2f) * proportion[one];
      }
    }

    void step_timber_truck (GameSession& session,
                            const InputFrame& input,
                            seconds_t dt,
                            seconds_t total_time) {
      GameLogicState& state = session.logic ();
      TimberTruckEquip& equip = state.m_equip.timber_truck;
      const bool driving =
        state.m_doing == Doing::driving (Machine::timber_truck);
      const blend_weight_t ease = smoothing_alpha (4.5f / u::s, dt);
      const float alpha = ease.numerical_value_in (one);
      equip.crane_active = driving && input.use_held;
      const radians_t target_yaw =
        equip.crane_active
          ? (0.95f * std::sin (seconds_value (total_time) * 2.2f)) * u::rad
          : 0.0f * u::rad;
      const radians_t target_pitch =
        equip.crane_active ? -0.42f * u::rad : 0.0f * u::rad;
      equip.crane_yaw += (target_yaw - equip.crane_yaw) * alpha;
      equip.boom_pitch += (target_pitch - equip.boom_pitch) * alpha;

      // Scoop any nearby landed fallen tree straight onto the timmerbil deck!
      if (equip.crane_active && equip.log_count < TimberTruckEquip::max_logs) {
        const position_t rear = session.timber_truck ().point (
          displacement (Vec3 (0.0f, 1.2f, -4.5f)));
        for (FallenTree& ft : state.m_equip.harvester.fallen_trees) {
          if (ft.picked_up || !ft.landed)
            continue;
          const position_t mid =
            ft.root + quantity_cast<isq::position_vector> (
                        along (ft.fall_dir, ft.length * 0.4f));
          const displacement_t d =
            quantity_cast<isq::displacement> (mid - rear);
          if (d.magnitude () < 9.5f * u::m) {
            ft.picked_up = true;
            ++equip.log_count;
            session.dust ().emit (mid,
                                  velocity (Vec3 (0.0f, 2.2f, 0.0f)),
                                  8,
                                  DisplayColor (0.86f, 0.72f, 0.40f));
            break;
          }
        }
      }
    }

    void
    step_x_wing (GameSession& session, const InputFrame& input, seconds_t dt) {
      GameLogicState& state = session.logic ();
      XWingEquip& equip = state.m_equip.x_wing;
      const mov::Helicopter& xwing = session.x_wing ();
      const bool flying = state.m_doing == Doing::driving (Machine::x_wing);

      // Automatically split the 4 LEGO S-foils into X attack position in flight
      // or whenever toggled with R!
      const bool want_open = equip.attack_position ||
                             (flying && !xwing.grounded ()) ||
                             xwing.rotor () > 0.65f * proportion[one];
      const float target_open = want_open ? 1.0f : 0.0f;
      const float cur = equip.wings_open.numerical_value_in (one);
      const blend_weight_t ease = smoothing_alpha (3.6f / u::s, dt);
      equip.wings_open =
        (cur + (target_open - cur) * ease.numerical_value_in (one)) *
        proportion[one];

      equip.fire_cooldown = std::max (0.0f * u::s, equip.fire_cooldown - dt);
      if (flying && input.use_held && equip.fire_cooldown <= 0.0f * u::s) {
        equip.fire_cooldown = 0.22f * u::s;
        equip.attack_position = true;
        const float open = equip.wings_open.numerical_value_in (one);
        const float wing_y = 0.28f + 1.08f * open;
        const direction_t fwd = xwing.forward ();
        const velocity_t bolt_vel =
          xwing.velocity () + velocity (direction_value (fwd) * 115.0f);
        static constexpr std::array<std::pair<float, float>, 4> tips { {
          { 4.2f, 1.0f },
          { 4.2f, -1.0f },
          { -4.2f, 1.0f },
          { -4.2f, -1.0f },
        } };
        for (const auto [tx, ysgn] : tips) {
          const position_t muzzle = xwing.point (
            displacement (Vec3 (tx, 1.12f + ysgn * wing_y, 1.85f)));
          equip.bolts.push_back (LaserBolt {
            .position = muzzle,
            .velocity = bolt_vel,
            .age = 0.0f * u::s,
            .lifetime = 1.3f * u::s,
          });
        }
        if (equip.bolts.size () > 64)
          equip.bolts.erase (
            equip.bolts.begin (),
            equip.bolts.begin () +
              static_cast<std::ptrdiff_t> (equip.bolts.size () - 64));
      }

      for (LaserBolt& b : equip.bolts) {
        b.age += dt;
        b.position =
          b.position + quantity_cast<isq::position_vector> (b.velocity * dt);
      }
      std::erase_if (equip.bolts,
                     [] (const LaserBolt& b) { return b.age >= b.lifetime; });
    }

    void
    step_plane (GameSession& session, const InputFrame& input, seconds_t dt) {
      GameLogicState& state = session.logic ();
      PlaneEquip& equip = state.m_equip.plane;
      const mov::Helicopter& plane = session.plane ();
      const bool flying = state.m_doing == Doing::driving (Machine::plane);

      // Spin the nose propeller fast whenever piloted or moving!
      const speed_t spd = plane.velocity ().magnitude ();
      const proportion_t throttle = std::clamp (
        (flying ? (plane.grounded () ? 0.55f : 1.0f) : 0.0f) * proportion[one] +
          proportion_t (spd / (22.0f * (u::m / u::s))) * 0.45f,
        0.0f * proportion[one],
        1.0f * proportion[one]);
      const blend_weight_t ease = smoothing_alpha (4.0f / u::s, dt);
      equip.prop_blur = (equip.prop_blur.numerical_value_in (one) +
                         (throttle.numerical_value_in (one) -
                          equip.prop_blur.numerical_value_in (one)) *
                           ease.numerical_value_in (one)) *
                        proportion[one];
      const radians_per_second_t spin =
        (equip.prop_blur.numerical_value_in (one) * 34.0f) * (u::rad / u::s);
      equip.prop_angle += spin * dt;

      // Hold E to trail bright white skywriting smoke behind the tail!
      equip.smoke_on = flying && input.use_held;
      equip.smoke_timer = std::max (0.0f * u::s, equip.smoke_timer - dt);
      if (equip.smoke_on && equip.smoke_timer <= 0.0f * u::s) {
        equip.smoke_timer = 0.055f * u::s;
        const position_t tail =
          plane.point (displacement (Vec3 (0.0f, 1.15f, -4.35f)));
        equip.smoke.push_back (PlaneSmokePuff {
          .position = tail,
          .velocity = velocity (Vec3 (0.0f, 0.35f, 0.0f)),
          .age = 0.0f * u::s,
          .lifetime = 3.2f * u::s,
        });
        if (equip.smoke.size () > 72)
          equip.smoke.erase (
            equip.smoke.begin (),
            equip.smoke.begin () +
              static_cast<std::ptrdiff_t> (equip.smoke.size () - 72));
      }
      for (PlaneSmokePuff& p : equip.smoke) {
        p.age += dt;
        p.position =
          p.position + quantity_cast<isq::position_vector> (p.velocity * dt);
      }
      std::erase_if (equip.smoke, [] (const PlaneSmokePuff& p) {
        return p.age >= p.lifetime;
      });
    }

    void step_monster_truck (GameSession& session,
                             const InputFrame& input,
                             seconds_t dt) {
      GameLogicState& state = session.logic ();
      MonsterTruckEquip& equip = state.m_equip.monster_truck;
      mov::Car& truck = session.monster_truck ();
      const bool driving =
        state.m_doing == Doing::driving (Machine::monster_truck);
      equip.nitro = driving && input.use_held;
      if (equip.nitro) {
        const direction_t fwd = truck.forward ();
        const impulse_t kick =
          impulse (direction_value (fwd) * (36000.0f * seconds_value (dt)));
        truck.push (truck.position (), kick);
      }
    }

    void step_ice_cream_truck (GameSession& session,
                               const InputFrame& input,
                               seconds_t dt,
                               seconds_t total_time) {
      GameLogicState& state = session.logic ();
      IceCreamTruckEquip& equip = state.m_equip.ice_cream_truck;
      const mov::Car& van = session.ice_cream_truck ();
      const bool driving =
        state.m_doing == Doing::driving (Machine::ice_cream_truck);
      equip.party_on = driving && input.use_held;
      const radians_per_second_t cone_rate =
        (equip.party_on ? 5.2f : 1.1f) * (u::rad / u::s);
      equip.cone_spin += cone_rate * dt;

      equip.spark_timer = std::max (0.0f * u::s, equip.spark_timer - dt);
      if (equip.party_on && equip.spark_timer <= 0.0f * u::s) {
        equip.spark_timer = 0.06f * u::s;
        const position_t top =
          van.point (displacement (ice_cream_truck_model::cone_top));
        for (int k = 0; k < 3; ++k) {
          const radians_t a = (seconds_value (total_time) * 7.3f +
                               static_cast<float> (k) * 2.09f) *
                              u::rad;
          equip.sparks.push_back (ConfettiSpark {
            .position = top,
            .velocity = velocity (
              Vec3 (3.2f * libm::cos (a), 4.6f, 3.2f * libm::sin (a))),
            .age = 0.0f * u::s,
            .lifetime = 1.5f * u::s,
            .color_index = static_cast<std::uint8_t> (
              (equip.sparks.size () + static_cast<std::size_t> (k)) % 5),
          });
        }
        if (equip.sparks.size () > 64)
          equip.sparks.erase (
            equip.sparks.begin (),
            equip.sparks.begin () +
              static_cast<std::ptrdiff_t> (equip.sparks.size () - 64));
      }
      for (ConfettiSpark& sp : equip.sparks) {
        sp.age += dt;
        sp.velocity = sp.velocity +
                      velocity (Vec3 (0.0f, -5.2f * seconds_value (dt), 0.0f));
        sp.position =
          sp.position + quantity_cast<isq::position_vector> (sp.velocity * dt);
      }
      std::erase_if (equip.sparks, [] (const ConfettiSpark& sp) {
        return sp.age >= sp.lifetime;
      });
    }

    void
    step_ufo (GameSession& session, const InputFrame& input, seconds_t dt) {
      GameLogicState& state = session.logic ();
      UfoEquip& equip = state.m_equip.ufo;
      const bool flying = state.m_doing == Doing::driving (Machine::ufo);
      equip.beam_on = flying && input.use_held;
      const radians_per_second_t rim_rate =
        (equip.beam_on ? 5.5f : (flying ? 2.6f : 0.8f)) * (u::rad / u::s);
      equip.rim_angle += rim_rate * dt;
      const proportion_t target =
        (equip.beam_on ? 1.0f : 0.0f) * proportion[one];
      const blend_weight_t ease = smoothing_alpha (5.5f / u::s, dt);
      equip.beam_power = (equip.beam_power.numerical_value_in (one) +
                          (target.numerical_value_in (one) -
                           equip.beam_power.numerical_value_in (one)) *
                            ease.numerical_value_in (one)) *
                         proportion[one];
    }

    void step_nasa_shuttle (GameSession& session,
                            const InputFrame& input,
                            seconds_t dt,
                            seconds_t total_time) {
      GameLogicState& state = session.logic ();
      NasaShuttleEquip& equip = state.m_equip.nasa_shuttle;
      const mov::Helicopter& orbiter = session.nasa_shuttle ();
      const bool flying =
        state.m_doing == Doing::driving (Machine::nasa_shuttle);

      const proportion_t spool = orbiter.rotor ();
      const meters_t alt = orbiter.altitude ();
      const velocity_t vel = orbiter.velocity ();
      const speed_t speed = length (velocity_value (vel)) * u::m / u::s;
      const speed_t fwd_speed =
        dot (velocity_value (vel), direction_value (orbiter.forward ())) *
        u::m / u::s;
      const speed_t climb_speed = velocity_value (vel)[1] * u::m / u::s;

      const bool burning = flying && input.use_held;
      equip.main_burn = burning;
      // Keep the orbiter's main engines active while climbing, cruising, or
      // performing a full 104% RS-25 main engine burn.
      const proportion_t climb_demand =
        (flying
           ? std::max (0.0f, state.m_controls.lift.numerical_value_in (one))
           : 0.0f) *
        proportion[one];
      const proportion_t drive_demand =
        (flying ? std::max (0.0f, state.m_controls.go.numerical_value_in (one))
                : 0.0f) *
        proportion[one];
      const bool idle_on_pad = orbiter.grounded () && !burning &&
                               climb_demand < 0.05f * proportion[one] &&
                               drive_demand < 0.05f * proportion[one] &&
                               speed < 2.0f * u::m / u::s;
      const proportion_t target_throttle =
        (!flying || idle_on_pad)
          ? 0.0f * proportion[one]
          : std::clamp (
              burning ? 1.0f
                      : 0.14f * spool.numerical_value_in (one) +
                          0.44f * climb_demand.numerical_value_in (one) +
                          0.38f * drive_demand.numerical_value_in (one) +
                          0.16f * std::clamp (
                                    speed_value (speed) / 90.0f, 0.0f, 1.0f),
              0.0f,
              1.0f) *
              proportion[one];
      const blend_weight_t th_ease = smoothing_alpha (5.2f / u::s, dt);
      equip.throttle = (equip.throttle.numerical_value_in (one) +
                        (target_throttle.numerical_value_in (one) -
                         equip.throttle.numerical_value_in (one)) *
                          th_ease.numerical_value_in (one)) *
                       proportion[one];

      // Automatic tricycle landing gear: extended when parked or within 26 m
      // AGL, retracted cleanly flush inside the HRSI belly in flight.
      const proportion_t target_gear =
        ((!flying || orbiter.grounded () || alt < 26.0f * u::m) ? 1.0f : 0.0f) *
        proportion[one];
      const blend_weight_t gear_ease = smoothing_alpha (2.4f / u::s, dt);
      equip.gear_down = (equip.gear_down.numerical_value_in (one) +
                         (target_gear.numerical_value_in (one) -
                          equip.gear_down.numerical_value_in (one)) *
                           gear_ease.numerical_value_in (one)) *
                        proportion[one];

      // Clam-shell payload bay doors (toggled with R).
      const proportion_t target_bay =
        (equip.bay_doors_open ? 1.0f : 0.0f) * proportion[one];
      const blend_weight_t bay_ease = smoothing_alpha (1.6f / u::s, dt);
      equip.bay_doors = (equip.bay_doors.numerical_value_in (one) +
                         (target_bay.numerical_value_in (one) -
                          equip.bay_doors.numerical_value_in (one)) *
                           bay_ease.numerical_value_in (one)) *
                        proportion[one];

      // Split rudder speedbrake opens on braking ('S') or final descent.
      const bool braking =
        flying && (state.m_controls.go < -0.1f * control_signal[one] ||
                   (state.m_controls.lift < -0.1f * control_signal[one] &&
                    fwd_speed > 18.0f * u::m / u::s));
      const proportion_t target_brake =
        (braking ? 1.0f : 0.0f) * proportion[one];
      const blend_weight_t brake_ease = smoothing_alpha (4.5f / u::s, dt);
      equip.speedbrake = (equip.speedbrake.numerical_value_in (one) +
                          (target_brake.numerical_value_in (one) -
                           equip.speedbrake.numerical_value_in (one)) *
                            brake_ease.numerical_value_in (one)) *
                         proportion[one];

      // Elevon deflections and RCS vernier firing cues.
      const control_signal_t ctrl_turn =
        flying ? state.m_controls.turn : 0.0f * control_signal[one];
      const control_signal_t ctrl_lift =
        flying ? state.m_controls.lift : 0.0f * control_signal[one];
      const radians_t target_epitch =
        std::clamp (-0.28f * ctrl_lift.numerical_value_in (one) -
                      0.14f * (burning ? 1.0f : 0.0f),
                    -0.36f,
                    0.36f) *
        u::rad;
      const radians_t target_eroll =
        std::clamp (0.34f * ctrl_turn.numerical_value_in (one), -0.36f, 0.36f) *
        u::rad;
      const blend_weight_t surf_ease = smoothing_alpha (8.0f / u::s, dt);
      equip.elevon_pitch =
        (radians_value (equip.elevon_pitch) +
         (radians_value (target_epitch) - radians_value (equip.elevon_pitch)) *
           surf_ease.numerical_value_in (one)) *
        u::rad;
      equip.elevon_roll =
        (radians_value (equip.elevon_roll) +
         (radians_value (target_eroll) - radians_value (equip.elevon_roll)) *
           surf_ease.numerical_value_in (one)) *
        u::rad;
      equip.rcs_pitch = ctrl_lift;
      equip.rcs_yaw = ctrl_turn;
      equip.rcs_roll =
        (std::fabs (ctrl_turn.numerical_value_in (one)) > 0.12f &&
         speed < 45.0f * u::m / u::s)
          ? ctrl_turn
          : 0.0f * control_signal[one];

      // Subtle cockpit ignition vibration during full RS-25 main engine burn.
      if (burning && alt < 120.0f * u::m) {
        state.m_shake = std::max (state.m_shake, 0.11f * u::deg);
        state.m_shake_time = 0.0f * u::s;
      }

      // Billowing white launchpad water-deluge steam clouds near the pad, and
      // crisp high-altitude exhaust contrails when burning through the sky.
      equip.plume_timer = std::max (0.0f * u::s, equip.plume_timer - dt);
      const proportion_t th_now = equip.throttle;
      const bool on_pad_steam = flying && th_now > 0.25f * proportion[one] &&
                                alt < 38.0f * u::m &&
                                (burning || climb_speed > 2.5f * u::m / u::s ||
                                 climb_demand > 0.1f * proportion[one]);
      const bool sky_contrail =
        flying && (burning || (th_now > 0.50f * proportion[one] &&
                               speed > 48.0f * u::m / u::s));
      if ((on_pad_steam || sky_contrail) && equip.plume_timer <= 0.0f * u::s) {
        equip.plume_timer = (on_pad_steam ? 0.032f : 0.042f) * u::s;
        const direction_t fwd = orbiter.forward ();
        const direction_t left = orbiter.left ();
        const direction_t up = orbiter.up ();
        const radians_t phase = (seconds_value (total_time) * 11.7f) * u::rad;
        if (on_pad_steam) {
          const position_t pad_hit =
            orbiter.point (displacement (Vec3 (0.0f, 0.35f, -7.8f)));
          for (int k = 0; k < 2; ++k) {
            const radians_t a =
              phase + static_cast<float> (k) * 3.14159f * u::rad;
            const velocity_t spread = velocity (
              direction_value (left) * (libm::cos (a) * 14.5f) -
              direction_value (fwd) * (7.5f + 5.0f * libm::sin (a)) +
              Vec3 (0.0f, 2.2f + 1.8f * std::fabs (libm::sin (a)), 0.0f));
            equip.plume.push_back (ShuttlePlumePuff {
              .position = pad_hit,
              .velocity = spread,
              .age = 0.0f * u::s,
              .lifetime = 2.6f * u::s,
              .start_radius = 1.6f * u::m,
              .end_radius = 7.4f * u::m,
              .steam = true,
            });
          }
        } else {
          const position_t tail =
            orbiter.point (displacement (Vec3 (0.0f, 2.10f, -8.8f)));
          const velocity_t jitter =
            velocity (direction_value (left) * (libm::sin (phase) * 1.4f) +
                      direction_value (up) * (libm::cos (phase) * 1.1f));
          equip.plume.push_back (ShuttlePlumePuff {
            .position = tail,
            .velocity = velocity (velocity_value (vel) * 0.14f -
                                  direction_value (fwd) * 18.0f +
                                  velocity_value (jitter)),
            .age = 0.0f * u::s,
            .lifetime = (burning ? 3.4f : 2.1f) * u::s,
            .start_radius = (burning ? 1.15f : 0.72f) * u::m,
            .end_radius = (burning ? 5.6f : 3.2f) * u::m,
            .steam = false,
          });
        }
        if (equip.plume.size () > 96)
          equip.plume.erase (
            equip.plume.begin (),
            equip.plume.begin () +
              static_cast<std::ptrdiff_t> (equip.plume.size () - 96));
      }
      for (ShuttlePlumePuff& p : equip.plume) {
        p.age += dt;
        const damping_t drag = (p.steam ? 1.45f : 0.55f) / u::s;
        const proportion_t keep =
          std::max (0.0f, 1.0f - (drag * dt).numerical_value_in (one)) *
          proportion[one];
        p.velocity = velocity (
          velocity_value (p.velocity) * keep.numerical_value_in (one) +
          Vec3 (0.0f, (p.steam ? 1.6f : 0.35f) * seconds_value (dt), 0.0f));
        p.position =
          p.position + quantity_cast<isq::position_vector> (p.velocity * dt);
      }
      std::erase_if (equip.plume, [] (const ShuttlePlumePuff& p) {
        return p.age >= p.lifetime;
      });
    }

    void step_heli_bucket (GameSession& session,
                           seconds_t dt,
                           seconds_t total_time,
                           const WorldGround& ground,
                           EquipmentSystems& systems) {
      GameLogicState& state = session.logic ();
      mov::Helicopter& heli = session.helicopter ();
      const position_t hook = heli.point (sling_hook ());
      const bool bucket_out = state.m_heli_bucket && !state.m_sling.hooked;
      const HeliBucketStep bstep =
        systems.heli_bucket.step (dt,
                                  total_time,
                                  bucket_out,
                                  state.m_heli_bucket_dumping,
                                  hook,
                                  heli.velocity (),
                                  ground,
                                  systems.wildfire);
      state.m_heli_bucket_fill = bstep.fill;
      state.m_heli_bucket_scooping = bstep.scooping;
      state.m_heli_bucket_dumping = bstep.dumping;
      state.m_heli_bucket_pos = bstep.bucket_position;
      state.m_heli_bucket_pull = bstep.hook_pull;
      state.m_heli_bucket_hang = bstep.hang;
      if (bucket_out && length2 (force_value (bstep.hook_pull)) > 0.0f) {
        heli.push (hook, quantity_cast<isq::impulse> (bstep.hook_pull * dt));
      }
    }
  }

  void spawn_falling_tree (HarvesterEquip& equip,
                           const WorldGround& ground,
                           const position_t& root,
                           const direction_t& fall_dir,
                           meters_t length,
                           meters_t radius,
                           std::uint8_t species) {
    const plan_position_t rp = plan (root);
    const meters_t ry =
      terrain::surface_elevation_value (ground.elevation (rp)) * u::m;
    const position_t grounded_root = at_height (rp, ry);
    Vec3 flat (
      direction_value (fall_dir)[0], 0.0f, direction_value (fall_dir)[2]);
    const direction_t dir = length2 (flat) > 1e-4f
                              ? unit_direction (normalized (flat))
                              : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    const position_t tip_ground =
      grounded_root + quantity_cast<isq::position_vector> (along (dir, length));
    const meters_t tip_y =
      terrain::surface_elevation_value (ground.elevation (plan (tip_ground))) *
      u::m;
    const meters_t dy = tip_y - ry;
    const radians_t rest = std::clamp (
      (1.56f - std::atan2 (meters_value (dy), meters_value (length))) * u::rad,
      1.15f * u::rad,
      1.82f * u::rad);
    equip.stumps.push_back (CutStump {
      .root = grounded_root,
      .radius = radius,
      .species = species,
    });
    if (equip.stumps.size () > 128)
      equip.stumps.erase (equip.stumps.begin ());
    equip.fallen_trees.push_back (FallenTree {
      .root = grounded_root,
      .fall_dir = dir,
      .length = length,
      .radius = radius,
      .tilt = 0.04f * u::rad,
      .rest_tilt = rest,
      .tilt_rate = 0.18f * u::rad / u::s,
      .species = species,
      .landed = false,
      .picked_up = false,
    });
    if (equip.fallen_trees.size () > 16)
      equip.fallen_trees.erase (equip.fallen_trees.begin ());
  }

  void
  step_fallen_trees (GameSession& session, seconds_t dt, const WorldGround&) {
    HarvesterEquip& equip = session.logic ().m_equip.harvester;
    for (FallenTree& tree : equip.fallen_trees) {
      if (tree.picked_up || tree.landed)
        continue;
      const float accel = 1.05f + 2.35f * libm::sin (tree.tilt);
      tree.tilt_rate += (accel * seconds_value (dt)) * (u::rad / u::s);
      tree.tilt += tree.tilt_rate * dt;
      if (tree.tilt >= tree.rest_tilt) {
        tree.tilt = tree.rest_tilt;
        tree.tilt_rate = 0.0f * u::rad / u::s;
        tree.landed = true;
        // Dramatic impact cloud of forest dust & pine needles along the trunk!
        for (int k = 1; k <= 4; ++k) {
          const meters_t dist = tree.length * (0.22f * static_cast<float> (k));
          const position_t pt =
            tree.root +
            quantity_cast<isq::position_vector> (along (tree.fall_dir, dist)) +
            quantity_cast<isq::position_vector> (
              displacement (Vec3 (0.0f, 0.35f, 0.0f)));
          session.dust ().emit (pt,
                                velocity (Vec3 (0.0f, 2.4f, 0.0f)),
                                6,
                                k >= 3 ? DisplayColor (0.18f, 0.34f, 0.16f)
                                       : DisplayColor (0.52f, 0.44f, 0.34f));
        }
      }
    }
    std::erase_if (equip.fallen_trees,
                   [] (const FallenTree& t) { return t.picked_up; });
  }

  EquipmentStepResult step_vehicle_equipment (GameSession& session,
                                              const InputFrame& input,
                                              bool was_holding_hose,
                                              seconds_t dt,
                                              const WorldGround& ground,
                                              mov::TrunkField& trunk_field,
                                              EquipmentSystems& systems,
                                              std::string_view demo_mode) {
    EquipmentStepResult result;
    const seconds_t total_time = seconds (
      static_cast<float> (seconds_into_play (session.logic ().m_total_time)));
    const WaterSource water_source = step_firefighting_gear (session,
                                                             input,
                                                             was_holding_hose,
                                                             dt,
                                                             total_time,
                                                             ground,
                                                             systems,
                                                             demo_mode);
    systems.wildfire.advance_day (session.logic ().m_day_hours,
                                  ground,
                                  trunk_field,
                                  session.subject_position ());
    systems.wildfire.step (dt, total_time, ground, trunk_field);
    systems.water_cannon.step (
      dt, total_time, water_source, ground, systems.wildfire);
    step_fallen_trees (session, dt, ground);
    step_harvester (session,
                    input,
                    dt,
                    total_time,
                    ground,
                    trunk_field,
                    demo_mode,
                    result.felled_trees);
    step_rally_car (session, input, dt, demo_mode);
    step_garbage_truck (session, input, dt);
    step_timber_truck (session, input, dt, total_time);
    step_x_wing (session, input, dt);
    step_plane (session, input, dt);
    step_monster_truck (session, input, dt);
    step_ice_cream_truck (session, input, dt, total_time);
    step_ufo (session, input, dt);
    step_nasa_shuttle (session, input, dt, total_time);
    step_heli_bucket (session, dt, total_time, ground, systems);
    result.wildfire_extinguished = systems.wildfire.take_extinguished_notice ();
    result.new_wildfires = systems.wildfire.take_new_outbreaks_notice ();
    return result;
  }
}
