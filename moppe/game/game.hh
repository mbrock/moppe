// The host for one world, session and set of NXT rules. The launch
// options have already been resolved by main.cc.
//
// This header is private to the game's own files: hosts reach the game
// through make_moppe_game (moppe_game.hh). The member functions are
// defined across game.cc and the game_*.cc files beside it, by topic.

#ifndef MOPPE_GAME_GAME_HH
#define MOPPE_GAME_GAME_HH

#include <moppe/frame_workers.hh>
#include <moppe/game/air_mail.hh>
#include <moppe/game/atmosphere.hh>
#include <moppe/game/blob_shadow.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/boat_render.hh>
#include <moppe/game/boulders.hh>
#include <moppe/game/bridge_render.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/companionship.hh>
#include <moppe/game/cruise_camera.hh>
#include <moppe/game/cursor.hh>
#include <moppe/game/customizer.hh>
#include <moppe/game/demo_pilot.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/forest.hh>
#include <moppe/game/frame_capture.hh>
#include <moppe/game/garments.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/heads_up.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/input_frame_adapter.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/local_route.hh>
#include <moppe/game/lunar_realm.hh>
#include <moppe/game/moppe_game.hh>
#include <moppe/game/opening_director.hh>
#include <moppe/game/phone.hh>
#include <moppe/game/play_director.hh>
#include <moppe/game/programming_terminal.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/rescue_cutscene.hh>
#include <moppe/game/scan.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/simulation_clock.hh>
#include <moppe/game/sky_clock.hh>
#include <moppe/game/studio_control.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/terrain.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/waterfall_surface.hh>
#include <moppe/game/way_back.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_loading.hh>
#include <moppe/game/world_places.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <atomic>

namespace nxtrt {
  template <typename T>
  class task;
}

namespace moppe {
  namespace game {
    class TrafficBuffers;
    class TrafficSample;

    class MoppeGame : public platform::Game {
      friend class StudioControl;

    public:
      MoppeGame (const LaunchOptions& options, terrain::WorldRecipe recipe);
      ~MoppeGame () override;

      // -- lifecycle ---------------------------------------------------

      void setup (render::Renderer& r, int, int) override;
      void resize (int, int) override;
      platform::Audio* audio () override {
        // The film clock and the audio callback cannot both consume it.
        return m_capture.video_audio () ? nullptr : &m_atmosphere;
      }
      Soundscape soundscape (const FrameView& frame) const;

      GameSession& session () noexcept {
        return *m_session;
      }

      const GameSession& session () const noexcept {
        return *m_session;
      }

      GameLogicState& logic () noexcept {
        return session ().logic ();
      }

      const GameLogicState& logic () const noexcept {
        return session ().logic ();
      }

      const GeneratedWorld& generated_world () const noexcept {
        return *m_generated_world;
      }

      GeneratedWorld& generated_world () noexcept {
        return *m_generated_world;
      }

      // The recipe and its bound parameters are known before the world is
      // generated; the loading screen runs on them alone.
      const terrain::WorldRecipe& recipe () const noexcept {
        return m_recipe;
      }

      const WorldParams& world () const noexcept {
        return m_params;
      }

      const map::SurfaceGeometry& surface () const noexcept {
        return generated_world ().surface ();
      }

      const map::SurfaceGeometry& active_surface () const noexcept {
        return logic ().m_on_moon ? m_lunar_realm.surface () : surface ();
      }

      const LunarRealm& lunar_realm () const noexcept {
        return m_lunar_realm;
      }

      // Trans-Lunar Injection (Earth -> Moon) and Trans-Earth Injection
      // (Moon -> Earth) in the NASA Space Shuttle.
      void travel_to_moon (bool landed_on_pad = false);
      void return_to_earth ();
      void check_lunar_transfer (const InputFrame& input, seconds_t dt);

      bool draws_cursor () const override;
      TouchMode touch_mode () const override;
      void cursor_position (std::optional<platform::CursorPosition>) override;
      void
      pointer_move (points_t x, points_t y, points_t dx, points_t dy) override;
      void pointer_button (platform::PointerButton button,
                           bool down,
                           points_t x,
                           points_t y) override;
      void pointer_scroll (points_t x,
                           points_t y,
                           platform::wheel_travel_t delta) override;

