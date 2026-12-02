// The game shell's construction, its input, and the simulation step: what
// each tick asks of the world, the session, and the scripts and captures
// driving them. The class is in game.hh; the rest of its members live in the
// game_*.cc files beside this one.

#include <moppe/environment.hh>
#include <moppe/game/game.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/profile.hh>

#include <chrono>
#include <random>

namespace moppe {
  namespace game {
    MoppeGame::MoppeGame (const LaunchOptions& options,
                          terrain::WorldRecipe recipe)
        : m_params (bind_world_params (options.world, recipe)),
          m_recipe (std::move (recipe)),
          m_loading (this->recipe (), options.world_cache),
          m_graphics (options.graphics), m_sky (m_graphics.sun_height),
          m_spawn_position (this->world ().spawn_position ()), m_renderer (0),
          m_capture (options.screenshot_path),
          m_record_key (options.record_key), m_ready (false) {
      m_pending_multiplayer = options.multiplayer;
    }

    MoppeGame::~MoppeGame () {
      if (m_generated_world) {
        mov::attach_ice (m_generated_world->surface (), {});
        mov::attach_roads (m_generated_world->surface (), nullptr);
      }
    }

    void MoppeGame::setup (render::Renderer& r, int, int) {
      MOPPE_PROFILE_ZONE ("MoppeGame::setup");
      m_renderer = &r;
      std::cerr << "moppe: simulation: fixed-step=120 Hz, catch-up-limit="
                << MAX_SIMULATION_CATCH_UP_STEPS << " steps" << std::endl;

      // Fast, main-thread resource setup; the heavy world build
      // runs behind the loading screen.
      {
        MOPPE_PROFILE_ZONE ("startup.load_hud");
        m_heads_up.hud.load (r);
      }
      {
        MOPPE_PROFILE_ZONE ("startup.load_blob_shadow");
        m_blob.load (r);
      }

      {
        MOPPE_PROFILE_ZONE ("startup.dispatch_world_generation");
        m_loading.start (world (), recipe ());
      }
    }

    void MoppeGame::sync_pointer_capture () const {
      platform::set_pointer_captured (!m_pointer_free &&
                                      !m_heads_up.map.open () &&
                                      !m_customizer.open ());
    }

    void MoppeGame::open_customizer (bool startup, CustomizerScreen::Tab tab) {
      if (!m_ready)
        return;
      m_heads_up.cheat_open = false;
      m_heads_up.multiplayer_open = false;
      m_heads_up.map.show (MapSheet::View::Closed);
      m_way_back.stop ();
      m_opening.stop ();
      m_live_input.clear ();
      const direction_t sun = sun_direction_for (m_sky.sky ().sun_height);
      m_customizer.begin (
        session (), world_ground (), sun, m_customization, startup, tab);
      m_company.outfit = m_customization.avatar.nearest_outfit ();
      sync_pointer_capture ();
      m_teleport_cut = true;
    }

    void MoppeGame::apply_customizer_action (
      const CustomizerScreen::Action& action) {
      if (action.avatar_changed)
        m_company.outfit = m_customization.avatar.nearest_outfit ();
      if (action.vehicle_changed)
        m_customizer.stage_vehicle (
          session (), world_ground (), m_customization.vehicle.starting_vehicle);
      if (action.finished) {
        m_customizer.finish (session (), world_ground (), m_customization);
        sync_pointer_capture ();
        m_live_input.clear ();
        m_teleport_cut = true;
      }
    }

    void MoppeGame::pointer_move (points_t x,
                                  points_t y,
                                  points_t dx,
                                  points_t dy) {
      m_heads_up.map_pointer = std::pair { x, y };
      if (m_ready && m_customizer.open ()) {
        const platform::Insets safe_insets = platform::safe_insets ();
        m_customizer.handle_pointer_move (
          x - safe_insets.left, y - safe_insets.top, dx, dy);
        return;
      }
      if (m_ready && !m_pointer_free && !m_heads_up.map.open ())
        m_live_input.look (dx, dy);
    }

    void MoppeGame::pointer_button (platform::PointerButton button,
                                    bool down,
                                    points_t x,
                                    points_t y) {
      m_heads_up.map_pointer = std::pair { x, y };
      if (m_ready && m_customizer.open () && m_renderer) {
        const platform::Insets safe_insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt -
          (safe_insets.left + safe_insets.right);
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt -
          (safe_insets.top + safe_insets.bottom);
        const CustomizerScreen::Action action =
          m_customizer.handle_pointer_button (button,
                                              down,
                                              x - safe_insets.left,
                                              y - safe_insets.top,
                                              width,
                                              height,
                                              m_customization);
        apply_customizer_action (action);
        return;
      }
      if (!down || button != platform::PointerButton::Secondary || !m_ready ||
          logic ().m_game_over || m_opening.active () || !m_renderer ||
          !m_heads_up.map.open ())
        return;
      const platform::Insets safe_insets = platform::safe_insets ();
      const points_t width =
        static_cast<float> (m_renderer->width_pts ()) * u::pt -
        (safe_insets.left + safe_insets.right);
      const points_t height =
        static_cast<float> (m_renderer->height_pts ()) * u::pt -
        (safe_insets.top + safe_insets.bottom);
      const points_t hx = x - safe_insets.left;
      const points_t hy = y - safe_insets.top;
      const std::optional<plan_position_t> target = m_heads_up.map.pick (
        hx, hy, width, height, session ().subject_position ());
      if (!target)
        return;
      m_way_back.stop ();
      teleport_to (session (), world_ground (), *target);
      if (logic ().m_heli_bucket) {
        const mov::Helicopter& heli = session ().helicopter ();
        m_heli_bucket.place (heli.point (sling_hook ()),
                             heli.velocity (),
                             logic ().m_heli_bucket_fill,
                             false);
        logic ().m_heli_bucket_dumping = false;
        logic ().m_heli_bucket_pos = m_heli_bucket.position_of_bucket ();
      }
      m_heads_up.map.show (MapSheet::View::Closed);
      sync_pointer_capture ();
      m_live_input.clear ();
      session ().clear_controls ();
      session ().settle_camera (surface ());
      m_teleport_cut = true;
      std::cerr << "moppe: map: teleported to "
                << meters_value (x_of (*target)) << ", "
                << meters_value (z_of (*target)) << '\n';
    }

