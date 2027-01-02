#include <moppe/carpentry/brygga.hh>
#include <moppe/environment.hh>
#include <moppe/game/equipment_step.hh>
#include <moppe/game/game.hh>
#include <moppe/game/guest_book.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_ride.hh>
#include <moppe/game/outing_obstacles.hh>
#include <moppe/game/pier_ledger.hh>
#include <moppe/game/range_obstacles.hh>
#include <moppe/game/traffic.hh>
#include <moppe/game/yard.hh>
#include <moppe/game/yard_view.hh>
#include <moppe/platform/live_edit.hh>
#include <moppe/profile.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace moppe::game {
  namespace {
    std::string_view walk_script () {
      static const char* name = environment ("MOPPE_WALK_START_ONLY")
                                  ? nullptr
                                  : environment ("MOPPE_WALK");
      return name ? name : "";
    }
  }

  void GameSession::sync_outing_parts (const Toboggan* run,
                                       plan_extent_t period,
                                       seconds_t dt) {
    const auto here = subject_position ();
    const auto frame = [&] (position_t at, const Mat4& axes) {
      return Mat4::translation (
               position_value (terrain::nearest_image (at, here, period))) *
             axes;
    };
    const auto remove = [&] (WorkPart& part) {
      sync_part (part, dt, {}, {}, {}, false, 0);
    };
    const auto& car = logic ().m_cable;
    if (car.line.outing) {
      const auto axes = Mat4::basis (direction_value (car.right),
                                     { 0, 1, 0 },
                                     direction_value (car.forward));
      sync_part (m_cabin,
                 dt,
                 frame (car.cabin (), car.cabin_axes ()),
                 { 0, 1.1f, 0 },
                 { 1.51f, 1.33f, 1.55f },
                 true,
                 0);
      sync_part (
        m_cradle,
        dt,
        frame (car.trolley (),
               axes * Mat4::rotation (car.cradle_tilt (), { 0, 0, 1 })),
        { 0, .43f, 0 },
        { .83f, .73f, 1.02f },
        true,
        0);
    } else {
      remove (m_cabin);
      remove (m_cradle);
    }
    if (!run) {
      remove (m_sled);
      remove (m_coach);
      remove (m_raft);
      remove (m_launch);
      return;
    }
    const auto axes = Mat4::basis (direction_value (run->site.across ()),
                                   { 0, 1, 0 },
                                   direction_value (run->site.forward));
    const auto site = frame (run->site.at, axes);
    sync_part (m_sled,
               dt,
               site * run->sled_frame (),
               { 0, .34f, 0 },
               { .48f, .34f, .84f },
               true,
               0);
    sync_part (m_coach,
               dt,
               site,
               { meters_value (run->bus) - 11,
                 meters_value (run->bed (run->start)) + 1.77f,
                 -70.5f },
               { 4, 1.7f, 1.48f },
               run->open || run->bus > -36.f * u::m ||
                 run->view == RunState::View::bus,
               0);
    sync_part (m_raft,
               dt,
               site,
               { 0,
                 meters_value (run->heave ()) - .13f,
                 meters_value (run->landing ()) },
               { 3.1f, .33f, 3.6f },
               run->works.raft != 0,
               0);
    sync_part (m_launch,
               dt,
               site,
               { -4, .21f, meters_value (run->boat) },
               { .94f, .45f, 1.91f },
               run->open || run->view == RunState::View::boat ||
                 run->splash > meters_t {},
               0);
  }

  TrafficBuffers::Farm::loan TrafficBuffers::borrow (std::size_t buses) {
    auto slot = m_free.try_borrow ();
    if (!slot)
      throw std::logic_error ("Too many simultaneous traffic samples");
    const auto capacity = (max_companions + 1) * machine_count + buses;
    if (slot->size () < capacity)
      *slot = Rack (capacity);
    return slot;
  }

  TrafficSample::TrafficSample (TrafficBuffers& buffers,
                                const GameSession& session,
                                const WorldLayout& places,
                                plan_extent_t period,
                                std::span<const MachineBody> peers,
                                bool include_parked,
                                const map::SurfaceGeometry* surface)
      : m_slot (buffers.borrow (
          places.bus.buses () + places.city.cars ().size () +
          places.lift.ferry ().buses () +
          BusLine::train_cars * places.rail.buses () +
          (places.layout.market ? places.layout.market->hauls.size () : 0))),
        m_bodies (m_slot->ref ()) {
    if (peers.size () > max_companions * machine_count)
      throw std::logic_error ("Companion fleet exceeds its roster");
    const auto here = session.subject_position ();
    m_bodies.write (peers).take_ready ();
    m_bodies.write (places.city.cars ()).take_ready ();
    const auto now = bus_time (session.logic ());
    for (const auto* line :
         { &places.bus, &places.lift.ferry (), &places.rail })
      line->each_bus (now, [&] (std::size_t, const BusPose& pose) {
        if (line->railway ()) {
          for (int i = 0; i < BusLine::train_cars; ++i)
            m_bodies.write (line->body (line->carriage (pose, i), here))
              .take_ready ();
        } else
          m_bodies.write (line->body (pose, here)).take_ready ();
      });
    if (surface && places.layout.market)
      market::each_truck (
        session.logic (),
        *places.layout.market,
        *surface,
        here,
        period,
        [&] (const MachineBody& body) { m_bodies.write (body).take_ready (); });
    m_visitors = m_bodies.buffered_size ();
    if (!include_parked)
      return;
    for (int i = 0; i < machine_count; ++i) {
      const auto m = static_cast<Machine> (i);
      if (retired_vehicle (m) || m == session.logic ().m_doing.machine ||
          (m == Machine::jeep && session.logic ().m_jeep_in_pickup))
        continue;
      auto body = session.machine_body (m);
      body.position = terrain::nearest_image (body.position, here, period);
      if (length (plan (body.position) - plan (here)) > 96.f * u::m)
        continue;
      if (body.towing)
        body.towed_position =
          terrain::nearest_image (body.towed_position, here, period);
      m_bodies.write (body).take_ready ();
    }
  }

  TrafficSample MoppeGame::traffic (bool include_parked) {
    return { *m_traffic,
             session (),
             m_places,
             world_ground ().period (),
             m_company.strangers,
             include_parked,
             &surface () };
  }

  PlayPlan MoppeGame::play_plan () const {
    // The winter starts only place the walker. Bump and boat-fish
    // continue to supply controls on the machines they stage.
    const auto walk = walk_script ();
    return m_director.read (
      { .menu = m_heads_up.wheel.menu_open () || m_heads_up.multiplayer_open,
        .connected = m_company.link != nullptr,
        .air_mail = m_air_mail.has_value (),
        .opening = m_opening.active (),
        .rescue = m_rescue_cutscene.active (),
        .customizing = m_customizer.open (),
        .moon = logic ().m_on_moon,
        .returning = m_way_back.active (),
        .filming = m_letters.filming (),
        .pointing = point_view (),
        .studio = m_studio.camera_active (),
        .script = !walk.empty () && walk != "ice" && walk != "ski" &&
                  !walk.starts_with ("cable") &&
                  (logic ().m_doing == Doing::on_foot () || walk == "bump" ||
                   walk == "trailer" || walk == "boat-fish" ||
                   walk == "shore:launch" || walk == "shore:delivery" ||
                   walk == "shore:return" || walk == "mallards" ||
                   walk == "market:lift" || walk == "market:back" ||
                   walk == "market:round" || walk == "market:quick"),
        .demo = m_demo.options ().pilot (),
        .dialog = dialog_open (),
        .reading_map = m_heads_up.map.open () });
  }

  bool MoppeGame::overlay_open () const {
    return m_heads_up.map.open () || dialog_open ();
  }

  bool MoppeGame::dialog_open () const {
    return m_capture.editing_note () || m_heads_up.wheel.open () ||
           m_customizer.open () || m_heads_up.multiplayer_open ||
           m_phone.open () || m_terminal.open ();
  }

  void MoppeGame::tick (seconds_t interval) {
    m_studio.poll (*this);
    if (!m_ready) {
      if (platform::live_edit)
        platform::live_edit->trail.clear ();
      m_simulation_clock.reset ();
      return;
    }
    if (auto* edit = platform::live_edit) {
      if (!edit->query.empty ()) {
        edit->answer = m_studio.inspect (*this, edit->query);
        edit->query.clear ();
      }
      if (edit->sample <= std::chrono::steady_clock::now () &&
          (edit->phase == platform::LiveEdit::recording ||
           edit->phase == platform::LiveEdit::listening)) {
        edit->scene =
          m_studio.inspect (*this, R"({"cmd":"state"})") + "\nNearby: " +
          m_studio.inspect (*this,
                            R"({"cmd":"find","kind":"places","limit":5})");
      }
    }
    // Stop the bike where the report was made. An online world keeps
    // stepping with neutral controls while the player writes.
    if (m_capture.editing_note () && !m_company.link) {
      m_simulation_clock.reset ();
      return;
    }
    if (m_point.pad && (!can_point () || logic ().m_game_over))
      leave_pad ();
    if (m_point.pad)
      aim_pad (interval);
    update_outing ();
    keep_company (interval);
    auto& gallery = m_heads_up.gallery;
    if (!m_capture.video_planned ())
      gallery.tick (interval);
    gallery.tagged = m_company.link && m_company.link->tagged ();
    for (auto player : gallery.hits)
      if (m_company.link && m_company.link->tag_player (player)) {
        gallery.last += 20;
        gallery.score += 20;
        gallery.scored_tag = true;
      }
    gallery.hits.clear ();

    // A video advances the world in exact 60 Hz steps, however slowly the
    // frames are written, so recorded motion is even. The steps whose
    // picture it does not keep go by without being drawn.
    if (m_capture.video_planned ()) {
      m_simulation_clock.reset ();
      const int steps = m_capture.video_steps ();
      for (int step = 0; step < steps; ++step) {
        gallery.tick (seconds (1.0f / 60.0f));
        tick_simulation (seconds (1.0f / 60.0f));
      }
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

  void MoppeGame::tick_wheel (seconds_t dt) {
    auto& wheel = m_heads_up.wheel;
    if (!wheel.open ())
      return;
    if (wheel.sheet () && !wheel.outings () && !(m_run && m_run->active ()) &&
        !keep_sheet (Interaction::Presence { interaction_present () }))
      return;
    if (wheel.page () == ActionWheel::gear &&
        winter_gear (session (), world_ground ()) != wheel.action (0).kind)
      finish_wheel ();
    else
      wheel.tick (dt);
  }

  void MoppeGame::tick_simulation (seconds_t dt) {
    MOPPE_PROFILE_ZONE ("MoppeGame::tick_simulation");
    if (!m_ready)
      return;
    logic ().m_frame_time = dt;
    if (logic ().m_game_over)
      return;

    if (m_places.fallen_targets != m_heads_up.gallery.down) {
      range_obstacles (
        m_trunk_field, WorldPlaces::range_site, m_heads_up.gallery);
      m_places.fallen_targets = m_heads_up.gallery.down;
    }

    if (m_first_play && play_plan ().in_field () && !overlay_open ()) {
      m_first_play = false;
      if (environment ("MOPPE_SHOW_CONTROLS") ||
          (!m_capture.taking_still () && !m_capture.video_planned () &&
           m_demo.options ().name.empty () && !environment ("MOPPE_WALK"))) {
        open_main_menu (m_heads_up.using_gamepad);
        m_heads_up.wheel.navigate (WheelAction::controls);
        m_heads_up.wheel.welcome = true;
        m_live_input.clear ();
        sync_pointer_capture ();
      }
    }
    if (m_point.tap_age < 1.f * u::s)
      m_point.tap_age += dt;
    tick_wheel (dt);
    const auto plan = play_plan ();
    if (!plan.pointing () || logic ().m_doing != Doing::on_foot ()) {
      if (m_point.gripping)
        session ().carry = {};
      m_point.gripping = m_point.pending_grab = false;
    }
    if (logic ().m_doing != Doing::on_foot () || !plan.in_field () ||
        overlay_open ())
      m_live_input.clear_hands ();
    if (!using_spyglass ())
      m_sun_focus = {};
    if (plan.pilot == Pilot::paused)
      return;

    if (m_heads_up.map.open ())
      m_live_input.clear_arrows ();
    const bool walking = logic ().m_doing == Doing::on_foot () &&
                         !session ().walker ().on_runners () &&
                         !session ().walker ().swimming () &&
                         plan.in_field () &&
                         !session ().logic ().m_camp.resting;
    InputFrame input = m_live_input.take_frame (dt, walking);
    if (walking && m_places.city.paired ()) {
      // Both players use the same fixed sideline axes.
      input.look_yaw = yaw_between (session ().walker ().heading (),
                                    m_places.city.pitch_forward ());
      input.look_pitch = {};
    }
    if (using_spyglass ()) {
      input.look_pitch *= .2f;
      input.look_yaw *= .2f;
    }
    if (plan.pilot == Pilot::coast)
      input = {};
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
    // Authored shots normally keep the chosen hour. During a time
    // lapse only the sky clock runs at MOPPE_DAY speed. The actors
    // remain paused and the camera still follows its real-time track.
    if (plan.scene == PlayScene::opening &&
        environment ("MOPPE_OPENING_TIME_LAPSE"))
      logic ().m_day_hours += m_sky.day ().pace * dt;
    const seconds_t total_time =
      seconds (static_cast<float> (seconds_into_play (logic ().m_total_time)));
    update_sky (total_time);

    step_scene (plan, input, dt, total_time, looking);
    const bool in_town = plan.in_field () && !logic ().m_on_moon &&
                         logic ().m_doing == Doing::on_foot ();
    const auto room = in_town
                        ? m_places.city.room (session ().walker ().position ())
                        : AlpineCity::Room::outside;
    if (room != AlpineCity::Room::pizzeria)
      m_meal = Meal::outside;
    else if (m_meal == Meal::outside)
      m_meal = Meal::menu;
    else if (m_meal == Meal::baking && (m_oven -= dt) <= seconds_t {})
      m_meal = Meal::pizza;
    if (!logic ().m_on_moon)
      m_places.city.step (dt,
                          world_ground (),
                          session ().subject_position (),
                          m_sky.sky ().clock,
                          logic ().m_weather.wetness,
                          in_town && walking && !using_spyglass ());
    // Camera cycling and mounting can both change the lens after point
    // steering runs. Release mouse look before the first frame back.
    sync_pointer_capture ();
    update_frame_flare (dt);
  }

  void MoppeGame::update_sky (seconds_t total_time) {
    m_sky.summer_outing = m_run && m_run->active ();
    m_sky.update (logic (), total_time);
    const auto before = play_date ();
    const auto today = m_sky.date_at (logic ().m_day_hours);
    if (today.index == before.index)
      return;
    active_date () = today;
    if (before.season () == today.season ())
      return;
    // Only change the untouched seasonal outfit. Keep personal choices.
    auto& avatar = logic ().m_customization.avatar;
    if (avatar == AvatarCustomization::for_season (before.season ()))
      avatar = AvatarCustomization::for_season (today.season ());
    if (before.season () == Season::Winter ||
        today.season () == Season::Winter) {
      refresh_ice ();
      build_home_base_marker ();
      m_heads_up.skating_lake = world_ground ().skating_lake ();
      m_heads_up.ski_run =
        world_ground ().ski_run (session ().snowmobile ().position ());
    }
    m_teleport_cut = true;
  }

  void MoppeGame::step_scene (PlayPlan plan,
                              InputFrame input,
                              seconds_t dt,
                              seconds_t total_time,
                              bool looking) {
    if (plan.scene == PlayScene::air_mail) {
      const int previous = m_air_mail->shot_index ();
      m_air_mail->time += dt;
      if (m_air_mail->time >= AirMail::duration)
        finish_air_mail ();
      else if (previous != m_air_mail->shot_index ())
        m_teleport_cut = true;
      return;
    }

    if (plan.scene == PlayScene::opening) {
      const OpeningDirector::Step opening =
        m_opening.step (input, dt, session (), surface (), m_sky);
      if (opening.left)
        leave_cinematic ();
      if (opening.played) {
        m_terminal.tick (dt, TerminalContext {});
        return;
      }
      // Skipping the opening spends the gesture. Re-elect the owner
      // of this same interval without advancing the clock twice.
      plan = play_plan ();
    }

    if (plan.scene == PlayScene::customizer) {
      m_customizer.tick (dt);
      return;
    }

    tick_communications (dt);
    tick_chimney (dt, total_time);
    const auto publish_door = [&] {
      const auto open = logic ().m_garage_door_open;
      if (m_places.base.garage.valid && m_places.published_door != open) {
        sync_garage_door (m_trunk_field,
                          WorldPlaces::garage_door,
                          m_places.base.garage,
                          open,
                          m_places.published_door);
        m_places.published_door = open;
      }
    };
    if (plan.scene == PlayScene::rescue) {
      m_trunk_field.focus (session ().fire_truck ().position ());
      const bool ended =
        m_rescue_cutscene.step (dt, session (), world_ground (), m_trunk_field);
      logic ().m_garage_door_open = m_rescue_cutscene.door_open ();
      publish_door ();
      if (ended)
        m_teleport_cut = true;
      return;
    }

    const auto before = logic ().m_doing;
    const auto catch_time = logic ().m_fishing.creel.last_time;
    const bool fire = logic ().m_camp.fire;
    if (plan.scene == PlayScene::moon)
      step_moon (input, dt);
    else {
      tick_garage (dt);
      publish_door ();
      step_field (plan, input, dt, total_time, looking);
    }
    check_lunar_transfer (input, dt);
    if (!m_company.link) {
      if (before != logic ().m_doing)
        m_phone.remember (travel_label (before) + " to " +
                          travel_label (logic ().m_doing));
      const auto& creel = logic ().m_fishing.creel;
      if (creel.last_time != catch_time) {
        const auto cm = std::lround (100.f * meters_value (creel.last.length));
        m_phone.remember ((creel.last_lost ? "Lost a " : "Kept a ") +
                          std::to_string (cm) + " cm " +
                          fish_name (creel.last.kind));
      }
      if (logic ().m_on_moon != (plan.scene == PlayScene::moon))
        m_phone.remember (logic ().m_on_moon ? "Reached the Moon"
                                             : "Returned to Earth");
      if (!fire && logic ().m_camp.fire)
        m_phone.remember ("Lit a campfire");
    }
    auto& goals = m_phone.goals ();
    goals.step (session (), dt);
    if (session ().badges () != 99)
      session ().set_badges (int (goals.total ()));
  }

  void MoppeGame::tick_communications (seconds_t dt) {
    // The phone took its trail reading at send time. Don't rescan the
    // road network and wildfire clusters each frame while waiting.
    PhoneContext ctx;
    ctx.clock = m_sky.sky ().clock;
    ctx.multiplayer_online = m_company.link != nullptr;
    m_phone.tick (dt, ctx);
    if (const auto stop = m_phone.take_arrival ()) {
      platform::set_text_input (false);
      if (!logic ().m_on_moon && logic ().m_doing == Doing::on_foot () &&
          !session ().carry.carried_by) {
        m_point.target.reset ();
        m_point.pan = {};
        teleport_from_map (stop->at);
        if (stop->facing) {
          session ().walker ().spawn (world_ground ().on_ground (stop->at),
                                      *stop->facing);
          if (point_view ())
            session ().orbit = *stop->facing;
          session ().settle_camera (surface ());
        }
      }
      sync_pointer_capture ();
    }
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
  }

  void MoppeGame::tick_chimney (seconds_t dt, seconds_t total_time) {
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
        const direction_t wind = WildfireSystem::wind_direction (total_time);
        session ().dust ().emit (
          m_places.base.house.chimney_top,
          velocity (direction_value (wind) * 0.9f + Vec3 (0.0f, 1.0f, 0.0f)),
          1,
          DisplayColor (0.86f, 0.87f, 0.89f),
          wisp);
      }
    }
  }

  void MoppeGame::tick_garage (seconds_t dt) {
    // Auto-open the garage's roll-up bay door when the player or fire truck
    // approaches it in live play (unless overridden from the computer)!
    if (m_places.base.garage.valid) {
      const auto near_garage = [&] (const position_t& p) {
        const plan_displacement_t d = plan (p) - plan (m_places.base.garage.at);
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
  }

  void MoppeGame::step_moon (InputFrame& input, seconds_t dt) {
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
    step_equipment (input, dt, false);
    auto& patrol = logic ().m_patrol;
    if (logic ().m_doing != Doing::on_foot () || !patrol.remaining)
      return;
    if (patrol.retry > seconds_t {}) {
      patrol.retry -= dt;
      if (patrol.retry <= seconds_t {})
        patrol = {};
      return;
    }
    const auto player = session ().walker ().position ();
    const auto front = session ().walker ().heading ();
    const auto side = spatial::left_of (front);
    patrol.cooldown -= dt;
    int selected = -1;
    auto closest = 30.f * u::m;
    for (int i = 0; i < 5; i++) {
      auto& scout = patrol.scouts[i];
      if (!scout.armour)
        continue;
      if (!patrol.awake)
        scout.at = player +
                   as_move (along (front, (11.f + 2.f * (i % 2)) * u::m)) +
                   as_move (along (side, (i - 2) * 3.f * u::m));
      auto delta = position_value (player) - position_value (scout.at);
      delta[1] = 0;
      const auto range = length (delta) * u::m;
      if (range < 1.6f * u::m) {
        scout.at = player + as_move (along (front, 13.f * u::m)) +
                   as_move (along (side, (i - 2) * 3.f * u::m));
        if (--patrol.shields == 0) {
          patrol.retry = 3.f * u::s;
          return;
        }
      } else {
        auto toward = unit_direction (delta / meters_value (range));
        scout.at =
          scout.at +
          as_move (along (toward, (1.1f + .12f * i) * u::m / u::s * dt));
        if (range < closest &&
            dot (direction_value (front), direction_value (toward)) < -.77f) {
          closest = range;
          selected = i;
        }
      }
      auto site = plan (scout.at);
      scout.at = at_height (site, m_lunar_realm.elevation_at (site));
    }
    patrol.awake = true;
    if (selected >= 0 && patrol.cooldown <= seconds_t {} &&
        (input.point_hand[0] || input.hang_hammock)) {
      auto& target = patrol.scouts[selected];
      patrol.target = target.at;
      patrol.cooldown = .32f * u::s;
      if (--target.armour == 0)
        --patrol.remaining;
    }
  }

  void MoppeGame::step_field (PlayPlan plan,
                              InputFrame& input,
                              seconds_t dt,
                              seconds_t total_time,
                              bool looking) {
    if (const auto& day = m_places.layout.market)
      m_places.market_obstacles.sync (m_trunk_field,
                                      WorldPlaces::market_site,
                                      *day,
                                      world_ground (),
                                      bus_time (logic ()));
    m_trunk_field.focus (session ().subject_position ());
    if (plan.scene == PlayScene::return_trip) {
      input = {};
      step_return (dt);
    } else {
      if (plan.pilot == Pilot::walk)
        input = m_walk.step (script_stage (), walk_script (), dt);
      else if (plan.pilot == Pilot::demo) {
        input = m_demo.steer (
          input, session (), m_parking, world_ground (), total_time, dt);
        const auto& clock = m_heads_up.downhill;
        if (m_demo.options ().name == "two-echoes" &&
            (clock.echo == DownhillClock::Echo::Quiet ||
             (clock.echo == DownhillClock::Echo::Matched &&
              clock.elapsed >= 1.5f * u::s)))
          input.drive = {};
      }
      if (m_letters.reel () && plan.pilot != Pilot::coast)
        m_letters.direct (logic (), input);
    }
    m_company.ride_along (session (), input);
    m_company.keep_time (session ());
    const bool riding_cable = step_cable (input, dt);
    const auto& cable = logic ().m_cable;
    const auto site =
      cable.line.outing ? std::optional (cable.top) : std::nullopt;
    if (site != m_cable_site) {
      cable_obstacles (
        m_trunk_field, WorldPlaces::cable_site, cable, world_ground ());
      m_cable_site = site;
    }
    if (riding_cable)
      return;
    // The ground shows what the basket holds, a restored one too.
    m_mushrooms.follow (logic ().m_basket);
    const auto floor = world_ground ();
    const AnimalGround animals = m_places.animal_ground (floor);
    const Surroundings around = surroundings (&animals);
    if (m_point.nozzle_down)
      nozzle_pointer (dt);
    assist_road (plan, input);
    const bool steering =
      (m_point.enabled || m_point.assisting) &&
      logic ().m_doing.way == Doing::Way::driving &&
      (m_point.road || m_point.stopping || m_point.pull.held ||
       !m_point.path.empty () || m_point.search.pending ());
    const auto nearby = traffic (steering);
    if (m_run &&
        (m_run->me || !m_run->active () || !m_heads_up.wheel.open ())) {
      if (m_run->trailer)
        m_run->direct (dt);
      else
        m_run->step (dt, m_heads_up.wheel.open () ? InputFrame {} : input);
    }
    if (m_run) {
      const auto& works = m_run->works;
      if (!m_built_run || works.bank != m_built_run->bank ||
          works.ramp != m_built_run->ramp || works.lift != m_built_run->lift ||
          works.kiosk != m_built_run->kiosk ||
          works.queue != m_built_run->queue) {
        toboggan_obstacles (m_trunk_field, WorldPlaces::run_site, *m_run);
        m_built_run = works;
      }
    }
    if (m_run && m_run->active ()) {
      input = {};
    } else if (m_point.enabled && logic ().m_riga.yard.sliding) {
      // The arrival at the bottom owns a fresh camera anchor. An
      // earlier click pointed at the landing, a storey above us.
      m_point.cancel_route ();
      m_point.target.reset ();
      session ().adventure.reset ();
    } else if ((m_point.enabled || m_point.assisting) &&
               !logic ().m_sand.active && !using_spyglass ()) {
      follow_point (input, dt, around, nearby.all ());
    }
    // Route a clock hold through the bench's ordinary wait input. Sliding
    // off the clock releases it, as do an overlay and getting to one's feet.
    if (m_point.clock_down) {
      const auto hit = pointed_prompt ();
      if (pointing () && !overlay_open () && hit && hit->bench_clock &&
          logic ().m_camp.resting &&
          logic ().m_camp.place_rest.kind == PlaceRest::Kind::bench)
        input.drive = 1.f * control_signal[one];
      else
        m_point.clock_down = false;
    }
    step_sauna (input, dt);
    const bool playing_sand = logic ().m_sand.active;
    const bool was_holding_hose = logic ().m_fire_hose;
    if (was_holding_hose && logic ().m_doing == Doing::on_foot ())
      session ().walker ().tether (
        session ().fire_hose_reel (), 0.0f * u::m, FireHose::max_length);
    const auto meals = logic ().m_hospitality.meals;
    m_places.lift.sync (session (), floor.period (), dt);
    session ().sync_outing_parts (
      m_run ? &*m_run : nullptr, floor.period (), dt);
    const GameSessionAdvanceResult advance =
      advance_game_session (world (),
                            surface (),
                            session (),
                            input,
                            dt,
                            &m_trunk_field,
                            ground_cover (session ().subject_position ()),
                            generated_world ().water_view (),
                            nearby.visitors (),
                            &around);
    m_company.carry_along (session (), input, dt, m_trunk_field);
    // A crossed grab can turn us into the passenger this tick. Releasing
    // our old grip must not clear the passenger's acknowledgement.
    if (session ().carry.load == Load::none)
      m_point.gripping = false;
    const auto& hiker = session ().walker ();
    if (logic ().m_doing == Doing::on_foot () && hiker.grounded () &&
        !session ().carry.carried_by && !logic ().m_camp.resting &&
        !logic ().m_sauna.busy () && !playing_sand && !m_customizer.open ()) {
      logic ().m_hiking.step (floor, hiker.position (), hiker.velocity (), dt);
      if (m_company.link)
        m_company.prefer (logic ().worn_avatar ().nearest_outfit ());
    }
    if (const auto& day = m_places.layout.market;
        day && !day->neighbours.empty ()) {
      const auto& player = session ().walker ();
      auto& feet = logic ().m_hospitality.footsteps;
      const bool walking = logic ().m_doing == Doing::on_foot () &&
                           !session ().carry.carried_by && !player.swimming ();
      const auto period = m_places.layout.period;
      if (auto walk = feet.step (
            *day,
            period,
            walking ? std::optional { moppe::plan (player.position ()) }
                    : std::nullopt,
            player.grounded (),
            dt)) {
        const auto book =
          market::GuestBook::open (recipe (), world ().resolution, period);
        const auto& pair = day->neighbours[*feet.pair];
        const auto changed = book.pass (pair, std::move (*walk));
        if (changed != market::Traces::Change::none) {
          feet.wet_notice = false;
          feet.notice = changed;
          feet.remaining = 6.42f * u::s;
          const bool worn = changed == market::Traces::Change::confirmed;
          std::cerr << "moppe: " << (worn ? "a return path" : "one walk")
                    << " between " << day->name (pair.garden) << " and farm "
                    << pair.farm << '\n';
        }
      }
      const auto& camp = logic ().m_camp;
      std::optional<position_t> sitting;
      if (walking && camp.resting &&
          camp.place_rest.kind == PlaceRest::Kind::bench &&
          place_rest_load (camp, logic ().m_total_time) >
            .97f * proportion[one])
        sitting = camp.place_rest.seat;
      if (auto guest = feet.witness (*day,
                                     period,
                                     sitting,
                                     market::phase (bus_time (logic ())),
                                     logic ().m_weather.rain,
                                     dt)) {
        const auto book =
          market::GuestBook::open (recipe (), world ().resolution, period);
        const auto& pair = day->neighbours[*guest];
        if (book.record_rain (pair)) {
          feet.wet_notice = true;
          feet.remaining = 6.42f * u::s;
          std::cerr << "moppe: remembered the rain at "
                    << day->name (pair.garden) << " during the exchange\n";
        }
      }
    }
    const auto& help = logic ().m_hospitality;
    if (meals != help.meals && m_places.layout.market) {
      const auto book = market::GuestBook::open (
        recipe (), world ().resolution, m_places.layout.period);
      if (!book.directory.empty ()) {
        const auto last =
          std::ranges::max_element (help.book, {}, &market::Welcome::shared);
        for (const auto& p : m_places.layout.market->suppers)
          if (last != help.book.end () && p.delivery == last->delivery) {
            if (book.record (p, *last))
              std::cerr << "moppe: remembered a guest at this fire\n";
            else
              std::cerr << "moppe: cannot write guest book in "
                        << book.directory << '\n';
            break;
          }
      }
    }
    const bool riding = logic ().m_doing == Doing::driving (Machine::bike);
    const bool rally = logic ().m_doing == Doing::driving (Machine::rally_car);
    m_heads_up.downhill.step (
      floor.generated.trails ().downhills,
      floor.period (),
      riding || rally
        ? std::optional (moppe::plan (session ().subject_position ()))
        : std::nullopt,
      dt,
      logic ().m_landed_clean && logic ().m_landed_age <= dt,
      riding && play_season () == Season::Autumn,
      abs (input.drive) < .05f * control_signal[one] &&
        input.boost == proportion_t {},
      riding && m_outing == OutingId::echoes);
    if (!playing_sand && logic ().m_sand.active)
      focus_sand (true);
    if (const auto& plot = m_places.riga.kalna) {
      yard::follow (session (), floor, *plot);
      sync_yard_obstacles ();
    }
    if (around.pier) {
      auto& published = m_places.published_plank;
      const auto before = published;
      const auto& board = logic ().m_shore_repair;
      repair::sync (m_trunk_field,
                    WorldPlaces::repair_obstacle,
                    *around.pier,
                    board,
                    published);
      if (published != before && published && published->fastened) {
        const auto* path = environment ("MOPPE_SHORE_LEDGER");
        const auto* walk = environment ("MOPPE_WALK");
        if (path && *path &&
            (!walk || std::string_view (walk) != "shore:mend")) {
          const PierLedger ledger { static_cast<std::uint32_t> (
                                      recipe ().seed ().value),
                                    world ().resolution,
                                    m_places.layout.period,
                                    *around.pier };
          if (ledger.record (path, board))
            std::cerr << "moppe: recorded the last board on this pier\n";
          else
            std::cerr << "moppe: cannot record repair in " << path << '\n';
        }
      }
    }
    observe_letter (looking);
    handle_session_result (advance);
    // A short spring line takes out the last bit of way without
    // snapping the boat to a pose or holding it down against the waves.
    const auto moor = [&] (auto& line, Machine machine, auto& hull) {
      if (!line)
        return;
      const auto aboard = logic ().m_doing == Doing::driving (machine);
      const auto& berth = m_places.lake_landings[*line];
      const auto at = hull.position ();
      const auto d = terrain::torus_offset (
        moppe::plan (at), moppe::plan (berth.berth), places_period ());
      if ((aboard && (!m_point.finish || m_point.road)) ||
          length (d) > PointPlay::line_length || session ().hauling ()) {
        line.reset ();
        return;
      }
      if (!hull.asleep ()) {
        const auto settle =
          std::max (1.2f * u::s, length (d) / (1.6f * u::m / u::s));
        auto slip = hull.velocity () -
                    velocity (x_of (d) / settle, {}, z_of (d) / settle);
        velocity_value (slip)[1] = 0.f;
        const auto brake = std::min (1.f, scalar_value (dt / (.24f * u::s)));
        hull.push (at,
                   quantity_cast<isq::impulse> (-slip * hull.mass () * brake));
      }
      if (aboard && length (d) < 1.f * u::m) {
        const auto& pier = m_places.layout.stages[berth.stage];
        const SiteFrame site { pier.root, pier.out };
        const auto step = site.world (
          displacement (pier.half_width - .32f * u::m,
                        .025f * u::m,
                        pier.fitted->floor_length () - .62f * u::m));
        session ().set_boat_landing (
          terrain::nearest_image (step, at, places_period ()));
      }
    };
    moor (m_point.ski_line, Machine::jet_ski, session ().jet_ski ());
    moor (m_point.boat_line, Machine::boat, session ().boat ());
    update_destination ();
    step_equipment (input, dt, was_holding_hose);
    tick_falling_tree (dt);
    make_room ();
    finish_camera (dt);
  }

  void MoppeGame::step_return (seconds_t dt) {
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
      if (!clear_return (spot)) {
        m_way_back = {};
        return;
      }
      set_down (session (), spot);
      session ().settle_camera (surface ());
    }
    if (!m_way_back.active () && m_company.peers.empty () &&
        m_way_back.place ().stop)
      wait_for_bus (logic (), m_places.bus, *m_way_back.place ().stop);
  }

  void MoppeGame::observe_letter (bool looking) {
    if (m_letters.carried ()) {
      std::optional<Passage> visit;
      if (m_letters.carried () == Letter::postcard && !m_letters.finished () &&
          !m_letters.destination ().empty ()) {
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
  }

  void
  MoppeGame::handle_session_result (const GameSessionAdvanceResult& advance) {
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
  }

  void MoppeGame::step_equipment (const InputFrame& input,
                                  seconds_t dt,
                                  bool was_holding_hose) {
    const bool moon = logic ().m_on_moon;
    auto& field = moon ? m_lunar_realm.trunks () : m_trunk_field;
    const auto equip_result = step_vehicle_equipment (session (),
                                                      input,
                                                      was_holding_hose,
                                                      dt,
                                                      world_ground (),
                                                      field,
                                                      m_demo.options ().name);
    if (moon)
      return;
    for (const std::uint32_t tid : equip_result.felled_trees) {
      m_forest.mark_felled (tid);
      if (m_renderer)
        m_renderer->remove_forest_tree (tid);
    }
    m_fire_notice_age += dt;
    if (equip_result.wildfire_extinguished) {
      if (!m_company.link)
        m_phone.remember ("Forest fire extinguished");
      m_fire_notice_age = 0.0f * u::s;
      std::cerr << "moppe: wildfire: forest fire extinguished!\n";
    }
    if (equip_result.new_wildfires > 0) {
      const auto& wildfire = session ().firefighting ().wildfire;
      const int active_fires =
        static_cast<int> (wildfire.active_cluster_count (places_period ()));
      const std::string alert =
        "Day " + std::to_string (wildfire.days_elapsed () + 1) + ": " +
        std::to_string (equip_result.new_wildfires) +
        (equip_result.new_wildfires == 1 ? " new forest fire broke out ("
                                         : " new forest fires broke out (") +
        std::to_string (active_fires) + " burning now)! Check the map.";
      m_phone.receive_peer_message (
        "Freja", DisplayColor (0.24f, 0.74f, 0.44f), alert, m_sky.sky ().clock);
    }
  }

  void MoppeGame::tick_falling_tree (seconds_t dt) {
    // Live gameplay: while driving a truck/car toward a burning wildfire, a
    // nearby tree beside the path can crack and fall ahead of you (ready for
    // the forest machine to come pick up!).
    const auto& wildfire = session ().firefighting ().wildfire;
    m_drive_fall_cooldown = std::max (0.0f * u::s, m_drive_fall_cooldown - dt);
    if (m_drive_fall_cooldown <= 0.0f * u::s && wildfire.active_count () > 0 &&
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
          for (const BurningTree& bt : wildfire.trees ()) {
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
  }

  void MoppeGame::finish_camera (seconds_t dt) {
    if ((session ().orbit || logic ().m_doing == Doing::gliding ()) &&
        !session ().interior () && logic ().m_cam_mode == CAM_CHASE) {
      const auto& k = m_places.riga.kalna;
      if (!(k && logic ().m_doing == Doing::on_foot () &&
            yard::keep_overhead (*k,
                                 logic ().m_riga.yard,
                                 session ().walker ().position (),
                                 session ().camera ().forward (),
                                 places_period ())))
        session ().camera ().keep_clear (m_trunk_field);
    }
    // The hammock draws the eye from the original shot each tick.
    if (m_point.from_dial && logic ().m_camp.resting)
      use_dial_eye ();
    m_capture_camera.override_camera (
      session (), world_ground (), dt, m_places.layout.market.get ());
    // Whichever camera is in use keeps to the subject's side of the
    // water, under it with a diver and over it otherwise.
    const position_t eye = session ().camera ().position ();
    const meters_t water = water_surface_at (world (),
                                             surface (),
                                             generated_world ().water_view (),
                                             eye,
                                             logic ().m_total_time);
    if (water > terrain::surface_elevation_value (
                  world_ground ().elevation (plan (eye))) *
                  u::m)
      session ().camera ().hold_off_water (water,
                                           logic ().m_doing ==
                                               Doing::on_foot () &&
                                             session ().walker ().submerged ());
  }
}