      // The trodden trail tread is loose dirt; bare eroded faces are soil;
      // turf holds most of its dust and throws up clods of itself, and
      // fallen leaves lie wherever the turned groves have dropped them.
      GroundCover ground_cover (const position_t& at) const;

      // The trailhead is marked by a cairn at the path's edge, built once
      // per world.
      void build_home_base_marker ();

      void draw_home_base_marker (render::DrawList& dl) const;

      // The scan (scan.hh): a ring out from the walker, and what it finds
      // labelled where it stands. `ago` starts it that long back.
      void start_scan (duration_t ago);

      bool scan_visible () const;
      void draw_scan (render::Renderer& r, const FrameView& frame);

      void activate_completed_world (std::unique_ptr<GeneratedWorld> completed);

      BuildSteps prepare_world_water ();
      void lay_boardwalks ();

      void prepare_world_surface ();

      void place_stars_and_player ();

      // What the session's step reaches for beside the ground
      // (surroundings.hh); what the animals read of the world is left
      // out unless the step is to tend them.
      Surroundings surroundings (const AnimalGround* animals = nullptr) const;

      // The active world as what stands on it reads it, and what parking
      // reads and moves.
      WorldGround world_ground () const {
        return { world (), generated_world (), m_trunk_field, m_land_relief };
      }

      // Far travel must see the same resident ground as the first frame.
      WorldGround destination_ground (plan_position_t at);
      void travel_to (plan_position_t target);

      ParkingLot parking_lot () {
        return { session (),    world_ground (),  m_places.layout,
                 m_trunk_field, m_spawn_position, &m_places.base };
      }

      // MOPPE_DEMO=forest: park the bike in the forest's densest conifer
      // stand.
      void move_spawn_to_forest ();

      // Separate a film location from the actual home and respawn point.
      position_t script_origin () const {
        return m_script_origin.value_or (m_spawn_position);
      }
      void grow_global_forest ();

      // Loose rock is planned from the finished surface each time a world
      // activates: it is cheap beside the forest and needs no cache.
      void scatter_boulders ();

      // The autumn's mushrooms come up around the trees each time a world
      // activates; like the boulders they are cheap and need no cache.
      void grow_mushrooms ();

      // Trunks, the larger boulders, and (once built) the places' walls
      // stop the rider alike, so all feed the one streamed collision
      // field.
      void settle_obstacles (bool with_places);

      // -- camp and the HUD ----------------------------------------------

      // What the HUD reads of the world and of play (heads_up.hh).
      HudWorld hud_world () const;

      // What the walk scripts stand in and move (capture_scripts.hh).
      ScriptStage script_stage ();

      // Main-thread setup presents each stage before touching the world
      // or the renderer. The host can still resize or quit between them.
      struct Arrival;
      void begin_arrival (render::Renderer& r,
                          std::unique_ptr<GeneratedWorld> completed);
      void advance_arrival ();
      nxtrt::task<void> finish_loading (render::Renderer& r);

      void upload_world_terrain (render::Renderer& r);
      std::uint64_t upload_fine_terrain (render::Renderer& r, bool prime);

      // -- company -----------------------------------------------------

      std::uint32_t this_world () const;
      WorldSummary this_world_summary () const;

      // Players begin beside vehicles parked on the same spots. Latecomers
      // shift theirs laterally by seniority rank and avoid peers' pads and
      // berths.
      void make_room (std::span<const CompanionSnapshot> newly_met);

      // Once a frame: hears other players (companionship.hh), making room
      // when newly met, and tells them how this one looks.
      void keep_company (seconds_t interval);