    void MoppeGame::tick (seconds_t interval) {
      if (!m_ready) {
        m_simulation_clock.reset ();
        return;
      }
      keep_company (interval);

      // A video advances exactly one 60 Hz frame of world time per rendered
      // frame, so recorded motion is even however slowly the frames are
      // written.
      if (m_capture.video_planned ()) {
        m_simulation_clock.reset ();
        // The time a video lets pass before it begins is not looked at,
        // so it goes by many steps to a drawn frame, until two seconds
        // before the first frame taken, which gives the picture's
        // history time to settle.
        // A remote control's taps are timed by drawn frames, so a
        // driven video keeps to one step each.
        const int steps = m_capture.video_steps (
          moppe::environment ("MOPPE_CONTROL_FILE") != nullptr);
        for (int step = 0; step < steps; ++step)
          tick_simulation (seconds (1.0f / 60.0f));
        m_capture.skip_video_frames (steps - 1);
        return;
      }

      const int steps = m_simulation_clock.consume (interval);
      MOPPE_PROFILE_PLOT ("simulation.steps", steps);
      for (int step = 0; step < steps; ++step)
        tick_simulation (value_cast<float> (FIXED_SIMULATION_STEP));

      // The HUD reports rendered-frame cadence, not the internal 120 Hz
      // integration frequency.
      if (m_ready)
        logic ().m_frame_time = interval;
    }

