// Construction, input and view composition. The simulation clock and
// the scene selected by the play director live in game_step.cc.

#include <moppe/environment.hh>
#include <moppe/game/game.hh>
#include <moppe/game/sand_controls.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/traffic.hh>
#include <moppe/game/water_trailer.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/platform/voice.hh>
#include <moppe/profile.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/spatial/geometry.hh>

#include <chrono>
#include <cmath>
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
          m_spawn_position (this->world ().spawn_position ()),
          m_traffic (std::make_unique<TrafficBuffers> ()), m_renderer (0),
          m_capture (options.screenshot_path),
          m_record_key (options.record_key), m_ready (false) {
      m_pending_multiplayer = options.multiplayer;
      // Preserve the lenses and headings of authored recordings.
      const char* mode = moppe::environment ("MOPPE_POINT");
      const bool staged = !m_demo.options ().name.empty () ||
                          moppe::environment ("MOPPE_WALK") ||
                          moppe::environment ("MOPPE_WALK_CAMERA");
      if (!staged && !environment ("MOPPE_PHONE"))
        m_phone = Phone (game::freja_from_environment ());
      m_point.grab_reel = mode && std::string_view (mode) == "grab";
      m_point.reel =
        m_point.grab_reel || (mode && std::string_view (mode) == "reel");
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
      platform::set_pointer_captured (!pointer_free () && !overlay_open () &&
                                      (!m_ready || !logic ().m_sand.active));
    }

    void MoppeGame::open_customizer (bool startup, CustomizerScreen::Tab tab) {
      if (!m_ready)
        return;
      close_phone ();
      close_terminal ();
      dismiss_wheel ();
      m_heads_up.multiplayer_open = false;
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_way_back.stop ();
      m_opening.stop ();
      m_live_input.clear ();
      const direction_t sun = sun_direction_for (m_sky.sky ().sun_height);
      // Read the real campsite before the preview borrows the walker.
      std::optional<Pack> pack;
      if (!startup && logic ().m_doing == Doing::on_foot () &&
          !logic ().m_on_moon) {
        pack = pack_for (session (), world_ground (), surroundings ());
        pack->letters = m_letters.read ();
      }
      m_customizer.begin (session (),
                          world_ground (),
                          sun,
                          logic ().m_customization,
                          startup,
                          tab,
                          std::move (pack));
      m_company.prefer (logic ().worn_avatar ().nearest_outfit ());
      sync_pointer_capture ();
      m_teleport_cut = true;
    }

    void MoppeGame::apply_customizer_action (
      const CustomizerScreen::Action& action) {
      if (action.avatar_changed) {
        logic ().m_hiking.choose_manually ();
        m_company.prefer (logic ().m_customization.avatar.nearest_outfit ());
      }
      if (action.vehicle_changed)
        m_customizer.stage_vehicle (
          session (),
          world_ground (),
          logic ().m_customization.vehicle.starting_vehicle);
      if (action.finished) {
        m_customizer.finish (
          session (), world_ground (), logic ().m_customization);
        make_room ({}, true);
        session ().settle_camera (active_surface ());
        sync_pointer_capture ();
        m_live_input.clear ();
        m_teleport_cut = true;
        if (action.toggle_flashlight)
          logic ().m_flashlight = !logic ().m_flashlight;
        if (action.put_down != Load::none)
          for (auto& item : session ().gear)
            if (item.kind == action.put_down)
              item.put_down (session ().walker (), world_ground ().trunks);
        if (action.offer)
          take_offer (*action.offer);
        if (action.harvest) {
          pick_fruit (*action.harvest);
          open_pack (false);
        }
        if (action.sale) {
          sell_one (*action.sale);
          open_customizer (false, CustomizerScreen::Tab::Market);
        }
        if (action.letter)
          open_pack (false, { .letter = action.letter });
        if (action.use) {
          const auto use = *action.use;
          if (use == WheelAction::scan)
            start_scan (duration_t {});
          else
            equip (use);
        }
      }
    }

    bool MoppeGame::draws_cursor () const {
      return m_ready &&
             (pointer_free () || overlay_open () || logic ().m_sand.active);
    }

    MoppeGame::TouchMode MoppeGame::touch_mode () const {
      if (!draws_cursor ())
        return TouchMode::direct;
      if (m_customizer.open ())
        return TouchMode::editor;
      if (dialog_open () || logic ().m_sand.active || m_heads_up.gallery.active)
        return TouchMode::dialog;
      if (m_heads_up.map.open () || m_heads_up.map.expanded ())
        return TouchMode::chart;
      if (m_run && (m_run->view == Toboggan::View::bus ||
                    m_run->view == Toboggan::View::boat ||
                    m_run->view == Toboggan::View::ride))
        return TouchMode::direct;
      return pointing () ? TouchMode::adventure : TouchMode::direct;
    }

    void MoppeGame::cursor_position (
      std::optional<platform::CursorPosition> position) {
      // The OS can take the pointer back without a last motion event.
      if (!m_point.pad && m_cursor && !position) {
        m_point.hovering = false;
        m_point.clock_down = false;
        m_point.orbiting = false;
      }
      // A dialog can consume the release of a drag begun in the world.
      if (m_point.orbiting && overlay_open ())
        m_point.orbiting = false;
      if (position && !m_cursor && !m_point.pad) {
        m_point.x = position->x;
        m_point.y = position->y;
        m_point.mouse_time = m_point.age;
      }
      m_cursor = position;
    }

    void
    MoppeGame::pointer_move (points_t x, points_t y, points_t dx, points_t dy) {
      if (m_capture.editing_note ())
        return;
      if (m_ready && m_heads_up.wheel.outings ()) {
        m_heads_up.wheel.point (wheel_hit (x, y), false);
        return;
      }
      if (m_ready && m_heads_up.gallery.active) {
        const auto inset = platform::safe_insets ();
        auto& gallery = m_heads_up.gallery;
        if (!gallery.keyboard_aim || dx != points_t {} || dy != points_t {}) {
          gallery.keyboard_aim = false;
          gallery.aim = { x - inset.left, y - inset.top };
        }
        return;
      }
      if (m_point.pad && (dx != points_t {} || dy != points_t {}))
        leave_pad ();
      move_pointer (x, y, dx, dy);
    }

    void
    MoppeGame::move_pointer (points_t x, points_t y, points_t dx, points_t dy) {
      m_point.mouse_time = m_point.age;
      if (m_ready && logic ().m_sand.active) {
        sand_pointer (x, y);
        return;
      }
      if (m_point.orbiting && m_point.panning && dx == points_t {} &&
          dy == points_t {}) {
        // Absolute pointers can drag without relative motion events.
        dx = x - m_point.x;
        dy = y - m_point.y;
      }
      m_point.x = x;
      m_point.y = y;
      // Window creation can centre the pointer on the opening actor.
      // Let the first deliberate move or tap in play reveal a label.
      const bool touch = platform::touch_controls ();
      m_point.hovering = m_ready && !touch;
      if (dx != points_t {} || dy != points_t {})
        m_heads_up.using_gamepad = m_point.pad;
      if (m_point.orbiting) {
        m_point.orbit_travel += hypot (dx, dy);
        if (m_point.orbit_button == platform::PointerButton::Secondary &&
            m_point.orbit_travel >= 5.f * u::pt) {
          m_live_input.point_hand (0, false);
          if (m_ready)
            logic ().m_point_hold[0] = seconds_t {};
        }
      }
      if (m_ready && m_heads_up.multiplayer_open) {
        if (dx != points_t {} || dy != points_t {})
          multiplayer_point (x, y, false);
        return;
      }
      if (m_ready && m_heads_up.wheel.open ()) {
        if (m_heads_up.wheel.placing)
          m_heads_up.map_pointer = std::pair { x, y };
        else
          m_heads_up.wheel.point (wheel_hit (x, y), false);
        return;
      }
      if (m_ready && m_heads_up.map.expanded () && m_heads_up.map_dragging &&
          !m_point.orbiting) {
        const auto safe = platform::safe_insets ();
        m_heads_up.map_drag_travel += hypot (dx, dy);
        m_heads_up.navigator.drag (x - safe.left, y - safe.top, dx, dy);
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
          m_heads_up.map.drag_at (x - safe_insets.left,
                                  y - safe_insets.top,
                                  dx,
                                  dy,
                                  width,
                                  height,
                                  session ().subject_position ());
        }
        return;
      }
      if (m_ready && play_plan ().scene == PlayScene::customizer) {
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
      if (m_ready && m_point.orbiting && m_point.panning && pointing ()) {
        pan_point (dx, dy);
        return;
      }
      if (m_ready && (!pointer_free () || (pointing () && m_point.orbiting)) &&
          !m_heads_up.map.open ())
        m_live_input.look (dx, dy);
    }

    void MoppeGame::pointer_scroll (points_t x,
                                    points_t y,
                                    platform::wheel_travel_t delta) {
      if (m_capture.editing_note ())
        return;
      m_point.mouse_time = m_point.age;
      if (m_ready && logic ().m_sand.active) {
        if (logic ().m_sand.country.active)
          return;
        sand_pointer (x, y);
        sand::scroll (logic ().m_sand, delta);
        return;
      }
      if (m_ready && m_heads_up.multiplayer_open) {
        if (!m_heads_up.multiplayer_editing &&
            delta != platform::wheel_travel_t {})
          step_multiplayer (delta > platform::wheel_travel_t {} ? -1 : 1);
        return;
      }
      if (m_ready && m_heads_up.wheel.open () && !m_heads_up.wheel.placing) {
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
      if (m_ready && m_heads_up.map.expanded () && m_heads_up.on_chart (x, y) &&
          !dialog_open ()) {
        const auto safe = platform::safe_insets ();
        m_heads_up.navigator.scroll (x - safe.left, y - safe.top, delta);
        return;
      }
      if (m_ready && pointing ()) {
        const auto factor = platform::wheel_zoom (
          delta, std::exp (-.13f) * scale_factor[one], 8.f * wheel_travel[one]);
        m_point.idle = {};
        m_point.zoom =
          std::clamp (m_point.zoom * factor.numerical_value_in (one),
                      .66f * scale_factor[one],
                      max_orbit_zoom);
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
                                delta);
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
      if (m_capture.editing_note ())
        return;
      if (m_company.watching && down) {
        m_company.watching = 0;
        return;
      }
      if (m_ready && m_heads_up.wheel.outings ()) {
        if (!down)
          return;
        auto& wheel = m_heads_up.wheel;
        const auto hit = wheel_hit (x, y);
        if (button == platform::PointerButton::Secondary)
          finish_wheel ();
        else if (!m_company.link && m_trip_button.contains (x, y))
          connect_multiplayer ("");
        else if (m_play_button.contains (x, y) ||
                 m_invite_button.contains (x, y))
          start_outing (OutingId (wheel.index () + 1),
                        m_invite_button.contains (x, y));
        else if (hit.kind == ActionWheel::Hit::option)
          wheel.point (hit, false);
        else if (hit.kind == ActionWheel::Hit::outside)
          finish_wheel ();
        return;
      }
      if (m_ready && down && button == platform::PointerButton::Primary &&
          m_trip_button.contains (x, y) && outing_access ()) {
        open_outings ();
        return;
      }
      if (m_ready && m_heads_up.gallery.active) {
        if (down && button == platform::PointerButton::Primary) {
          const auto inset = platform::safe_insets ();
          if (!m_heads_up.gallery.keyboard_aim || platform::touch_controls ())
            m_heads_up.gallery.aim = { x - inset.left, y - inset.top };
          m_heads_up.gallery.fire ();
        }
        return;
      }
      // In the right-handed world frame, AvatarSkeleton arm 1 (+cross(up, fwd))
      // is the hiker's left arm and arm 0 is the right arm.
      constexpr int left_hand = 1;
      constexpr int right_hand = 0;
      if (!down) {
        if (button == platform::PointerButton::Primary)
          m_live_input.point_hand (left_hand, false);
        else if (button == platform::PointerButton::Secondary)
          m_live_input.point_hand (right_hand, false);
      }
      m_point.mouse_time = m_point.age;
      if (!down && button != platform::PointerButton::Middle) {
        if (m_point.gripping) {
          if (m_ready && m_heads_up.adventure_button &&
              m_heads_up.adventure_button->contains (x, y) && stow_grip ())
            return;
          m_point.gripping = false;
          if (m_ready)
            session ().carry = {};
          return;
        }
        if (m_point.pending_grab &&
            button == platform::PointerButton::Primary) {
          m_point.pending_grab = false;
          if (m_ready && pointing () && !overlay_open ()) {
            m_point.x = x;
            m_point.y = y;
            point_click ();
            if (m_point.pull.held)
              release_ride (x, y);
          }
          return;
        }
      }
      if (!down && button == platform::PointerButton::Primary &&
          m_point.clock_down) {
        m_point.clock_down = false;
        return;
      }
      if (m_ready && logic ().m_sand.active) {
        const auto primary = button == platform::PointerButton::Primary;
        auto& play = logic ().m_sand;
        const sand::Controls controls (m_renderer);
        if (play.country.active) {
          if (!primary)
            return;
          if (down) {
            m_point.tap_x = x;
            m_point.tap_y = y;
          }
          const auto i = controls.country_button (m_point.tap_x, m_point.tap_y);
          if (i == country::leave && down)
            focus_sand (false);
          else
            country::action (play.country, i, down);
          return;
        }
        if (primary && down && sand_exit (x, y)) {
          focus_sand (false);
        } else if (primary && down && controls.change (x, y)) {
          sand::change_tool (play);
          focus_sand (true);
        } else if (primary || button == platform::PointerButton::Secondary) {
          if (primary && play.digger.riding) {
            // A press on a lever stays captured until release, even if
            // the finger slides off it. Dragging sand ignores the strip.
            if (down) {
              m_point.tap_x = x;
              m_point.tap_y = y;
            }
            const auto lever = controls.lever (m_point.tap_x, m_point.tap_y);
            if (!down)
              m_point.tap_x = m_point.tap_y = {};
            if (lever) {
              sand::drive (play, *lever, down);
              return;
            }
            if (!down && !play.primary)
              return;
          }
          sand_pointer (x, y);
          sand::button (play, primary, down);
        }
        return;
      }
      if (down && m_ready && button == platform::PointerButton::Primary &&
          (pointing () || m_heads_up.wheel.open ())) {
        m_point.tap_x = x;
        m_point.tap_y = y;
        m_point.tap_age = {};
      }
      if (!down && button == platform::PointerButton::Primary &&
          m_point.nozzle_down) {
        m_point.nozzle_down = false;
        if (!m_ready)
          return;
        auto& play = logic ().m_riga;
        const auto tap = !play.nozzle.spray;
        play.nozzle = {};
        // Short clicks retain normal point navigation and fixture
        // actions. Never send a completed spray through the walker.
        if (tap && play.water.armed () && pointing () && !overlay_open ()) {
          m_point.x = x;
          m_point.y = y;
          point_click ();
          if (m_point.pull.held)
            release_ride (x, y);
        }
        return;
      }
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
      // A glance never gives up the route. Decide on release whether
      // the player backed out of a tree pick or just looked around.
      if (m_point.orbiting && !down && button == m_point.orbit_button) {
        m_point.orbiting = false;
        if (!m_point.panning && button == platform::PointerButton::Secondary &&
            m_point.orbit_travel < 5.f * u::pt && pointing () &&
            m_interaction.trees ())
          finish_interaction (false);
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
        else if (down && button == platform::PointerButton::Primary) {
          if (m_heads_up.wheel.placing) {
            m_heads_up.map_pointer = std::pair { x, y };
            finish_wheel (m_heads_up.wheel.selected ());
            return;
          }
          const auto hit = wheel_hit (x, y);
          // A finger has no hover. Preview another road before committing
          // to it; tap the highlighted name again for its details.
          auto& wheel = m_heads_up.wheel;
          if (platform::touch_controls () &&
              hit.kind == ActionWheel::Hit::option &&
              hit.index != wheel.index () && wheel.sheet () &&
              wheel.sheet ()->options[hit.index].board) {
            wheel.point (hit, false);
            return;
          }
          if (hit.kind == ActionWheel::Hit::outside) {
            // Consume the tap here, never walk or drive to the scenery
            // behind the menu. Back still goes up one page.
            dismiss_wheel ();
            m_live_input.clear ();
            sync_pointer_capture ();
          } else if (hit.kind == ActionWheel::Hit::depart)
            finish_interaction (true, true);
          else if (m_heads_up.wheel.point (hit, true))
            finish_wheel (m_heads_up.wheel.selected ());
        }
        return;
      }
      if (m_ready && m_run && m_run->active () && !overlay_open ()) {
        if (down && button == platform::PointerButton::Primary &&
            (!pointing () || (m_heads_up.adventure_button &&
                              m_heads_up.adventure_button->contains (x, y))))
          run_menu (Toboggan::ride);
        return;
      }
      if (m_ready && m_heads_up.map.open ())
        m_heads_up.map_pointer = std::pair { x, y };
      if (m_ready && play_plan ().scene == PlayScene::customizer &&
          m_renderer) {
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
                                              logic ().m_customization);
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
      if (down && button == platform::PointerButton::Primary && pointing () &&
          !overlay_open () && m_heads_up.adventure_button &&
          m_heads_up.adventure_button->contains (x, y)) {
        const bool driving = logic ().m_doing.way == Doing::Way::driving;
        m_heads_up.wheel.adventure_menu (driving,
                                         !driving && !logic ().m_camp.resting);
        m_live_input.clear ();
        sync_pointer_capture ();
        return;
      }
      if (m_ready && !logic ().m_game_over && !m_opening.active () &&
          m_renderer && map_button (button, down, x, y))
        return;
      if (down && m_ready && button == platform::PointerButton::Primary &&
          !overlay_open () && play_plan ().in_field () && !logic ().m_on_moon &&
          logic ().m_doing == Doing::on_foot () &&
          !session ().walker ().boarding () &&
          m_places.city.room (session ().walker ().position ()) ==
            AlpineCity::Room::pitch) {
        m_places.city.kick (session ().walker ().position (),
                            session ().walker ().heading ());
        return;
      }
      if (down && m_live_input.waving () && !overlay_open () &&
          button != platform::PointerButton::Middle && !m_point.gripping &&
          !m_point.pending_grab && !m_point.orbiting) {
        m_live_input.point_hand (
          button == platform::PointerButton::Primary ? left_hand : right_hand,
          true);
        return;
      }
      if (down && m_ready && button == platform::PointerButton::Primary &&
          !overlay_open () && !m_opening.active () && !logic ().m_game_over &&
          logic ().m_riga.water.armed () && !logic ().m_riga.water.gesture) {
        m_point.x = x;
        m_point.y = y;
        m_point.nozzle_time = {};
        if (pointing ()) {
          if (const auto label = pointed_prompt ()) {
            if (!label->action || label->action->button != Button::use) {
              point_click ();
              return;
            }
            // Pressing the spray label uses the current facing. Once
            // the pointer leaves it, aim at the garden as usual.
            m_point.nozzle_time = .165f * u::s;
          }
        }
        m_point.nozzle_down = true;
        return;
      }
      if (down && m_ready && !pointing () &&
          button == platform::PointerButton::Primary && !overlay_open () &&
          !m_opening.active () && !logic ().m_game_over) {
        // A captured mouse aims with the whole view. Beside the sand
        // tray the primary button releases it straight into tool mode.
        const auto around = surroundings ();
        const auto a = affordances (session (), surface (), &around).prompt ();
        if (a && a->verb == Affordance::Verb::visit_riga &&
            a->activity == RigaAction::sand) {
          take_offer (*a);
          return;
        }
      }
      if (down && m_ready && pointing ()) {
        m_point.hovering = !platform::touch_controls ();
        m_point.x = x;
        m_point.y = y;
        const bool primary = button == platform::PointerButton::Primary;
        const bool secondary = button == platform::PointerButton::Secondary;
        // The next ground press releases cruise even over a grabbable
        // object. Don't also start reaching for what was underneath it.
        if (primary && m_point.pull.locked) {
          if (logic ().m_doing == Doing::on_foot ()) {
            m_point.cancel_route ();
            m_point.target.reset ();
            m_point.fast = false;
          } else
            stop_ride ();
          return;
        }
        if ((primary || secondary) && !(m_point.orbiting && m_point.panning) &&
            !m_live_input.shift_held () && !m_interaction.trees () &&
            !pointed_prompt ()) {
          const auto target = grab_target ();
          if (target.load != Load::none) {
            if ((primary && m_point.orbiting &&
                 m_point.orbit_travel < 5.f * u::pt) ||
                (secondary && m_point.pending_grab)) {
              grab (target);
              return;
            }
            if (primary && !m_point.orbiting) {
              m_point.pending_grab = true;
              return;
            }
          }
        }
        if (button == platform::PointerButton::Primary) {
          if (auto hit = pointed_prompt (); hit && hit->bench_clock) {
            m_point.clock_down = true;
            return;
          }
          point_click ();
          if (!overlay_open () && !logic ().m_sand.active &&
              logic ().m_doing == Doing::on_foot () &&
              !logic ().m_camp.resting) {
            logic ().m_point_dir[left_hand] = point_hand_aim (m_point.target);
            m_live_input.point_hand (left_hand, true);
          }
        } else if (button == platform::PointerButton::Secondary ||
                   button == platform::PointerButton::Middle) {
          m_point.orbit_button = button;
          m_point.orbit_travel = {};
          // Choose once on press, so lifting Shift halfway through a
          // drag never turns a pan into an orbit. On bikes Shift skids.
          m_point.panning = logic ().m_doing == Doing::on_foot () &&
                            !m_point.pull.held &&
                            (button == platform::PointerButton::Middle ||
                             m_live_input.shift_held ());
          m_point.orbiting = true;
          if (button == platform::PointerButton::Secondary &&
              !m_point.panning && !m_interaction.trees () &&
              logic ().m_doing == Doing::on_foot () &&
              !logic ().m_camp.resting) {
            logic ().m_point_dir[right_hand] = point_hand_aim (point_target ());
            m_live_input.point_hand (right_hand, true);
          }
        }
        return;
      }
      if (down && m_ready && logic ().m_doing == Doing::on_foot () &&
          !logic ().m_game_over && !m_opening.active () &&
          !m_heads_up.map.open () && !overlay_open ()) {
        if (button == platform::PointerButton::Primary) {
          logic ().m_point_dir[left_hand].reset ();
          m_live_input.point_hand (left_hand, true);
          return;
        }
        if (button == platform::PointerButton::Secondary) {
          logic ().m_point_dir[right_hand].reset ();
          m_live_input.point_hand (right_hand, true);
          return;
        }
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
        auto& bucket = session ().firefighting ().heli_bucket;
        bucket.place (heli.point (sling_hook ()),
                      heli.velocity (),
                      logic ().m_heli_bucket_fill,
                      false);
        logic ().m_heli_bucket_dumping = false;
        logic ().m_heli_bucket_pos = bucket.position_of_bucket ();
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

    void MoppeGame::run_menu (Toboggan::Action page) {
      m_heads_up.wheel.offer (m_run->menu (page), m_heads_up.using_gamepad);
      m_live_input.clear ();
      sync_pointer_capture ();
    }

    void MoppeGame::visit_run () {
      if (!m_run)
        return;
      if (logic ().m_on_moon)
        return_to_earth ();
      m_point.cancel_route ();
      m_point.target.reset ();
      m_point.pan = {};
      session ().set_mode (Doing::on_foot ());
      auto p = m_run->site.ground ().world (-15.f * u::m, Toboggan::start);
      session ().clear_controls ();
      m_teleport_cut = true;
      m_first_play = false;
      session ().walker ().spawn (destination_ground (p).on_ground (p),
                                  m_run->site.forward);
      // The forestry road predates the trees. Clear only its footprint,
      // including trees in tiles the camera has not streamed in yet.
      const auto& site = m_run->site;
      const auto middle = site.world (displacement ({ -7, 0, -36 }));
      for (const auto& tree : m_forest.gather_trunks (middle, 46.f * u::m)) {
        const auto local = site.local (tree.root, places_period ());
        const auto z = z_of (local), x = x_of (local);
        const bool station = z < -55.f * u::m && z > -74.f * u::m &&
                             x > -22.f * u::m && x < 2.f * u::m;
        const auto across = x - Toboggan::line (z);
        const bool corridor =
          z >= Toboggan::start && z <= 1.f * u::m &&
          (abs (across) <= 4.f * u::m ||
           abs (across - Toboggan::tow_offset) <= 1.5f * u::m);
        if (!station && !corridor)
          continue;
        m_forest.mark_felled (tree.tree_index);
        m_trunk_field.remove_tree (tree.tree_index);
        if (m_renderer)
          m_renderer->remove_forest_tree (tree.tree_index);
      }
      session ().settle_camera (surface ());
      m_run->view = Toboggan::View::gate;
      run_menu (Toboggan::ride);
    }

    void MoppeGame::visit_riga (WheelAction::Kind place) {
      const auto arrive = [&] (const auto& site) {
        if (!site)
          return;
        if (logic ().m_on_moon)
          return_to_earth ();
        m_point.target.reset ();
        m_point.pan = {};
        session ().set_mode (Doing::on_foot ());
        const auto entrance =
          terrain::wrap (plan (site->arrival), places_period ());
        teleport_from_map (entrance);
        // The planner left a clear approach here. A general-purpose
        // search for dry land can put us on the other side of a fence.
        const auto feet = world_ground ().on_ground (entrance);
        session ().walker ().spawn (feet, site->facing);
        if (point_view ())
          session ().orbit = site->facing;
        session ().settle_camera (surface ());
      };
      if (place == WheelAction::fukusima)
        arrive (m_places.riga.fukusima);
      if (place == WheelAction::kalna)
        arrive (m_places.riga.kalna);
      if (place == WheelAction::hola)
        arrive (m_places.riga.hola);
    }

    void MoppeGame::travel_to_moon (bool landed_on_pad) {
      GameLogicState& state = logic ();
      mov::Helicopter& shuttle = session ().nasa_shuttle ();
      if (!state.m_on_moon) {
        state.m_earth_return_pos = shuttle.position ();
        state.m_earth_return_fwd = shuttle.forward ();
      }
      state.m_on_moon = true;
      state.m_patrol = {};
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

    ActionWheel::Hit MoppeGame::wheel_hit (points_t x, points_t y) const {
      if (!m_renderer || m_heads_up.multiplayer_open)
        return {};
      const auto safe = platform::safe_insets ();
      x -= safe.left;
      y -= safe.top;
      const auto& wheel = m_heads_up.wheel;
      const auto& nav = m_heads_up.navigator;
      if (nav.offers (wheel.sheet (), wheel.index ())) {
        const auto hit = nav.hit (x, y);
        if (hit == Navigator::Hit::depart)
          return { ActionWheel::Hit::depart };
        if (hit != Navigator::Hit::outside)
          return {};
      }
      if (wheel.reading ())
        return m_heads_up.hud.sheet_hit (wheel, x, y);
      const auto w =
        m_renderer->width_pts () * 1.f * u::pt - safe.left - safe.right;
      const auto h =
        m_renderer->height_pts () * 1.f * u::pt - safe.top - safe.bottom;
      if (wheel.page () == ActionWheel::guide)
        return wheel.hit (wheel.guide_layout (w, h), x, y);
      return wheel.hit (wheel.layout (w, h), x, y);
    }

    void MoppeGame::sandbox_visit (WheelAction action, bool swap) {
      m_way_back.stop ();
      if (logic ().m_on_moon)
        return_to_earth ();
      const auto from = driven_machine (logic ().m_doing);
      auto heading = spatial::level_dir (session ().subject_heading ());
      auto target = plan (session ().subject_position ());
      const auto& base = m_places.base;
      const auto stop = [&] (const BusLine& line) {
        const auto& s = line.stops ().front ();
        target = plan (position (terrain::torus_position_value (s.sign)));
        heading = s.forward;
      };
      switch (action.kind) {
      case WheelAction::vehicle:
        m_heads_up.last_machine = action.machine;
        if (from && *from != action.machine) {
          // Keep the rider on the road. Move the old machine to a
          // shoulder instead of dropping the incoming one in a ditch.
          const auto& avatar = logic ().m_customization.avatar;
          const auto scale = std::max (avatar.vehicle_scale (*from),
                                       avatar.vehicle_scale (action.machine));
          const auto separation = 5.f * u::m * scale.numerical_value_in (one);
          const auto side = spatial::left_of (heading);
          const auto shoulder = plan (
            spatial::moved (session ().subject_position (), side, separation));
          const auto ground = world_ground ();
          const auto water = machine_kind (*from).medium == Medium::water;
          const auto away =
            water
              ? shoulder
              : ground.open_near (
                  shoulder, 3.f * u::m, 2.f * u::m, 14.f * u::m, [&] (auto at) {
                    return length (at - target) >= separation;
                  });
          auto spot = ground.on_ground (away);
          if (water)
            spot = at_height (away,
                              std::max (y_of (spot),
                                        terrain::surface_elevation_value (
                                          ground.still_water (away)) *
                                          u::m));
          RoadsidePlace parked { .machine = spot, .heading = heading };
          if (water)
            parked.water_level = y_of (spot);
          clear_return (parked);
          set_down (session (), parked);
        }
        take_over (session (), action.machine);
        break;
      case WheelAction::rally_start:
      case WheelAction::downhill_start:
        for (const auto& run : generated_world ().trails ().downhills) {
          if (run.rally != (action.kind == WheelAction::rally_start))
            continue;
          heading = unit_direction (lift (plan_value (run.heading ())));
          target = run.points[run.start];
          // Leave the parked rally car a grid slot.
          if (run.rally && from != Machine::rally_car)
            target = target + along (run.heading (), 7.f * u::m);
          break;
        }
        break;
      case WheelAction::fire_station:
        target = plan (
          spatial::moved (base.garage.at, base.garage.forward, 17.f * u::m));
        heading = -base.garage.forward;
        break;
      case WheelAction::radar_station:
        target = plan (spatial::moved (
          base.vehicle_garage.at, base.vehicle_garage.forward, 16.f * u::m));
        heading = -base.vehicle_garage.forward;
        break;
      case WheelAction::airfield:
        heading = base.runway.forward;
        target =
          plan (spatial::moved (base.runway.start, heading, 28.f * u::m));
        break;
      case WheelAction::sauna:
        heading = m_places.sauna->forward;
        target =
          plan (spatial::moved (m_places.sauna->at, heading, -11.f * u::m));
        break;
      case WheelAction::fukusima: {
        const auto& site = *m_places.riga.fukusima;
        target = plan (site.arrival);
        heading = site.facing;
        if (m_rider_home) {
          target = m_rider_home->feet;
          heading = unit_direction (lift (plan_value (m_rider_home->out)));
        }
        break;
      }
      case WheelAction::hola: {
        const auto& site = *m_places.riga.hola;
        target = plan (site.arrival);
        heading = site.facing;
        if (swap && from && !site.driveway.empty ()) {
          target = site.driveway.back ();
          heading = site.plot.forward;
        }
        break;
      }
      case WheelAction::kalna: {
        const auto& site = *m_places.riga.kalna;
        target = plan (site.arrival);
        heading = site.facing;
        if (swap && from && site.driveway.size () >= 2) {
          target = site.driveway.back ();
          // A visitor who kept the vehicle can pull straight out.
          heading = unit_direction (
            lift (plan_value (direction_of (site.driveway.front () - target))));
        }
        break;
      }
      case WheelAction::station:
        if (m_places.rail.stops ().empty ())
          return;
        stop (m_places.rail);
        break;
      case WheelAction::ferry:
        stop (m_places.lift.ferry ());
        break;
      case WheelAction::lake:
        target = plan (*m_heads_up.skating_lake);
        break;
      case WheelAction::ski_run:
        target = plan (m_heads_up.ski_run->start);
        heading = m_heads_up.ski_run->downhill;
        break;
      default:
        return;
      }
      if (!swap)
        session ().set_mode (Doing::on_foot ());
      m_point.cancel_route ();
      m_point.target.reset ();
      m_point.pan = {};
      session ().clear_controls ();
      auto place = sandbox_arrival (
        session (), destination_ground (target), target, heading);
      // A sandbox choice still lands on the requested patch if there
      // is no conventional bay, e.g. a boat on the rally course.
      clear_return (place);
      set_down (session (), place);
      // A new place has its own bearing. The old orbit can be looking
      // back through a fence when the driver first pulls out of the bay.
      if (session ().orbit)
        session ().orbit = place.heading;
      session ().settle_camera (surface ());
      m_teleport_cut = true;
    }

    void MoppeGame::open_main_menu (bool pad) {
      std::optional<ActionWheel::WorldSettings> solo;
      if (!m_company.link)
        solo = { m_sky.sky ().clock,
                 m_sky.held_weather (),
                 m_sky.day ().pace == day_pace_t {},
                 world ().landscape };
      m_heads_up.wheel.main_menu (pad, solo);
    }

    void MoppeGame::finish_wheel (std::optional<WheelAction> action) {
      if (m_heads_up.wheel.outings ()) {
        if (action)
          start_outing (OutingId (m_heads_up.wheel.index () + 1), false);
        else {
          dismiss_wheel ();
          sync_pointer_capture ();
        }
        return;
      }
      if (m_run && m_run->active () && m_heads_up.wheel.sheet ()) {
        const int i = m_heads_up.wheel.index ();
        dismiss_wheel ();
        sync_pointer_capture ();
        if (action && i >= 0 && i < int (m_run->choices.size ())) {
          const auto choice = m_run->choices[i];
          if (choice == Toboggan::build || choice == Toboggan::operate)
            run_menu (choice);
          else
            m_run->choose (choice);
        }
        return;
      }
      if (m_heads_up.wheel.sheet ()) {
        finish_interaction (action.has_value ());
        return;
      }
      auto& wheel = m_heads_up.wheel;
      if (wheel.placing) {
        if (action && m_renderer && m_heads_up.map_pointer) {
          const auto safe = platform::safe_insets ();
          const auto [x, y] = *m_heads_up.map_pointer;
          const auto at = m_heads_up.map.pick (
            x - safe.left,
            y - safe.top,
            float (m_renderer->width_pts ()) * u::pt - safe.left - safe.right,
            float (m_renderer->height_pts ()) * u::pt - safe.top - safe.bottom,
            session ().subject_position ());
          if (!at)
            return;
          wheel.settings->landscape.pins.push_back (
            { *wheel.placing, terrain::wrap (*at, world_ground ().period ()) });
          wheel.settings->fresh = false;
        }
        wheel.placing.reset ();
        m_heads_up.map_pointer.reset ();
        m_heads_up.map.show (MapSheet::View::Closed);
        return;
      }
      if (wheel.welcome)
        action.reset ();
      else if (wheel.navigate (action)) {
        if (wheel.placing && m_renderer) {
          m_heads_up.map.show (MapSheet::View::Whole);
          m_heads_up.map_pointer =
            std::pair { .5f * m_renderer->width_pts () * u::pt,
                        .5f * m_renderer->height_pts () * u::pt };
        }
        return;
      }
      if (m_heads_up.wheel.page () == ActionWheel::world && action) {
        if (m_company.link)
          return;
        auto& settings = *m_heads_up.wheel.settings;
        if (action->kind == WheelAction::weather) {
          auto& kind = settings.weather;
          if (!kind)
            kind = SkyKind::clear;
          else if (*kind == SkyKind::storm)
            kind.reset ();
          else
            kind = static_cast<SkyKind> (int (*kind) + 1);
          m_sky.set_weather_override (kind);
        } else if (action->kind == WheelAction::season) {
          m_sky.next_season (logic ());
        } else {
          // Keep the day number, including when rounding up past midnight.
          auto hour = hours_since_midnight (logic ().m_day_hours);
          if (action->kind == WheelAction::next_hour)
            hour = std::floor (hour) + 1;
          else
            settings.frozen = action->kind == WheelAction::freeze_time;
          m_sky.set_clock_hour (
            logic (), static_cast<float> (hour) * u::h, settings.frozen);
          settings.clock = m_sky.sky ().clock;
        }
        // The solo menu stops simulation ticks, including sky updates.
        update_sky (seconds (
          static_cast<float> (seconds_into_play (logic ().m_total_time))));
        settings.weather = m_sky.held_weather ();
        return;
      }
      const auto settings = m_heads_up.wheel.settings;
      const bool swap = m_heads_up.wheel.swap ();
      const bool shortcut = wheel.page () == ActionWheel::shortcuts;
      const bool destination = wheel.page () == ActionWheel::places;
      m_heads_up.wheel.close ();
      m_live_input.clear ();
      sync_pointer_capture ();
      if (!action)
        return;
      if (shortcut) {
        // Dispatch after closing so the destination owns the next input.
        using platform::Key;
        Key key;
        switch (action->kind) {
        case WheelAction::pack:
          key = Key::I;
          break;
        case WheelAction::leave:
          key = Key::Mount;
          break;
        case WheelAction::rides:
          key = Key::Cheat;
          break;
        case WheelAction::chart:
          key = Key::M;
          break;
        case WheelAction::phone:
          key = Key::C;
          break;
        case WheelAction::pause:
          key = Key::Escape;
          break;
        case WheelAction::view:
          key = Key::Tab;
          break;
        case WheelAction::scan:
          key = Key::Q;
          break;
        default:
          return;
        }
        handle_key (key, true, false);
        handle_key (key, false, false);
        return;
      }
      if (action->kind == WheelAction::vehicle &&
          !session ().unlocked (action->machine))
        return;
      if (action->kind == WheelAction::vehicle &&
          logic ().m_equip.water_cargo.carries (action->machine)) {
        const bool boat = action->machine == Machine::boat;
        if (logic ().m_doing != Doing::driving (Machine::pickup))
          take_over (session (), Machine::pickup);
        water_trailer::notice (session (),
                               platform::touch_controls ()
                                 ? (boat ? "Boat aboard" : "Jet ski aboard")
                               : boat
                                 ? "Boat aboard - press U near open water"
                                 : "Jet ski aboard - press Z near open water");
        session ().settle_camera (active_surface ());
        return;
      }
      if ((destination && action->kind != WheelAction::cable_car) ||
          action->kind == WheelAction::vehicle)
        logic ().m_cable = {};
      if (action->kind == WheelAction::toboggan)
        return visit_run ();
      if (swap && action->kind != WheelAction::cable_car &&
          (action->kind == WheelAction::vehicle ||
           driven_machine (logic ().m_doing)))
        return sandbox_visit (*action, true);
      switch (action->kind) {
      case WheelAction::cable_car:
        return start_cable ();
      case WheelAction::fire_station:
      case WheelAction::radar_station:
      case WheelAction::airfield:
      case WheelAction::rally_start:
      case WheelAction::downhill_start:
        return sandbox_visit (*action, false);
      case WheelAction::mushroom:
      case WheelAction::football:
      case WheelAction::target:
      case WheelAction::toboggan:
      case WheelAction::bank:
      case WheelAction::jump_ramp:
      case WheelAction::raft:
      case WheelAction::kiosk:
      case WheelAction::queue:
      case WheelAction::dispatch:
      case WheelAction::egg:
      case WheelAction::inspect:
      case WheelAction::approach:
      case WheelAction::haul:
      case WheelAction::rides:
      case WheelAction::chart:
      case WheelAction::phone:
      case WheelAction::pause:
      case WheelAction::view:
      case WheelAction::scan:
      case WheelAction::leave:
      case WheelAction::mail:
      case WheelAction::basket:
      case WheelAction::sell:
      case WheelAction::pack:
      case WheelAction::hammock:
      case WheelAction::cast_line:
      case WheelAction::canteen:
      case WheelAction::skillet:
      case WheelAction::rest:
      case WheelAction::chair:
      case WheelAction::blanket:
      case WheelAction::quilt:
      case WheelAction::row:
      case WheelAction::door:
      case WheelAction::flame:
      case WheelAction::draft:
      case WheelAction::log:
      case WheelAction::ladder:
      case WheelAction::ladle:
      case WheelAction::resume:
      case WheelAction::controls:
      case WheelAction::customize:
      case WheelAction::weather:
      case WheelAction::season:
      case WheelAction::next_hour:
      case WheelAction::freeze_time:
      case WheelAction::run_time:
      case WheelAction::mountains:
      case WheelAction::forests:
      case WheelAction::snow:
      case WheelAction::lakes:
      case WheelAction::coast:
      case WheelAction::layout_seed:
      case WheelAction::places:
      case WheelAction::town:
      case WheelAction::grove:
      case WheelAction::peak:
      case WheelAction::pond:
      case WheelAction::crater:
      case WheelAction::undo:
      case WheelAction::defaults:
      case WheelAction::create_world:
      case WheelAction::back:
        break;
      case WheelAction::quit:
        m_capture.finish_video ();
        platform::request_quit ();
        break;
      case WheelAction::new_world:
        if (settings)
          m_params.landscape = settings->landscape;
        regenerate_world (!settings || settings->fresh);
        break;
      case WheelAction::vehicle:
        m_heads_up.last_machine = action->machine;
        if (logic ().m_on_moon && action->machine != Machine::nasa_shuttle)
          return_to_earth ();
        take_over (session (), action->machine);
        session ().settle_camera (active_surface ());
        break;
      case WheelAction::sauna:
        visit_sauna ();
        break;
      case WheelAction::fukusima:
      case WheelAction::kalna:
      case WheelAction::hola:
        visit_riga (action->kind);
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
      case WheelAction::skates:
      case WheelAction::boots:
      case WheelAction::pogo:
        equip (action->kind);
        break;
      }
    }

    void MoppeGame::equip (WheelAction::Kind kind) {
      auto& walker = session ().walker ();
      if (kind == WheelAction::boots)
        walker.stow_runners ();
      else if (kind == WheelAction::pogo)
        mount_pogo (session ());
      else if (winter_gear (session (), world_ground ()) == kind) {
        if (kind == WheelAction::skates)
          walker.put_on_skates (active_surface ());
        else
          walker.put_on_skis (
            active_surface (),
            world_ground ().snow_cover (plan (walker.position ())));
      }
    }

    void MoppeGame::wheel_key (platform::Key k, bool pad) {
      using platform::Key;
      auto& wheel = m_heads_up.wheel;
      wheel.controller (pad);
      if (wheel.placing && m_heads_up.map_pointer) {
        auto& [x, y] = *m_heads_up.map_pointer;
        if (k == Key::Left || k == Key::Right)
          x += (k == Key::Left ? -10.f : 10.f) * u::pt;
        else if (k == Key::Up || k == Key::Down)
          y += (k == Key::Up ? -10.f : 10.f) * u::pt;
        else if (k == Key::Escape || k == Key::Backspace ||
                 (pad && k == Key::Mount))
          finish_wheel ();
        else if (k == Key::Enter || k == Key::Space || k == Key::E)
          finish_wheel (wheel.selected ());
        return;
      }
      const bool gear = wheel.page () == ActionWheel::gear;
      const bool target = wheel.page () == ActionWheel::interact;
      if (target && wheel.reading () &&
          wheel.sheet ()->preview (wheel.index ()) && !wheel.sheet ()->route &&
          k == Key::Space) {
        finish_interaction (true, true);
        return;
      }
      if (target && k == Key::I && !pad) {
        dismiss_wheel ();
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
          using Arrow = ActionWheel::Arrow;
          wheel.arrow (up      ? Arrow::up
                       : right ? Arrow::right
                       : down  ? Arrow::down
                               : Arrow::left);
        }
        return;
      }
      if (k == Key::Escape || k == Key::Cheat || (pad && k == Key::Mount) ||
          ((gear || pad) && k == Key::B)) {
        finish_wheel ();
      } else if (!gear && (k == Key::Q || (pad && k == Key::Tab))) {
        wheel.toggle_mode ();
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
        wheel.arrow (k == Key::Right || k == Key::D ? ActionWheel::Arrow::right
                                                    : ActionWheel::Arrow::left);
      } else if (k == Key::Left) {
        wheel.advance (-1);
      } else if (k == Key::Right) {
        wheel.advance (1);
      } else if (k == Key::A || (pad && k == Key::R)) {
        wheel.change_page (-1);
      } else if (k == Key::D || k == Key::Tab || (pad && k == Key::T)) {
        wheel.change_page (1);
      } else if (!gear && k == Key::H && m_places.sauna) {
        finish_wheel (WheelAction::sauna);
      } else if (k == Key::J && wheel.destinations ().fukusima) {
        finish_wheel (WheelAction::fukusima);
      } else if (k == Key::G && wheel.destinations ().kalna) {
        finish_wheel (WheelAction::kalna);
      } else if (!gear && k == Key::L && wheel.destinations ().hola) {
        finish_wheel (WheelAction::hola);
      } else if (!gear && k == Key::T) {
        finish_wheel (WheelAction::station);
      } else if (!gear && k == Key::B && !m_places.lift.ferry ().empty ()) {
        finish_wheel (WheelAction::ferry);
      }
    }

    bool MoppeGame::pad_aiming () const {
      return m_outing == OutingId::none && m_point.pad && !dialog_open () &&
             (pointing () || m_heads_up.map.open ());
    }

    void MoppeGame::leave_pad () {
      auto& p = m_point;
      if (p.pad_press)
        pointer_button (platform::PointerButton::Primary, false, p.x, p.y);
      p.pad = p.pad_press = p.hovering = false;
      p.aim_x = p.aim_y = {};
      m_live_input.controls ({});
    }

    void MoppeGame::aim_pad (seconds_t dt) {
      auto& p = m_point;
      if (!pad_aiming () || !m_renderer)
        return;
      const auto w = display_points (m_renderer->width_pts ());
      const auto h = display_points (m_renderer->height_pts ());
      if (w < 1.f * u::pt || h < 1.f * u::pt)
        return;
      // Cross a screen in roughly a second. Small deflections need
      // sub-pixel precision for the scanner's diamonds and small objects.
      const auto distance = h * 1.35f * seconds_value (dt);
      const auto move = [distance] (control_signal_t axis) {
        const auto v = axis.numerical_value_in (one);
        return distance * (v * std::abs (v));
      };
      const auto x =
        std::clamp (p.x + move (p.aim_x), points_t {}, w - 1.f * u::pt);
      const auto y =
        std::clamp (p.y - move (p.aim_y), points_t {}, h - 1.f * u::pt);
      if (x != p.x || y != p.y || !p.hovering) {
        // Absolute motion keeps the gamepad prompts and maps to the
        // same world ray as a mouse. Map drags also need the delta.
        move_pointer (x, y, x - p.x, y - p.y);
      }
    }

    void MoppeGame::gamepad_key (platform::Key k, bool down) {
      if (m_capture.editing_note ()) {
        handle_key (k, down, true);
        return;
      }
      using platform::Key;
      auto& p = m_point;
      if (k == Key::L) {
        if (!down || !m_ready || logic ().m_game_over || !m_renderer ||
            !can_point () || !play_plan ().in_field () || overlay_open ())
          return;
        if (p.pad) {
          leave_pad ();
          m_release_stick = true;
          return;
        }
        if (!point_view ())
          handle_key (Key::L, true, true);
        if (!pointing ())
          return;
        p.orbiting = false;
        m_live_input.clear ();
        m_heads_up.using_gamepad = p.pad = p.hovering = true;
        p.x = .5f * display_points (m_renderer->width_pts ());
        p.y = .5f * display_points (m_renderer->height_pts ());
        p.mouse_time = p.age;
        p.pad_hint = p.age + 6.f * u::s;
        return;
      }
      // A press belongs to its original target even if a wheel has
      // opened or the player has mounted in the meantime.
      if (k == Key::E && !down && p.pad_press) {
        p.pad_press = false;
        pointer_button (platform::PointerButton::Primary, false, p.x, p.y);
        return;
      }
      if (down && pad_aiming ()) {
        m_heads_up.using_gamepad = true;
        if (k == Key::E) {
          p.pad_press = true;
          pointer_button (platform::PointerButton::Primary, true, p.x, p.y);
          if (m_heads_up.wheel.open ())
            m_heads_up.wheel.controller (true);
          return;
        }
        if (k == Key::Mount) {
          if (m_heads_up.map.open () || m_heads_up.map.expanded ())
            handle_key (Key::Escape, true, true);
          else if (m_interaction.trees ())
            finish_interaction (false);
          else {
            p.cancel_route ();
            p.target.reset ();
            leave_pad ();
            m_release_stick = true;
          }
          return;
        }
        if (k == Key::R || k == Key::T) {
          pointer_scroll (
            p.x, p.y, (k == Key::T ? 1.f : -1.f) * wheel_travel[one]);
          return;
        }
        if (k == Key::Tab || k == Key::Space) {
          if (!m_heads_up.map.open ())
            handle_key (k == Key::Tab ? Key::Q : Key::I, true, true);
          return;
        }
      }
      handle_key (k, down, true);
    }

    void MoppeGame::controls (const platform::ControlState& state) {
      if (!m_ready || logic ().m_game_over || m_capture.editing_note ())
        return;
      if (state.steer != control_signal_t {} ||
          state.drive != control_signal_t {} ||
          state.look_x != control_signal_t {} ||
          state.look_y != control_signal_t {})
        m_heads_up.using_gamepad = !platform::touch_controls ();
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
      m_point.aim_x = m_point.aim_y = {};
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
      if (pad_aiming ()) {
        m_point.aim_x = state.steer;
        m_point.aim_y = state.drive;
        m_live_input.controls (
          { .look_x = state.look_x, .look_y = state.look_y });
        return;
      }
      m_live_input.controls (state);
    }

    void MoppeGame::key (platform::Key k, bool down) {
      handle_key (k, down, false);
    }

    void MoppeGame::handle_key (platform::Key k, bool down, bool pad) {
      using platform::Key;
      // The desktop host owns push-to-talk. Don't also cycle the camera.
      if (k == Key::F5 && platform::voice && m_company.link)
        return;
      // A menu opened during a run must not swallow Alex's release.
      if (!pad && !down && m_places.city.paired ())
        m_places.city.partner_key (k, false);
      if (k == Key::O && !down) {
        m_live_input.key (k, false);
        m_sun_focus = {};
        return;
      }
      if (m_capture.editing_note ()) {
        if (down && m_capture.note_key (k)) {
          platform::set_text_input (false);
          sync_pointer_capture ();
        }
        return;
      }
      if (down && k != Key::Screenshot && k != Key::Record) {
        if (!pad && m_point.pad)
          leave_pad ();
        m_heads_up.using_gamepad = pad;
      }

      if (!m_ready) {
        if (k == Key::Space && down)
          m_skip_cinematic_requested = true;
        else if (k == Key::Escape && down)
          platform::request_quit ();
        return;
      }

      auto& dial = m_heads_up.wheel;
      if (dial.outings () && k != Key::Screenshot && k != Key::Record) {
        if (down && (k == Key::J || (pad && k == Key::Space)))
          start_outing (OutingId (dial.index () + 1), true);
        else if (down && k == Key::Tab && !m_company.link)
          connect_multiplayer ("");
        else if (down)
          wheel_key (k, pad);
        return;
      }
      if (down &&
          (k == Key::Four ||
           (pad && k == Key::Space &&
            (dial.menu_open () ||
             (m_heads_up.multiplayer_open && m_inviter))) ||
           (pad && k == Key::Escape &&
            (m_outing != OutingId::none || m_inviter))) &&
          outing_access ()) {
        open_outings ();
        return;
      }
      if (k == Key::CycleCamera) {
        if (down && play_plan ().in_field () && !overlay_open ()) {
          const bool starting = !m_company.watching;
          m_company.cycle_camera ();
          if (starting && !m_company.watching)
            open_multiplayer_menu ();
        }
        return;
      }
      if (down && m_company.watching && k != Key::Screenshot &&
          k != Key::Record) {
        m_company.watching = 0;
        if (k == Key::Escape)
          return;
      }

      auto& gallery = m_heads_up.gallery;
      const auto centre_aim = [&] {
        gallery.keys = {};
        gallery.keyboard_aim = true;
        if (m_renderer) {
          const auto inset = platform::safe_insets ();
          gallery.width = display_points (m_renderer->width_pts ()) -
                          inset.left - inset.right;
          gallery.height = display_points (m_renderer->height_pts ()) -
                           inset.top - inset.bottom;
        }
        gallery.aim = { gallery.width / 2.f, gallery.height / 2.f };
      };
      if (!pad && down && k == Key::Tab && m_live_input.shift_held () &&
          (gallery.active ||
           (!overlay_open () && !m_opening.active () &&
            !logic ().m_sand.active && !logic ().m_game_over))) {
        const bool switching = gallery.active;
        gallery.equip ();
        if (!switching) {
          m_live_input.clear ();
          m_live_input.key (Key::Shift, true);
          m_point.orbiting = false;
          centre_aim ();
        }
        sync_pointer_capture ();
        return;
      }
      if (gallery.active && k != Key::Screenshot && k != Key::Record) {
        if (k == Key::Up)
          gallery.keys.up = down;
        if (k == Key::Down)
          gallery.keys.down = down;
        if (k == Key::Left)
          gallery.keys.left = down;
        if (k == Key::Right)
          gallery.keys.right = down;
        if (k == Key::Shift || k == Key::W || k == Key::A || k == Key::S ||
            k == Key::D)
          m_live_input.key (k, down, pad);
        if (down && k == Key::G && !logic ().m_on_moon) {
          session ().set_mode (Doing::on_foot ());
          travel_to (plan (gallery.line));
          session ().walker ().spawn (gallery.line,
                                      unit_direction (Vec3 (0, 0, 1)));
          session ().orbit.reset ();
          logic ().m_look_yaw = {};
          logic ().m_look_pitch = {};
          logic ().m_cam_mode = CAM_HELMET;
          m_live_input.clear ();
          session ().clear_controls ();
          session ().settle_camera (surface ());
          centre_aim ();
          sync_pointer_capture ();
          m_teleport_cut = true;
        }
        if (down && k == Key::R)
          gallery.reset ();
        if (down && (k == Key::Space || (pad && k == Key::E)))
          gallery.fire ();
        if (down && (k == Key::Escape || (pad && k == Key::Mount))) {
          gallery.active = false;
          if (m_outing == OutingId::sun)
            logic ().m_cam_mode = CAM_CHASE;
          m_live_input.clear ();
          sync_pointer_capture ();
        }
        return;
      }

      if (logic ().m_sand.active && k != Key::Screenshot && k != Key::Record) {
        auto& play = logic ().m_sand;
        if (play.country.active) {
          if ((k == Key::Escape || (pad && k == Key::Mount)) && down)
            focus_sand (false);
          else
            for (int i = 0; i < country::leave; ++i)
              if ((pad ? sand::country_pad_keys : sand::country_keys)[i] == k)
                country::action (play.country, i, down);
          return;
        }
        if ((k == Key::Mount && !play.digger.riding) || k == Key::Tab) {
          if (down) {
            sand::change_tool (play);
            focus_sand (true);
          }
          return;
        }
        if (play.digger.riding) {
          if (const auto lever = sand::lever_key (k))
            sand::drive (play, *lever, down);
          else if (down && (k == Key::Escape || k == Key::Mount || k == Key::E))
            focus_sand (false);
          return;
        }
        if (!down)
          return;
        const auto walk = k == Key::W || k == Key::A || k == Key::S ||
                          k == Key::D || k == Key::Up || k == Key::Down;
        if (walk || k == Key::Escape)
          focus_sand (false);
        if (!walk)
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

      const auto scene = play_plan ().scene;
      if (scene == PlayScene::air_mail) {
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
          WildfireSystem::Survey survey;
          const auto fires =
            session ().firefighting ().wildfire.active_clusters (map.period (),
                                                                 survey);
          const auto marks = m_heads_up.map_marks (hud_world (), fires);
          if (const auto match = search->find (marks)) {
            const auto target =
              terrain::plan (match->mark.position)
                .point_for (terrain::world_plan_origin,
                            plan (session ().subject_position ()),
                            map.period ());
            if (k == Key::Enter) {
              mark_destination (target, match->mark.name);
              const auto& preview = m_heads_up.navigator.draft;
              if (preview && preview->plan.route)
                map.show_route (preview->from, *preview->plan.route);
              else
                map.focus (target, 1650.f * u::m);
            } else {
              map.set_waypoint (target, match->mark.name);
              update_destination (true);
            }
            close_map_search ();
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

      // Keep the same room reachable from outing controls, too.
      if (k == Key::J && down &&
          (!m_heads_up.wheel.open () || m_heads_up.wheel.sheet ())) {
        if (m_heads_up.multiplayer_open)
          close_multiplayer_menu ();
        else
          open_multiplayer_menu ();
        return;
      }

      // Reading a sign from the saddle brakes the machine. The arrow
      // keys and stick browse the directions. WASD still rides away.
      if (down && !pad && m_heads_up.wheel.sheet () &&
          (k == Key::W || k == Key::S || k == Key::A || k == Key::D))
        keep_sheet (Interaction::Controls {
          .riding = logic ().m_doing != Doing::on_foot (), .manual = true });
      if (m_heads_up.wheel.open () && k != Key::Screenshot &&
          k != Key::Record) {
        if (down)
          wheel_key (k, pad);
        return;
      }

      if (m_run && m_run->active () && !overlay_open () &&
          k != Key::Screenshot && k != Key::Record) {
        if (down && (k == Key::Space || k == Key::E || k == Key::Mount ||
                     k == Key::I || k == Key::Escape || k == Key::Cheat))
          run_menu (Toboggan::ride);
        else
          m_live_input.key (k, down);
        return;
      }
      if (down && !overlay_open () && sauna_key (k, pad))
        return;
      if (down && m_interaction.trees ()) {
        if (k == Key::Escape || k == Key::Backspace) {
          finish_interaction (false);
          return;
        }
        if (k == Key::Q || k == Key::L || k == Key::M || k == Key::G)
          m_interaction.withdraw ();
      }

      // A bite, a hot pan and an airborne parachute cannot wait for
      // key-up. The gamepad and touch buttons have no wave keys either.
      const bool free = play_plan ().in_field () && !overlay_open () &&
                        logic ().m_doing == Doing::on_foot () &&
                        !logic ().m_camp.resting && !logic ().m_sauna.busy () &&
                        !m_point.gripping && !m_point.pending_grab &&
                        !session ().carry.carried_by;
      if (down && !pad && free && !logic ().m_on_moon &&
          (m_places.city.paired () || k == Key::Enter) &&
          m_places.city.room (session ().walker ().position ()) ==
            AlpineCity::Room::pitch &&
          m_places.city.partner_key (k, down)) {
        m_live_input.clear_arrows ();
        return;
      }
      if (free && k == Key::E && !logic ().m_on_moon) {
        if (logic ().m_cable.action != CableCar::none) {
          if (down)
            logic ().m_cable.pressed = true;
          return;
        }
        auto& walker = session ().walker ();
        const auto room = m_places.city.room (walker.position ());
        if (room == AlpineCity::Room::lobby ||
            room == AlpineCity::Room::landing ||
            room == AlpineCity::Room::vent || room == AlpineCity::Room::suite) {
          if (!down)
            return;
          auto& city = m_places.city;
          if (room == AlpineCity::Room::suite && city.guest () &&
              city.hunt () == AlpineCity::Hunt::idle) {
            logic ().m_body.sleep (28800.f * u::s);
            logic ().m_day_hours += 8.0 * u::h;
          } else if (room == AlpineCity::Room::lobby ||
                     room == AlpineCity::Room::landing ||
                     city.hunt () == AlpineCity::Hunt::found ||
                     city.hunt () == AlpineCity::Hunt::hidden) {
            city.hotel_lift (walker, m_live_input.shift_held ());
            session ().settle_camera (surface ());
          }
          return;
        }
        if (room == AlpineCity::Room::skatepark || walker.boarding ()) {
          if (down) {
            if (walker.boarding ())
              walker.stow_runners ();
            else
              walker.put_on_board ();
          }
          return;
        }
        if (room == AlpineCity::Room::pitch) {
          if (down)
            m_places.city.kick (walker.position (), walker.heading ());
          return;
        }
      }
      if (free && k == Key::E && m_meal != Meal::outside) {
        if (!down)
          return;
        if (m_meal == Meal::menu) {
          m_funghi =
            m_live_input.shift_held () && logic ().m_basket.total () > 0;
          m_meal = Meal::baking;
          m_oven = 4.f * u::s;
        } else if (m_meal == Meal::pizza) {
          logic ().m_body.eat ((m_funghi ? .55f : .45f) * proportion[one]);
          m_meal = Meal::finished;
        }
        return;
      }
      if (!pad && (k == Key::Q || k == Key::E)) {
        const int side = k == Key::Q ? 1 : 0;
        if (!down) {
          if (m_live_input.tapped (side) && free) {
            if (k == Key::Q)
              start_scan (duration_t {});
            else if (!logic ().m_on_moon && m_places.city.conversation ())
              m_places.city.talk ();
            else
              m_live_input.key (Key::E, true);
          }
        } else if (free && !platform::touch_controls () &&
                   !session ().walker ().on_runners () &&
                   session ().walker ().grounded () && !logic ().m_on_moon &&
                   !logic ().m_camp.pan.on &&
                   !line_out (logic ().m_fishing.line) &&
                   !logic ().m_fire_hose && !session ().hauling () &&
                   !logic ().m_riga.water.armed () && !m_interaction.trees ()) {
          if (m_point.pull.held) {
            m_point.cancel_route ();
            m_point.target.reset ();
          }
          m_live_input.wave_key (side);
          return;
        }
      }
      if (free && down && k == Key::K && !logic ().m_on_moon) {
        logic ().m_flashlight = !logic ().m_flashlight;
        return;
      }
      if (free && down && k == Key::Z) {
        m_point.cancel_route ();
        m_point.target.reset ();
        m_live_input.key (k, true);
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
        m_capture.request_snapshot (m_live_input.shift_held () &&
                                    m_heads_up.hud.font ());
        return;
      }

      // V starts a video of what is on screen, and V again ends it, when
      // enabled at launch (--record-key or MOPPE_RECORD_KEY=1).
      if (k == Key::Record && down) {
        if (m_record_key)
          m_capture.toggle_clip ();
        return;
      }
      if (scene == PlayScene::opening) {
        if (k == Key::Escape && down) {
          m_capture.finish_video ();
          platform::request_quit ();
        } else
          m_live_input.cinematic_key (k, down);
        return;
      }

      if (scene == PlayScene::rescue) {
        if ((k == Key::Space || k == Key::Escape || k == Key::Enter) && down) {
          m_rescue_cutscene.finish (session (), world_ground (), m_trunk_field);
          logic ().m_garage_door_open = 1.0f * proportion[one];
          m_teleport_cut = true;
          m_live_input.clear ();
        }
        return;
      }

      if (scene == PlayScene::customizer) {
        const CustomizerScreen::Action action =
          m_customizer.handle_key (k, down, logic ().m_customization);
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

      if (down && !overlay_open () && (k == Key::U || k == Key::Z) &&
          driven_machine (logic ().m_doing) == Machine::pickup) {
        water_trailer::toggle (session (),
                               world_ground (),
                               k == Key::U ? Machine::boat : Machine::jet_ski);
        return;
      }
      if (k == Key::X && down && m_live_input.shift_held () &&
          !m_heads_up.multiplayer_open && !m_heads_up.map.open ()) {
        m_heads_up.hud.toggle_clock ();
        return;
      }

      if ((k == Key::X || k == Key::Y) && down &&
          !m_heads_up.multiplayer_open && !m_heads_up.wheel.open ()) {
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
            open_main_menu (pad);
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
      const bool plan_key =
        k == Key::Enter && !map.expanded () && !dialog_open ();
      if ((k == Key::I || plan_key) && down && way == Doing::Way::foot &&
          !map.open () && !m_way_back.active () && !logic ().m_on_moon) {
        if (m_point.gripping && k == Key::I && stow_grip ())
          return;
        open_pack (pad, { .plan = plan_key });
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
              .ski_run = m_heads_up.ski_run.has_value (),
              .toboggan = m_run.has_value (),
              .sauna = m_places.sauna.has_value (),
              .fukusima = m_places.riga.fukusima.has_value (),
              .kalna = m_places.riga.kalna.has_value (),
              .hola = m_places.riga.hola.has_value (),
              .radar = m_places.base.vehicle_garage.valid,
              .fire = m_places.base.garage.valid,
              .airfield = m_places.base.runway.valid,
              .rally =
                std::ranges::any_of (generated_world ().trails ().downhills,
                                     [] (const auto& r) { return r.rally; }),
              .downhill =
                std::ranges::any_of (generated_world ().trails ().downhills,
                                     [] (const auto& r) { return !r.rally; }),
              .driving = way == Doing::Way::driving,
              .badges = session ().badges () });
        m_heads_up.wheel.controller (pad);
        m_live_input.clear ();
        sync_pointer_capture ();
        return;
      }

      if (down && way == Doing::Way::driving &&
          machine_kind (logic ().m_doing.machine).medium == Medium::land &&
          (k == Key::One || k == Key::Two || k == Key::Three)) {
        m_point.pace = k == Key::One   ? RidePace::amble
                       : k == Key::Two ? RidePace::cruise
                                       : RidePace::brisk;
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
        logic ().m_point_dir = {};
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

      // M enlarges the navigator. Enter unfolds the atlas. Pressing
      // either M or Escape there returns to the corner first.
      if (down && k == Key::Enter && map.expanded () && !dialog_open ()) {
        if (!(logic ().m_camp.resting ||
              logic ().m_doing == Doing::on_market_run () ||
              logic ().m_hospitality.carrying) ||
            !m_heads_up.market_map (hud_world ()))
          map.show (MapSheet::View::Whole);
        m_heads_up.map_dragging = false;
        m_heads_up.map_pointer.reset ();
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
      if (down && (k == Key::M ||
                   (k == Key::Escape && (map.open () || map.expanded ())))) {
        if (m_point.pull.held)
          release_ride (m_point.x, m_point.y);
        m_point.orbiting = false;
        map.turn ();
        if (map.expanded ())
          update_destination (true);
        m_heads_up.map_pointer.reset ();
        m_heads_up.map_dragging = false;
        sync_pointer_capture ();
        return;
      }
      if (down && (k == Key::Escape || (k == Key::N && !map.open ()))) {
        auto& wheel = m_heads_up.wheel;
        m_point.cancel_route ();
        open_main_menu (pad);
        if (k == Key::N)
          wheel.navigate (WheelAction::new_world);
        session ().clear_controls ();
        m_live_input.clear ();
        sync_pointer_capture ();
        return;
      }

      if (k != Key::Z)
        m_live_input.key (k, down, pad);
    }

    void MoppeGame::text_input (const char* utf8) {
      if (!utf8)
        return;
      if (m_capture.editing_note ()) {
        m_capture.note_text (utf8);
        return;
      }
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

    bool MoppeGame::using_spyglass () const {
      return m_live_input.spyglass () && !overlay_open () &&
             logic ().m_doing == Doing::on_foot () && !logic ().m_game_over &&
             !logic ().m_camp.resting && !logic ().m_sauna.busy () &&
             !logic ().m_sand.active && !session ().walker ().swimming () &&
             !m_studio.camera_active () && play_plan ().in_field ();
    }

    FrameViewInput MoppeGame::frame_view_input (float aspect) const {
      FrameSceneMode scene = FrameSceneMode::Gameplay;
      FrameCameraReading camera = {
        .position = session ().camera ().position (),
        .forward = session ().camera ().forward (),
        .view = session ().camera ().view_matrix (),
        .field_of_view = 66.0f * u::deg,
        .eye_residual = session ().camera ().view_remainder (),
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
      const auto selected = play_plan ().scene;
      const bool cinematic = selected == PlayScene::opening;
      if (cinematic) {
        if (const auto shot = m_opening.camera ()) {
          scene = FrameSceneMode::Cinematic;
          camera = *shot;
        }
      }
      const std::string_view demo = m_demo.options ().name;
      if (demo == "farewell" && !m_places.lift.ferry ().empty ()) {
        scene = FrameSceneMode::Cinematic;
        const auto boat =
          *m_places.lift.ferry ().bus_at (0, rail_frame_time ());
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto side = unit_direction (
          cross (direction_value (up), direction_value (boat.forward)));
        const position_t target =
          boat.position + quantity_cast<isq::position_vector> (
                            along (up, 2.1f * u::m) -
                            along (boat.forward, z_of (ferry_rider_seat ())));
        camera.position =
          target + quantity_cast<isq::position_vector> (
                     along (side, .8f * u::m) + along (up, .32f * u::m) -
                     along (boat.forward, 2.1f * u::m));
        camera.eye_residual = {};
        camera.forward = direction_of (
          quantity_cast<isq::displacement> (target - camera.position));
        camera.view = Mat4::look_at (position_value (camera.position),
                                     position_value (target),
                                     direction_value (up));
      }
      if (demo == "lift_bridge" && m_places.lift.active ()) {
        scene = FrameSceneMode::Cinematic;
        camera.position = m_places.lift.viewpoint ();
        camera.eye_residual = {};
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
          !cinematic ? m_capture_camera.lens (aspect * aspect_ratio[one])
                     : std::nullopt,
        .sky = m_sky.sky (),
        .water = logic ().m_on_moon ? terrain::WaterView {}
                                    : generated_world ().water_view (),
        .base_alarm_active =
          !logic ().m_on_moon &&
          (m_rescue_cutscene.active () ||
           session ().firefighting ().wildfire.active_count () > 0 ||
           m_manual_fire_alarm),
      };
      if (const auto depth = m_capture_camera.portrait_distance ();
          depth && !cinematic && input.capture_field_of_view) {
        // The far blur starts at 1.85 times focus. Keep both the
        // projecting bill and the bag inside the sharp interval.
        input.override_depth_of_field = FrameDepthOfField {
          .focus_distance = .675f * *depth,
          .max_blur = 7.5f * u::pt,
          .far_strength = 1.f * proportion[one],
        };
      }
      if (selected == PlayScene::air_mail) {
        input.scene = FrameSceneMode::Cinematic;
        input.selected_camera = m_air_mail->shot ().camera;
        input.cinematic_elapsed = m_air_mail->time;
        input.cinematic_motion_blur = 0.18f * proportion[one];
        input.reveal_player = true;
      } else if (selected == PlayScene::rescue) {
        if (const std::optional<FrameCameraReading> c =
              m_rescue_cutscene.camera (session (), world_ground ())) {
          input.selected_camera = *c;
          input.scene = FrameSceneMode::Gameplay;
          input.reveal_player = true;
          input.capture_field_of_view = c->field_of_view;
        }
      } else if (selected == PlayScene::customizer) {
        const auto insets = platform::safe_insets ();
        const points_t width =
          static_cast<float> (m_renderer->width_pts ()) * u::pt - insets.left -
          insets.right;
        const points_t height =
          static_cast<float> (m_renderer->height_pts ()) * u::pt - insets.top -
          insets.bottom;
        input.selected_camera = m_customizer.camera (
          session (), world_ground (), logic ().m_customization, width, height);
        input.override_depth_of_field = m_customizer.focus (
          input.selected_camera, logic ().m_customization.avatar.scale ());
        input.scene = FrameSceneMode::Gameplay;
        input.reveal_player = true;
        input.capture_field_of_view = input.selected_camera.field_of_view;
      } else if (selected == PlayScene::return_trip) {
        camera.field_of_view = gameplay_field_of_view (input);
        input.selected_camera = camera;
        input.scene = FrameSceneMode::Cinematic;
        input.cinematic_motion_blur = m_way_back.motion_blur ();
        input.reveal_player = true;
        input.capture_field_of_view = std::nullopt;
      } else if (scene == FrameSceneMode::Gameplay &&
                 selected == PlayScene::letter) {
        frame_letter (input);
      } else if (scene == FrameSceneMode::Gameplay &&
                 selected == PlayScene::point) {
        point_focus (input);
        if (m_point.cruise && m_point.intro > seconds_t {})
          frame_cruise (input);
      }
      if (scene == FrameSceneMode::Gameplay && !logic ().m_on_moon &&
          (selected == PlayScene::point || selected == PlayScene::field))
        frame_sauna (input);
      if (scene == FrameSceneMode::Gameplay && !logic ().m_on_moon)
        yard_camera (input, aspect * aspect_ratio[one]);
      const auto& avatar = logic ().m_customization.avatar;
      const auto driven = driven_machine (logic ().m_doing);
      const bool play_view =
        (selected == PlayScene::field || selected == PlayScene::point) &&
        !input.capture_field_of_view && !input.hide_player &&
        !input.reveal_player;
      if (avatar.size != AvatarSize::Normal &&
          (play_view || selected == PlayScene::return_trip) &&
          (driven || logic ().m_doing == Doing::on_foot ())) {
        const auto size =
          (driven ? avatar.vehicle_scale (*driven) : avatar.scale ())
            .numerical_value_in (one);
        const auto pivot = session ().subject_position ();
        auto& eye = input.selected_camera;
        const auto before = eye.position;
        eye.position = pivot + (before - pivot) * size;
        const auto floor =
          y_of (world_ground ().on_ground (plan (eye.position)));
        eye.position =
          at_height (plan (eye.position),
                     std::max (y_of (eye.position), floor + .1f * u::m));
        eye.eye_residual *= size;
        eye.view = eye.view * Mat4::translation (position_value (before) -
                                                 position_value (eye.position));
      }
      const bool glass = using_spyglass ();
      const auto room =
        play_view && !logic ().m_on_moon &&
            logic ().m_doing == Doing::on_foot ()
          ? m_places.city.room (session ().walker ().position ())
          : AlpineCity::Room::outside;
      const bool sport =
        room == AlpineCity::Room::pitch || room == AlpineCity::Room::skatepark;
      if (glass || room != AlpineCity::Room::outside) {
        const auto& walker = session ().walker ();
        const auto ahead = direction_value (walker.heading ());
        const Vec3 up (0, 1, 0);
        const auto gaze = Quaternion::rotate (
          ahead, cross (ahead, up), radians_t (logic ().m_look_pitch));
        auto& lens = input.selected_camera;
        lens.position =
          walker.position () + (walker.eye_position () - walker.position ()) *
                                 avatar.scale ().numerical_value_in (one);
        lens.eye_residual = {};
        lens.forward = unit_direction (gaze);
        if (sport && !glass) {
          const auto target = at_height (
            plan (walker.position ()), y_of (walker.position ()) + .75f * u::m);
          lens.position =
            m_places.city.sports_camera (walker.position (), walker.heading ());
          lens.forward = unit_direction (
            normalized (position_value (target) -
                        position_value (lens.position) + ahead * 1.2f));
          if (room == AlpineCity::Room::pitch && m_places.city.paired ())
            lens.forward = unit_direction (normalized (
              direction_value (m_places.city.pitch_forward ()) * .68f - up));
        }
        lens.view =
          Mat4::look_at (Vec3 (), direction_value (lens.forward), up) *
          Mat4::translation (-position_value (lens.position));
        // Keep the ring in view when the lens is over the tinder.
        const auto focus = m_sun_focus > seconds_t {} ? 42.f : 14.f;
        input.capture_field_of_view = (glass ? focus : 78.f) * u::deg;
        input.hide_player = glass || !sport;
      }
      // Scale the landing view, not the flight path across the world.
      if (selected == PlayScene::return_trip)
        input.selected_camera =
          m_way_back.camera (input.selected_camera, world_ground ());
      if (logic ().m_cable.line.outing && !logic ().m_on_moon &&
          (selected == PlayScene::field || selected == PlayScene::point))
        logic ().m_cable.compose (input);
      if (m_run && m_run->active ())
        m_run->frame (input);
      m_studio.apply_view (input);
      return input;
    }

    void MoppeGame::update_frame_flare (seconds_t dt) {
      const FrameView frame = compose_frame_view (frame_view_input (1.0f));
      const proportion_t target =
        sun_visibility_target (frame, world (), active_surface ());
      logic ().m_flare += (target - logic ().m_flare) * 0.12f;
      if (dt <= seconds_t {})
        return;
      m_afterimage = std::max (seconds_t {}, m_afterimage - dt);
      const auto previous = m_sun_focus;
      m_sun_focus = {};
      const auto gaze = m_sun_gaze;
      m_sun_gaze = {};
      if (!play_plan ().in_field () || overlay_open () ||
          logic ().m_doing != Doing::on_foot () || logic ().m_on_moon ||
          logic ().m_camp.resting || m_studio.camera_active ())
        return;
      const auto& sun = m_sky.sky ().sun;
      const auto elevation = direction_value (sun)[1];
      const auto& weather = logic ().m_weather;
      // A clear sky allows up to 30% cloud cover. Below that the lens
      // gets full beam strength, attenuated by the longer path at low sun.
      const auto beam =
        std::min (1.f, target.numerical_value_in (one) / .805f) *
        weather.sunlight.numerical_value_in (one) *
        std::clamp (elevation / .45f, 0.f, 1.f);
      const auto forward = direction_value (frame.camera.frame_forward);
      const bool staring = dot (forward, direction_value (sun)) >= .99939f;
      const auto& walker = session ().walker ();
      if (beam < .18f || (!staring && !using_spyglass ()) ||
          m_places.city.room (walker.position ()) != AlpineCity::Room::outside)
        return;

      // Trace incoming sunlight from the tinder, not the player's eyes.
      auto source = frame.camera.position;
      const auto& camp = logic ().m_camp;
      if (!staring) {
        if (camp.fire || !walker.grounded () || forward[1] >= 0.f ||
            weather.rain > scale_factor_t {})
          return;
        auto hearth = hearth_at_hand (m_places.layout, walker.position ());
        if (hearth_laid (camp) &&
            (camp.hearth - walker.position ()).magnitude () < 1.6f * u::m)
          hearth = camp.hearth;
        if (!hearth ||
            (*hearth - walker.position ()).magnitude () > 1.6f * u::m ||
            y_of (*hearth) >= y_of (source) ||
            dot (forward, normalized (displacement_value (*hearth - source))) <
              .9962f ||
            fire_at_hand (session (), surroundings ()))
          return;
        source = *hearth;
      }
      if (m_trunk_field.cast_mover (
            source, {}, {}, .04f * u::m, along (sun, 90.f * u::m)) <
          1.f * proportion[one])
        return;
      // The distant flare probe starts at 90 m. Check the local ridge too.
      for (int i = 1; i < 45; ++i) {
        const auto p = spatial::moved (source, along (sun, (2.f * i) * u::m));
        if (y_of (world_ground ().on_ground (plan (p))) > y_of (p))
          return;
      }
      if (staring) {
        m_sun_gaze = gaze + dt * beam * (using_spyglass () ? 3.f : 1.f);
        if (m_sun_gaze >= 6.f * u::s) {
          if (gaze < 6.f * u::s)
            logic ().m_health = std::max (
              1.f * health[one], logic ().m_health - 15.f * health[one]);
          m_afterimage = 8.f * u::s;
        }
        return;
      }
      if (source == m_focus_hearth)
        m_sun_focus = previous;
      m_focus_hearth = source;
      m_sun_focus +=
        dt * beam / (1.f + weather.wetness.numerical_value_in (one));
      if (m_sun_focus >= ignition_time) {
        light_fire (session (), source);
        m_sun_focus = {};
      }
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
      if (!m_ready || !session ().unlocked (Machine::fire_truck))
        return;
      m_opening.stop ();
      m_way_back.stop ();
      dismiss_wheel ();
      m_heads_up.multiplayer_open = false;
      close_phone ();
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_live_input.clear ();
      m_rescue_cutscene.start (
        session (), m_places.base, world_ground (), m_trunk_field);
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

    bool MoppeGame::clear_return (RoadsidePlace& spot) {
      if (arrives_on_foot (session (), spot))
        return true;
      const auto m = driven_machine (logic ().m_doing).value_or (Machine::bike);
      std::vector<Parking::Neighbour> others;
      for (const auto& peer : m_company.peers)
        if (peer.snapshot)
          for_each_machine (
            peer.snapshot->fleet, [&] (Machine other, const auto& pose) {
              if (!peer.snapshot->equip.water_cargo.carries (other) &&
                  (other != Machine::jeep || !peer.snapshot->jeep_in_pickup))
                others.push_back ({ other,
                                    pose.position,
                                    true,
                                    peer.dressed.vehicle_scale (other) });
            });
      const auto bay = Parking::landing (
        parking_lot (), m, spot.machine, spot.heading, others);
      if (!bay)
        return false;
      spot.machine = *bay;
      if (spot.water_level)
        spot.water_level = y_of (*bay);
      return true;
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
      for_each_machine (session ().fleet (), [&] (Machine m, const auto& body) {
        if (driven_machine (logic ().m_doing) != m &&
            !logic ().m_equip.water_cargo.carries (m) &&
            !(m == Machine::jeep && session ().jeep_in_pickup ()))
          avoid.push_back (body.position ());
      });
      for (const RemotePeer& peer : m_company.peers) {
        if (!peer.snapshot)
          continue;
        const CompanionSnapshot& theirs = *peer.snapshot;
        if (theirs.walker)
          avoid.push_back (theirs.walker->position);
        if (theirs.pogo)
          avoid.push_back (theirs.pogo->position);
        for_each_machine (theirs.fleet, [&] (Machine m, const auto& pose) {
          if (!theirs.equip.water_cargo.carries (m))
            avoid.push_back (pose.position);
        });
      }
      auto place = rescue_place_for (
        session (), m_places.bus, ground, subject_position (), avoid);
      if (!place || !clear_return (*place))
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

    void MoppeGame::regenerate_world (bool fresh) {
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
      dismiss_wheel ();
      m_scan = {};
      m_point = { .enabled = m_point.enabled,
                  .reel = m_point.reel,
                  .cruise = m_point.cruise };
      m_ready = false;
      m_skip_cinematic_requested = false;
      m_opening.forget ();
      m_waterfall_surface.clear ();
      m_bridges.clear ();
      m_tunnels.clear ();
      m_wakes.clear ();
      m_lunar_realm.clear_gpu ();
      if (logic ().m_on_moon)
        return_to_earth ();
      m_fire_notice_age = 100.0f * u::s;
      m_sun_gaze = m_afterimage = m_sun_focus = {};
      m_drive_fall_cooldown = 12.0f * u::s;
      m_chimney_smoke_clock = 0.0f * u::s;
      m_snow_origin = {};
      m_snow_revision = 0;
      m_teleport_cut = false;
      const terrain::Seed next_seed =
        fresh ? terrain::next_seed (recipe ().seed ()) : recipe ().seed ();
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
      auto& bike = session ().bike ();
      const auto at =
        m_rider_home ? m_rider_home->bike : plan (m_spawn_position);
      bike.reset (position_value (world_ground ().on_ground (at, 1.2f * u::m)));
      if (m_rider_home)
        bike.set_heading (lift (plan_value (m_rider_home->out)));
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