      // Connects or switches multiplayer transport in-game, or disconnects.
      void connect_multiplayer (const std::string& target);
      void disconnect_multiplayer ();
      void open_multiplayer_menu ();
      void close_multiplayer_menu ();
      void multiplayer_action (platform::Key key);
      void multiplayer_point (points_t x, points_t y, bool click);
      void step_multiplayer (int delta);
      void close_map_search ();
      void mark_destination (plan_position_t at, std::string name);
      bool ride_to (Directions::Way route, bool fast);
      TripPlanner m_trips;
      void update_destination (bool refresh = false);
      void accept_destination ();
      bool map_button (platform::PointerButton button,
                       bool down,
                       points_t x,
                       points_t y);
      void teleport_from_map (plan_position_t target);
      void close_phone ();
      PhoneContext phone_context () const;
      void apply_phone_send (const PhoneSendEvent& sent);
      std::optional<position_t>
      peer_position (const CompanionSnapshot& peer) const;
      void open_terminal (ProgrammingTerminal::Tab tab);
      void close_terminal ();
      TerminalContext terminal_context () const;
      void apply_terminal_action (const TerminalAction& action);
      RadarVisualState radar_visual_state () const;

      // -- simulation --------------------------------------------------

      void tick (seconds_t interval) override;

      PlayPlan play_plan () const;
      bool dialog_open () const;
      bool overlay_open () const;
      void tick_simulation (seconds_t interval);
      void tick_wheel (seconds_t dt);
      void step_scene (PlayPlan plan,
                       InputFrame input,
                       seconds_t dt,
                       seconds_t total_time,
                       bool looking);
      void tick_communications (seconds_t dt);
      void tick_chimney (seconds_t dt, seconds_t total_time);
      void tick_garage (seconds_t dt);
      void step_moon (InputFrame& input, seconds_t dt);
      void step_field (PlayPlan plan,
                       InputFrame& input,
                       seconds_t dt,
                       seconds_t total_time,
                       bool looking);
      void step_return (seconds_t dt);
      void observe_letter (bool looking);
      void handle_session_result (const GameSessionAdvanceResult& advance);
      EquipmentSystems equipment_systems ();
      void step_equipment (const InputFrame& input,
                           seconds_t dt,
                           bool was_holding_hose);
      void tick_falling_tree (seconds_t dt);
      void finish_camera (seconds_t dt);

      // -- rendering ---------------------------------------------------

      static render::FrameParams frame_params_for (const FrameView& frame);

      plan_extent_t places_period () const;

      // The vehicles lend their meshes to the sun's shadow before it is
      // drawn, so that they shade the ground under them and their own
      // insides; riders, skinned into a draw list, cast none.
      void cast_actor_shadows (render::Renderer& r,
                               const FrameView& frame,
                               const render::ShadowCascade& cascade);

      void draw_world_layers (render::Renderer& r, const FrameView& frame);

      void draw_actor_layers (render::Renderer& r, const FrameView& frame);

      void draw_sky_and_undergrowth (render::Renderer& r,
                                     const FrameView& frame);

      void light_opaque_scene (render::Renderer& r, const FrameView& frame);

      void draw_water_surfaces (render::Renderer& r, const FrameView& frame);

      // The boats' wakes lie on the water, so they are drawn over it.
      void draw_boat_wakes (render::Renderer& r, const FrameView& frame);

      void draw_actor_glows (render::Renderer& r, const FrameView& frame);

      void draw_effect_layers (render::Renderer& r, const FrameView& frame);

      bool loading () const override {
        return !m_ready;
      }
      void render (render::Renderer& r) override;

      seconds_t loading_interval () const override {
        return m_loading.surveying () ? .04f * u::s : .2f * u::s;
      }
      void render_loading (render::Renderer& r);
      void render_game_over (render::Renderer& r);

      // -- input -------------------------------------------------------

      // A launch recording itself runs its remote control by the frames of
      // play it has drawn, starting with the first.
      std::optional<platform::host_time_t> script_seconds () const override;

      void controls (const platform::ControlState& state) override;

      void key (platform::Key k, bool down) override;
      void gamepad_key (platform::Key k, bool down) override;

      void text_input (const char* utf8) override;

    private:
      FrameViewInput frame_view_input (float aspect) const;
      play_time_t rail_frame_time () const;

      void update_frame_flare ();

      position_t subject_position () const {
        return session ().subject_position ();
      }