    void MoppeGame::tick_simulation (seconds_t dt) {
      MOPPE_PROFILE_ZONE ("MoppeGame::tick_simulation");
      if (!m_ready)
        return;
      logic ().m_frame_time = dt;
      if (logic ().m_game_over)
        return;

      InputFrame input = m_live_input.take_frame (dt);

      // The companion's pose clock counts only time the world was stepped
      // by, at the step it was stepped by.
      m_company.stepped += dt;
      logic ().m_total_time += dt;
      const seconds_t total_time = seconds (
        static_cast<float> (seconds_into_play (logic ().m_total_time)));
      m_sky.update (logic (), total_time);

      const OpeningDirector::Step opening =
        m_opening.step (input, dt, session (), surface (), m_sky);
      if (opening.left)
        leave_cinematic ();
      if (opening.played) {
        update_frame_flare ();
        return;
      }

      if (m_customizer.open ()) {
        m_customizer.tick (dt);
        update_frame_flare ();
        return;
      }

      m_trunk_field.focus (session ().subject_position ());
      static const char* walk_script = moppe::environment ("MOPPE_WALK");
      // A walk script drives (the bump script drives the jeep too, and
      // boat-fish the boat), or else the demo autopilot (demo_pilot.hh).
      if (walk_script && (logic ().m_doing == Doing::on_foot () ||
                          std::string_view (walk_script) == "bump" ||
                          std::string_view (walk_script) == "boat-fish"))
        input = m_walk.step (script_stage (), walk_script, dt);
      else if (DemoPilot::active ())
        input = m_demo.steer (
          input, session (), m_parking, world_ground (), total_time, dt);
      // While the way back flies, play's controls rest, and over its top
      // the player is set down at the rescue spot.
      if (m_way_back.active ()) {
        input = InputFrame {};
        if (m_way_back.tick (dt)) {
          set_down (session (), m_way_back.place ());
          session ().settle_camera (surface ());
        }
        if (!m_way_back.active () && m_company.peers.empty () &&
            m_way_back.place ().stop)
          wait_for_bus (logic (), m_places.bus, *m_way_back.place ().stop);
      }
      m_company.ride_along (session (), input);
      m_company.keep_time (session ());
      // The ground shows what the basket holds, a restored one too.
      m_mushrooms.follow (logic ().m_basket);
      const AnimalGround animals = m_places.animal_ground (world_ground ());
      const Surroundings around = surroundings (&animals);
      // Ours bump into the other player's machines and into the buses.
      std::vector<MachineBody> strangers = m_company.strangers;
      for (const BusPose& bus : m_places.bus.where (bus_time (logic ())))
        strangers.push_back (bus_body (
          bus, session ().subject_position (), m_places.layout.period));
      const bool was_holding_hose = logic ().m_fire_hose;
      if (was_holding_hose && logic ().m_doing == Doing::on_foot ())
        session ().walker ().tether (
          session ().fire_hose_reel (), 0.0f * u::m, FireHose::max_length);
      const GameSessionAdvanceResult advance =
        advance_game_session (world (),
                              surface (),
                              session (),
                              input,
                              dt,
                              &m_trunk_field,
                              ground_cover (session ().subject_position ()),
                              generated_world ().water_view (),
                              strangers,
                              &around);
      if (advance.say_ouchies)
        platform::say ("Ouchies. That hurts.");

      // Fire truck roof monitor OR handheld fire hose (on foot or bouncing on
      // the pogo stick), plus wildfire spread & extinguishment.
      {
        if (!was_holding_hose && logic ().m_fire_hose)
          m_hose_spray_armed = false;
        if (!input.use_held)
          m_hose_spray_armed = true;

        const bool in_truck =
          logic ().m_doing == Doing::driving (Machine::fire_truck);
        const bool on_foot = logic ().m_doing == Doing::on_foot ();
        const bool on_pogo = logic ().m_doing == Doing::pogoing ();
        const char* demo_env = moppe::environment ("MOPPE_DEMO");
        const bool truck_demo =
          demo_env && std::string_view (demo_env) == "fire_truck";
        const bool hose_demo =
          demo_env && (std::string_view (demo_env) == "fire_hose" ||
                       std::string_view (demo_env) == "pogo_hose");

        if (logic ().m_fire_hose &&
            ((on_foot && session ().walker ().swimming ()) ||
             (!on_foot && !on_pogo)))
          drop_fire_hose (session ());

        const WorldGround wg = world_ground ();
        const CarPose truck_pose = poses (session ().fleet ()).fire_truck;
        const position_t reel_pos = fire_truck_hose_reel_position (truck_pose);
        WaterSource water_source;

        if (logic ().m_fire_hose) {
          const position_t subject = session ().subject_position ();
          const displacement_t from_reel =
            quantity_cast<isq::displacement> (subject - reel_pos);
          const meters_t hose_dist = from_reel.magnitude ();
          if (hose_dist > FireHose::break_length) {
            drop_fire_hose (session ());
            m_fire_hose.clear ();
          } else {
            // Gently pull taut if stretching past max hose reach while
            // airborne on the pogo stick.
            if (hose_dist > FireHose::max_length && on_pogo) {
              const direction_t back = -direction_of (from_reel);
              const meters_t over = hose_dist - FireHose::max_length;
              session ().pogo ().add_velocity (
                velocity (direction_value (back) *
                          (std::min (18.0f, 3.2f * meters_value (over)) *
                           seconds_value (dt))));
            }
            const direction_t flat_heading = session ().subject_heading ();
            const radians_t aim_pitch = std::clamp (
              (0.16f -
               0.82f * logic ().m_look_pitch.numerical_value_in (u::rad)) *
                u::rad,
              -0.45f * u::rad,
              0.92f * u::rad);
            Vec3 aim_vec =
              direction_value (flat_heading) * libm::cos (aim_pitch) +
              Vec3 (0.0f, libm::sin (aim_pitch), 0.0f);
            if (hose_demo && !m_wildfire.trees ().empty ()) {
              const BurningTree* picked = &m_wildfire.trees ().front ();
              for (const BurningTree& bt : m_wildfire.trees ()) {
                const displacement_t d =
                  quantity_cast<isq::displacement> (bt.root - subject);
                if (d.magnitude () >= 10.0f * u::m) {
                  picked = &bt;
                  break;
                }
              }
              const position_t target = position (
                position_value (picked->root) + Vec3 (0.0f, 3.2f, 0.0f));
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
              const Vec3 raw_to =
                displacement_value (to_fire) +
                Vec3 (0.0f, meters_value (drop) - 1.15f, 0.0f);
              if (length2 (raw_to) > 1e-4f)
                aim_vec = normalized (raw_to);
            }
            const direction_t aim = unit_direction (
              length2 (aim_vec) > 1e-5f ? normalized (aim_vec)
                                        : direction_value (flat_heading));
            logic ().m_fire_hose_aim = aim;
            logic ().m_fire_hose_spraying =
              (m_hose_spray_armed && input.use_held) || hose_demo;

            position_t grip {};
            velocity_t carrier_vel {};
            if (on_pogo) {
              PogoPose pp =
                pogo_pose (session ().pogo (), logic ().m_look_pitch);
              pp.hose = HosePose { .aim = aim,
                                   .spraying = logic ().m_fire_hose_spraying };
              grip = pogo_hose_grip (pp, total_time);
              carrier_vel = session ().pogo ().velocity ();
            } else {
              WalkerPose wp =
                walker_pose (session ().walker (), logic ().m_look_pitch);
              wp.hose = HosePose { .aim = aim,
                                   .spraying = logic ().m_fire_hose_spraying };
              grip = walker_hose_grip (wp, total_time);
              carrier_vel = session ().walker ().velocity ();
            }
            const position_t tail = fire_nozzle_tail (grip, aim);
            m_fire_hose.step (
              dt, reel_pos, tail, aim, logic ().m_fire_hose_spraying, wg);

            // Playful pressurized water-jet recoil while airborne on pogo!
            if (on_pogo && logic ().m_fire_hose_spraying &&
                !session ().pogo ().grounded ()) {
              session ().pogo ().add_velocity (velocity (
                -direction_value (aim) * (2.6f * seconds_value (dt))));
            }

            water_source.spraying = logic ().m_fire_hose_spraying;
            water_source.nozzle = fire_nozzle_tip (grip, aim);
            water_source.carrier_velocity = carrier_vel;
            water_source.muzzle_speed = WaterCannon::hose_muzzle_speed;
            water_source.stream_scale = 0.72f * scale_factor[one];
          }
          m_fire_truck_equip.spraying = false;
        } else {
          m_fire_hose.clear ();
          logic ().m_fire_hose_spraying = false;
          if (in_truck) {
            if (input.hang_hammock)
              m_fire_truck_equip.lights_on = !m_fire_truck_equip.lights_on;
            m_fire_truck_equip.spraying = input.use_held || truck_demo;
            if (m_fire_truck_equip.spraying)
              logic ().m_look_idle = 0.0f * u::s;
            // Aim the roof cannon with the camera look (looking slightly up by
            // default gives a natural 25-40 m parabolic fire-fighting arc).
            radians_t target_yaw = logic ().m_look_yaw;
            inclination_t target_pitch =
              (0.14f -
               0.65f * logic ().m_look_pitch.numerical_value_in (u::rad)) *
              inclination[u::rad];
            if (truck_demo) {
              target_yaw = 0.0f * u::rad;
              target_pitch = 0.16f * inclination[u::rad];
              if (!m_wildfire.trees ().empty ()) {
                const mov::Car& truck = session ().fire_truck ();
                const displacement_t to = quantity_cast<isq::displacement> (
                  m_wildfire.trees ().front ().root - truck.position ());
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
                  (static_cast<float> (displacement_value (to)[1]) + 2.8f -
                   2.95f) *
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
            WaterCannon::aim (m_fire_truck_equip, target_yaw, target_pitch, dt);
          } else {
            m_fire_truck_equip.spraying = false;
          }
          water_source.spraying = m_fire_truck_equip.spraying;
          if (water_source.spraying)
            water_source.nozzle =
              fire_truck_nozzle_pose (truck_pose, m_fire_truck_equip);
          water_source.carrier_velocity = session ().fire_truck ().velocity ();
          water_source.muzzle_speed = WaterCannon::muzzle_speed;
          water_source.stream_scale = 1.0f * scale_factor[one];
        }

        m_wildfire.step (dt, total_time, wg, m_trunk_field);
        m_water_cannon.step (dt, total_time, water_source, wg, m_wildfire);
        {
          const bool in_harvester =
            logic ().m_doing == Doing::driving (Machine::harvester);
          const bool harvester_demo =
            demo_env && std::string_view (demo_env) == "harvester";
          const blend_weight_t ease = smoothing_alpha (4.8f / u::s, dt);
          const float alpha = ease.numerical_value_in (one);
          const mov::Car& harvester = session ().harvester ();
          const CarPose hpose = poses (session ().fleet ()).harvester;

          // Helper to drop a tree stem onto the terrain under a world point.
          const auto drop_log_at = [&] (const position_t& where,
                                        const direction_t& axis,
                                        const CarriedTree& tree) {
            const plan_position_t spot = plan (where);
            const meters_t gy =
              terrain::surface_elevation_value (wg.elevation (spot)) * u::m;
            const meters_t rad =
              std::clamp (tree.radius, 0.14f * u::m, 0.26f * u::m);
            const Vec3 flat (direction_value (axis)[0],
                             0.0f,
                             direction_value (axis)[2]);
            const direction_t flat_axis =
              length2 (flat) > 1e-4f
                ? unit_direction (normalized (flat))
                : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
            m_harvester_equip.ground_logs.push_back (GroundLog {
              .centre = at_height (spot, gy + rad),
              .axis = flat_axis,
              .length = std::clamp (tree.length, 3.6f * u::m, 5.4f * u::m),
              .radius = rad,
              .species = tree.species,
            });
            if (m_harvester_equip.ground_logs.size () > 64)
              m_harvester_equip.ground_logs.erase (
                m_harvester_equip.ground_logs.begin ());
          };

          if (in_harvester) {
            if (input.hang_hammock)
              m_harvester_equip.lights_on = !m_harvester_equip.lights_on;

            // Search for the nearest standing harvestable tree in the crane's
            // forward work envelope.
            const position_t reach_origin =
              harvester.point (displacement (Vec3 (0.0f, 0.0f, 2.8f)));
            const std::vector<mov::Trunk> nearby =
              m_trunk_field.gather (reach_origin, 8.5f * u::m);
            std::optional<mov::Trunk> best_tree;
            meters_t best_dist = 8.5f * u::m;
            radians_t best_yaw = 0.0f * u::rad;
            const position_t crane_origin =
              harvester.point (displacement (Vec3 (0.0f, 0.94f, 1.62f)));
            const direction_t fwd = harvester.forward ();
            const direction_t left = harvester.left ();
            for (const mov::Trunk& tr : nearby) {
              if (tr.tree_index == mov::Trunk::no_tree ||
                  tr.height < 1.5f * u::m)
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
            m_harvester_equip.tree_in_reach =
              best_tree.has_value () && !m_harvester_equip.held_tree;

            // G drops the held tree or unloads one cut log from the rear bunk.
            if (input.light_fire) {
              if (m_harvester_equip.held_tree) {
                const position_t drop_pt =
                  harvester_head_position (hpose, m_harvester_equip);
                drop_log_at (drop_pt, harvester.left (),
                             *m_harvester_equip.held_tree);
                m_harvester_equip.held_tree.reset ();
              } else if (!m_harvester_equip.bunk_logs.empty ()) {
                const position_t behind =
                  harvester.point (displacement (Vec3 (1.8f, 0.0f, -1.6f)));
                drop_log_at (behind, harvester.forward (),
                             m_harvester_equip.bunk_logs.back ());
                m_harvester_equip.bunk_logs.pop_back ();
              }
            }

            // Fresh E press while carrying a tree loads it onto the rear log
            // bunk (or drops it on the ground when the bunk is full).
            if (input.use && m_harvester_equip.held_tree) {
              if (m_harvester_equip.bunk_logs.size () <
                  HarvesterEquip::max_bunk_logs) {
                m_harvester_equip.bunk_logs.push_back (
                  *m_harvester_equip.held_tree);
                session ().dust ().emit (
                  harvester.point (displacement (Vec3 (0.0f, 1.85f, -1.48f))),
                  velocity (Vec3 (0.0f, 1.8f, 0.0f)),
                  6,
                  DisplayColor (0.86f, 0.68f, 0.36f));
              } else {
                const position_t drop_pt =
                  harvester_head_position (hpose, m_harvester_equip);
                drop_log_at (drop_pt, harvester.left (),
                             *m_harvester_equip.held_tree);
              }
              m_harvester_equip.held_tree.reset ();
              m_harvester_equip.cutting = false;
              m_harvester_equip.cut_progress = 0.0f * proportion[one];
            } else if (!m_harvester_equip.held_tree &&
                       (input.use_held || harvester_demo)) {
              m_harvester_equip.cutting = true;
              logic ().m_look_idle = 0.0f * u::s;
              if (best_tree && !harvester_demo) {
                m_harvester_equip.target_tree = best_tree->tree_index;
                m_harvester_equip.cut_progress = std::min (
                  1.0f * proportion[one],
                  m_harvester_equip.cut_progress +
                    (dt / (0.75f * u::s)).numerical_value_in (one) *
                      proportion[one]);
                const position_t saw_spot = position (
                  position_value (best_tree->root) + Vec3 (0.0f, 0.65f, 0.0f));
                session ().dust ().emit (
                  saw_spot,
                  velocity (Vec3 (0.0f, 2.2f, 0.0f)),
                  4,
                  DisplayColor (0.90f, 0.74f, 0.40f));
                if (m_harvester_equip.cut_progress >= 1.0f * proportion[one]) {
                  const std::uint32_t tid = best_tree->tree_index;
                  m_trunk_field.remove_tree (tid);
                  if (m_renderer)
                    m_renderer->remove_forest_tree (tid);
                  m_harvester_equip.stumps.push_back (CutStump {
                    .root = best_tree->root,
                    .radius = best_tree->radius,
                    .species = best_tree->species,
                  });
                  if (m_harvester_equip.stumps.size () > 128)
                    m_harvester_equip.stumps.erase (
                      m_harvester_equip.stumps.begin ());
                  m_harvester_equip.held_tree = CarriedTree {
                    .length =
                      std::clamp (best_tree->height * 0.32f,
                                  4.0f * u::m,
                                  6.0f * u::m),
                    .radius =
                      std::clamp (best_tree->radius, 0.16f * u::m, 0.28f * u::m),
                    .species = best_tree->species,
                  };
                  session ().dust ().emit (
                    saw_spot,
                    velocity (Vec3 (0.0f, 3.2f, 0.0f)),
                    12,
                    DisplayColor (0.92f, 0.76f, 0.42f));
                  m_harvester_equip.cut_progress = 0.0f * proportion[one];
                  m_harvester_equip.target_tree.reset ();
                  m_harvester_equip.cutting = false;
                }
              } else {
                m_harvester_equip.target_tree.reset ();
                m_harvester_equip.cut_progress = 0.0f * proportion[one];
                const position_t saw_tip =
                  harvester_head_position (hpose, m_harvester_equip);
                session ().dust ().emit (
                  saw_tip,
                  velocity (velocity_value (harvester.velocity ()) * 0.25f +
                            Vec3 (0.0f, 1.4f, 0.0f)),
                  2,
                  DisplayColor (0.86f, 0.68f, 0.36f));
              }
            } else {
              m_harvester_equip.cutting = false;
              m_harvester_equip.target_tree.reset ();
              m_harvester_equip.cut_progress = 0.0f * proportion[one];
            }

            const radians_t target_yaw =
              harvester_demo
                ? 0.22f * u::rad
                : (m_harvester_equip.cutting && best_tree)
                    ? best_yaw
                    : std::clamp (
                        logic ().m_look_yaw, -1.10f * u::rad, 1.10f * u::rad);
            const radians_t target_boom =
              m_harvester_equip.cutting     ? -0.20f * u::rad
              : m_harvester_equip.held_tree ? 0.18f * u::rad
                                            : 0.08f * u::rad;
            const radians_t target_stick =
              m_harvester_equip.cutting     ? -0.24f * u::rad
              : m_harvester_equip.held_tree ? 0.10f * u::rad
                                            : 0.05f * u::rad;
            m_harvester_equip.crane_yaw +=
              (target_yaw - m_harvester_equip.crane_yaw) * alpha;
            m_harvester_equip.boom_pitch +=
              (target_boom - m_harvester_equip.boom_pitch) * alpha;
            m_harvester_equip.stick_pitch +=
              (target_stick - m_harvester_equip.stick_pitch) * alpha;
            if (m_harvester_equip.cutting) {
              const radians_t wobble =
                0.08f * std::sin (seconds_value (total_time) * 18.0f) * u::rad;
              m_harvester_equip.head_spin = wobble;
            } else {
              m_harvester_equip.head_spin *= (1.0f - alpha);
            }
          } else {
            m_harvester_equip.cutting = false;
            m_harvester_equip.tree_in_reach = false;
            m_harvester_equip.cut_progress = 0.0f * proportion[one];
            m_harvester_equip.target_tree.reset ();
            m_harvester_equip.boom_pitch +=
              ((m_harvester_equip.held_tree ? 0.16f : 0.06f) * u::rad -
               m_harvester_equip.boom_pitch) *
              alpha;
            m_harvester_equip.stick_pitch +=
              (0.04f * u::rad - m_harvester_equip.stick_pitch) * alpha;
            m_harvester_equip.head_spin *= (1.0f - alpha);
          }
        }
        {
          const bool in_rally =
            logic ().m_doing == Doing::driving (Machine::rally_car);
          const bool rally_demo =
            demo_env && std::string_view (demo_env) == "rally_car";
          if (in_rally) {
            if (input.hang_hammock)
              m_rally_car_equip.lights_on = !m_rally_car_equip.lights_on;
            m_rally_car_equip.turbo = input.use_held || rally_demo;
            if (m_rally_car_equip.turbo) {
              mov::Car& car = session ().rally_car ();
              const speed_t spd =
                length (velocity_value (car.velocity ())) * (u::m / u::s);
              if (car.grounded () && spd < 52.0f * (u::m / u::s)) {
                const force_t thrust =
                  force (direction_value (car.forward ()) * 14500.0f);
                car.push (car.position (),
                          quantity_cast<isq::impulse> (thrust * dt));
              }
              if (car.grounded ())
                session ().dust ().emit (
                  car.point (displacement (Vec3 (0.0f, -0.22f, -1.65f))),
                  velocity (velocity_value (car.velocity ()) * 0.15f -
                            direction_value (car.forward ()) * 3.5f),
                  2,
                  DisplayColor (0.64f, 0.56f, 0.44f));
            }
          } else {
            m_rally_car_equip.turbo = false;
          }
        }
        {
          mov::Helicopter& heli = session ().helicopter ();
          const position_t hook = heli.point (sling_hook ());
          const bool bucket_out =
            logic ().m_heli_bucket && !logic ().m_sling.hooked;
          const HeliBucketStep bstep =
            m_heli_bucket.step (dt,
                                total_time,
                                bucket_out,
                                logic ().m_heli_bucket_dumping,
                                hook,
                                heli.velocity (),
                                wg,
                                m_wildfire);
          logic ().m_heli_bucket_fill = bstep.fill;
          logic ().m_heli_bucket_scooping = bstep.scooping;
          logic ().m_heli_bucket_dumping = bstep.dumping;
          logic ().m_heli_bucket_pos = bstep.bucket_position;
          logic ().m_heli_bucket_pull = bstep.hook_pull;
          logic ().m_heli_bucket_hang = bstep.hang;
          if (bucket_out && length2 (force_value (bstep.hook_pull)) > 0.0f) {
            heli.push (hook,
                       quantity_cast<isq::impulse> (bstep.hook_pull * dt));
          }
        }
        m_fire_notice_age += dt;
        if (m_wildfire.take_extinguished_notice ()) {
          m_fire_notice_age = 0.0f * u::s;
          std::cerr << "moppe: wildfire: forest fire extinguished!\n";
        }
      }

      m_capture_camera.override_camera (session (), world_ground (), dt);
      // Whichever camera is in use keeps to the subject's side of the
      // water, under it with a diver and over it otherwise.
      const position_t eye = session ().camera ().position ();
      const meters_t water =
        water_surface_at (world (),
                          surface (),
                          generated_world ().water_view (),
                          eye,
                          seconds_into_play (logic ().m_total_time));
      if (water > terrain::surface_elevation_value (
                    world_ground ().elevation (plan (eye))) *
                    u::m)
        session ().camera ().hold_off_water (
          water,
          logic ().m_doing == Doing::on_foot () &&
            session ().walker ().submerged ());

      update_frame_flare ();
    }

    std::optional<platform::host_time_t> MoppeGame::script_seconds () const {
      return m_capture.script_seconds (m_ready && !m_opening.active ());
    }

    void MoppeGame::controls (const platform::ControlState& state) {
      if (!m_ready || logic ().m_game_over)
        return;
      m_live_input.controls (state);
    }

    void MoppeGame::key (platform::Key k, bool down) {
      using platform::Key;

      if (!m_ready) {
        if (k == Key::Space && down)
          m_skip_cinematic_requested = true;
        else if (k == Key::Escape && down)
          platform::request_quit ();
        return;
      }

      // In great pain, only R (ride again) and ESC work.
      if (logic ().m_game_over) {
        if ((k == Key::R || k == Key::Restart) && down)
          revive ();
        else if (k == Key::Escape && down)
          platform::request_quit ();
        return;
      }

      // While typing an address or room in the multiplayer menu, swallow
      // regular hotkeys so characters never toggle diagnostics or capture.
      if (m_heads_up.multiplayer_open && m_heads_up.multiplayer_editing) {
        if (!down) {
          m_live_input.key (k, down);
          return;
        }
        if (k == Key::Escape) {
          m_heads_up.multiplayer_editing = false;
          platform::set_text_input (false);
        } else if (k == Key::Backspace) {
          if (!m_heads_up.multiplayer_input.empty ())
            m_heads_up.multiplayer_input.pop_back ();
        } else if (k == Key::Enter) {
          m_heads_up.multiplayer_editing = false;
          platform::set_text_input (false);
          std::string target = m_heads_up.multiplayer_input;
          while (!target.empty () &&
                 (target.front () == ' ' || target.front () == '\t'))
            target.erase (target.begin ());
          while (!target.empty () &&
                 (target.back () == ' ' || target.back () == '\t'))
            target.pop_back ();
          m_heads_up.multiplayer_input = target;
          if (!target.empty ())
            connect_multiplayer (target);
        }
        return;
      }

      if (k == Key::Q && down && logic ().m_doing == Doing::on_foot () &&
          !logic ().m_camp.resting) {
        start_scan (duration_t {});
        return;
      }

      if (k == Key::H && down) {
        m_heads_up.hud.set_diagnostics (!m_heads_up.hud.diagnostics ());
        return;
      }

      if (k == Key::Screenshot && down) {
        m_capture.request_snapshot ();
        return;
      }

      // V starts a video of what is on screen, and V again ends it, when
      // enabled at launch (--record-key or MOPPE_RECORD_KEY=1).
      if (k == Key::Record && down) {
        if (m_record_key)
          m_capture.toggle_clip ();
        return;
      }
      // Esc in play asks whether to quit: Esc again quits, and any
      // other key goes back to the game (its releases still count, so
      // nothing stays held).
      if (m_heads_up.quit_asked && down) {
        m_heads_up.quit_asked = false;
        if (k == Key::Escape) {
          m_capture.finish_video ();
          platform::request_quit ();
        }
        return;
      }

      if (m_opening.active ()) {
        if (k == Key::Escape && down) {
          m_capture.finish_video ();
          platform::request_quit ();
        } else
          m_live_input.cinematic_key (k, down);
        return;
      }

      if (m_customizer.open ()) {
        const CustomizerScreen::Action action =
          m_customizer.handle_key (k, down, m_customization);
        apply_customizer_action (action);
        return;
      }

      // Y opens the Avatar & Vehicle Customizer anytime during play.
      if (k == Key::Y && down && !m_heads_up.multiplayer_open &&
          !m_heads_up.cheat_open) {
        open_customizer (false);
        return;
      }

      // J opens the multiplayer menu: connect on LAN, open/join a relay
      // room, or disconnect.
      if (k == Key::J && down) {
        if (m_heads_up.multiplayer_open) {
          close_multiplayer_menu ();
        } else {
          m_heads_up.cheat_open = false;
          m_heads_up.map.show (MapSheet::View::Closed);
          sync_pointer_capture ();
          m_heads_up.multiplayer_open = true;
          if (m_heads_up.multiplayer_input.empty () &&
              !m_company.target_address.empty ())
            m_heads_up.multiplayer_input = m_company.target_address;
          m_live_input.clear ();
        }
        return;
      }
      if (m_heads_up.multiplayer_open) {
        if (!down) {
          m_live_input.key (k, down);
          return;
        }
        const int choice = m_heads_up.multiplayer_choice;
        if (k == Key::W || k == Key::Up) {
          m_heads_up.multiplayer_choice = (choice + 3) % 4;
        } else if (k == Key::S || k == Key::Down) {
          m_heads_up.multiplayer_choice = (choice + 1) % 4;
        } else if (k == Key::Escape) {
          close_multiplayer_menu ();
        } else if (k == Key::Space || k == Key::Enter || k == Key::Mount) {
          if (choice == 0) {
            connect_multiplayer ("");
          } else if (choice == 1) {
            static constexpr const char* words[] = {
              "birch",   "spruce", "pine",  "fjord", "lichen", "moss",
              "heather", "cairn",  "alder", "rowan", "marsh",  "ridge",
            };
            std::uint32_t pick = static_cast<std::uint32_t> (
              std::chrono::steady_clock::now ().time_since_epoch ().count ());
            try {
              std::random_device rd;
              pick ^= rd ();
            } catch (...) {}
            const std::string room = std::string ("room:") +
                                     words[pick % std::size (words)] + "-" +
                                     std::to_string (10 + ((pick / 17u) % 90u));
            m_heads_up.multiplayer_input = room;
            connect_multiplayer (room);
          } else if (choice == 2) {
            m_heads_up.multiplayer_editing = true;
            platform::set_text_input (true);
          } else if (choice == 3 && m_company.link) {
            disconnect_multiplayer ();
          }
        }
        return;
      }

      // ` opens the cheat menu, on foot or at a wheel: W and S choose a
      // machine, Space or F takes it over where it stands, and Esc or `
      // again closes it. Releases still count, so nothing stays held.
      const Doing::Way way = logic ().m_doing.way;
      if (k == Key::Cheat && down &&
          (way == Doing::Way::foot || way == Doing::Way::driving ||
           way == Doing::Way::pogo)) {
        m_heads_up.cheat_open = !m_heads_up.cheat_open;
        if (const std::optional<Machine> driven =
              driven_machine (logic ().m_doing))
          m_heads_up.cheat_choice = *driven;
        m_live_input.clear ();
        return;
      }
      if (m_heads_up.cheat_open) {
        if (!down) {
          m_live_input.key (k, down);
          return;
        }
        const int choice = static_cast<int> (m_heads_up.cheat_choice);
        const auto choose = [&] (int step) {
          m_heads_up.cheat_choice = static_cast<Machine> (
            (choice + step + machine_count) % machine_count);
        };
        if (k == Key::W || k == Key::Up)
          choose (-1);
        else if (k == Key::S || k == Key::Down)
          choose (1);
        else if (k == Key::Space || k == Key::Mount) {
          m_heads_up.cheat_open = false;
          take_over (session (), m_heads_up.cheat_choice);
          session ().settle_camera (surface ());
        } else if (k == Key::Escape)
          m_heads_up.cheat_open = false;
        return;
      }

      if (k == Key::G && down) {
        take_way_back ();
        return;
      }

      if (k == Key::L && down) {
        m_pointer_free = !m_pointer_free;
        sync_pointer_capture ();
        return;
      }

      // M unfolds the map, looks closer, and folds it away; Esc folds
      // it away too, and with it folded asks whether to quit.
      if (k == Key::M && down && m_ready) {
        m_heads_up.map.turn ();
        sync_pointer_capture ();
        return;
      }
      if (k == Key::Escape && down) {
        if (m_heads_up.map.open ()) {
          m_heads_up.map.show (MapSheet::View::Closed);
          sync_pointer_capture ();
        } else
          m_heads_up.quit_asked = true;
        return;
      }

      if (k == Key::N && down && m_ready) {
        regenerate_world ();
        return;
      }

      m_live_input.key (k, down);
    }

    void MoppeGame::text_input (const char* utf8) {
      if (!utf8 || !m_heads_up.multiplayer_open ||
          !m_heads_up.multiplayer_editing)
        return;
      for (const unsigned char* p =
             reinterpret_cast<const unsigned char*> (utf8);
           *p != '\0' && m_heads_up.multiplayer_input.size () < 128;
           ++p) {
        if (*p >= 0x20 && *p < 0x7f)
          m_heads_up.multiplayer_input.push_back (static_cast<char> (*p));
      }
    }

    FrameViewInput MoppeGame::frame_view_input (float aspect) const {
      FrameSceneMode scene = FrameSceneMode::Gameplay;
      FrameCameraReading camera = {
        .position = session ().camera ().position (),
        .forward = session ().camera ().forward (),
        .view = session ().camera ().view_matrix (),
        .field_of_view = 70.0f * u::deg,
      };
      const bool cinematic = m_opening.active ();
      if (const std::optional<FrameCameraReading> shot = m_opening.camera ()) {
        scene = FrameSceneMode::Cinematic;
        camera = *shot;
      }

      FrameViewInput input {
        .world = world (),
        .surface = surface (),
        .session = session (),
        .graphics = m_graphics,
        .selected_camera = camera,
        .scene = scene,
        .aspect = aspect * aspect_ratio[one],
        .cinematic_motion_blur = m_opening.motion_blur (),
        .cinematic_elapsed = m_opening.elapsed (),
        .reveal_player = m_opening.reveal_player (),
        .capture_field_of_view =
          !cinematic ? m_capture_camera.lens () : std::nullopt,
        .sky = m_sky.sky (),
        .water = generated_world ().water_view (),
      };
      if (m_customizer.open () && !cinematic) {
        input.selected_camera =
          m_customizer.camera (session (), world_ground (), m_customization);
        input.scene = FrameSceneMode::Gameplay;
        input.reveal_player = true;
        input.capture_field_of_view = input.selected_camera.field_of_view;
      } else if (m_way_back.active () && !cinematic) {
        camera.field_of_view = gameplay_field_of_view (input);
        input.selected_camera = m_way_back.camera (camera, world_ground ());
        input.scene = FrameSceneMode::Cinematic;
        input.cinematic_motion_blur = m_way_back.motion_blur ();
        input.reveal_player = true;
        input.capture_field_of_view = std::nullopt;
      }
      return input;
    }

    void MoppeGame::update_frame_flare () {
      const FrameView frame = compose_frame_view (frame_view_input (1.0f));
      const proportion_t target =
        sun_visibility_target (frame, world (), surface ());
      logic ().m_flare += (target - logic ().m_flare) * 0.12f;
    }

    void MoppeGame::leave_cinematic () {
      m_opening.stop ();
      m_live_input.clear ();
      // The opening has already arrived where play takes up the view.
      session ().settle_camera (surface ());
    }

    void MoppeGame::take_way_back () {
      if (!m_ready || m_way_back.active () || !can_take_way_back (session ()))
        return;
      const WorldGround ground = world_ground ();
      const bool solo = m_company.peers.empty ();
      if (solo && logic ().m_doing == Doing::on_foot ()) {
        if (const auto stop = bus_stop_near (m_places.bus,
                                             subject_position (),
                                             12.0f * u::m,
                                             ground.period ())) {
          wait_for_bus (logic (), m_places.bus, *stop);
          return;
        }
      }
      // Keep clear of companions and their vehicles when choosing a rescue
      // spot.
      std::vector<position_t> avoid;
      for (const RemotePeer& peer : m_company.peers) {
        if (!peer.snapshot)
          continue;
        const CompanionSnapshot& theirs = *peer.snapshot;
        if (theirs.walker)
          avoid.push_back (theirs.walker->position);
        if (theirs.pogo)
          avoid.push_back (theirs.pogo->position);
        for_each_machine (theirs.fleet, [&] (Machine, const auto& pose) {
          avoid.push_back (pose.position);
        });
      }
      const std::optional<RoadsidePlace> place = rescue_place_for (
        session (), m_places.bus, ground, subject_position (), avoid);
      if (!place)
        return;
      const FrameViewInput view = frame_view_input (1.0f);
      FrameCameraReading from = view.selected_camera;
      from.field_of_view = gameplay_field_of_view (view);
      m_way_back.start (from,
                        subject_position (),
                        arrives_on_foot (session (), *place) ? place->feet
                                                             : place->machine,
                        *place,
                        ground);
      if (place->stop)
        std::cerr << "moppe: way back to "
                  << m_places.bus.stops ()[*place->stop].name << std::endl;
      else
        std::cerr << "moppe: way back to " << place->destination << std::endl;
    }

    void MoppeGame::regenerate_world () {
      m_customizer.abort (session ());
      close_multiplayer_menu ();
      m_company.forget ();
      m_way_back.stop ();
      session ().clear_controls ();
      m_live_input.clear ();
      m_ready = false;
      m_skip_cinematic_requested = false;
      m_opening.forget ();
      m_waterfall_surface.clear ();
      m_bridges.clear ();
      const terrain::Seed next_seed = terrain::next_seed (recipe ().seed ());
      terrain::WorldRecipe next_recipe =
        terrain::make_world_recipe (recipe ().extent (),
                                    recipe ().resolution (),
                                    next_seed,
                                    recipe ().water_datum (),
                                    recipe ().generation_profile ());
      session ().set_mode (Doing::driving (Machine::bike));
      logic ().m_game_over = false;
      logic ().m_health = 100.0f * health[one];
      m_params = bind_world_params (m_params, next_recipe);
      m_recipe = next_recipe;
      m_loading.start (world (), std::move (next_recipe));
    }

    void MoppeGame::revive () {
      m_way_back.stop ();
      logic ().m_lives = 10;
      logic ().m_health = 100.0f * health[one];
      logic ().m_shake = 0.0f * u::deg;
      logic ().m_shake_time = 0.0f * u::s;
      logic ().m_jump_airtime = 0.0f * u::s;
      logic ().m_jump_spin = 0.0f * u::rad;
      logic ().m_jump_peak_spin = 0.0f * u::rad;
      logic ().m_landed_age = 10.0f * u::s;
      logic ().m_wheelie_m = 0.0f * u::m;
      session ().set_mode (Doing::driving (Machine::bike));
      // Back to the start, but ON the ground rather than 600 m
      // over it.
      const meters_t ground =
        spatial::sample<terrain::surface_elevation> (
          surface (), at_height (plan (m_spawn_position), 0.0f * u::m))
          .delta_from_zero ()
          .numerical_value_in (u::m) *
        u::m;
      session ().bike ().reset (position_value (
        at_height (plan (m_spawn_position), ground + 1.2f * u::m)));
      // Key releases were swallowed during the game-over screen;
      // don't resume with the throttle stuck open.
      m_live_input.clear ();
      session ().clear_controls ();
      logic ().m_game_over = false;
    }

    std::unique_ptr<platform::Game>
    make_moppe_game (const LaunchOptions& options,
                     terrain::WorldRecipe recipe) {
      return std::make_unique<MoppeGame> (options, std::move (recipe));
    }
  }
}
