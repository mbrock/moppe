// The frame: render() in the pass order of the original GL build, the
// loading and game-over screens; the captures taken of it are
// frame_capture.hh's.

#include <moppe/environment.hh>
#include <moppe/game/brygga_render.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/game.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/riga_fx.hh>
#include <moppe/game/weather_roofs.hh>
#include <moppe/platform/input.hh>
#include <moppe/platform/live_edit.hh>
#include <moppe/platform/platform.hh>
#include <moppe/profile.hh>
#include <moppe/shared/indoor_view.hh>
#include <moppe/terrain/torus.hh>

#include <array>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace moppe {
  namespace game {
    std::uint64_t MoppeGame::upload_fine_terrain (render::Renderer& r,
                                                  bool prime) {
      if (!m_fine_terrain) {
        r.set_fine_terrain_window ({});
        return 0;
      }
      // Cover the central 3x3 immediately at spawn or after a cut. Stream
      // the rest without draining 64 tiles (~16 MiB) into one frame arena.
      using Cache = terrain::FineTerrainCache;
      const int budget = prime ? 9 : 4;
      Cache::ReadyTile tile;
      for (int i = 0; i < budget && m_fine_terrain->pop_ready_gpu_tile (tile);
           ++i)
        r.upload_fine_terrain_tile (tile.slot_x,
                                    tile.slot_z,
                                    static_cast<int> (Cache::tile_fine),
                                    *tile.heights);
      const auto window = m_fine_terrain->window_state ();
      r.set_fine_terrain_window ({
        .origin_tx = window.origin_tx,
        .origin_tz = window.origin_tz,
        .tile_coarse_cells = window.tile_coarse_cells,
        .window_side = window.window_side,
        .valid_mask = window.valid_mask,
      });
      return window.revision;
    }

    void MoppeGame::render (render::Renderer& r) {
      MOPPE_PROFILE_FRAME ();
      MOPPE_PROFILE_ZONE ("MoppeGame::render");
      m_studio.poll (*this);
      m_point.choices.clear ();
      if (!m_ready) {
        m_atmosphere.listen ({});
        render_loading (r);
        return;
      }
      if (logic ().m_game_over) {
        m_atmosphere.listen ({});
        render_game_over (r);
        return;
      }

      const auto selected = play_plan ();
      const aspect_ratio_t aspect =
        (static_cast<float> (r.width_pts ()) / std::max (1, r.height_pts ())) *
        aspect_ratio[one];
      auto input = frame_view_input (aspect.numerical_value_in (one));
      const auto& avatar = logic ().m_customization.avatar;
      if (m_phone.camera () && logic ().m_doing == Doing::on_foot ()) {
        const auto& walker = session ().walker ();
        auto& lens = input.selected_camera;
        const auto size = avatar.scale ().numerical_value_in (one);
        lens.position = walker.eye_position ();
        lens.eye_residual = {};
        input.reveal_player = m_phone.selfie ();
        input.hide_player = !m_phone.selfie ();
        input.capture_field_of_view = 55.f * u::deg;
        if (m_phone.selfie ()) {
          const auto reach = along (walker.heading (), .85f * u::m);
          lens.position +=
            as_move ((reach + displacement (Vec3 (0, .08f, 0))) * size);
          lens.forward =
            direction_of (-reach - displacement (Vec3 (0, .06f, 0)));
        }
        lens.view = Mat4::look_at (
                      Vec3 (), direction_value (lens.forward), Vec3 (0, 1, 0)) *
                    Mat4::translation (-position_value (lens.position));
      }
      FrameView frame = compose_frame_view (input);
      // Only the local lens omits the handset. Friends still see it.
      if (m_phone.selfie () && frame.actors.walker)
        frame.actors.walker->holding_phone = false;
      // The second camera never drives input. Keep projecting each
      // click through the play view, even when the edit cuts away.
      const auto prior_camera = m_point.sauna_camera;
      m_point.sauna_camera =
        m_point.sauna_reel && m_point.reel ? sauna_insert (input) : 0;
      if (m_point.sauna_camera) {
        m_point.view = frame.camera;
        frame = compose_frame_view (input);
      }
      // Broadcast our own view even when both players watch each other.
      const bool playable = selected.in_field () && !logic ().m_on_moon &&
                            !logic ().m_sand.active && !m_point.sauna_camera;
      const auto& local = frame.camera;
      m_company.local_camera =
        playable ? CompanionCamera { local.position,
                                     local.frame_forward,
                                     local.up,
                                     local.field_of_view,
                                     frame.actors.helmet_camera }
                 : CompanionCamera {};
      if (!playable || overlay_open ())
        m_company.watching = 0;
      if (const auto* peer = m_company.watched ()) {
        const auto& cam = peer->camera;
        const auto forward = direction_value (cam.forward);
        auto up = direction_value (cam.up);
        if (length (cross (forward, up)) < .01f)
          up = std::abs (forward[1]) < .9f ? Vec3 (0, 1, 0) : Vec3 (1, 0, 0);
        input.selected_camera = {
          .position = cam.eye,
          .forward = cam.forward,
          .view = Mat4::look_at (Vec3 (), forward, up) *
                  Mat4::translation (-position_value (cam.eye)),
          .field_of_view = cam.lens,
        };
        input.capture_field_of_view = cam.lens;
        input.reveal_player = true;
        input.hide_player = false;
        input.spectator = true;
        frame = compose_frame_view (input);
      } else {
        m_company.watching = 0;
      }
      const bool on_moon = logic ().m_on_moon;
      if (!on_moon && m_places.shore && m_places.shore->jetty)
        frame.actors.plank =
          pose_plank (logic ().m_shore_repair,
                      *m_places.shore->jetty,
                      frame.actors.walker ? &*frame.actors.walker : nullptr,
                      frame.camera.position,
                      places_period (),
                      m_places.layout.boatyard.get (),
                      &session ().boat ());
      if (const auto& help = logic ().m_hospitality;
          (help.carrying || !help.book.empty ()) && !on_moon &&
          frame.actors.walker &&
          frame.actors.active_mode == Doing::on_foot () &&
          !logic ().m_camp.resting && !frame.actors.walker->lift &&
          !session ().walker ().swimming () && !session ().hauling () &&
          !logic ().m_fire_hose && session ().carry.load == Load::none &&
          m_places.layout.market)
        frame.actors.parcel =
          market::pose_portion (*frame.actors.walker,
                                *m_places.layout.market,
                                help,
                                bus_time (logic ()),
                                places_period (),
                                [&] (plan_position_t p) {
                                  return y_of (world_ground ().on_ground (p));
                                });
      m_company.stage_sauna (
        m_places.sauna, logic ().m_sauna, places_period ());
      const bool teleport_cut = std::exchange (m_teleport_cut, false);
      const bool story_cut = m_letters.cut ();
      if (avatar.size != AvatarSize::Normal || on_moon || teleport_cut ||
          story_cut || frame.scene != FrameSceneMode::Gameplay ||
          selected.scene == PlayScene::customizer) {
        m_boarding = {};
      } else {
        const auto ground = world_ground ();
        const auto& basket = logic ().m_basket;
        m_boarding.update (
          frame.actors,
          logic ().m_total_time,
          &ground,
          basket.used < basket.picked.size (),
          !m_company.dressed (logic ().worn_avatar ()).gardener ());
        // Aiming, authored shots and first person keep their own lens.
        const bool chase = selected.scene == PlayScene::field &&
                           frame.actors.camera_mode == CAM_CHASE &&
                           !input.capture_field_of_view && !input.hide_player &&
                           !input.reveal_player;
        if (!input.spectator &&
            m_boarding.follow (input.selected_camera, chase)) {
          // Both normal camera endpoints clear the ground, but the
          // intervening arc can cross the uphill bank of a road cut.
          auto& eye = input.selected_camera;
          const auto floor =
            y_of (ground.on_ground (plan (eye.position))) + .42f * u::m;
          const auto lift =
            floor - y_of (eye.position) - y_of (eye.eye_residual);
          if (lift > meters_t {}) {
            const auto up = displacement (meters_t {}, lift, meters_t {});
            const auto origin = m_boarding.figure->origin;
            const auto offset =
              quantity_cast<isq::displacement> (eye.position - origin) +
              eye.eye_residual;
            eye.forward =
              direction_of (along (eye.forward, offset.magnitude ()) - up);
            eye.position = at_height (plan (eye.position), floor);
            eye.eye_residual = eye_residual (origin, offset + up, eye.position);
            eye.view = Mat4::look_at (Vec3 (),
                                      direction_value (eye.forward),
                                      Vec3 (0, 1, 0)) *
                       Mat4::translation (-position_value (eye.position));
          }
          // Re-evaluate the view-dependent passes only during handoff.
          const auto door = frame.actors.fleet.caddy.door;
          frame = compose_frame_view (input);
          frame.actors.fleet.caddy.door = door;
        }
      }
      if (auto* edit = platform::live_edit) {
        const auto now = std::chrono::steady_clock::now ();
        if (now >= edit->sample) {
          edit->sample = now + std::chrono::milliseconds (500);
          const auto p = position_value (frame.hud.subject_position);
          const auto eye = position_value (frame.camera.position);
          const auto f = direction_value (frame.camera.frame_forward);
          std::ostringstream row;
          row << std::chrono::duration_cast<std::chrono::milliseconds> (
                   now.time_since_epoch ())
                   .count ()
              << ' ' << travel_label (logic ().m_doing) << " at " << std::fixed
              << std::setprecision (2) << p[0] << ' ' << p[1] << ' ' << p[2];
          edit->location = row.str ().substr (row.str ().find (' ') + 1);
          row << ' ' << eye[0] << ' ' << eye[1] << ' ' << eye[2] << ' '
              << std::setprecision (4) << f[0] << ' ' << f[1] << ' ' << f[2]
              << ' ' << frame.hud.speed.numerical_value_in (u::km / u::h);
          edit->trail.push_back (row.str ());
          if (edit->trail.size () > 240)
            edit->trail.pop_front ();
        }
      }
      const auto audio = on_moon ? Soundscape {} : soundscape (frame);
      m_atmosphere.listen (audio);
      if (on_moon) {
        m_lunar_realm.ensure_meshes (r, m_heads_up.hud.font ());
      } else {
        if (frame.actors.active_mode ==
            Doing::driving (Machine::nasa_shuttle)) {
          MOPPE_PROFILE_ZONE ("stream.lunar");
          m_lunar_realm.prepare_meshes (r, m_heads_up.hud.font ());
        }
        m_scene_lights.reset (m_places.bus.buses ());
        if (selected.scene != PlayScene::customizer && frame.actors.walker &&
            frame.actors.walker->flashlight) {
          const auto& w = *frame.actors.walker;
          const auto size = avatar.scale ().numerical_value_in (one);
          const auto height =
            (1.35f - .82f * w.sitting.numerical_value_in (one)) * u::m;
          const auto side = unit_direction (
            cross (Vec3 (0, 1, 0), direction_value (w.heading)));
          const auto clip = displacement (meters_t {}, height, meters_t {}) +
                            along (side, .12f * u::m) +
                            along (w.heading, .24f * u::m);
          m_scene_lights.add ({ .source = w.position + as_move (clip * size),
                                .axis = w.beam (),
                                .reach = 26.f * u::m,
                                .color = { 1.f, .95f, .78f },
                                .shape = render::LocalLight::Shape::full,
                                .lens = false });
        }
        const auto& camp = logic ().m_camp;
        m_scene_lights.add_fire (
          frame, camp.hearth, fire_burn (camp, logic ().m_total_time));
        for (const auto& peer : m_company.snapshots ())
          if (peer.hearth_laid)
            m_scene_lights.add_fire (frame, peer.hearth, peer.fire_burn);
        if (const auto hearth = market::cooking_fire (
              m_places.layout.market.get (),
              logic ().m_hospitality,
              bus_time (logic ()),
              places_period (),
              frame.camera.position,
              [&] (plan_position_t p) {
                return y_of (world_ground ().on_ground (p));
              }))
          m_scene_lights.add_fire (frame, hearth->at, hearth->burn);
        m_places.light_beacons (frame, logic ().m_beacon_burn, m_scene_lights);
        m_places.light_farms (frame, m_scene_lights);
        m_places.light_sauna (frame, logic ().m_sauna, m_scene_lights);
        const auto& car = logic ().m_cable;
        if (car.supper > seconds_t {}) {
          frame.lighting.lamp_position =
            car.bottom + as_move (along (car.forward, 4.84f * u::m) +
                                  displacement (Vec3 (0, 1.16f, 0)));
          frame.lighting.lamp_reach = 6.f * u::m;
          frame.lighting.lamp_color = DisplayColor (2.3f, 1.32f, .58f);
        }
        m_tunnels.illuminate (
          m_scene_lights, frame.camera.position, places_period ());
        m_places.railway.illuminate (
          m_scene_lights, frame.camera.position, places_period ());
        riga::illuminate (
          m_scene_lights, frame, logic (), m_places.riga, places_period ());
        m_places.riga_landscape.illuminate (m_scene_lights, frame);
        const auto& wildfire = session ().firefighting ().wildfire;
        frame.fires =
          wildfire.active_clusters (places_period (), m_fire_survey);
        wildfire.light_scene (frame, frame.environment.time, places_period ());
        if (selected.scene != PlayScene::customizer) {
          m_places.city.illuminate (m_scene_lights,
                                    frame,
                                    world_ground (),
                                    m_phone.preview (logic ().m_city_style));
          m_scene_lights.add_traffic (frame,
                                      session (),
                                      m_company.snapshots (),
                                      m_places.bus,
                                      places_period (),
                                      world_ground (),
                                      m_rescue_cutscene.active ());
        }
        frame.lighting.lights = m_scene_lights.view ();
      }
      if (selected.scene == PlayScene::customizer)
        m_customizer.stage_preview (frame, avatar, world_ground ());
      // A cut is a new view: the temporal history of the last one would
      // only smear into it.
      FrameWorkers::Batch batch (m_stream_workers);
      const bool opening_cut = m_opening.take_cut ();
      if (opening_cut || m_rescue_cutscene.take_cut () || teleport_cut ||
          story_cut || m_point.sauna_camera != prior_camera ||
          m_last_watched != m_company.watching)
        r.reset_temporal_state ();
      m_last_watched = m_company.watching;
      if (!on_moon) {
        // The rescue camera can stream while the script drives. Returning
        // control still primes the player's ground and nearby obstacles.
        const bool prime = teleport_cut && selected.scene != PlayScene::rescue;
        if (m_fine_terrain) {
          MOPPE_PROFILE_ZONE ("stream.fine_and_sites");
          // A new shot can start a metre from the face of a cliff.
          // Land the fine surface before evaluating its vegetation,
          // boulder feet and snow. The player has not teleported.
          const bool prime_ground = prime || opening_cut;
          if (prime_ground) {
            MOPPE_PROFILE_ZONE ("stream.prime");
            m_fine_terrain->prime_around (plan (frame.camera.position), 1);
          } else
            m_fine_terrain->update_focus (plan (frame.camera.position));
          m_fine_terrain->refine_queued ();
          const auto revision = upload_fine_terrain (r, prime_ground);
          m_places.cliffs.stream (r,
                                  m_trunk_field,
                                  generated_world (),
                                  m_places.layout,
                                  *m_fine_terrain,
                                  frame.camera.position,
                                  session ().subject_position (),
                                  batch,
                                  prime_ground || m_capture.taking_still ());
          std::optional<PlacesLandscape::Stream> stream;
          if (!prime && !m_capture.taking_still () && batch.parallel ())
            stream.emplace (
              batch, frame.camera.position, session ().subject_position ());
          m_places.settle_sites (r,
                                 world_ground (),
                                 m_trunk_field,
                                 logic ().m_camp,
                                 revision,
                                 stream);
        }

        {
          MOPPE_PROFILE_ZONE ("stream.forest");
          m_forest.update_streaming (r,
                                     frame.camera.position,
                                     session ().subject_position (),
                                     m_trunk_field,
                                     prime,
                                     &batch);
        }
        {
          MOPPE_PROFILE_ZONE ("stream.boulders");
          m_boulders.update_streaming (r,
                                       frame.camera.position,
                                       session ().subject_position (),
                                       m_trunk_field,
                                       prime,
                                       &batch);
        }
        {
          MOPPE_PROFILE_ZONE ("stream.mushrooms");
          const bool by_camera = input.spectator || m_studio.camera_active () ||
                                 selected.scene == PlayScene::opening;
          m_mushrooms.update_streaming (
            by_camera ? frame.camera.position : session ().subject_position (),
            prime || opening_cut);
          m_mushrooms.follow (logic ().m_basket);
        }
      }

      render::FrameParams params = frame_params_for (frame);
      params.winter = !on_moon && play_season () == Season::Winter;
      if (params.winter)
        frame.visibility.undergrowth = false;
      if (params.winter && m_sky.flurries ()) {
        // Dry powder uses the precipitation pass without wetting the
        // roads or triggering rain sounds.
        const auto fade = std::clamp (
          ((3100.f * u::m - y_of (params.camera_pos)) / (850.f * u::m))
            .numerical_value_in (one),
          0.f,
          1.f);
        params.rain = 1.1f * fade * scale_factor[one];
      }
      if (selected.scene == PlayScene::customizer &&
          m_customizer.snow_scene ()) {
        params.rain = {};
        params.mist = 1.f * proportion[one];
        params.clear_color = { .75f, .86f, .98f };
        params.fog_scale =
          .063f / u::m / avatar.scale ().numerical_value_in (one);
      }
      // Paving and reflected light use the eaves in fair weather too.
      if (!on_moon) {
        const auto eye = frame.camera.position;
        const auto ground = world_ground ();
        params.snow_melt = ground.snow_melt;
        // Kalna can sit above the snow line even in summer. Keep the
        // miniature course in a sunlit clearing without changing the slopes.
        if (logic ().m_sand.country.active && m_places.riga.kalna &&
            play_season () == Season::Summer)
          params.snow_melt.add (m_places.riga.kalna->sand.at, 22.f * u::m);
        for (std::size_t i = 0; i < params.snow_melt.count; ++i) {
          auto& patch = params.snow_melt.patches[i];
          patch.center =
            terrain::nearest_image (patch.center, plan (eye), ground.period ());
        }
        params.ground_clearance =
          y_of (eye) - y_of (ground.on_ground (plan (eye)));
        params.standing_water = generated_world ().road_surface ().boggy_near (
          plan (eye), 64.f * u::m);
        params.rain_roofs =
          weather_roofs (m_places.layout,
                         eye,
                         &generated_world ().road_surface (),
                         &m_places.base,
                         m_places.riga.hola ? &*m_places.riga.hola : nullptr,
                         &m_places.convivial);
      }
      if (!on_moon && m_places.sauna && logic ().m_sauna.revealed ()) {
        const auto& bath = logic ().m_sauna;
        const auto dark = bath.inside.numerical_value_in (one) *
                          (1.f - bath.foyer.numerical_value_in (one));
        params.exposure_bias *=
          1.f - dark * (.46f - .19f * bath.acclimate.numerical_value_in (one));
      }
      if (const auto& room = session ().interior ();
          room && selected.scene == PlayScene::point && !m_point.sauna_camera) {
        frame.visibility.cutaway = true;
        params.cutaway =
          indoor::cutaway (*room, frame.camera.position, places_period ());
      }
      params.subject_distance =
        m_capture_camera.portrait_distance ().value_or (0.f * u::m);
      if (selected.scene == PlayScene::letter &&
          frame.depth_of_field.max_blur > points_t {}) {
        params.sight_depth = std::max (
          meters_t {}, frame.depth_of_field.focus_distance - .18f * u::m);
      } else if (selected.scene == PlayScene::point) {
        const auto depth = [&] (position_t at) {
          return dot (position_value (at) -
                        position_value (frame.camera.position),
                      direction_value (params.cam_forward)) *
                 u::m;
        };
        auto z = depth (session ().subject_position ());
        if (m_point.focusing > seconds_t {})
          z = std::max (z, depth (m_point.subject));
        params.sight_depth = std::max (meters_t {}, z - .18f * u::m);
        // Lift the focused object a little in low light.
        if (m_point.focusing > seconds_t {} &&
            params.lamp_reach <= meters_t {}) {
          const auto strength =
            std::min (1.f, scalar_value (m_point.focusing / (.33f * u::s)));
          const auto across = along (params.cam_right, .68f * u::m);
          const auto toward = along (params.cam_forward, -.89f * u::m);
          const auto lift = displacement (Vec3 (0, 1.28f, 0));
          params.lamp_pos =
            m_point.subject +
            quantity_cast<isq::position_vector> (across + toward + lift);
          params.lamp_reach = 5.2f * u::m;
          params.lamp_color = scale_display (DisplayColor (1.12f, .92f, .68f),
                                             strength * scale_factor[one]);
        }
      }
      const SnowPack& snow = logic ().m_snow;
      auto corner = SnowPack::tile_at (plan (frame.camera.position));
      for (int& axis : corner)
        axis -= SnowPack::window / 2;
      if (snow.revision () != m_snow_revision ||
          (snow.revision () && corner != m_snow_origin)) {
        const bool any = snow.read (corner, m_snow_pixels);
        if (!any)
          m_snow_pixels.clear ();
        const meters_t tile = SnowPack::tile * SnowPack::spacing;
        r.set_snow_relief (plan_position (corner[0] * tile, corner[1] * tile),
                           SnowPack::window * tile,
                           SnowPack::depth,
                           SnowPack::pixels,
                           m_snow_pixels);
        m_snow_revision = snow.revision ();
        m_snow_origin = corner;
      }
      if (!m_capture.keeping_pace ())
        params.frame_rate_target = 0.0f * u::Hz;
      const auto finish_streaming = [&] {
        MOPPE_PROFILE_ZONE ("stream.finish");
        batch.finish ();
        m_places.finish_sites (r, m_trunk_field);
      };
      if (frame.visibility.undergrowth) {
        MOPPE_PROFILE_ZONE ("frame.undergrowth.masks");
        params.undergrowth = undergrowth_for (frame);
      }
      std::array<render::TyreMark, TyreTrace::limit> marks;
      if (!on_moon) {
        const auto eye = plan (params.camera_pos);
        const auto trail = logic ().m_tyre_trace.marks ();
        for (std::size_t i = 0; i < trail.size (); ++i) {
          auto& mark = marks[i];
          mark = trail[i];
          const auto run = mark.to - mark.from;
          mark.from = terrain::nearest_image (mark.from, eye, places_period ());
          mark.to = mark.from + run;
        }
        params.tyre_marks = std::span (marks).first (trail.size ());
      }
      std::vector<render::GroundContact> feet;
      if (const auto view = frame.graphics.contact_view;
          !on_moon && view != render::ContactView::off) {
        MOPPE_PROFILE_ZONE ("frame.contact");
        const auto eye = params.camera_pos;
        // The forest handles periodic images, felled trees and the
        // detached camera just as it does for the shadow pass.
        m_forest.root_contacts (feet, m_trunk_field, eye);
        m_mushrooms.ground_contacts (feet, eye);
        m_bridges.ground_contacts (feet, eye);
        for (auto c : m_places.landscape.contacts ()) {
          c.at = terrain::nearest_image (c.at, eye, places_period ());
          if (abs (x_of (c.at) - x_of (eye)) < 26.f * u::m &&
              abs (z_of (c.at) - z_of (eye)) < 26.f * u::m)
            feet.push_back (c);
        }
        params.contacts = feet;
        params.contact_view = view;
      }
      if (m_capture.pass_unseen (m_atmosphere)) {
        finish_streaming ();
        return;
      }
      bool drawing;
      {
        MOPPE_PROFILE_ZONE ("frame.begin");
        drawing = r.begin_frame (params);
      }
      if (!drawing) {
        // A missing drawable skips presentation, but simulation still
        // needs this revision's colliders before its next step.
        finish_streaming ();
        if (m_capture.video_audio ())
          throw std::runtime_error ("video: drawable lost during audio take");
        return;
      }
      // Only a successful begin knows the current scene resolution.
      // Keep requests pending through a missed drawable.
      // Start text input only after the clean frame reaches the recorder.
      const bool editing_note = m_capture.editing_note ();
      const bool shutter = m_phone.take_photo ();
      if (shutter)
        m_capture.request_snapshot ();
      const bool captured =
        m_capture.before_frame (r,
                                frame,
                                { generated_world (),
                                  m_sky,
                                  logic ().m_day_hours,
                                  logic ().m_total_time,
                                  subject_position (),
                                  logic ().m_on_moon },
                                selected.scene == PlayScene::opening,
                                audio);
      // One row per recorded frame. The study can follow skipped time
      // and cuts without advancing the simulation while drawing.
      if (static const bool report = environment ("MOPPE_BODY_REPORT");
          report && m_capture.took_video_frame ()) {
        const auto b = logic ().m_body.pose ();
        const auto value = [] (auto q) { return q.numerical_value_in (one); };
        std::fprintf (stderr,
                      "body %.6f %d %.5f %.3f %.5f %.5f %.5f %.5f %d "
                      "%.5f %.3f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n",
                      seconds_into_play (logic ().m_total_time),
                      static_cast<int> (logic ().m_doing.way),
                      value (b.breath_phase),
                      60.f * b.breath_rate.numerical_value_in (one / u::s),
                      value (b.breath),
                      value (b.depth),
                      value (b.inhale),
                      value (b.exhale),
                      b.held,
                      value (b.heart_phase),
                      60.f * b.heart_rate.numerical_value_in (one / u::s),
                      value (b.pulse),
                      value (b.tension),
                      value (b.arousal),
                      value (b.stamina),
                      value (b.fatigue),
                      value (b.hunger),
                      value (b.sauna_need),
                      value (logic ().m_fabric.saturation));
      }
      m_studio.before_frame (r);
      {
        // The sun may see the wearer first. Share one wardrobe frame
        // through caster collection and the subsequent colour pass.
        std::optional<figure::ScopedWeather> weather;
        if (!on_moon) {
          const auto& light = frame.lighting;
          const auto sky = figure::exposure_at (
            frame.environment.time,
            light.rain,
            std::max (0.f, direction_value (light.sky_sun)[1]) *
              proportion[one],
            light.cloudiness.numerical_value_in (one) * proportion[one],
            WildfireSystem::wind_direction (frame.environment.time));
          weather.emplace (m_wardrobe,
                           sky,
                           frame.actors.preview_time.has_value (),
                           &logic ().m_fabric);
        }
        {
          MOPPE_PROFILE_ZONE ("frame.world");
          draw_world_layers (r, frame);
        }
        {
          MOPPE_PROFILE_ZONE ("frame.actors");
          draw_actor_layers (r, frame);
        }
      }
      {
        MOPPE_PROFILE_ZONE ("frame.undergrowth");
        draw_sky_and_undergrowth (r, frame);
      }
      {
        MOPPE_PROFILE_ZONE ("frame.effects");
        {
          MOPPE_PROFILE_ZONE ("frame.opaque");
          light_opaque_scene (r, frame);
        }
        {
          MOPPE_PROFILE_ZONE ("frame.water");
          draw_water_surfaces (r, frame);
        }
        {
          MOPPE_PROFILE_ZONE ("frame.glass");
          r.draw_model_glass ();
          draw_boat_wakes (r, frame);
          draw_actor_glows (r, frame);
        }
        draw_effect_layers (r, frame);
      }
      if (input.spectator) {
        m_scan.clear_tags ();
        m_heads_up.draw (r, hud_world (), m_opening, frame);
      } else if (m_phone.camera ()) {
        auto& dl = m_heads_up.dl;
        auto& text = m_heads_up.text;
        dl.clear ();
        text.clear ();
        if (!shutter) {
          const auto safe = platform::safe_insets ();
          dl.translate (points_value (safe.left), points_value (safe.top), 0);
          m_phone.draw (dl,
                        text,
                        m_heads_up.hud.font (),
                        float (r.width_pts ()) * u::pt - safe.left - safe.right,
                        float (r.height_pts ()) * u::pt - safe.top -
                          safe.bottom,
                        phone_context ());
          text.translate (points_value (safe.left), points_value (safe.top));
        }
        r.draw_hud_text (text);
        r.draw_hud (dl);
      } else if (using_spyglass ()) {
        m_scan.clear_tags ();
        auto& glass = m_heads_up.curves;
        glass.clear ();
        const auto x = .5f * r.width_pts (), y = .5f * r.height_pts ();
        const auto radius = .91f * std::min (x, y);
        const auto rim =
          [&] (float size, float half, DisplayColor color, float opacity) {
            glass.add_ellipse (x,
                               y,
                               1.f,
                               0.f,
                               size,
                               size,
                               half,
                               color,
                               opacity,
                               {},
                               0.f,
                               0.f,
                               -.6f,
                               -.8f,
                               0.f);
          };
        const auto border = .5f * (std::hypot (x, y) - radius) + 2.f;
        const DisplayColor brass (.82f, .62f, .32f);
        rim (radius + border, border, { .018f, .016f, .014f }, 1.f);
        rim (radius + 4.f, 1.4f, brass, .85f);
        rim (radius - 2.f, 2.f, {}, .55f);
        rim (.045f * radius, 1.1f, {}, .65f);
        rim (.045f * radius, .55f, { 1.f, .94f, .76f }, .95f);
        if (m_sun_focus > seconds_t {}) {
          const auto progress =
            (m_sun_focus / ignition_time).numerical_value_in (one);
          const auto left = x - .28f * radius, right = x + .28f * radius;
          const auto at = y + .74f * radius;
          glass.add_line (left, at, right, at, 3.5f, {}, .82f);
          glass.add_line (left,
                          at,
                          left + progress * (right - left),
                          at,
                          2.f,
                          { 1.f, .62f, .14f },
                          1.f);
        }
        r.draw_hud_curves (glass);
      } else if (logic ().m_sand.active && !m_heads_up.wheel.outings ()) {
        m_scan.clear_tags ();
        draw_sand_hud (r);
        draw_outings (r);
      } else if (!m_point.sauna_camera) {
        MOPPE_PROFILE_ZONE ("frame.hud");
        m_scan.clear_tags ();
        if (scan_visible () && frame.visibility.game_hud &&
            !m_heads_up.hud.hidden () && !overlay_open () &&
            logic ().m_doing == Doing::on_foot ())
          draw_scan (r, frame);
        // A clean take still runs the letter's actor and camera. Keep its
        // titles, matte and subtitles off the picture with MOPPE_HUD=none.
        const bool letter =
          m_letters.carried () && !overlay_open () && selected.in_field () &&
          !m_studio.camera_active () && !m_heads_up.hud.hidden () &&
          (m_letters.reel () || m_letters.filming () ||
           (frame.visibility.game_hud && !scan_visible ()));
        const auto top = letter ? platform::safe_insets ().top : points_t {};
        auto hud = hud_world ();
        hud.toboggan = m_run && m_run->active ();
        if (letter)
          hud.caption_top = letter_margin (r);
        // The minimap would cover the near corner of the shared pitch.
        if (!m_places.city.paired () || overlay_open () ||
            m_heads_up.map.expanded ())
          m_heads_up.draw (r, hud, m_opening, frame);
        if (letter)
          draw_letter (r, top);
        auto tip = m_cursor;
        if (pad_aiming ())
          tip = platform::CursorPosition { m_point.x, m_point.y };
        if (!tip && m_point.hovering &&
            (m_point.reel || (m_point.cruise && !m_point.cue)))
          tip = platform::CursorPosition { m_point.x, m_point.y };
        const bool drag = m_heads_up.map_dragging || m_point.pull.dragging;
        const auto chart_action = [&] () {
          if (!tip || m_heads_up.map.search)
            return false;
          const auto& nav = m_heads_up.navigator;
          const auto safe = platform::safe_insets ();
          const auto x = tip->x - safe.left, y = tip->y - safe.top;
          using Hit = Navigator::Hit;
          const auto hit = nav.hit (x, y);
          if (hit == Hit::ground || hit == Hit::outside)
            return m_heads_up.map.open () || m_heads_up.map.expanded ()
                     ? nav.targets.find (x, y) != nullptr
                     : m_heads_up.on_chart (tip->x, tip->y);
          return hit != Hit::frame;
        };
        const bool action = chart_action ();
        m_cursor_cue = drag     ? CursorCue::drag
                       : action ? CursorCue::choose
                                : CursorCue::point;
        if (m_point.enabled || m_point.assisting) {
          m_point.view = frame.camera;
          if (frame.visibility.game_hud &&
              (!m_heads_up.hud.hidden () || m_heads_up.wheel.open ()))
            draw_pointer (r, frame.camera, top + hud.caption_top);
        }
        if (frame.visibility.game_hud || m_heads_up.wheel.open () ||
            m_heads_up.multiplayer_open)
          draw_outings (r);
        // Last in the native drawable. The hotspot includes the safe
        // insets already, even with a reduced scene render scale.
        if ((!m_heads_up.gallery.active || m_heads_up.wheel.outings ()) &&
            tip && !m_point.orbiting && draws_cursor () &&
            (overlay_open () ||
             (frame.visibility.game_hud && !m_heads_up.hud.hidden ()))) {
          // A modal dial owns the pointer even above an actionable landmark.
          if (m_heads_up.wheel.open ()) {
            const auto& wheel = m_heads_up.wheel;
            if (!wheel.reading () && wheel.page () != ActionWheel::guide)
              m_cursor_cue = CursorCue::menu;
            else
              m_cursor_cue = wheel_hit (tip->x, tip->y) ? CursorCue::choose
                                                        : CursorCue::point;
          }
          auto& cursors = m_heads_up.curves;
          cursors.clear ();
          // A pointer left where the ride started would sit over the
          // road or the map for kilometres. Let it go once the rider
          // has joined the lane. Any motion or click brings it back.
          const auto& p = m_point;
          const auto resting =
            !p.hovering || hypot (p.x - p.last_x, p.y - p.last_y) < 5.f * u::pt;
          const bool coast = resting && p.road && p.road->joined && p.lead &&
                             !p.pull.held && !p.stopping && !p.braking;
          // A menu tap is distinct from the last pathfinding click.
          // Let its pointer rest while sitting or sleeping. Deliberate
          // movement to another fixture keeps its hover and pointer.
          const bool sitting =
            logic ().m_sauna.seated &&
            hypot (p.x - p.tap_x, p.y - p.tap_y) < 3.f * u::pt;
          const bool idle = (coast || sitting) && !overlay_open () &&
                            !m_heads_up.map.expanded ();
          append_tap (cursors, p.tap_x, p.tap_y, p.tap_age);
          append_cursor (cursors,
                         tip->x,
                         tip->y,
                         m_cursor_cue,
                         idle ? p.age - p.mouse_time : seconds_t {});
          if (!cursors.empty ())
            r.draw_hud_curves (cursors);
        }
      }
      const bool burning = logic ().m_burning > seconds_t {};
      const bool danger =
        burning || m_sun_gaze > seconds_t {} || m_afterimage > seconds_t {};
      const auto* chat =
        logic ().m_on_moon ? nullptr : m_places.city.conversation ();
      std::string sports;
      bool pitch = false;
      if (!logic ().m_on_moon && logic ().m_doing == Doing::on_foot ()) {
        const auto& walker = session ().walker ();
        const auto room = m_places.city.room (walker.position ());
        if (walker.boarding ())
          sports = "W Ride  S Brake  Space Jump  E Off";
        else if (room == AlpineCity::Room::lobby ||
                 room == AlpineCity::Room::landing ||
                 room == AlpineCity::Room::vent ||
                 room == AlpineCity::Room::suite)
          sports = m_places.city.hotel_hint (room);
        else if (room == AlpineCity::Room::skatepark)
          sports = "E   Ride skateboard";
        else if (room == AlpineCity::Room::pitch && !m_heads_up.hud.hidden () &&
                 !m_places.city.autumn ()) {
          pitch = true;
          const auto& city = m_places.city;
          const auto score = std::to_string (city.goals ()) + " : " +
                             std::to_string (city.conceded ());
          sports = city.online () ? std::to_string (city.goals ())
                   : platform::touch_controls () ? score
                   : city.paired ()
                     ? "WASD   E       +       Arrows   Enter"
                     : "E      " + score + "      + Alex   Enter";
        }
        if (!sports.empty ())
          chat = sports.c_str ();
      }
      if (!overlay_open () && (danger || ((chat || m_meal != Meal::outside) &&
                                          !using_spyglass ()))) {
        auto& glare = m_heads_up.curves;
        glare.clear ();
        const auto x = .5f * r.width_pts (), y = .5f * r.height_pts ();
        const auto fade = seconds_value (m_afterimage) / 8.f;
        const DisplayColor spot (.16f, .05f, .22f);
        if (fade > 0.f) {
          for (int i = 1; i <= 12; ++i)
            glare.add_line (x, y, x + .1f, y, y * .018f * i, spot, .16f * fade);
        }
        const auto size = std::min (18.f, x / 11.f);
        const bool shared_score = pitch && !danger && m_places.city.online ();
        const auto half_width = (shared_score      ? 3.f
                                 : chat && !danger ? 9.5f
                                                   : 7.5f) *
                                size;
        // Leave the ball, aiming dots and board visible below the player.
        const auto at = y * (danger ? .52f : sports.empty () ? 1.45f : .27f);
        const bool special =
          m_meal == Meal::menu && logic ().m_basket.total () > 0;
        const auto label =
          burning                             ? "On fire! Get into water!"
          : m_sun_gaze > seconds_t {}         ? "Look away from the sun!"
          : danger                            ? "Your eyes are burning"
          : chat                              ? chat
          : special                           ? "E Classic · Shift+E Funghi"
          : m_meal == Meal::menu              ? "E   Order a Margherita"
          : m_meal == Meal::baking            ? "Pizza in the oven…"
          : m_meal == Meal::pizza && m_funghi ? "E   Eat pizza funghi"
          : m_meal == Meal::pizza             ? "E   Eat your pizza"
                                              : "Tack! See you soon!";
        glare.add_line (x - half_width,
                        at,
                        x + half_width,
                        at,
                        size,
                        danger ? DisplayColor (.16f, .035f, .015f)
                               : DisplayColor (.06f, .19f, .14f),
                        .94f);
        if (pitch && !danger) {
          for (int side : { -1, 1 }) {
            const auto cx = x + side * (half_width - .8f * size);
            const auto coat = side > 0 ? DisplayColor (1.f, .7f, .16f)
                                       : DisplayColor (.98f, .29f, .13f);
            glare.add_line (cx,
                            at - .34f * size,
                            cx + .1f,
                            at - .34f * size,
                            .27f * size,
                            coat,
                            1.f);
            glare.add_line (cx - .21f * size,
                            at + .34f * size,
                            cx + .21f * size,
                            at + .34f * size,
                            .29f * size,
                            coat,
                            1.f);
          }
        }
        if (!danger && !chat && m_meal != Meal::finished) {
          const auto cx = x - 6.8f * size;
          const auto dot =
            [&] (float dx, float dy, float radius, DisplayColor c) {
              const auto px = cx + dx * size, py = at + dy * size;
              glare.add_line (px, py, px + .1f, py, radius * size, c, 1.f);
            };
          dot (0, 0, .79f, { .94f, .65f, .32f });
          dot (0, 0, .65f, { .84f, .21f, .09f });
          for (int i = 0; i < 5; ++i) {
            const auto a = i * 1.257f;
            dot (.38f * std::cos (a),
                 .38f * std::sin (a),
                 .17f,
                 m_funghi && m_meal != Meal::menu
                   ? DisplayColor (.74f, .52f, .32f)
                   : DisplayColor (1.f, .92f, .71f));
          }
          dot (0, 0, .15f, { .23f, .58f, .19f });
          if (m_meal == Meal::baking)
            glare.add_line (x - 5.f * size,
                            at + .7f * size,
                            x + (5.f - 2.5f * seconds_value (m_oven)) * size,
                            at + .7f * size,
                            1.f,
                            { .94f, .65f, .32f },
                            1.f);
        }
        r.draw_hud_curves (glare);
        if (const auto* font = m_heads_up.hud.font ()) {
          m_heads_up.text.clear ();
          m_heads_up.dl.clear ();
          font->draw (m_heads_up.text,
                      x,
                      at + .34f * size,
                      label,
                      { .size = size },
                      render::TextAlign::Center);
          r.draw_hud_text (m_heads_up.text);
          r.draw_hud (m_heads_up.dl);
        }
      }
      using Edit = platform::LiveEdit;
      if (auto* edit = platform::live_edit;
          edit && edit->phase != Edit::idle && m_heads_up.hud.font ()) {
        constexpr const char* labels[] = { "",
                                           "Listening",
                                           "Working",
                                           "Compiling",
                                           "Live",
                                           "Undone",
                                           "Saved",
                                           "Failed",
                                           "Video",
                                           "Speech",
                                           "Listening + video",
                                           "Measuring",
                                           "Liv",
                                           "Rebuild needed",
                                           "Building preview",
                                           "Preview ready",
                                           "Restarting",
                                           "Preview running" };
        const auto now = std::chrono::steady_clock::now ();
        const bool decision =
          edit->phase == Edit::rebuild || edit->phase == Edit::ready;
        const bool busy =
          edit->phase == Edit::thinking || edit->phase == Edit::building ||
          edit->phase == Edit::inspecting || edit->phase == Edit::compiling;
        std::string label = labels[edit->phase];
        if (edit->phase == Edit::thinking && edit->in_space)
          label = "Moppe Space";
        if (busy || edit->phase == Edit::recording ||
            edit->phase == Edit::listening) {
          const auto elapsed = now - edit->started;
          const auto seconds = elapsed / std::chrono::seconds (1);
          label += "   " + std::to_string (seconds / 60) +
                   (seconds % 60 < 10 ? ":0" : ":") +
                   std::to_string (seconds % 60);
        }
        std::string action;
        if (decision) {
          action = edit->gamepad ? "Hold View + Y" : "Hold F9";
          action +=
            edit->phase == Edit::ready ? "   Restart once" : "   Build in Amp";
          action +=
            edit->gamepad ? "       View + B   Skip" : "       F7   Skip";
        } else if (edit->phase == Edit::listening ||
                   edit->phase == Edit::recording)
          action = edit->gamepad ? "View + A   Send     View + B   Cancel"
                                 : "F6   Send     F7   Cancel";
        else if (edit->phase == Edit::reply)
          action = edit->gamepad ? "View + A   Reply" : "F6   Reply";
        else if (edit->phase == Edit::applied)
          action = edit->gamepad ? "View + B   Undo     View + Y   Save"
                                 : "F7   Undo     F9   Save";
        auto& ink = m_heads_up.curves;
        ink.clear ();
        const DisplayColor accent = decision ? DisplayColor (1.f, .79f, .36f)
                                    : edit->phase == Edit::failed ||
                                        edit->phase == Edit::listening ||
                                        edit->phase == Edit::recording
                                      ? DisplayColor (1.f, .32f, .21f)
                                      : DisplayColor (.46f, 1.f, .68f);
        auto* font = m_heads_up.hud.font ();
        const render::TextStyle style { .size = 16.f, .tabular_figures = true };
        const render::TextStyle controls {
          .size = 14.f, .red = 1.f, .green = .83f, .blue = .5f
        };
        const auto half = std::clamp (r.width_pts () * .5f - 32, 96.f, 178.f);
        const auto x = 28 + half;
        auto& text = m_heads_up.text;
        text.clear ();
        font->draw (text, 56, 45, label, style);
        int bottom = 40;
        std::vector<int> dots;
        auto row =
          [&] (std::string caption, int lines, render::TextStyle face) {
            if (caption.empty ())
              return;
            caption.resize (std::min (caption.size (), size_t (512)));
            std::replace_if (
              caption.begin (),
              caption.end (),
              [] (unsigned char c) { return c < 32; },
              ' ');
            dots.push_back (bottom + 23);
            while (!caption.empty () && lines-- > 0) {
              size_t n = 0, space = 0;
              while (n < caption.size ()) {
                auto next = n + 1;
                while (next < caption.size () && (caption[next] & 0xc0) == 0x80)
                  ++next;
                if (font->measure (std::string_view (caption).substr (0, next),
                                   face) > 2 * half - 50)
                  break;
                if (caption[n] == ' ')
                  space = n;
                n = next;
              }
              if (!n)
                break;
              if (n < caption.size () && space)
                n = space;
              auto part = caption.substr (0, n);
              caption.erase (0, n);
              caption.erase (0, caption.find_first_not_of (' '));
              if (!lines && !caption.empty ())
                part += "...";
              bottom += 19;
              font->draw (text, 56, bottom + 5, part, face);
            }
            bottom += 4;
          };
        if (!edit->spoken.empty () &&
            (busy || decision || edit->phase == Edit::reply))
          row ("You   " + edit->spoken, 1, controls);
        if (busy && !edit->comment.empty ())
          row ("Amp   " + edit->comment, 2, style);
        row (edit->detail, 3, style);
        if (!action.empty ()) {
          bottom += 20;
          font->draw (text, 32, bottom + 4, action, controls);
        }
        for (int y = 40; y <= bottom; y += 2)
          ink.add_line (
            x - half, y, x + half, y, 16, { .025f, .07f, .08f }, .96f);
        if (!dots.empty ()) {
          ink.add_line (36, 50, 36, dots.back (), .7f, accent, .38f);
          for (auto y : dots)
            ink.add_line (36, y - 4, 36, y - 3, 2.5f, accent, 1.f);
        }
        for (int i = 0; i < 4; ++i)
          ink.add_line (x + half - 20 + i * 5,
                        45,
                        x + half - 20 + i * 5,
                        42 - 3 * i,
                        1.4f,
                        accent,
                        1.f);
        if (busy || decision) {
          const auto y = bottom + 9;
          ink.add_line (x - half, y, x + half, y, 1.4f, accent, .18f);
          if (busy) {
            const auto t =
              (now - edit->started) / std::chrono::milliseconds (1);
            const auto left =
              x - half + (2 * half - 40) * std::abs (t % 2400 - 1200) / 1200.f;
            ink.add_line (left, y, left + 40, y, 1.4f, accent, 1.f);
          } else if (edit->hold != decltype (edit->hold) {}) {
            const auto held = std::clamp (
              (now - edit->hold) / std::chrono::milliseconds (1) / 1000.f,
              0.f,
              1.f);
            ink.add_line (
              x - half, y, x - half + 2 * half * held, y, 1.4f, accent, 1.f);
          }
        }
        auto line = [&] (int a, int b, int c, int d) {
          ink.add_line (36 + a, 40 + b, 36 + c, 40 + d, 1.6f, accent, 1.f);
        };
        if (edit->phase == Edit::failed) {
          line (-5, -5, 5, 5);
          line (-5, 5, 5, -5);
        } else if (edit->phase == Edit::rebuild ||
                   edit->phase == Edit::building) {
          line (-6, -3, 0, -8);
          line (0, -8, 6, -1);
          line (-3, -5, 6, 6);
        } else if ((edit->phase >= Edit::applied &&
                    edit->phase <= Edit::saved) ||
                   edit->phase == Edit::ready || edit->phase == Edit::preview) {
          line (-7, 0, -2, 5);
          line (-2, 5, 7, -5);
        } else {
          for (int i = -2; i <= 2; ++i) {
            const int h = 8 - 3 * std::abs (i);
            line (4 * i, -h, 4 * i, h);
          }
        }
        r.draw_hud_curves (ink);
        r.draw_hud_text (text);
        r.draw_hud ({});
      }
      if (editing_note && m_heads_up.hud.font ())
        m_capture.draw_note (r, *m_heads_up.hud.font ());
      {
        MOPPE_PROFILE_ZONE ("frame.end");
        r.end_frame ();
      }
      finish_streaming ();
      m_studio.on_frame_presented (*this);
      m_capture.after_frame (captured, m_atmosphere);
      if (!editing_note && m_capture.editing_note ()) {
        m_live_input.clear ();
        session ().clear_controls ();
        platform::set_text_input (true);
        sync_pointer_capture ();
      }
    }

    void MoppeGame::render_loading (render::Renderer& r) {
      const points_t width = static_cast<float> (r.width_pts ()) * u::pt;
      const points_t height = static_cast<float> (r.height_pts ()) * u::pt;

      if (!m_arrival) {
        if (auto completed = m_loading.take_completed_world ())
          begin_arrival (r, std::move (completed));
      }

      // Share the world budget with the loading sky and the survey. The
      // latter can prepare reconstruction without allocating scene targets.
      render::FrameParams fp;
      fp.scene_scale = m_graphics.scene_scale;
      fp.render_scale_override = m_graphics.render_scale_override;
      fp.scene_megapixel_budget = m_graphics.scene_megapixel_budget;
      const auto loading = m_loading.status ();
      bool started = false;
      if (m_loading.surveying ())
        started = r.begin_survey_frame (loading.view, fp);
      else {
        // Hosts without the relief pass retain a low-rate sky.
        const position_t eye = position (Vec3 (0.0f, 34.0f, 0.0f));
        const position_t target = position (Vec3 (0.0f, 27.0f, -100.0f));
        fp.view = Mat4::look_at (
          position_value (eye), position_value (target), Vec3 (0, 1, 0));
        fp.proj = Mat4::perspective_reversed (
          64.0f * u::deg,
          (width / std::max (1.0f * u::pt, height)).numerical_value_in (one),
          render::camera_near_m,
          render::camera_far_m);
        fp.camera_pos = eye;
        const proportion_t loading_sun_height = 0.70f * proportion[one];
        fp.clear_color = horizon_color_for (loading_sun_height);
        fp.sun_dir = direction_of (displacement (Vec3 (0.82f, 0.58f, 0.0f)));
        sun_light_colors_for (
          loading_sun_height, fp.sun_diffuse, fp.sun_specular);
        fp.ambient = DisplayColor (0.58f, 0.55f, 0.48f);
        fp.elapsed = loading.elapsed;
        fp.exposure_bias = 1.0f * scale_factor[one];
        fp.sun_visibility = 0.32f * proportion[one];
        started = r.begin_frame (fp);
        if (started) {
          render::SkyParams sky;
          sky.time = loading.elapsed;
          sky.sun_height = loading_sun_height;
          sky.cloudiness = 0.14f * proportion[one];
          sky.sun_dir = fp.sun_dir;
          sky.fog_color = fp.clear_color;
          r.draw_sky (sky);
        }
      }
      if (!started) {
        advance_arrival ();
        return;
      }
      m_heads_up.draw_survey (r, loading);
      if (const char* prefix = environment ("MOPPE_SURVEY_CAPTURE")) {
        std::ostringstream path;
        path << prefix << '-' << std::setfill ('0') << std::setw (8)
             << std::lround (seconds_value (loading.elapsed) * 1000.f)
             << ".png";
        r.request_screenshot (path.str ());
        std::cerr << "moppe: survey " << path.str () << "  " << loading.title;
        if (loading.image)
          std::cerr << "  "
                    << terrain::surface_elevation_value (loading.image->low)
                    << ".."
                    << terrain::surface_elevation_value (loading.image->high)
                    << " m";
        std::cerr << '\n';
      }
      r.end_frame ();

      advance_arrival ();
    }

    void MoppeGame::render_game_over (render::Renderer& r) {
      render::FrameParams fp;
      fp.scene_scale = m_graphics.scene_scale;
      fp.render_scale_override = m_graphics.render_scale_override;
      fp.scene_megapixel_budget = m_graphics.scene_megapixel_budget;
      fp.clear_color = DisplayColor (0, 0, 0);
      fp.view = Mat4 ();
      fp.proj = Mat4 ();
      if (!r.begin_frame (fp))
        return;

      m_heads_up.dl.clear ();
      m_heads_up.text.clear ();
      m_heads_up.hud.draw_game_over (
        m_heads_up.dl,
        m_heads_up.text,
        static_cast<float> (r.width_pts ()) * u::pt,
        static_cast<float> (r.height_pts ()) * u::pt);
      m_heads_up.hud.publish_offers ();
      r.draw_hud_text (m_heads_up.text);
      r.draw_hud (m_heads_up.dl);
      r.end_frame ();
    }

  }
}