      direction_t subject_heading () const {
        return session ().subject_heading ();
      }

      void leave_cinematic ();
      void start_air_mail ();
      void finish_air_mail ();
      void start_rescue_cutscene ();

      // G: the way back to the road by the nearest bus stop
      // (way_back.hh).
      void take_way_back ();
      void visit_station (const BusLine& line);

      void regenerate_world ();

      void revive ();
      void sync_pointer_capture () const;
      ActionWheel::Hit wheel_hit (points_t x, points_t y) const;
      void handle_key (platform::Key k, bool down, bool pad);
      void wheel_key (platform::Key key, bool pad);
      void finish_wheel (std::optional<WheelAction> action = {});
      bool m_release_stick = false;

      WorldParams m_params;
      terrain::WorldRecipe m_recipe;
      // Absent until the loading worker finishes the first world. The active
      // owner changes only in activate_completed_world(); all gameplay reads
      // go through the accessors above, so no stale reference aliases survive
      // a handoff.
      std::unique_ptr<GeneratedWorld> m_generated_world;
      // Declared after its world so session-held terrain and surface borrows
      // release first during normal teardown.
      std::unique_ptr<GameSession> m_session;
      WorldLoading m_loading;
      std::shared_ptr<Arrival> m_arrival;
      std::uint32_t m_company_world_tag = 0;
      GraphicsSettings m_graphics;
      // The day and its weather.
      SkyClock m_sky;
      position_t m_spawn_position;
      std::optional<position_t> m_script_origin;
      // Where the machines were parked, and the boat moored.
      Parking m_parking;
      position_t m_home_base_position;
      render::DrawList m_home_base_marker;
      // Each road place's name and RouteGraph place's name (place_names.hh),
      // concatenated in `m_sign_names` for fingerposts.
      std::vector<std::string> m_place_names;
      std::vector<std::string> m_route_place_names;
      std::vector<std::string> m_sign_names;
      RoadSigns m_signs;
      Scanner m_scan;
      Atmosphere m_atmosphere;
      bool m_skip_cinematic_requested = false;
      // The opening (opening_director.hh).
      OpeningDirector m_opening;
      std::optional<AirMail> m_air_mail;
      RescueCutscene m_rescue_cutscene;
      seconds_t m_chimney_smoke_clock = 0.0f * u::s;
      seconds_t m_drive_fall_cooldown = 12.0f * u::s;
      WayBack m_way_back;
      InputFrameAdapter m_live_input;
      SimulationClock m_simulation_clock;
      PlayDirector m_director;
      WaterfallSurface m_waterfall_surface;
      BridgeSurface m_bridges;
      Terrain m_terrain;
      std::unique_ptr<terrain::FineTerrainCache> m_fine_terrain;
      meters_t m_land_relief = 1.0f * u::m;
      SnowPack::Key m_snow_origin {};
      std::uint64_t m_snow_revision {};
      std::vector<std::uint8_t> m_snow_pixels;
      FrameWorkers m_stream_workers;
      ForestLandscape m_forest;
      BoulderLandscape m_boulders;
      // What stands at the ends of the roads, and what lives there.
      WorldPlaces m_places;
      void visit_riga (WheelAction::Kind place);
      void visit_sauna (bool film = false);
      void step_sauna (InputFrame& input, seconds_t dt);
      void focus_sand (bool enter);
      void sand_pointer (points_t x, points_t y);
      void nozzle_pointer (seconds_t dt);
      bool sand_exit (points_t x, points_t y) const;
      void draw_sand_hud (render::Renderer&);
      void yard_camera (FrameViewInput&, aspect_ratio_t) const;
      void frame_sauna (FrameViewInput& input) const;
      size_t sauna_insert (FrameViewInput& input) const;
      bool sauna_key (platform::Key, bool pad);
      bool tend_sauna (SaunaAction);
      bool choose_sauna (SaunaIntent);
      bool sauna_walk (InputFrame&, seconds_t, displacement_t);
      bool sauna_seat (bool);
      void draw_sauna_effects_layer (render::Renderer&, const FrameView&);
      MushroomPatch m_mushrooms;
      // Scratch for the basket's contents as drawn.
      std::vector<MushroomSite> m_basket_contents;
      // The other players, when connected, and any launch target waiting for
      // the first world to finish loading.
      Companionship m_company;
      std::unique_ptr<TrafficBuffers> m_traffic;
      SceneLights m_scene_lights;
      std::optional<std::string> m_pending_multiplayer;
      // Scratch for a pan's contents as drawn, and bus riders.
      std::vector<MushroomSite> m_pan_contents;
      std::vector<BusRider> m_bus_riders;
      // The boats' wakes, ours and the other player's, and their list.
      BoatWakes m_wakes;
      BoardingMotion m_boarding;
      figure::Wardrobe m_wardrobe;
      BlobShadow m_blob;
      mov::TrunkField m_trunk_field;
      LunarRealm m_lunar_realm;
      WildfireSystem m_wildfire;
      WildfireSystem::Survey m_fire_survey;
      WaterCannon m_water_cannon;
      FireHose m_fire_hose;
      HeliBucket m_heli_bucket;
      seconds_t m_fire_notice_age = 100.0f * u::s;
      // The automated captures' walk scripts and cameras, and the demo
      // autopilot.
      WalkScripts m_walk;
      CaptureCameras m_capture_camera;
      DemoPilot m_demo { DemoOptions::requested () };
      // The HUD, the map sheet, the avatar/vehicle customizer, and the quit
      // question.
      void open_customizer (
        bool startup,
        CustomizerScreen::Tab tab = CustomizerScreen::Tab::Avatar);
      void apply_customizer_action (const CustomizerScreen::Action& action);

