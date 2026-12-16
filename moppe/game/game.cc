// The game shell's construction, its input, and the simulation step: what
// each tick asks of the world, the session, and the scripts and captures
// driving them. The class is in game.hh; the rest of its members live in the
// game_*.cc files beside this one.

#include <moppe/environment.hh>
#include <moppe/game/equipment_step.hh>
#include <moppe/game/game.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/profile.hh>

#include <chrono>
#include <cstdlib>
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
      // Preserve the lenses and headings of authored recordings.
      const char* mode = moppe::environment ("MOPPE_POINT");
      const bool staged = moppe::environment ("MOPPE_DEMO") ||
                          moppe::environment ("MOPPE_WALK") ||
                          moppe::environment ("MOPPE_WALK_CAMERA");
      m_point.reel = mode && std::string_view (mode) == "reel";
      m_point.cruise = mode && std::string_view (mode) == "cruise";
      const auto scripted_pointer = m_point.reel || m_point.cruise;
      m_point.enabled = options.point_controls || scripted_pointer ||
                        (mode && std::string_view (mode) == "1");
      m_pointer_free = mode ? scripted_pointer || std::string_view (mode) == "1"
                            : m_point.enabled && !staged;
    }

    MoppeGame::~MoppeGame () {
      m_arrival.reset ();
      model_mesh::clear_cache ();
      m_heads_up.forget_map ();
      if (m_generated_world) {
        mov::attach_refinement (m_generated_world->surface (), nullptr);
        mov::attach_ice (m_generated_world->surface (), {});
        mov::attach_roads (m_generated_world->surface (), nullptr);
        mov::attach_earthworks (m_generated_world->surface (), nullptr);
        mov::attach_floors (m_generated_world->surface (), {});
      }
      m_fine_terrain.reset ();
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
        m_loading.start (world (), recipe (), r.supports_survey ());
      }
      m_studio.start (m_capture.keeping_pace ());
    }

    void MoppeGame::resize (int, int) {
      if (m_renderer)
        m_heads_up.hud.align_to (m_renderer->scale_factor () *
                                 render::px_per_pt);
    }

    void MoppeGame::sync_pointer_capture () const {
      platform::set_pointer_captured (
        !pointer_free () && !m_heads_up.map.open () &&
        !m_heads_up.wheel.open () && !m_customizer.open () &&
        !m_heads_up.multiplayer_open && !m_phone.open () &&
        !m_terminal.open ());
    }

    void MoppeGame::open_customizer (bool startup, CustomizerScreen::Tab tab) {
      if (!m_ready)
        return;
      close_phone ();
      close_terminal ();
      m_interaction.withdraw ();
      m_heads_up.wheel.close ();
      m_heads_up.multiplayer_open = false;
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_way_back.stop ();
      m_opening.stop ();
      m_live_input.clear ();
      const direction_t sun = sun_direction_for (m_sky.sky ().sun_height);
      m_customizer.begin (
        session (), world_ground (), sun, m_customization, startup, tab);
      logic ().m_customization = m_customization;
      m_company.prefer (m_customization.avatar.nearest_outfit ());
      sync_pointer_capture ();
      m_teleport_cut = true;
    }

    void MoppeGame::apply_customizer_action (
      const CustomizerScreen::Action& action) {
      logic ().m_customization = m_customization;
      if (action.avatar_changed)
        m_company.prefer (m_customization.avatar.nearest_outfit ());
      if (action.vehicle_changed)
        m_customizer.stage_vehicle (session (),
                                    world_ground (),
                                    m_customization.vehicle.starting_vehicle);
      if (action.finished) {
        m_customizer.finish (session (), world_ground (), m_customization);
        logic ().m_customization = m_customization;
        sync_pointer_capture ();
        m_live_input.clear ();
        m_teleport_cut = true;
      }
    }

    void
    MoppeGame::pointer_move (points_t x, points_t y, points_t dx, points_t dy) {
      m_point.x = x;
      m_point.y = y;
      // Window creation can centre the pointer on the opening actor.
      // Let the first deliberate move or tap in play reveal a label.
      const bool touch = platform::touch_controls ();
      m_point.hovering = m_ready && !touch;
      if (dx != points_t {} || dy != points_t {})
        m_heads_up.using_gamepad = false;
      if (m_ready && m_heads_up.multiplayer_open) {
        if (dx != points_t {} || dy != points_t {})
          multiplayer_point (x, y, false);
        return;
      }
      if (m_ready && m_heads_up.wheel.open ()) {
        wheel_point (x, y, false);
        return;
      }
      if (m_ready && m_heads_up.map.open ()) {
        m_heads_up.map_pointer = std::pair { x, y };
        if (m_heads_up.map_dragging && m_renderer) {
          m_heads_up.map_drag_travel += hypot (dx, dy);
          const platform::Insets safe_insets = platform::safe_insets ();
          const points_t width =
            static_cast<float> (m_renderer->width_pts ()) * u::pt -
            (safe_insets.left + safe_insets.right);
          const points_t height =
            static_cast<float> (m_renderer->height_pts ()) * u::pt -
            (safe_insets.top + safe_insets.bottom);
          m_heads_up.map.pan_by (
            dx, dy, width, height, session ().subject_position ());
        }
        return;
      }
      if (m_ready && m_customizer.open ()) {
        const platform::Insets safe_insets = platform::safe_insets ();
        m_customizer.handle_pointer_move (
          x - safe_insets.left, y - safe_insets.top, dx, dy);
        return;
      }
      if (m_ready && m_phone.open ()) {
        const platform::Insets safe_insets = platform::safe_insets ();
        m_phone.handle_pointer_move (x - safe_insets.left, y - safe_insets.top);
        return;
      }
      if (m_ready && m_terminal.open ()) {
        const platform::Insets safe_insets = platform::safe_insets ();
        m_terminal.handle_pointer_move (x - safe_insets.left,
                                        y - safe_insets.top);
        return;
      }
      if (m_ready &&
          (!pointer_free () || (pointing () && (m_point.orbiting || touch))) &&
          !m_heads_up.map.open ())
        m_live_input.look (dx, dy);
    }

    void MoppeGame::pointer_scroll (points_t x,
                                    points_t y,
                                    platform::wheel_travel_t delta) {
      if (m_ready && m_heads_up.multiplayer_open) {
        if (!m_heads_up.multiplayer_editing &&
            delta != platform::wheel_travel_t {})
          step_multiplayer (delta > platform::wheel_travel_t {} ? -1 : 1);
        return;
      }
      if (m_ready && m_heads_up.wheel.open ()) {
        if (delta != platform::wheel_travel_t {}) {
          auto& wheel = m_heads_up.wheel;
          const int step = delta > platform::wheel_travel_t {} ? -1 : 1;
          if (!wheel.fleet ())
            wheel.advance (step);
          else
            wheel.change_page (step);
        }
        return;
      }
      if (m_ready && m_letters.filming () &&
          delta != platform::wheel_travel_t {})
        m_letters.dismiss ();
      if (m_ready && pointing ()) {
        const auto ticks =
          std::clamp (delta.numerical_value_in (one), -8.f, 8.f);
        m_point.zoom = std::clamp (m_point.zoom * std::exp (-.13f * ticks),
                                   .66f * scale_factor[one],
                                   2.4f * scale_factor[one]);
        return;
      }
      if (m_ready && m_heads_up.map.open () && m_renderer) {
        m_heads_up.map_pointer = std::pair { x, y };
        const platform::Insets safe_insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt -
          (safe_insets.left + safe_insets.right);
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt -
          (safe_insets.top + safe_insets.bottom);
        m_heads_up.map.zoom_at (x - safe_insets.left,
                                y - safe_insets.top,
                                width,
                                height,
                                session ().subject_position (),
                                delta.numerical_value_in (one));
        return;
      }
      if (m_ready && m_terminal.open ()) {
        m_terminal.handle_pointer_scroll (delta);
        return;
      }
      if (m_ready && m_phone.open ())
        m_phone.handle_pointer_scroll (delta);
    }

    void MoppeGame::pointer_button (platform::PointerButton button,
                                    bool down,
                                    points_t x,
                                    points_t y) {
      if (!down && button == platform::PointerButton::Primary &&
          m_point.pull.held) {
        release_ride (x, y);
        return;
      }
      if (down && m_ready && m_letters.filming () && !m_letters.reel ()) {
        // The player tapped a film frame. Do not project that same tap
        // through a different lens or start an unintended walk.
        m_letters.dismiss ();
        m_point.view.reset ();
        return;
      }
      if (button == platform::PointerButton::Middle) {
        m_point.orbiting = down && m_ready && pointing ();
        if (m_point.orbiting)
          return;
      }
      if (m_ready && m_heads_up.multiplayer_open) {
        if (down && button == platform::PointerButton::Secondary)
          handle_key (platform::Key::Escape, true, false);
        else if (down && button == platform::PointerButton::Primary)
          multiplayer_point (x, y, true);
        return;
      }
      if (m_ready && m_heads_up.wheel.open ()) {
        if (down && button == platform::PointerButton::Secondary)
          finish_wheel ();
        else if (down && button == platform::PointerButton::Primary &&
                 wheel_point (x, y, true))
          finish_wheel (m_heads_up.wheel.selected ());
        return;
      }
      if (m_ready && m_heads_up.map.open ())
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
      if (m_ready && m_phone.open () && m_renderer) {
        const platform::Insets safe_insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt -
          (safe_insets.left + safe_insets.right);
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt -
          (safe_insets.top + safe_insets.bottom);
        const std::optional<PhoneSendEvent> sent =
          m_phone.handle_pointer_button (button,
                                         down,
                                         x - safe_insets.left,
                                         y - safe_insets.top,
                                         width,
                                         height,
                                         phone_context ());
        if (sent)
          apply_phone_send (*sent);
        if (!m_phone.open ()) {
          platform::set_text_input (false);
          sync_pointer_capture ();
        }
        return;
      }
      if (m_ready && m_terminal.open () && m_renderer) {
        const platform::Insets safe_insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt -
          (safe_insets.left + safe_insets.right);
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt -
          (safe_insets.top + safe_insets.bottom);
        const TerminalAction act =
          m_terminal.handle_pointer_button (button,
                                            down,
                                            x - safe_insets.left,
                                            y - safe_insets.top,
                                            width,
                                            height,
                                            terminal_context ());
        apply_terminal_action (act);
        return;
      }
      if (m_heads_up.map.search)
        return;
      if (down && m_ready && pointing ()) {
        m_point.hovering = true;
        m_point.x = x;
        m_point.y = y;
        if (button == platform::PointerButton::Primary)
          point_click ();
        else if (button == platform::PointerButton::Secondary)
          m_point.cancel_route ();
        return;
      }
      if (m_ready && !logic ().m_game_over && !m_opening.active () &&
          m_renderer && m_heads_up.map.open () &&
          button == platform::PointerButton::Primary) {
        const platform::Insets safe_insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt -
          (safe_insets.left + safe_insets.right);
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt -
          (safe_insets.top + safe_insets.bottom);
        const points_t hx = x - safe_insets.left;
        const points_t hy = y - safe_insets.top;
        if (down) {
          m_heads_up.map_dragging = true;
          m_heads_up.map_drag_travel = 0.0f * u::pt;
        } else {
          const bool was_click = m_heads_up.map_dragging &&
                                 m_heads_up.map_drag_travel < 6.0f * u::pt;
          m_heads_up.map_dragging = false;
          if (was_click) {
            if (const std::optional<plan_position_t> picked =
                  m_heads_up.map.pick (
                    hx, hy, width, height, session ().subject_position ())) {
              const auto [_, active_span] = m_heads_up.map.active_region (
                plan (session ().subject_position ()));
              const meters_t clear_r =
                std::clamp (active_span * 0.022f, 20.0f * u::m, 900.0f * u::m);
              m_heads_up.map.toggle_waypoint (*picked, clear_r);
            }
          }
        }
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
      teleport_from_map (*target);
    }

    void MoppeGame::close_map_search () {
      if (m_heads_up.map.search) {
        m_heads_up.map.search.reset ();
        platform::set_text_input (false);
      }
    }

    WorldGround MoppeGame::destination_ground (plan_position_t at) {
      // Establish the landing tile before choosing heights or rebuilding
      // any wheel contacts. Waiting for the camera to arrive can strand a
      // freshly placed machine under a rising patch of ground.
      if (m_fine_terrain)
        m_fine_terrain->prime_around (at, 1);
      return world_ground ();
    }

    void MoppeGame::travel_to (plan_position_t target) {
      m_way_back.stop ();
      m_point.cancel_route ();
      teleport_to (session (), destination_ground (target), target);
    }

    void MoppeGame::teleport_from_map (plan_position_t target) {
      travel_to (target);
      if (logic ().m_heli_bucket) {
        const mov::Helicopter& heli = session ().helicopter ();
        m_heli_bucket.place (heli.point (sling_hook ()),
                             heli.velocity (),
                             logic ().m_heli_bucket_fill,
                             false);
        logic ().m_heli_bucket_dumping = false;
        logic ().m_heli_bucket_pos = m_heli_bucket.position_of_bucket ();
      }
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      sync_pointer_capture ();
      m_live_input.clear ();
      session ().clear_controls ();
      session ().settle_camera (surface ());
      m_teleport_cut = true;
      std::cerr << "moppe: map: teleported to " << meters_value (x_of (target))
                << ", " << meters_value (z_of (target)) << '\n';
    }

    void MoppeGame::tick (seconds_t interval) {
      m_studio.poll (*this);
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

      if (m_heads_up.wheel.open ()) {
        const auto& wheel = m_heads_up.wheel;
        if (wheel.sheet () && !interaction_present ()) {
          m_interaction.withdraw ();
          m_heads_up.wheel.close ();
          m_point.cancel_route ();
          sync_pointer_capture ();
        } else if (m_heads_up.wheel.page () == ActionWheel::gear &&
                   winter_gear (session (), world_ground ()) !=
                     m_heads_up.wheel.action (0).kind)
          finish_wheel ();
        else
          m_heads_up.wheel.tick (dt);
        // Keep processing UI and the capture clock. A shared world
        // continues to run even while one player reads the controls.
        if (m_heads_up.wheel.menu_open () && !m_company.link)
          return;
      }
      if (m_heads_up.multiplayer_open && !m_company.link)
        return;
      if (m_heads_up.map.open ())
        m_live_input.clear_arrows ();
      InputFrame input = m_live_input.take_frame (dt);
      // Only a player's gesture can dismiss a glimpse. Scripted gaze
      // levelling and the orbit controller can also change the frame.
      const bool looking = input.cycle_camera || input.leave_cinematic ||
                           input.look_pitch != radians_t {} ||
                           input.look_yaw != radians_t {} ||
                           std::abs (input_value (input.drive)) > .1f;

      // The companion's pose clock counts only time the world was stepped
      // by, at the step it was stepped by.
      m_company.stepped += dt;
      logic ().m_total_time += dt;
      const seconds_t total_time = seconds (
        static_cast<float> (seconds_into_play (logic ().m_total_time)));
      m_sky.update (logic (), total_time);

      if (m_air_mail) {
        const int previous = m_air_mail->shot_index ();
        m_air_mail->time += dt;
        if (m_air_mail->time >= AirMail::duration)
          finish_air_mail ();
        else if (previous != m_air_mail->shot_index ())
          m_teleport_cut = true;
        update_frame_flare ();
        return;
      }

      const OpeningDirector::Step opening =
        m_opening.step (input, dt, session (), surface (), m_sky);
      if (opening.left)
        leave_cinematic ();
      if (opening.played) {
        m_terminal.tick (dt, TerminalContext {});
        update_frame_flare ();
        return;
      }

      if (m_customizer.open ()) {
        m_customizer.tick (dt);
        update_frame_flare ();
        return;
      }

      m_phone.tick (
        dt, m_phone.friend_typing () ? phone_context () : PhoneContext {});
      logic ().m_holding_phone = m_phone.visible ();

      const auto& track = m_terminal.track ();
      const bool following = track.active && m_heads_up.map.waypoint () ==
                                               plan (track.target_position);
      m_terminal.tick (dt,
                       (m_terminal.open () || m_terminal.track ().active)
                         ? terminal_context ()
                         : TerminalContext {});
      if (following) {
        if (track.active)
          m_heads_up.map.set_waypoint (plan (track.target_position));
        else
          m_heads_up.map.clear_waypoint ();
      }

      // Cozy gentle chimney smoke from the little house at the trailhead.
      if (!logic ().m_on_moon && m_places.base.house.valid) {
        m_chimney_smoke_clock += dt;
        if (m_chimney_smoke_clock >= 0.45f * u::s) {
          m_chimney_smoke_clock = 0.0f * u::s;
          Dust::Style wisp;
          wisp.size = 0.46f * u::m;
          wisp.lifetime = 3.2f * u::s;
          wisp.downward_acceleration =
            -0.55f * isq::acceleration[u::m / pow<2> (u::s)];
          wisp.spread = 0.35f * one;
          const direction_t wind = m_wildfire.wind_direction (total_time);
          session ().dust ().emit (
            m_places.base.house.chimney_top,
            velocity (direction_value (wind) * 0.9f + Vec3 (0.0f, 1.0f, 0.0f)),
            1,
            DisplayColor (0.86f, 0.87f, 0.89f),
            wisp);
        }
      }

      if (m_rescue_cutscene.active ()) {
        m_trunk_field.focus (session ().fire_truck ().position ());
        EquipmentSystems equip_systems {
          .wildfire = m_wildfire,
          .water_cannon = m_water_cannon,
          .fire_hose = m_fire_hose,
          .heli_bucket = m_heli_bucket,
        };
        const bool ended = m_rescue_cutscene.step (
          dt, session (), world_ground (), m_trunk_field, equip_systems);
        logic ().m_garage_door_open = m_rescue_cutscene.door_open ();
        if (ended)
          m_teleport_cut = true;
        update_frame_flare ();
        return;
      }

      // Auto-open the garage's roll-up bay door when the player or fire truck
      // approaches it in live play (unless overridden from the computer)!
      if (!logic ().m_on_moon && m_places.base.garage.valid) {
        const auto near_garage = [&] (const position_t& p) {
          const plan_displacement_t d =
            plan (p) - plan (m_places.base.garage.at);
          return dot (d, d) < (22.0f * u::m) * (22.0f * u::m);
        };
        const bool want_open =
          m_manual_garage_door
            ? *m_manual_garage_door
            : (near_garage (session ().subject_position ()) ||
               near_garage (session ().fire_truck ().position ()));
        const proportion_t target =
          want_open ? 1.0f * proportion[one] : 0.0f * proportion[one];
        const proportion_t cur = logic ().m_garage_door_open;
        const proportion_t rate = (seconds_value (dt) * 0.9f) * proportion[one];
        logic ().m_garage_door_open = cur < target
                                        ? std::min (target, cur + rate)
                                        : std::max (target, cur - rate * 0.6f);
      }

      if (logic ().m_on_moon) {
        m_lunar_realm.trunks ().focus (session ().subject_position ());
        const GroundCover lunar_cover {
          .dust = 1.0f * proportion[one],
          .dust_color = DisplayColor (0.50f, 0.51f, 0.53f),
        };
        advance_game_session (world (),
                              m_lunar_realm.surface (),
                              session (),
                              input,
                              dt,
                              &m_lunar_realm.trunks (),
                              lunar_cover,
                              terrain::WaterView {},
                              {},
                              nullptr);
        const char* demo_env = moppe::environment ("MOPPE_DEMO");
        EquipmentSystems equip_systems {
          .wildfire = m_wildfire,
          .water_cannon = m_water_cannon,
          .fire_hose = m_fire_hose,
          .heli_bucket = m_heli_bucket,
        };
        step_vehicle_equipment (session (),
                                input,
                                false,
                                dt,
                                world_ground (),
                                m_lunar_realm.trunks (),
                                equip_systems,
                                demo_env ? std::string_view (demo_env)
                                         : std::string_view {});
        check_lunar_transfer (input, dt);
        update_frame_flare ();
        return;
      }

      m_trunk_field.focus (session ().subject_position ());
      static const char* walk_script =
        moppe::environment ("MOPPE_WALK_START_ONLY")
          ? nullptr
          : moppe::environment ("MOPPE_WALK");
      // A walk script drives (the bump script drives the jeep too, and
      // boat-fish the boat), or else the demo autopilot (demo_pilot.hh).
      // The winter starts only position the walker. Exercise the
      // real controls (including the gear wheel) on both surfaces.
      if (walk_script && std::string_view (walk_script) != "ice" &&
          std::string_view (walk_script) != "ski" &&
          (logic ().m_doing == Doing::on_foot () ||
           std::string_view (walk_script) == "bump" ||
           std::string_view (walk_script) == "boat-fish"))
        input = m_walk.step (script_stage (), walk_script, dt);
      else if (DemoPilot::active ())
        input = m_demo.steer (
          input, session (), m_parking, world_ground (), total_time, dt);
      if (m_letters.reel ())
        m_letters.direct (logic (), input);
      // While the way back flies, play's controls rest, and over its top
      // the player is set down at the rescue spot.
      if (m_way_back.active ()) {
        input = InputFrame {};
        if (m_way_back.tick (dt)) {
          auto spot = m_way_back.place ();
          // The flight was planned from afar. Sample its final contact
          // point again now that we have arrived.
          if (!spot.water_level) {
            if (arrives_on_foot (session (), spot)) {
              const auto at = plan (spot.feet);
              spot.feet = destination_ground (at).on_ground (at, .1f * u::m);
            } else {
              const auto at = plan (spot.machine);
              spot.machine = destination_ground (at).on_ground (at);
            }
          }
          set_down (session (), spot);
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
      if (m_point.enabled)
        follow_point (input, dt, around, strangers);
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
      if (m_letters.carried ()) {
        std::optional<Passage> visit;
        if (m_letters.carried () == Letter::postcard &&
            !m_letters.finished () && !m_letters.destination ().empty ()) {
          const auto subject = session ().subject_position ();
          const auto here = plan (subject);
          const auto floor = world_ground ();
          const auto road = generated_world ().road_surface ().nearest (here);
          const bool on_deck =
            road.found && road.bridge && abs (road.across) <= road.half_width;
          const speed_t speed =
            logic ().m_doing == Doing::on_foot ()
              ? length (velocity_value (session ().walker ().velocity ())) *
                  (u::m / u::s)
              : session ().subject_speed_kmh ().in (u::m / u::s);
          const bool near =
            abs (y_of (subject) - y_of (floor.on_ground (here))) < 4.f * u::m;
          visit = Passage {
            here, floor.period (), speed, near && on_deck, m_point.waiting, near
          };
        }
        m_letters.observe (logic (), visit ? &*visit : nullptr);
        if (looking || m_heads_up.wheel.open () || m_heads_up.map.open () ||
            m_phone.open () || m_way_back.active ())
          m_letters.dismiss ();
      }
      if (logic ().m_game_over)
        close_map_search ();
      if (advance.say_ouchies)
        platform::say ("Ouchies. That hurts.");
      if (logic ().m_camp.kiosk_map_requested) {
        logic ().m_camp.kiosk_map_requested = false;
        m_heads_up.map.show (MapSheet::View::Near);
        m_heads_up.map_pointer.reset ();
        m_heads_up.map_dragging = false;
        sync_pointer_capture ();
      }
      if (logic ().m_camp.computer_requested != 0) {
        const std::uint8_t req = logic ().m_camp.computer_requested;
        logic ().m_camp.computer_requested = 0;
        open_terminal (req == 2u ? ProgrammingTerminal::Tab::radar
                                 : ProgrammingTerminal::Tab::shell);
      }

      // Specialized firefighting, forestry, and rally equipment.
      {
        const char* demo_env = moppe::environment ("MOPPE_DEMO");
        EquipmentSystems equip_systems {
          .wildfire = m_wildfire,
          .water_cannon = m_water_cannon,
          .fire_hose = m_fire_hose,
          .heli_bucket = m_heli_bucket,
        };
        const EquipmentStepResult equip_result = step_vehicle_equipment (
          session (),
          input,
          was_holding_hose,
          dt,
          world_ground (),
          m_trunk_field,
          equip_systems,
          demo_env ? std::string_view (demo_env) : std::string_view {});
        for (const std::uint32_t tid : equip_result.felled_trees) {
          m_forest.mark_felled (tid);
          if (m_renderer)
            m_renderer->remove_forest_tree (tid);
        }
        m_fire_notice_age += dt;
        if (equip_result.wildfire_extinguished) {
          m_fire_notice_age = 0.0f * u::s;
          std::cerr << "moppe: wildfire: forest fire extinguished!\n";
        }
        if (equip_result.new_wildfires > 0) {
          const int active_fires = static_cast<int> (
            m_wildfire.active_clusters (places_period ()).size ());
          const std::string alert =
            "Day " + std::to_string (m_wildfire.days_elapsed () + 1) + ": " +
            std::to_string (equip_result.new_wildfires) +
            (equip_result.new_wildfires == 1
               ? " new forest fire broke out ("
               : " new forest fires broke out (") +
            std::to_string (active_fires) +
            " burning now)! Check M for the map.";
          m_phone.receive_peer_message ("Freja",
                                        DisplayColor (0.24f, 0.74f, 0.44f),
                                        alert,
                                        m_sky.sky ().clock);
        }
      }

      // Live gameplay: while driving a truck/car toward a burning wildfire, a
      // nearby tree beside the path can crack and fall ahead of you (ready for
      // the forest machine to come pick up!).
      m_drive_fall_cooldown =
        std::max (0.0f * u::s, m_drive_fall_cooldown - dt);
      if (m_drive_fall_cooldown <= 0.0f * u::s &&
          m_wildfire.active_count () > 0 &&
          logic ().m_equip.harvester.fallen_trees.empty ()) {
        const std::optional<Machine> driven = driven_machine (logic ().m_doing);
        if (driven &&
            (*driven == Machine::fire_truck || *driven == Machine::jeep ||
             *driven == Machine::pickup || *driven == Machine::garbage_truck ||
             *driven == Machine::timber_truck)) {
          const speed_t spd = session ().subject_speed_kmh ().in (u::m / u::s);
          const position_t pos = session ().subject_position ();
          const direction_t fwd = session ().subject_heading ();
          if (spd > 5.0f * (u::m / u::s)) {
            bool fire_ahead = false;
            for (const BurningTree& bt : m_wildfire.trees ()) {
              if (bt.intensity <= 0.1f * proportion[one])
                continue;
              const displacement_t to =
                quantity_cast<isq::displacement> (bt.root - pos);
              const meters_t dist = to.magnitude ();
              if (dist > 18.0f * u::m && dist < 68.0f * u::m &&
                  dot (direction_value (direction_of (to)),
                       direction_value (fwd)) > 0.45f) {
                fire_ahead = true;
                break;
              }
            }
            if (fire_ahead) {
              const Vec3& fv = direction_value (fwd);
              const direction_t left =
                unit_direction (Vec3 (fv[2], 0.0f, -fv[0]));
              const position_t root =
                pos + quantity_cast<isq::position_vector> (
                        along (fwd, 20.0f * u::m) + along (left, 5.2f * u::m));
              spawn_falling_tree (logic ().m_equip.harvester,
                                  world_ground (),
                                  root,
                                  -left,
                                  11.2f * u::m,
                                  0.24f * u::m,
                                  0);
              m_drive_fall_cooldown = 45.0f * u::s;
            }
          }
        }
      }

      if (session ().orbit && logic ().m_cam_mode == CAM_CHASE)
        session ().camera ().keep_clear (m_trunk_field);
      // The hammock draws the eye from the original shot each tick.
      if (m_point.from_dial && logic ().m_camp.resting)
        use_dial_eye ();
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

      check_lunar_transfer (input, dt);
      update_frame_flare ();
    }

    void MoppeGame::travel_to_moon (bool landed_on_pad) {
      GameLogicState& state = logic ();
      mov::Helicopter& shuttle = session ().nasa_shuttle ();
      if (!state.m_on_moon) {
        state.m_earth_return_pos = shuttle.position ();
        state.m_earth_return_fwd = shuttle.forward ();
      }
      state.m_on_moon = true;
      state.m_moon_transfer_to_moon = true;
      state.m_moon_transfer_age = 0.0f * u::s;
      m_way_back.stop ();
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      sync_pointer_capture ();

      shuttle.set_surface (m_lunar_realm.surface ());
      shuttle.set_trunks (&m_lunar_realm.trunks ());
      shuttle.set_gravity_scale (LunarRealm::lunar_gravity_scale);
      const direction_t heading = m_lunar_realm.landing_heading ();
      if (landed_on_pad) {
        shuttle.place (m_lunar_realm.landing_pad (), heading);
        state.m_equip.nasa_shuttle.gear_down = 1.0f * proportion[one];
        state.m_equip.nasa_shuttle.throttle = 0.0f * proportion[one];
      } else {
        const position_t arrival = m_lunar_realm.approach_position ();
        const velocity_t glide = velocity (direction_value (heading) * 26.0f +
                                           Vec3 (0.0f, -4.5f, 0.0f));
        shuttle.place_in_flight (arrival, heading, glide);
        state.m_equip.nasa_shuttle.gear_down = 0.0f * proportion[one];
        state.m_equip.nasa_shuttle.throttle = 0.45f * proportion[one];
      }
      state.m_equip.nasa_shuttle.lights_on = true;
      session ().set_mode (Doing::driving (Machine::nasa_shuttle));
      state.m_cam_mode = CAM_CHASE;
      state.m_look_yaw = 0.0f * u::rad;
      state.m_look_pitch = 0.0f * inclination[u::rad];
      session ().settle_camera (m_lunar_realm.surface ());
      m_teleport_cut = true;
      std::cerr << "moppe: lunar: Trans-Lunar Injection complete -- arrived at "
                   "Mare Tranquillitatis!\n";
    }

    void MoppeGame::return_to_earth () {
      GameLogicState& state = logic ();
      if (!state.m_on_moon)
        return;
      mov::Helicopter& shuttle = session ().nasa_shuttle ();
      state.m_on_moon = false;
      state.m_moon_transfer_to_moon = false;
      state.m_moon_transfer_age = 0.0f * u::s;

      shuttle.set_surface (surface ());
      shuttle.set_trunks (&m_trunk_field);
      shuttle.set_gravity_scale (1.0f * scale_factor[one]);
      const plan_position_t earth_plan =
        length2 (position_value (state.m_earth_return_pos)) > 1.0f
          ? plan (state.m_earth_return_pos)
          : plan (m_spawn_position);
      const meters_t ground = terrain::surface_elevation_value (
                                world_ground ().elevation (earth_plan)) *
                              u::m;
      const position_t reentry = at_height (earth_plan, ground + 950.0f * u::m);
      const direction_t fwd =
        length2 (direction_value (state.m_earth_return_fwd)) > 0.1f
          ? unit_direction (
              normalized (Vec3 (direction_value (state.m_earth_return_fwd)[0],
                                0.0f,
                                direction_value (state.m_earth_return_fwd)[2])))
          : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      shuttle.place_in_flight (
        reentry,
        fwd,
        velocity (direction_value (fwd) * 65.0f + Vec3 (0.0f, -12.0f, 0.0f)));
      session ().set_mode (Doing::driving (Machine::nasa_shuttle));
      state.m_cam_mode = CAM_CHASE;
      state.m_look_yaw = 0.0f * u::rad;
      state.m_look_pitch = 0.0f * inclination[u::rad];
      session ().settle_camera (surface ());
      m_teleport_cut = true;
      std::cerr
        << "moppe: lunar: Trans-Earth Injection complete -- re-entering "
           "Earth atmosphere!\n";
    }

    void MoppeGame::check_lunar_transfer (const InputFrame& input,
                                          seconds_t dt) {
      GameLogicState& state = logic ();
      state.m_moon_transfer_age += dt;
      if (state.m_doing != Doing::driving (Machine::nasa_shuttle))
        return;
      // Avoid immediate bounce-back right after a transfer.
      if (state.m_moon_transfer_age < 2.0f * u::s)
        return;
      const mov::Helicopter& shuttle = session ().nasa_shuttle ();
      if (!state.m_on_moon) {
        const meters_t alt = y_of (shuttle.position ());
        if (alt >= LunarRealm::earth_tli_altitude ||
            (input.toggle_pogo && alt >= LunarRealm::earth_tli_prompt_altitude))
          travel_to_moon (false);
      } else {
        const meters_t agl =
          y_of (shuttle.position ()) - LunarRealm::base_elevation;
        if (agl >= LunarRealm::moon_tei_altitude ||
            (input.toggle_pogo && agl >= LunarRealm::moon_tei_prompt_altitude))
          return_to_earth ();
      }
    }

    std::optional<platform::host_time_t> MoppeGame::script_seconds () const {
      return m_capture.script_seconds (m_ready && !m_opening.active ());
    }

    bool MoppeGame::wheel_point (points_t x, points_t y, bool tap) {
      if (!m_renderer)
        return false;
      const auto safe = platform::safe_insets ();
      const auto w =
        m_renderer->width_pts () * 1.f * u::pt - safe.left - safe.right;
      const auto h =
        m_renderer->height_pts () * 1.f * u::pt - safe.top - safe.bottom;
      auto& wheel = m_heads_up.wheel;
      x -= safe.left;
      y -= safe.top;
      if (wheel.reading ())
        return m_heads_up.hud.sheet_point (wheel, x, y, tap);
      if (wheel.page () == ActionWheel::guide) {
        return tap && wheel.guide_point (wheel.guide_layout (w, h), x, y);
      }
      return wheel.point (wheel.layout (w, h), x, y, tap);
    }

    void MoppeGame::finish_wheel (std::optional<WheelAction> action) {
      if (m_heads_up.wheel.sheet ()) {
        finish_interaction (action.has_value ());
        return;
      }
      if (m_heads_up.wheel.navigate (action))
        return;
      m_heads_up.wheel.close ();
      m_live_input.clear ();
      sync_pointer_capture ();
      if (!action)
        return;
      switch (action->kind) {
      case WheelAction::mushroom:
      case WheelAction::egg:
      case WheelAction::inspect:
      case WheelAction::approach:
      case WheelAction::pack:
      case WheelAction::hammock:
      case WheelAction::cast_line:
      case WheelAction::skillet:
      case WheelAction::rest:
      case WheelAction::row:
      case WheelAction::resume:
      case WheelAction::controls:
      case WheelAction::back:
        break;
      case WheelAction::quit:
        m_capture.finish_video ();
        platform::request_quit ();
        break;
      case WheelAction::new_world:
        regenerate_world ();
        break;
      case WheelAction::vehicle:
        m_heads_up.last_machine = action->machine;
        if (logic ().m_on_moon && action->machine != Machine::nasa_shuttle)
          return_to_earth ();
        take_over (session (), action->machine);
        session ().settle_camera (active_surface ());
        break;
      case WheelAction::station:
        visit_station (m_places.rail);
        break;
      case WheelAction::ferry:
        visit_station (m_places.lift.ferry ());
        break;
      case WheelAction::lake:
        if (auto lake = m_heads_up.skating_lake) {
          if (logic ().m_on_moon)
            return_to_earth ();
          session ().set_mode (Doing::on_foot ());
          teleport_from_map (plan (*lake));
        }
        break;
      case WheelAction::ski_run:
        if (const auto& run = m_heads_up.ski_run) {
          if (logic ().m_on_moon)
            return_to_earth ();
          session ().set_mode (Doing::on_foot ());
          teleport_from_map (plan (run->start));
          auto& skier = session ().walker ();
          skier.spawn (skier.position (), run->downhill);
          session ().settle_camera (surface ());
        }
        break;
      case WheelAction::skis:
        if (session ().can_mount_pogo ()) {
          auto& skier = session ().walker ();
          skier.put_on_skis (
            active_surface (),
            world_ground ().snow_cover (plan (skier.position ())));
        }
        break;
      case WheelAction::skates:
        if (session ().can_mount_pogo ())
          session ().walker ().put_on_skates (active_surface ());
        break;
      case WheelAction::boots:
        session ().walker ().stow_runners ();
        break;
      case WheelAction::pogo:
        mount_pogo (session ());
        break;
      }
    }

    void MoppeGame::wheel_key (platform::Key k, bool pad) {
      using platform::Key;
      auto& wheel = m_heads_up.wheel;
      wheel.controller (pad);
      const bool gear = wheel.page () == ActionWheel::gear;
      const bool target = wheel.page () == ActionWheel::interact;
      if (target && k == Key::I && !pad) {
        m_interaction.withdraw ();
        wheel.close ();
        sync_pointer_capture ();
        return;
      }
      if (wheel.menu_open () || target) {
        if (wheel.page () == ActionWheel::menu &&
            (k == Key::J || (pad && k == Key::Tab))) {
          open_multiplayer_menu ();
        } else if (k == Key::Escape || k == Key::Backspace ||
                   (target && k == Key::B) || (pad && k == Key::Mount)) {
          finish_wheel ();
        } else if (k == Key::Enter || k == Key::Space || k == Key::E ||
                   k == Key::Mount) {
          finish_wheel (wheel.selected ());
        } else if (k == Key::Tab || (!pad && k == Key::R) ||
                   (pad && k == Key::T)) {
          wheel.advance (1);
        } else if (pad && k == Key::R) {
          wheel.advance (-1);
        } else {
          const bool left = k == Key::Left || k == Key::A;
          const bool right = k == Key::Right || k == Key::D;
          const bool up = k == Key::Up || k == Key::W;
          const bool down = k == Key::Down || k == Key::S;
          if (!(up || left || right || down))
            return;
          if (wheel.reading ())
            wheel.advance (up || left ? -1 : 1);
          else if (target || wheel.page () == ActionWheel::menu)
            wheel.advance ((up      ? 0
                            : right ? 1
                            : down  ? 2
                                    : 3) -
                           wheel.index ());
          else if (wheel.page () == ActionWheel::confirm && (left || right))
            wheel.advance (int (right) - wheel.index ());
          else
            wheel.advance (up || left ? -1 : 1);
        }
        return;
      }
      if (k == Key::Escape || k == Key::Cheat || (pad && k == Key::Mount) ||
          ((gear || pad) && k == Key::B)) {
        finish_wheel ();
      } else if (k == Key::Enter || k == Key::Space || k == Key::Mount ||
                 k == Key::E) {
        finish_wheel (wheel.selected ());
      } else if (k == Key::W || k == Key::Up) {
        wheel.advance (-1);
      } else if (k == Key::S || k == Key::Down || (gear && k == Key::Tab) ||
                 (!pad && k == Key::R)) {
        wheel.advance (1);
      } else if (gear && (k == Key::Left || k == Key::A || k == Key::Right ||
                          k == Key::D)) {
        const int to = k == Key::Right || k == Key::D ? 1 : 0;
        wheel.advance (to - wheel.index ());
      } else if (k == Key::Left) {
        wheel.advance (-1);
      } else if (k == Key::Right) {
        wheel.advance (1);
      } else if (k == Key::A || (pad && k == Key::R)) {
        wheel.change_page (-1);
      } else if (k == Key::D || k == Key::Tab || (pad && k == Key::T)) {
        wheel.change_page (1);
      } else if (!gear && k == Key::T) {
        finish_wheel (WheelAction::station);
      } else if (!gear && k == Key::B && !m_places.lift.ferry ().empty ()) {
        finish_wheel (WheelAction::ferry);
      }
    }

    void MoppeGame::gamepad_key (platform::Key k, bool down) {
      handle_key (k, down, true);
    }

    void MoppeGame::controls (const platform::ControlState& state) {
      if (!m_ready || logic ().m_game_over)
        return;
      if (state.steer != control_signal_t {} ||
          state.drive != control_signal_t {} ||
          state.look_x != control_signal_t {} ||
          state.look_y != control_signal_t {})
        m_heads_up.using_gamepad = true;
      if (m_heads_up.multiplayer_open) {
        if (!m_release_stick && !state.dpad &&
            !m_heads_up.multiplayer_editing &&
            abs (state.drive) > .55f * control_signal[one]) {
          step_multiplayer (state.drive > control_signal_t {} ? -1 : 1);
          m_release_stick = true;
        }
        if (state.dpad || abs (state.drive) < .24f * control_signal[one])
          m_release_stick = state.dpad;
        return;
      }
      if (m_heads_up.wheel.open ()) {
        m_release_stick =
          hypot (state.drive, state.steer) > .24f * control_signal[one];
        if (!state.dpad)
          m_heads_up.wheel.stick (state.steer, state.drive);
        return;
      }
      // A stick used to choose must not drive the new vehicle away.
      if (m_release_stick) {
        if (hypot (state.drive, state.steer) > .24f * control_signal[one])
          return;
        m_release_stick = false;
      }
      m_live_input.controls (state);
    }

    void MoppeGame::key (platform::Key k, bool down) {
      handle_key (k, down, false);
    }

    void MoppeGame::handle_key (platform::Key k, bool down, bool pad) {
      using platform::Key;
      if (down)
        m_heads_up.using_gamepad = pad;

      if (!m_ready) {
        if (k == Key::Space && down)
          m_skip_cinematic_requested = true;
        else if (k == Key::Escape && down)
          platform::request_quit ();
        return;
      }

      if (down && m_letters.filming () && !m_letters.reel () &&
          k != Key::Screenshot && k != Key::Record) {
        m_letters.dismiss ();
        if (k == Key::Escape)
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

      if (m_air_mail) {
        if (down && (k == Key::Space || k == Key::Escape || k == Key::Enter))
          finish_air_mail ();
        return;
      }

      auto& map = m_heads_up.map;
      if (auto& search = map.search) {
        if (!down)
          m_live_input.key (k, down, pad);
        else if (k == Key::Escape)
          close_map_search ();
        else if (k == Key::Backspace)
          search->backspace ();
        else if (k == Key::Up || k == Key::Down)
          search->choice += k == Key::Up ? -1 : 1;
        else if (k == Key::Enter || k == Key::Tab) {
          const auto fires = m_wildfire.active_clusters (map.period ());
          const auto marks = m_heads_up.map_marks (hud_world (), fires);
          if (const auto match = search->find (marks)) {
            const auto target =
              terrain::plan (match->mark.position)
                .point_for (terrain::world_plan_origin,
                            plan (session ().subject_position ()),
                            map.period ());
            if (k == Key::Enter)
              teleport_from_map (target);
            else {
              map.set_waypoint (target);
              close_map_search ();
            }
          }
        }
        return;
      }

      // While the Programming House computer terminal is open, route keys to
      // it (radar scope, world control, interactive shell, or Snake!).
      if (m_terminal.open ()) {
        if (!down) {
          m_live_input.key (k, down, pad);
          return;
        }
        const TerminalAction act =
          m_terminal.handle_key (k, down, terminal_context ());
        apply_terminal_action (act);
        return;
      }

      // While the smartphone is open for typing a chat message, route Enter,
      // Backspace, Up/Down, and Esc to the phone and swallow game hotkeys.
      if (m_phone.open ()) {
        if (!down) {
          m_live_input.key (k, down, pad);
          return;
        }
        const std::optional<PhoneSendEvent> sent =
          m_phone.handle_key (k, down, phone_context ());
        if (sent)
          apply_phone_send (*sent);
        if (!m_phone.open ()) {
          platform::set_text_input (false);
          sync_pointer_capture ();
        }
        return;
      }

      // While typing an address or room in the multiplayer menu, swallow
      // regular hotkeys so characters never toggle diagnostics or capture.
      if (m_heads_up.multiplayer_open && m_heads_up.multiplayer_editing) {
        if (!down) {
          m_live_input.key (k, down, pad);
          return;
        }
        if (k == Key::Escape || (pad && k == Key::Mount)) {
          m_heads_up.multiplayer_editing = false;
          platform::set_text_input (false);
        } else if (k == Key::Backspace) {
          if (!m_heads_up.multiplayer_input.empty ())
            m_heads_up.multiplayer_input.pop_back ();
        } else if (k == Key::Enter || (pad && k == Key::E)) {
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

      // Reading a sign from the saddle brakes the machine. The arrow
      // keys and stick browse the directions. WASD still rides away.
      if (down && !pad && m_heads_up.wheel.sheet () &&
          logic ().m_doing != Doing::on_foot () &&
          (k == Key::W || k == Key::S || k == Key::A || k == Key::D)) {
        m_interaction.withdraw ();
        m_heads_up.wheel.close ();
        m_point.cancel_route ();
        sync_pointer_capture ();
      }
      if (m_heads_up.wheel.open () && k != Key::Screenshot &&
          k != Key::Record) {
        if (down)
          wheel_key (k, pad);
        return;
      }

      if (k == Key::Q && down && !m_heads_up.multiplayer_open &&
          logic ().m_doing == Doing::on_foot () && !logic ().m_camp.resting) {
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
      if (m_opening.active ()) {
        if (k == Key::Escape && down) {
          m_capture.finish_video ();
          platform::request_quit ();
        } else
          m_live_input.cinematic_key (k, down);
        return;
      }

      if (m_rescue_cutscene.active ()) {
        if ((k == Key::Space || k == Key::Escape || k == Key::Enter) && down) {
          m_rescue_cutscene.finish (
            session (), world_ground (), m_trunk_field, m_wildfire);
          logic ().m_garage_door_open = 1.0f * proportion[one];
          m_teleport_cut = true;
          m_live_input.clear ();
        }
        return;
      }

      if (m_customizer.open ()) {
        const CustomizerScreen::Action action =
          m_customizer.handle_key (k, down, m_customization);
        apply_customizer_action (action);
        return;
      }

      if (down && k == Key::Six && !logic ().m_on_moon &&
          !m_heads_up.multiplayer_open && !m_heads_up.map.open () &&
          !m_way_back.active ()) {
        start_air_mail ();
        return;
      }

      // 5 starts Fire Rescue on demand.
      if (k == Key::Five && down && !m_heads_up.multiplayer_open &&
          !m_heads_up.map.open ()) {
        start_rescue_cutscene ();
        return;
      }

      // Y opens the Avatar & Vehicle Customizer anytime during play.
      if (k == Key::Y && down && !m_heads_up.multiplayer_open &&
          !m_heads_up.wheel.open ()) {
        open_customizer (false);
        return;
      }

      // C pulls out the smartphone to chat with your friend (solo trail buddy
      // Freja or live connected multiplayer companions).
      if (k == Key::C && down && !m_heads_up.multiplayer_open &&
          !m_heads_up.map.open ()) {
        m_phone.set_open (true, phone_context ());
        logic ().m_holding_phone = true;
        platform::set_text_input (true);
        sync_pointer_capture ();
        m_live_input.clear ();
        return;
      }

      // J opens the multiplayer menu: connect on LAN, open/join a relay
      // room, or disconnect.
      if (k == Key::J && down) {
        if (m_heads_up.multiplayer_open) {
          close_multiplayer_menu ();
        } else {
          open_multiplayer_menu ();
        }
        return;
      }
      if (m_heads_up.multiplayer_open) {
        if (!down) {
          m_live_input.key (k, down, pad);
          return;
        }
        const int choice =
          m_heads_up.multiplayer_selection.row (m_company.snapshots ());
        if (k == Key::W || k == Key::Up) {
          step_multiplayer (-1);
        } else if (k == Key::S || k == Key::Down) {
          step_multiplayer (1);
        } else if (k == Key::Escape || (pad && k == Key::Mount)) {
          if (m_heads_up.multiplayer_from_menu)
            m_heads_up.wheel.main_menu (pad);
          close_multiplayer_menu ();
        } else if (m_heads_up.multiplayer_selection.player) {
          if (k == Key::Enter || k == Key::Space || k == Key::Mount ||
              k == Key::Tab || k == Key::E)
            multiplayer_action (pad && k == Key::Space ? Key::Mount : k);
        } else if (k == Key::Space || k == Key::Enter || k == Key::Mount ||
                   k == Key::E) {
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

      const Doing::Way way = logic ().m_doing.way;
      if (k == Key::I && down && way == Doing::Way::foot && !map.open () &&
          !m_way_back.active () && !logic ().m_on_moon) {
        open_pack (pad);
        return;
      }
      const auto gear = k == Key::B && down
                          ? winter_gear (session (), world_ground ())
                          : std::nullopt;
      const bool vehicles =
        k == Key::Cheat && down &&
        (way == Doing::Way::foot || way == Doing::Way::driving ||
         way == Doing::Way::pogo);
      if ((gear || vehicles) && (map.open () || m_way_back.active ()))
        return;
      if (gear || vehicles) {
        if (gear)
          m_heads_up.wheel.equipment (*gear);
        else
          m_heads_up.wheel.vehicles (
            driven_machine (logic ().m_doing)
              .value_or (m_heads_up.last_machine),
            { .ferry = !m_places.lift.ferry ().empty (),
              .lake = m_heads_up.skating_lake.has_value (),
              .ski_run = m_heads_up.ski_run.has_value () });
        m_heads_up.wheel.controller (pad);
        m_live_input.clear ();
        sync_pointer_capture ();
        return;
      }

      if (k == Key::G && down) {
        take_way_back ();
        return;
      }

      if (k == Key::L && down) {
        // L returns to the overhead view from any land camera. A pilot
        // or swimmer can still release the mouse without changing views.
        if (m_point.enabled && !can_point ()) {
          m_point.released = !m_point.released;
          sync_pointer_capture ();
          return;
        }
        m_pointer_free = !pointer_free ();
        m_point.orbiting = m_point.hovering = m_point.released = false;
        m_point.cancel_route ();
        if (m_point.enabled) {
          session ().orbit.reset ();
          if (m_pointer_free) {
            logic ().m_cam_mode = CAM_CHASE;
            logic ().m_look_pitch = {};
            logic ().m_look_yaw = {};
          }
        }
        sync_pointer_capture ();
        return;
      }

      if (down && k == Key::Enter && map.open () && map.painted () &&
          !logic ().m_on_moon) {
        map.search = MapSheet::Search {};
        m_heads_up.map_dragging = false;
        m_live_input.clear ();
        platform::set_text_input (true);
        return;
      }

      // The topmost screen owns Escape. Close the map before opening
      // the main menu, and never replace a world on one stray key.
      if (down && (k == Key::M || (k == Key::Escape && map.open ()))) {
        m_point.cancel_route ();
        if (k == Key::M)
          map.turn ();
        else
          map.show (MapSheet::View::Closed);
        m_heads_up.map_pointer.reset ();
        m_heads_up.map_dragging = false;
        sync_pointer_capture ();
        return;
      }
      if (down && (k == Key::Escape || (k == Key::N && !map.open ()))) {
        auto& wheel = m_heads_up.wheel;
        m_point.cancel_route ();
        wheel.main_menu (pad);
        if (k == Key::N)
          wheel.navigate (WheelAction::new_world);
        session ().clear_controls ();
        m_live_input.clear ();
        sync_pointer_capture ();
        return;
      }

      m_live_input.key (k, down, pad);
    }

    void MoppeGame::text_input (const char* utf8) {
      if (!utf8)
        return;
      if (m_heads_up.map.search) {
        m_heads_up.map.search->append (utf8);
        return;
      }
      if (m_terminal.open ()) {
        m_terminal.text_input (utf8);
        return;
      }
      if (m_phone.open ()) {
        m_phone.text_input (utf8);
        return;
      }
      if (!m_heads_up.multiplayer_open || !m_heads_up.multiplayer_editing)
        return;
      for (const unsigned char* p =
             reinterpret_cast<const unsigned char*> (utf8);
           *p != '\0' && m_heads_up.multiplayer_input.size () < 128;
           ++p) {
        if (*p >= 0x20 && *p < 0x7f)
          m_heads_up.multiplayer_input.push_back (static_cast<char> (*p));
      }
    }

    play_time_t MoppeGame::rail_frame_time () const {
      return bus_time (logic ()) + m_simulation_clock.phase ();
    }

    FrameViewInput MoppeGame::frame_view_input (float aspect) const {
      FrameSceneMode scene = FrameSceneMode::Gameplay;
      FrameCameraReading camera = {
        .position = session ().camera ().position (),
        .forward = session ().camera ().forward (),
        .view = session ().camera ().view_matrix (),
        .field_of_view = 66.0f * u::deg,
      };
      // The analytic timetable can sample between fixed physics ticks.
      // Carry the observer by exactly the same displacement as the coach.
      if (logic ().m_doing == Doing::on_the_train () ||
          logic ().m_doing == Doing::on_the_ferry ()) {
        const auto& rail = logic ().m_doing == Doing::on_the_train ()
                             ? m_places.rail
                             : m_places.lift.ferry ();
        const auto now = rail.bus_at (logic ().m_bus, bus_time (logic ()));
        const auto shown = rail.bus_at (logic ().m_bus, rail_frame_time ());
        if (now && shown) {
          const auto delta = terrain::nearest_image (
                               shown->position, now->position, rail.period ()) -
                             now->position;
          camera.position += delta;
          camera.view =
            camera.view * Mat4::translation (-delta.numerical_value_in (u::m));
        }
      }
      const bool cinematic = m_opening.active ();
      if (const std::optional<FrameCameraReading> shot = m_opening.camera ()) {
        scene = FrameSceneMode::Cinematic;
        camera = *shot;
      }
      const char* demo = moppe::environment ("MOPPE_DEMO");
      if (demo && std::string_view (demo) == "lift_bridge" &&
          m_places.lift.active ()) {
        scene = FrameSceneMode::Cinematic;
        camera.position = m_places.lift.viewpoint ();
        const auto target = m_places.rail.point (m_places.lift.centre ());
        camera.forward = direction_of (
          quantity_cast<isq::displacement> (target - camera.position));
        camera.view = Mat4::look_at (position_value (camera.position),
                                     position_value (target),
                                     Vec3 (0, 1, 0));
      }

      FrameViewInput input {
        .world = world (),
        .surface = active_surface (),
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
        .water = logic ().m_on_moon ? terrain::WaterView {}
                                    : generated_world ().water_view (),
        .base_alarm_active =
          !logic ().m_on_moon &&
          (m_rescue_cutscene.active () || m_wildfire.active_count () > 0 ||
           m_manual_fire_alarm),
      };
      if (m_air_mail) {
        input.scene = FrameSceneMode::Cinematic;
        input.selected_camera = m_air_mail->shot ().camera;
        input.cinematic_elapsed = m_air_mail->time;
        input.cinematic_motion_blur = 0.18f * proportion[one];
        input.reveal_player = true;
      } else if (m_rescue_cutscene.active ()) {
        if (const std::optional<FrameCameraReading> c =
              m_rescue_cutscene.camera (session (), world_ground ())) {
          input.selected_camera = *c;
          input.scene = FrameSceneMode::Gameplay;
          input.reveal_player = true;
          input.capture_field_of_view = c->field_of_view;
        }
      } else if (m_customizer.open () && !cinematic) {
        const auto insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt - insets.left -
          insets.right;
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt - insets.top -
          insets.bottom;
        input.selected_camera = m_customizer.camera (
          session (), world_ground (), m_customization, width, height);
        input.override_depth_of_field =
          m_customizer.focus (input.selected_camera);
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
      } else if (m_letters.filming () && scene == FrameSceneMode::Gameplay &&
                 !m_studio.camera_active () && !logic ().m_on_moon) {
        frame_letter (input);
      } else if (scene == FrameSceneMode::Gameplay && point_view () &&
                 !m_studio.camera_active ()) {
        point_focus (input);
      }
      m_studio.apply_view (input);
      return input;
    }

    void MoppeGame::update_frame_flare () {
      const FrameView frame = compose_frame_view (frame_view_input (1.0f));
      const proportion_t target =
        sun_visibility_target (frame, world (), active_surface ());
      logic ().m_flare += (target - logic ().m_flare) * 0.12f;
    }

    void MoppeGame::leave_cinematic () {
      m_opening.stop ();
      m_live_input.clear ();
      // The opening has already arrived where play takes up the view.
      session ().settle_camera (surface ());
    }

    void MoppeGame::start_air_mail () {
      const auto* fixed = moppe::environment ("MOPPE_AIR_MAIL_SEED");
      const auto seed =
        fixed
          ? static_cast<unsigned> (std::strtoul (fixed, nullptr, 10))
          : static_cast<unsigned> (
              std::chrono::steady_clock::now ().time_since_epoch ().count ());
      m_air_mail = AirMail::plan_flight (
        world_ground (), session ().subject_position (), seed);
      m_live_input.clear ();
      m_teleport_cut = true;
    }

    void MoppeGame::finish_air_mail () {
      m_air_mail.reset ();
      m_live_input.clear ();
      m_teleport_cut = true;
    }

    void MoppeGame::start_rescue_cutscene () {
      if (!m_ready)
        return;
      m_opening.stop ();
      m_way_back.stop ();
      m_interaction.withdraw ();
      m_heads_up.wheel.close ();
      m_heads_up.multiplayer_open = false;
      close_phone ();
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_live_input.clear ();
      m_rescue_cutscene.start (session (),
                               m_places.base,
                               world_ground (),
                               m_trunk_field,
                               m_wildfire,
                               m_water_cannon);
      logic ().m_garage_door_open = m_rescue_cutscene.door_open ();
      sync_pointer_capture ();
      m_teleport_cut = true;
    }

    void MoppeGame::visit_station (const BusLine& line) {
      if (line.stops ().empty ())
        return;
      if (logic ().m_on_moon)
        return_to_earth ();
      m_live_input.clear ();
      session ().clear_controls ();
      session ().set_mode (Doing::on_foot ());
      const auto& stop = line.stops ().front ();
      const auto v = direction_value (stop.forward);
      const auto sign = position (terrain::torus_position_value (stop.sign));
      const auto ground =
        destination_ground (plan (sign)).on_ground (plan (sign));
      session ().walker ().spawn (
        y_of (sign) >= y_of (ground) ? sign : ground,
        line.ferry ()
          ? stop.forward
          : unit_direction (normalized (v - Vec3 (v[2], 0, -v[0]) * .39f)));
      session ().settle_camera (surface ());
      m_teleport_cut = true;
    }

    void MoppeGame::take_way_back () {
      if (!m_ready || m_way_back.active () || !can_take_way_back (session ()))
        return;
      if (logic ().m_on_moon) {
        travel_to_moon (true);
        return;
      }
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
      m_air_mail.reset ();
      m_rescue_cutscene.stop ();
      close_phone ();
      m_phone.reset_for_new_world ();
      close_terminal ();
      m_terminal.reset_for_new_world ();
      m_manual_garage_door.reset ();
      m_manual_fire_alarm = false;
      close_multiplayer_menu ();
      m_company.forget ();
      m_way_back.stop ();
      session ().clear_controls ();
      m_live_input.clear ();
      m_interaction.withdraw ();
      m_scan = {};
      m_point = { .enabled = m_point.enabled,
                  .reel = m_point.reel,
                  .cruise = m_point.cruise };
      m_ready = false;
      m_skip_cinematic_requested = false;
      m_opening.forget ();
      m_waterfall_surface.clear ();
      m_bridges.clear ();
      m_wakes.clear ();
      m_wildfire.clear ();
      m_lunar_realm.clear_gpu ();
      if (logic ().m_on_moon)
        return_to_earth ();
      m_water_cannon.clear ();
      m_fire_hose.clear ();
      m_heli_bucket.clear ();
      m_fire_notice_age = 100.0f * u::s;
      m_drive_fall_cooldown = 12.0f * u::s;
      m_chimney_smoke_clock = 0.0f * u::s;
      m_snow_origin = {};
      m_snow_revision = 0;
      m_teleport_cut = false;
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
      m_loading.start (world (),
                       std::move (next_recipe),
                       m_renderer && m_renderer->supports_survey ());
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