      PlayerCustomization m_customization;
      CustomizerScreen m_customizer;
      Phone m_phone;
      ProgrammingTerminal m_terminal;
      std::optional<bool> m_manual_garage_door;
      bool m_manual_fire_alarm = false;
      HeadsUp m_heads_up;

      render::Renderer* m_renderer;
      FrameCapture m_capture;
      StudioControl m_studio;
      // Whether V may start and stop in-game clip recording.
      bool m_record_key = false;
      // L remembers the control preference even on a flight or a switch
      // to first person. Those views temporarily take the pointer.
      bool m_pointer_free = false;
      std::optional<platform::CursorPosition> m_cursor;
      CursorCue m_cursor_cue = CursorCue::point;
      struct PointTarget {
        position_t at;
        std::optional<Subject> item;
        // A short-lived offer on a prop, e.g. a tug on the float.
        std::optional<Affordance> in_hand;
        RideTap ride = RideTap::go;
        // The prop can be clicked before it comes into reach. 'at'
        // names a place to stand beside it, never inside its collider.
        std::optional<Affordance> fixture;
      };
      std::optional<PointTarget>
      sauna_target (position_t eye, direction_t ray, meters_t depth) const;
      struct PointPlay {
        bool enabled = false, reel = false, cruise = false;
        bool sauna_reel = false;
        bool grill_reel = false;
        std::optional<position_t> sauna_stop;
        size_t sauna_camera = 0;
        bool orbiting = false, hovering = false, released = false;
        bool panning = false;
        bool nozzle_down = false;
        bool clock_down = false;
        seconds_t nozzle_time {};
        bool pad = false, pad_press = false;
        control_signal_t aim_x {}, aim_y {};
        seconds_t pad_hint {};
        plan_displacement_t pan {};
        platform::PointerButton orbit_button {};
        points_t orbit_travel {};
        scale_factor_t zoom = 1.f * scale_factor[one];
        int cue = 0, cue_limit = -1;
        position_t cap {}, start {}, subject {};
        displacement_t shoulder {};
        seconds_t focusing {}, intro {};
        scale_factor_t magnification = 1.f * scale_factor[one];
        std::optional<FrameCamera> view;
        std::optional<FrameCameraReading> from_dial;
        points_t x {}, y {}, last_x {}, last_y {};
        seconds_t age {}, last_click = -1.f * u::s, idle {};
        seconds_t mouse_time {};
        points_t tap_x {}, tap_y {};
        seconds_t tap_age = 1.f * u::s;
        bool fast = false;
        std::optional<PointTarget> target;
        LocalRoute::Path path;
        bool onward = false;
        bool doorway = false;
        // The next bend of a posted walk is last, like the follower's
        // local path. Each leg runs through the live obstacle checks.
        LocalRoute::Path bends;
        bool look_ahead = false;
        LocalRoute search;
        RideBarriers walls;
        Doing mode = Doing::on_foot ();
        RouteProgress progress;
        RidePull pull;
        RideSteering steering;
        CruiseCamera vistas;
        std::optional<RoadRide> road;
        std::optional<RoadLead> lead;
        std::optional<RideStop> stopping;
        seconds_t exit_blocked_until {}, route_blocked_until {};
        bool braking = false, waiting = false;
        bool en_route (Doing current) const {
          return mode == current &&
                 (!path.empty () || road || search.pending ());
        }
        // The camera and destination ring follow the end of the walk,
        // even while the local planner works on an intermediate bend.
        const position_t* destination () const {
          if (path.empty () && !search.pending ())
            return nullptr;
          if (!bends.empty ())
            return &bends.front ();
          if ((search.pending () || onward) && target)
            return &target->at;
          return path.empty () ? nullptr : &path.front ();
        }
        void cancel_route () {
          from_dial.reset ();
          if (search.pending ())
            search.cancel ();
          path.clear ();
          doorway = false;
          bends.clear ();
          look_ahead = false;
          pull.release ();
          road.reset ();
          lead.reset ();
          stopping.reset ();
          progress = {};
          steering = {};
          waiting = braking = false;
          exit_blocked_until = route_blocked_until = {};
        }
      } m_point;
      Interaction m_interaction;
      Letters m_letters;
      void stage_letter ();
      void frame_letter (FrameViewInput& input) const;
      points_t letter_margin (const render::Renderer& r) const;
      void draw_letter (render::Renderer& r, points_t top);
      bool target_present (const PointTarget&) const;
      bool interaction_present () const;
      void open_pack (bool pad);
      void dismiss_wheel ();
      bool keep_sheet (Interaction::Observation fact);
      void finish_interaction (bool accept, bool depart = false);
      bool can_point () const;
      void point_focus (FrameViewInput& input) const;
      bool point_view () const;
      bool pointer_free () const;
      bool pad_aiming () const;
      void aim_pad (seconds_t dt);
      void move_pointer (points_t x, points_t y, points_t dx, points_t dy);
      void leave_pad ();
      bool pointing () const;
      std::optional<PointTarget> point_target (bool tracking = false) const;
      std::optional<direction_t> point_hand_aim (points_t x, points_t y) const;
      std::optional<Hud::PromptHit> pointed_prompt () const;
      void take_offer (const Affordance& offered);
      void point_click ();
      void pan_point (points_t dx, points_t dy);
      void use_dial_eye ();
      bool begin_camp_view (const PointTarget&);
      void point_route ();
      void walk_to (const PostedRoute& path);
      void advance_route ();
      TrafficSample traffic (bool include_parked);
      void stop_ride ();
      void slow_ride (InputFrame&, seconds_t, std::span<const MachineBody>);
      void steer_ride (InputFrame&, seconds_t, std::span<const MachineBody>);
      void pull_target (bool final);
      void release_ride (points_t x, points_t y);
      void stage_point_reel ();
      void point_reel (seconds_t dt);
      void stage_cruise ();
      void frame_cruise (FrameViewInput&) const;
      void cruise_reel (seconds_t dt);
      void follow_point (InputFrame&,
                         seconds_t,
                         const Surroundings&,
                         std::span<const MachineBody>);
      void
      draw_pointer (render::Renderer&, const FrameCamera&, points_t margin);
      // Cut temporal history on the next rendered frame after an instant map
      // teleport so TAA does not smear across the jump.
      bool m_teleport_cut = false;
      std::atomic<bool> m_ready;

      render::DrawList m_world_dl;
      // Where the shadow casters' riders go, to be thrown away.
      render::DrawList m_caster_dl;
    };
  }
}

#endif
